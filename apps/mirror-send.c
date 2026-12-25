/* mirror-send [WIDTH] [FPS] [SCREEN]: sends the screen, or the one with that name such as Virtual-1, as H.264 to standard output, one picture as "length, milliseconds, data".
   The compositor copies into a graphics buffer; the graphics chip shrinks it and converts it to NV12, so only the small
   result is read by the processor. Nothing is sent while the picture stands still. */
#include <errno.h>
#include <fcntl.h>
#include <gbm.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <wayland-client.h>
#include <x264.h>
#include "linux-dmabuf.h"
#include "wlr-screencopy.h"

static struct wl_output *output;
static const char *wanted;
static struct zwlr_screencopy_manager_v1 *manager;
static struct zwp_linux_dmabuf_v1 *dmabuf;
static uint32_t format, width, height;
static int offered, ready, failed;

#define DIE(...) do { fprintf(stderr, "mirror-send: " __VA_ARGS__); fputc('\n', stderr); exit(1); } while (0)

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static void out_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t w, int32_t h, int32_t s, const char *a, const char *b, int32_t t) {}
static void out_mode(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r) {}
static void out_done(void *d, struct wl_output *o) {}
static void out_scale(void *d, struct wl_output *o, int32_t s) {}
static void out_name(void *d, struct wl_output *o, const char *name) { if (wanted && !strcmp(name, wanted)) output = o; }
static void out_text(void *d, struct wl_output *o, const char *text) {}
static const struct wl_output_listener screen = {out_geometry, out_mode, out_done, out_scale, out_name, out_text};

static void global(void *d, struct wl_registry *r, uint32_t name, const char *i, uint32_t v) {
    if (!strcmp(i, wl_output_interface.name) && wanted) wl_output_add_listener(wl_registry_bind(r, name, &wl_output_interface, 4), &screen, NULL);
    else if (!strcmp(i, wl_output_interface.name) && !output) output = wl_registry_bind(r, name, &wl_output_interface, 1);
    if (!strcmp(i, zwlr_screencopy_manager_v1_interface.name)) manager = wl_registry_bind(r, name, &zwlr_screencopy_manager_v1_interface, 3);
    if (!strcmp(i, zwp_linux_dmabuf_v1_interface.name)) dmabuf = wl_registry_bind(r, name, &zwp_linux_dmabuf_v1_interface, 3);
}
static void gone(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry = {global, gone};

typedef struct zwlr_screencopy_frame_v1 Frame;
static void on_shm(void *d, Frame *f, uint32_t fmt, uint32_t w, uint32_t h, uint32_t s) {}
static void on_flags(void *d, Frame *f, uint32_t flags) {}
static void on_ready(void *d, Frame *f, uint32_t a, uint32_t b, uint32_t c) { ready = 1; }
static void on_failed(void *d, Frame *f) { failed = 1; }
static void on_damage(void *d, Frame *f, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {}
static void on_dmabuf(void *d, Frame *f, uint32_t fmt, uint32_t w, uint32_t h) { format = fmt; width = w; height = h; }
static void on_done(void *d, Frame *f) { offered = 1; }
static const struct zwlr_screencopy_frame_v1_listener frame_events = {on_shm, on_flags, on_ready, on_failed, on_damage, on_dmabuf, on_done};

static GLuint shader(GLenum kind, const char *text) {
    GLuint s = glCreateShader(kind); GLint ok; char log[600];
    glShaderSource(s, 1, &text, NULL); glCompileShader(s); glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { glGetShaderInfoLog(s, sizeof log, NULL, log); DIE("shader: %s", log); }
    return s;
}

/* Packs NV12 into RGBA: four brightness values a texel, and below them two colour pairs a texel. */
static const char *vertex = "#version 300 es\nvoid main(){vec2 p=vec2(gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.);gl_Position=vec4(p,0,1);}";
static const char *fragment =
    "#version 300 es\n#extension GL_OES_EGL_image_external_essl3:require\nprecision highp float;"
    "uniform samplerExternalOES t;uniform vec2 size;out vec4 o;"
    "vec3 px(vec2 p){return texture(t,p/size).rgb;}"
    "float Y(vec3 c){return dot(c,vec3(.1826,.6142,.0620))+.0627;}"
    "vec2 C(vec3 c){return vec2(dot(c,vec3(-.1006,-.3386,.4392)),dot(c,vec3(.4392,-.3989,-.0403)))+.502;}"
    "void main(){vec2 q=floor(gl_FragCoord.xy);"
    "if(q.y<size.y){float x=q.x*4.,y=q.y+.5;o=vec4(Y(px(vec2(x+.5,y))),Y(px(vec2(x+1.5,y))),Y(px(vec2(x+2.5,y))),Y(px(vec2(x+3.5,y))));}"
    "else{float x=q.x*4.,y=(q.y-size.y)*2.+1.;o=vec4(C(px(vec2(x+1.,y))),C(px(vec2(x+3.,y))));}}";

static void put(const void *data, size_t n) {
    const char *p = data;
    while (n) { ssize_t k = write(1, p, n); if (k < 0 && errno == EINTR) continue; if (k <= 0) exit(0); p += k; n -= k; }
}

static struct slot { uint8_t *data; int full; } slot[2];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t change = PTHREAD_COND_INITIALIZER;
static x264_t *encoder;
static int luma, line;
static double start, spent;
static volatile sig_atomic_t fresh;
static void on_fresh(int s) { fresh = 1; }

static void *compress(void *unused) {
    x264_picture_t in, out; x264_picture_init(&in); in.img.i_csp = X264_CSP_NV12; in.img.i_plane = 2; in.img.i_stride[0] = in.img.i_stride[1] = line;
    int64_t pts = 0;
    for (int count = 0;; count++) {
        struct slot *s = &slot[count & 1];
        pthread_mutex_lock(&lock);
        while (!s->full && !(fresh && count)) {                       /* asked for a fresh start while nothing moves: the last picture again */
            struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_nsec += 100000000; if (t.tv_nsec > 999999999) t.tv_sec++, t.tv_nsec -= 1000000000;
            pthread_cond_timedwait(&change, &lock, &t);
        }
        int again = !s->full; pthread_mutex_unlock(&lock);
        if (again) s = &slot[(count + 1) & 1];
        in.i_type = fresh ? X264_TYPE_IDR : X264_TYPE_AUTO; fresh = 0;
        double a = now();
        in.img.plane[0] = s->data; in.img.plane[1] = s->data + luma; in.i_pts = pts++;
        x264_nal_t *nal; int nals, size = x264_encoder_encode(encoder, &nal, &nals, &in, &out);
        if (size > 0) { uint32_t info[2] = {size, (uint32_t)((now() - start) * 1000)}; put(info, sizeof info); put(nal[0].p_payload, size); }
        spent += now() - a;
        if (again) { count--; continue; }
        pthread_mutex_lock(&lock); s->full = 0; pthread_cond_broadcast(&change); pthread_mutex_unlock(&lock);
    }
    return NULL;
}

int main(int argc, char **argv) {
    int w = argc > 1 ? atoi(argv[1]) : 540, fps = argc > 2 ? atoi(argv[2]) : 60;
    w -= w % 4; wanted = argc > 3 ? argv[3] : NULL; signal(SIGUSR1, on_fresh);
    struct wl_display *display = wl_display_connect(NULL);
    if (!display) DIE("no Wayland display");
    wl_registry_add_listener(wl_display_get_registry(display), &registry, NULL); wl_display_roundtrip(display); if (wanted) wl_display_roundtrip(display);
    if (!manager || !dmabuf || !output) DIE("the compositor offers no screen copy");
    int card = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
    struct gbm_device *gbm = gbm_create_device(card);
    if (!gbm) DIE("no graphics device");

    Frame *frame = zwlr_screencopy_manager_v1_capture_output(manager, 0, output);
    zwlr_screencopy_frame_v1_add_listener(frame, &frame_events, NULL);
    while (!offered && !failed && wl_display_dispatch(display) >= 0);
    if (!format) DIE("the compositor offers no graphics buffer copy");
    struct gbm_bo *bo = gbm_bo_create(gbm, width, height, format, GBM_BO_USE_RENDERING);
    if (!bo) DIE("no graphics memory");
    int fd = gbm_bo_get_fd(bo); uint32_t stride = gbm_bo_get_stride(bo), offset = gbm_bo_get_offset(bo, 0); uint64_t mod = gbm_bo_get_modifier(bo);
    struct zwp_linux_buffer_params_v1 *params = zwp_linux_dmabuf_v1_create_params(dmabuf);
    zwp_linux_buffer_params_v1_add(params, fd, 0, offset, stride, mod >> 32, mod & 0xffffffff);
    struct wl_buffer *buffer = zwp_linux_buffer_params_v1_create_immed(params, width, height, format, 0);

    EGLDisplay egl = eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR, gbm, NULL); EGLContext context; EGLConfig config; EGLint n = 0;
    if (!eglInitialize(egl, NULL, NULL)) DIE("EGL");
    eglBindAPI(EGL_OPENGL_ES_API);
    eglChooseConfig(egl, (EGLint[]){EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, 0, EGL_NONE}, &config, 1, &n);
    context = eglCreateContext(egl, n ? config : EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, (EGLint[]){EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE});
    if (!eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) DIE("no graphics context");
    PFNEGLCREATEIMAGEKHRPROC create = (void *)eglGetProcAddress("eglCreateImageKHR");
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC target = (void *)eglGetProcAddress("glEGLImageTargetTexture2DOES");
    EGLImageKHR image = create(egl, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, (EGLint[]){
        EGL_WIDTH, width, EGL_HEIGHT, height, EGL_LINUX_DRM_FOURCC_EXT, format, EGL_DMA_BUF_PLANE0_FD_EXT, fd,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, offset, EGL_DMA_BUF_PLANE0_PITCH_EXT, stride, EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, mod & 0xffffffff,
        EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, mod >> 32, EGL_NONE});
    if (!image) DIE("the copy cannot be used as a picture");
    GLuint source, small, fbo, pbo, vao;
    glGenTextures(1, &source); glBindTexture(GL_TEXTURE_EXTERNAL_OES, source); target(GL_TEXTURE_EXTERNAL_OES, image);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    int h = (int)((int64_t)w * height / width) & ~1, bytes = w * h * 3 / 2;
    glGenRenderbuffers(1, &small); glBindRenderbuffer(GL_RENDERBUFFER, small); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w / 4, h * 3 / 2);
    glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, small);
    glGenBuffers(1, &pbo); glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo); glBufferData(GL_PIXEL_PACK_BUFFER, bytes, NULL, GL_STREAM_READ);
    GLuint program = glCreateProgram(); glAttachShader(program, shader(GL_VERTEX_SHADER, vertex)); glAttachShader(program, shader(GL_FRAGMENT_SHADER, fragment));
    glLinkProgram(program); glUseProgram(program); glUniform2f(glGetUniformLocation(program, "size"), w, h);
    glGenVertexArrays(1, &vao); glBindVertexArray(vao); glViewport(0, 0, w / 4, h * 3 / 2);

    x264_param_t p; x264_param_default_preset(&p, "ultrafast", "zerolatency"); x264_param_apply_profile(&p, "main");
    p.i_width = w; p.i_height = h; p.i_csp = X264_CSP_NV12; p.i_fps_num = fps; p.i_fps_den = 1; p.i_threads = 3; p.b_sliced_threads = 1;
    p.rc.i_rc_method = X264_RC_CRF; p.rc.f_rf_constant = 23; p.i_keyint_max = 600; p.b_repeat_headers = 1; p.b_annexb = 1; p.i_log_level = X264_LOG_ERROR;
    p.vui.i_colmatrix = p.vui.i_colorprim = p.vui.i_transfer = 1; p.b_vfr_input = 0;
    x264_t *enc = x264_encoder_open(&p); if (!enc) DIE("no encoder");
    uint32_t head[3] = {0x4c4c5445, width << 16 | height, w << 16 | h}; put(head, sizeof head);
    for (int i = 0; i < 2; i++) slot[i].data = malloc(bytes);
    encoder = enc; luma = w * h; line = w; start = now();
    pthread_t thread; pthread_create(&thread, NULL, compress, NULL);

    /* The next copy is asked for before the last result is read, and a second thread compresses, so the steps overlap. */
    double last = 0, t[3] = {0}; int count = 0, waiting = 0, stats = getenv("MIRROR_STATS") != NULL;
    for (int first = 1;; first = 0) {
        double a = now();
        if (!first) {
            double rest = last + 1.0 / fps - 0.002 - a;
            if (rest > 0 && !waiting) usleep(rest * 1e6);
            offered = ready = failed = 0;
            frame = zwlr_screencopy_manager_v1_capture_output(manager, wanted != NULL, output); zwlr_screencopy_frame_v1_add_listener(frame, &frame_events, NULL);
            while (!offered && !failed) if (wl_display_dispatch(display) < 0) exit(0);
        }
        if (!failed) { if (first) zwlr_screencopy_frame_v1_copy(frame, buffer); else zwlr_screencopy_frame_v1_copy_with_damage(frame, buffer); }
        wl_display_flush(display);
        double b = now();
        if (waiting) {
            void *map = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, bytes, GL_MAP_READ_BIT);
            if (!map) DIE("reading the picture failed: %x", glGetError());
            struct slot *s = &slot[count & 1];
            pthread_mutex_lock(&lock); while (s->full) pthread_cond_wait(&change, &lock); pthread_mutex_unlock(&lock);
            memcpy(s->data, map, bytes); glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            pthread_mutex_lock(&lock); s->full = 1; pthread_cond_broadcast(&change); pthread_mutex_unlock(&lock);
            waiting = 0; count++;
        }
        double c = now();
        while (!ready && !failed) if (wl_display_dispatch(display) < 0) exit(0);
        zwlr_screencopy_frame_v1_destroy(frame);
        if (failed) { usleep(200000); last = now(); continue; }          /* the screen is off, or changing */
        double d = last = now();
        glDrawArrays(GL_TRIANGLES, 0, 3); glReadPixels(0, 0, w / 4, h * 3 / 2, GL_RGBA, GL_UNSIGNED_BYTE, 0); glFlush(); waiting = 1;
        t[0] += c - b; t[1] += d - c; t[2] += d - a;
        if (stats && count && count % 60 == 0) { fprintf(stderr, "read %.1f  wait for copy %.1f  whole %.1f  compress %.1f ms\n", t[0] / .06, t[1] / .06, t[2] / .06, spent / .06); memset(t, 0, sizeof t); spent = 0; }
    }
}
