// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Camera for the UMIDIGI A9 Pro.
 *
 * The phone's picture processor cannot be used, so the camera delivers raw frames. The graphics chip reads them straight
 * from the camera's memory and does everything a picture processor would: colours, white balance, brightness and noise.
 * The camera has power only while the window is visible.
 */
#include <errno.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <epoxy/egl.h>
#include <epoxy/gl.h>
#include <linux/media-bus-format.h>
#include <linux/v4l2-subdev.h>
#include <linux/videodev2.h>
#include <math.h>
#include <sys/ioctl.h>

#define BUFFERS 7
#define BURST 4			/* frames merged into one photo */
#define SW 64			/* size of the picture brightness and colour are measured on */
#define SH 48
#define BLACK (16.0f / 255)

static const struct lens {
	const char *sensor, *setup;	/* driver name, and the word camera-setup knows it by */
	int w, h;
	int lines_30, lines_max;	/* longest exposure at 30 pictures a second, and in the dark */
	int frame_lines;
	int flash;			/* lines in 1/120 s, one flash of a lamp */
	float most;			/* highest gain */
	gboolean mirror;		/* the preview of a camera facing the user is a mirror */
} lenses[] = {
	{ "imx576", "front", 2880, 2156, 2179, 4358, 2227, 548, 16, TRUE },
	{ "gc2375", "small", 1600, 1200, 1224, 1224, 1240, 312, 8, FALSE },
}, *lens = lenses;

#define W (lens->w)
#define H (lens->h)

static struct {
	int video, sensor, facing;
	guint source;
	gboolean streaming, ready;
	int fd[BUFFERS];
	GLuint tex[BUFFERS];
	int now, before;		/* buffer on screen, and the one before it, which the graphics chip may still read */
	int burst[BURST], nburst;	/* frames held for a photo */
	gboolean want;
	GLuint vao, preview, stats, merge, develop, finish;
	GLuint sfbo, stex;
	float wb[3], level, gain;	/* white balance, digital brightness, analogue gain in use */
	int lines, settle;
	float mx, my;			/* where brightness is measured, in the preview; below 0: the whole picture */
	float bias;			/* the user's own brightness choice, in stops */
	int timer, count;
	double shown;			/* for the short dark blink of the shutter */
	char *last;
	int frames;
	gint64 since;
} c = { .video = -1, .sensor = -1, .now = -1, .before = -1, .wb = { 1.9f, 1, 1.9f }, .level = 1, .gain = 1, .lines = 1500, .mx = -1 };

static GtkWidget *window, *area, *shutter, *thumb, *timer_button, *flip_button, *countdown, *note, *bright, *ring;

/* ---------------------------------------------------------------- camera */

static int control(int fd, guint32 id, int value)
{
	struct v4l2_control v = { id, value };

	return ioctl(fd, VIDIOC_S_CTRL, &v);
}

static char *read_name(const char *dev)
{
	g_autofree char *path = g_strdup_printf("/sys/class/video4linux/%s/name", dev);
	char *text = NULL;

	return g_file_get_contents(path, &text, NULL, NULL) ? g_strchomp(text) : NULL;
}

static int open_by_name(const char *part)
{
	g_autoptr(GDir) d = g_dir_open("/sys/class/video4linux", 0, NULL);
	const char *n;

	while (d && (n = g_dir_read_name(d))) {
		g_autofree char *name = read_name(n);

		if (name && strstr(name, part)) {
			g_autofree char *dev = g_strdup_printf("/dev/%s", n);

			return open(dev, O_RDWR | O_NONBLOCK | O_CLOEXEC);
		}
	}
	return -1;
}

static void give_back(int i)
{
	struct v4l2_plane plane = { 0 };
	struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, .memory = V4L2_MEMORY_MMAP, .index = i, .m.planes = &plane, .length = 1 };

	if (i >= 0 && c.streaming && ioctl(c.video, VIDIOC_QBUF, &b))
		g_warning("frame %d not returned: %s", i, g_strerror(errno));
}

static gboolean frame_ready(int fd, GIOCondition cond, gpointer data)
{
	struct v4l2_plane plane = { 0 };
	struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, .memory = V4L2_MEMORY_MMAP, .m.planes = &plane, .length = 1 };
	int got = -1;

	while (!ioctl(fd, VIDIOC_DQBUF, &b)) {
		if (b.flags & V4L2_BUF_FLAG_ERROR) {
			give_back(b.index);
			continue;
		}
		if (got >= 0)
			give_back(got);
		got = b.index;
	}
	if (got < 0)
		return G_SOURCE_CONTINUE;
	if (c.want && c.nburst < BURST)
		c.burst[c.nburst++] = got;
	/* Two frames stay out of the camera's reach, unless a photo holds them anyway */
	gboolean held = FALSE;
	for (int i = 0; i < c.nburst; i++)
		held |= c.burst[i] == c.before;
	if (!held)
		give_back(c.before);
	c.before = c.now;
	c.now = got;
	c.frames++;
	gtk_gl_area_queue_render(GTK_GL_AREA(area));
	return G_SOURCE_CONTINUE;
}

static void set_exposure(void)
{
	int extra = MAX(0, c.lines - lens->lines_30);

	control(c.sensor, V4L2_CID_VBLANK, lens->frame_lines + extra - H);
	control(c.sensor, V4L2_CID_EXPOSURE, c.lines);
	/* The front camera counts gain as 512 / (512 - n), the small one in 64ths */
	control(c.sensor, V4L2_CID_ANALOGUE_GAIN, lens == lenses ? CLAMP((int)(512 - 512 / c.gain + .5f), 0, 480) : CLAMP((int)(c.gain * 64), 64, 512));
}

static const char *camera_open(void)
{
	struct v4l2_format f = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE };
	struct v4l2_requestbuffers r = { .count = BUFFERS, .type = f.type, .memory = V4L2_MEMORY_MMAP };

	const char *setup[] = { "/usr/local/sbin/camera-setup", lens->setup, NULL };
	int status = 0;

	/* Joins the chosen sensor to the receiver, which the two cameras share */
	if (!g_spawn_sync(NULL, (char **)setup, NULL, G_SPAWN_STDOUT_TO_DEV_NULL, NULL, NULL, NULL, NULL, &status, NULL) || status)
		return "This camera cannot be switched on. Another app may be using the other one.";
	c.video = open_by_name("camsv video stream");
	c.sensor = open_by_name(lens->sensor);
	if (c.video < 0 || c.sensor < 0)
		return "The camera did not start with the phone. Restarting the phone usually helps.";
	f.fmt.pix_mp.width = W;
	f.fmt.pix_mp.height = H;
	f.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_SRGGB8;
	f.fmt.pix_mp.num_planes = 1;
	if (ioctl(c.video, VIDIOC_S_FMT, &f) || f.fmt.pix_mp.width != W || f.fmt.pix_mp.plane_fmt[0].bytesperline != W)
		return "Another app is using the camera. Close it and open Camera again.";
	if (ioctl(c.video, VIDIOC_REQBUFS, &r) || r.count < BUFFERS)
		return "There is not enough memory for the camera. Close some apps and open Camera again.";
	for (int i = 0; i < BUFFERS; i++) {
		struct v4l2_exportbuffer e = { .type = f.type, .index = i, .flags = O_RDONLY | O_CLOEXEC };

		if (ioctl(c.video, VIDIOC_EXPBUF, &e))
			return "The camera's memory cannot be read.";
		c.fd[i] = e.fd;
	}
	return NULL;
}

static void message(const char *text)
{
	gtk_label_set_text(GTK_LABEL(note), text ? text : "");
	gtk_widget_set_visible(note, text != NULL);
}

static void stream(gboolean on)
{
	int type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;

	if (on == c.streaming || !c.ready)
		return;
	if (on) {
		c.streaming = TRUE;
		c.now = c.before = -1;
		c.nburst = 0;
		c.want = FALSE;
		for (int i = 0; i < BUFFERS; i++)
			give_back(i);
		set_exposure();
		if (ioctl(c.video, VIDIOC_STREAMON, &type)) {
			c.streaming = FALSE;
			message("The camera does not answer. Close Camera and open it again.");
			return;
		}
		c.settle = 3;
		c.source = g_unix_fd_add(c.video, G_IO_IN, frame_ready, NULL);
	} else {
		g_source_remove(c.source);
		ioctl(c.video, VIDIOC_STREAMOFF, &type);
		c.streaming = FALSE;
	}
	gtk_widget_set_sensitive(shutter, on);
}

/* ---------------------------------------------------------------- graphics */

#define HEAD "#version 310 es\nprecision highp float; precision highp int; precision highp sampler2D;\n"

static const char VERTEX[] = HEAD
"out vec2 uv; void main() { vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.; uv = p; gl_Position = vec4(p * 2. - 1., 0, 1); }";

/* From the light the chip counted to a picture: balance, a mild colour correction, and a curve that is soft at the top */
#define LOOK \
"uniform vec3 wb; uniform float level;\n" \
"vec3 look(vec3 v) { v = min(v * wb, vec3(1)) * level;\n" \
" v = max(mat3(1.45,-.18,-.02, -.35,1.36,-.38, -.10,-.18,1.40) * v, 0.);\n" \
" v = v * (1. + v * .12) / (1. + v * .55) * 1.38; v = pow(min(v, 1.), vec3(1. / 2.2)); return mix(v, v * v * (3. - 2. * v), .28); }\n"

/* Colour cells of 2 x 2 dots, and the turn from the upright screen to the camera, which lies on its side */
#define CELL \
"uniform sampler2D raw; const float B = 16. / 255.;\n" \
"vec3 cell(ivec2 q) { q = clamp(q, ivec2(0), textureSize(raw, 0) / 2 - 1) * 2; return max(vec3(texelFetch(raw, q, 0).r,\n" \
" (texelFetch(raw, q + ivec2(1, 0), 0).r + texelFetch(raw, q + ivec2(0, 1), 0).r) * .5, texelFetch(raw, q + 1, 0).r) - B, 0.) / (1. - B); }\n"
#define TURN "uniform mat2 turn; vec2 there(vec2 p) { return turn * (p - .5) + .5; }\n"

static const char PREVIEW[] = HEAD CELL TURN LOOK
"in vec2 uv; out vec4 o; uniform float dark;\n"
"void main() { vec2 p = there(uv) * vec2(textureSize(raw, 0) / 2) - .5; ivec2 i = ivec2(floor(p)); vec2 f = p - floor(p);\n"
" vec3 v = mix(mix(cell(i), cell(i + ivec2(1, 0)), f.x), mix(cell(i + ivec2(0, 1)), cell(i + 1), f.x), f.y); o = vec4(look(v) * dark, 1); }";

static const char STATS[] = HEAD CELL TURN
"in vec2 uv; out vec4 o; void main() { vec3 s = vec3(0); float full = 0.; ivec2 b = ivec2(gl_FragCoord.xy) * (textureSize(raw, 0) / 2 / ivec2(64, 48));\n"
" for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { vec3 v = cell(b + (ivec2(x, y) * textureSize(raw, 0) / 576 + 2)); s += v; full += step(.97, max(v.g, max(v.r, v.b))); }\n"
" o = vec4(s, full) / 16.; }";

/* The noise figures were measured on this phone at gain 8; 1.3e-6 is the rounding to 8 bits.
 * Averages the frames of a photo dot by dot. A frame counts less where it differs from the first by more than the noise explains, so movement stays sharp */
static const char MERGE[] = HEAD
"uniform sampler2D f0, f1, f2, f3; uniform float gain; out float o; const float B = 16. / 255.;\n"
"float near(sampler2D s, ivec2 p) { float v = 0.; for (int y = -2; y <= 2; y += 2) for (int x = -2; x <= 2; x += 2)\n"
"  v += texelFetch(s, clamp(p + ivec2(x, y), ivec2(0), textureSize(s, 0) - 1), 0).r; return v / 9.; }\n"
"void main() { ivec2 p = ivec2(gl_FragCoord.xy); float n0 = near(f0, p), sum = texelFetch(f0, p, 0).r, w = 1.;\n"
" float var = 1.1e-5 * gain * max(n0 - B, 0.) + 2.5e-9 * gain * gain + 1.3e-6; float k = 1. / (var * 1.1);\n"
" float d, a; d = near(f1, p) - n0; a = exp(-d * d * k); sum += texelFetch(f1, p, 0).r * a; w += a;\n"
" d = near(f2, p) - n0; a = exp(-d * d * k); sum += texelFetch(f2, p, 0).r * a; w += a;\n"
" d = near(f3, p) - n0; a = exp(-d * d * k); sum += texelFetch(f3, p, 0).r * a; w += a; o = max(sum / w - B, 0.) / (1. - B); }";

/* Finds the two missing colours of every dot (Malvar, He and Cutler's filters) */
static const char DEVELOP[] = HEAD LOOK
"uniform sampler2D raw; out vec4 o; ivec2 p; float t(int x, int y) { return texelFetch(raw, clamp(p + ivec2(x, y), ivec2(0), textureSize(raw, 0) - 1), 0).r; }\n"
"void main() { p = ivec2(gl_FragCoord.xy); float m = t(0, 0), h1 = t(-1, 0) + t(1, 0), v1 = t(0, -1) + t(0, 1), h2 = t(-2, 0) + t(2, 0), v2 = t(0, -2) + t(0, 2),\n"
"  x = t(-1, -1) + t(1, -1) + t(-1, 1) + t(1, 1);\n"
" float g = (4. * m + 2. * (h1 + v1) - h2 - v2) / 8., h = (5. * m + 4. * h1 - x - h2 + .5 * v2) / 8., v = (5. * m + 4. * v1 - x - v2 + .5 * h2) / 8., d = (6. * m + 2. * x - 1.5 * (h2 + v2)) / 8.;\n"
" bvec2 odd = bvec2(p.x & 1, p.y & 1); vec3 c = !odd.x && !odd.y ? vec3(m, g, d) : odd.x && odd.y ? vec3(d, g, m) : odd.x ? vec3(h, m, v) : vec3(v, m, h);\n"
" o = vec4(look(max(c, 0.)), 1); }";

/* Turns the photo upright, smooths colour specks where brightness is even, and sharpens a little */
static const char FINISH[] = HEAD TURN
"uniform sampler2D pic; uniform float soft; in vec2 uv; out vec4 o; const vec3 Y = vec3(.299, .587, .114);\n"
"void main() { ivec2 p = ivec2(there(uv) * vec2(textureSize(pic, 0))); vec3 m = texelFetch(pic, p, 0).rgb; float y = dot(m, Y), n = 0., near = 0.; vec3 s = vec3(0);\n"
" for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) { vec3 v = texelFetch(pic, clamp(p + ivec2(i, j) * 3, ivec2(0), textureSize(pic, 0) - 1), 0).rgb;\n"
"  float l = dot(v, Y), a = exp(-(l - y) * (l - y) * 260.); s += (v - l) * a; n += a; }\n"
" for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) near += dot(texelFetch(pic, clamp(p + ivec2(i, j), ivec2(0), textureSize(pic, 0) - 1), 0).rgb, Y) / 9.;\n"
" float e = y - near; e = sign(e) * max(abs(e) - soft, 0.); o = vec4(clamp(mix(y, near, clamp(soft * 14., 0., .5)) + e * .8 + mix(m - y, s / n, .85), 0., 1.), 1); }";

static GLuint program(const char *fragment)
{
	GLuint p = glCreateProgram();
	const char *src[] = { VERTEX, fragment };
	char log[1024];
	GLint ok;

	for (int i = 0; i < 2; i++) {
		GLuint s = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);

		glShaderSource(s, 1, &src[i], NULL);
		glCompileShader(s);
		glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
		if (!ok) {
			glGetShaderInfoLog(s, sizeof(log), NULL, log);
			g_error("shader: %s", log);
		}
		glAttachShader(p, s);
		glDeleteShader(s);
	}
	glLinkProgram(p);
	glGetProgramiv(p, GL_LINK_STATUS, &ok);
	if (!ok) {
		glGetProgramInfoLog(p, sizeof(log), NULL, log);
		g_error("program: %s", log);
	}
	return p;
}

static GLuint target(GLenum format, int w, int h, GLuint *tex)
{
	GLuint f;

	glGenTextures(1, tex);
	glBindTexture(GL_TEXTURE_2D, *tex);
	glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glGenFramebuffers(1, &f);
	glBindFramebuffer(GL_FRAMEBUFFER, f);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		g_warning("picture memory %#x not usable", format);
	return f;
}

/* Upright screen to camera. The preview is a mirror; a photo shows things as others see them */
static void turn(GLuint p, gboolean mirror)
{
	const char *side = g_getenv("CAMERA_TURN");
	float s = side && *side == '-' ? -1 : 1, m = mirror ? -1 : 1;
	float t[4] = { 0, s * m, s, 0 };	/* columns: across and up on the screen */

	glUniformMatrix2fv(glGetUniformLocation(p, "turn"), 1, GL_FALSE, t);
}

static void colours(GLuint p)
{
	glUniform3fv(glGetUniformLocation(p, "wb"), 1, c.wb);
	glUniform1f(glGetUniformLocation(p, "level"), c.level);
}

static void draw(int w, int h)
{
	glViewport(0, 0, w, h);
	glDrawArrays(GL_TRIANGLES, 0, 3);
}

/* Makes the camera's own memory readable for the graphics chip */
static const char *import_frames(void)
{
	EGLDisplay d = eglGetCurrentDisplay();

	glGenTextures(BUFFERS, c.tex);
	for (int i = 0; i < BUFFERS; i++) {
		EGLint at[] = { EGL_WIDTH, W, EGL_HEIGHT, H, EGL_LINUX_DRM_FOURCC_EXT, 0x20203852 /* R8 */,
			EGL_DMA_BUF_PLANE0_FD_EXT, c.fd[i], EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0, EGL_DMA_BUF_PLANE0_PITCH_EXT, W, EGL_NONE };
		EGLImageKHR im = eglCreateImageKHR(d, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, at);

		if (!im)
			return "The graphics chip cannot read the camera's memory.";
		glBindTexture(GL_TEXTURE_2D, c.tex[i]);
		glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, im);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		eglDestroyImageKHR(d, im);
	}
	return NULL;
}

static void realized(GtkGLArea *a, gpointer data)
{
	const char *problem;

	gtk_gl_area_make_current(a);
	if (gtk_gl_area_get_error(a)) {
		message("The graphics chip cannot show the camera.");
		return;
	}
	if (!c.vao) {
		problem = camera_open();
		if (problem) {
			message(problem);
			return;
		}
	}
	glGenVertexArrays(1, &c.vao);
	c.preview = program(PREVIEW);
	c.stats = program(STATS);
	c.merge = program(MERGE);
	c.develop = program(DEVELOP);
	c.finish = program(FINISH);
	c.sfbo = target(GL_RGBA16F, SW, SH, &c.stex);

	problem = import_frames();
	if (problem) {
		message(problem);
		return;
	}
	c.ready = TRUE;
	stream(!gtk_window_is_suspended(GTK_WINDOW(window)));
}

/* Lets go of one camera and takes the other */
static void flip(void)
{
	struct v4l2_requestbuffers r = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, .memory = V4L2_MEMORY_MMAP };
	const char *problem;

	if (!c.vao || c.want || c.count)
		return;
	gtk_gl_area_make_current(GTK_GL_AREA(area));
	stream(FALSE);
	c.ready = FALSE;
	glFinish();
	glDeleteTextures(BUFFERS, c.tex);
	for (int i = 0; i < BUFFERS; i++) {
		if (c.fd[i] > 0)
			close(c.fd[i]);
		c.fd[i] = 0;
	}
	if (c.video >= 0) {
		ioctl(c.video, VIDIOC_REQBUFS, &r);
		close(c.video);
	}
	if (c.sensor >= 0)
		close(c.sensor);
	c.now = c.before = -1;
	c.wb[0] = c.wb[2] = 1.9f;
	c.level = c.gain = 1;
	c.mx = -1;
	c.bias = 0;
	lens = lens == lenses ? lenses + 1 : lenses;
	c.lines = lens->flash * 2;
	gtk_widget_set_tooltip_text(flip_button, lens == lenses ? "Use the rear camera" : "Use the front camera");
	problem = camera_open();
	if (!problem)
		problem = import_frames();
	message(problem);
	c.ready = !problem;
	stream(TRUE);
	gtk_gl_area_queue_render(GTK_GL_AREA(area));
}

/* Measures a small copy of the frame and moves exposure, gain and white balance towards what it needs */
static void measure(void)
{
	static float s[SH][SW][4];
	double light = 0, weights = 0, full = 0, r = 0, g = 0, b = 0;
	float side = g_strcmp0(g_getenv("CAMERA_TURN"), "-") ? 1 : -1;

	glBindFramebuffer(GL_FRAMEBUFFER, c.sfbo);
	glUseProgram(c.stats);
	draw(SW, SH);
	glReadPixels(0, 0, SW, SH, GL_RGBA, GL_FLOAT, s);
	/* The tapped place, turned like the preview */
	float px = .5f, py = .5f;
	if (c.mx >= 0) {
		px = side * (c.my - .5f) + .5f;
		py = (lens->mirror ? -side : side) * (c.mx - .5f) + .5f;
	}
	for (int y = 0; y < SH; y++)
		for (int x = 0; x < SW; x++) {
			float *v = s[y][x], dx = (x + .5f) / SW - px, dy = (y + .5f) / SH - py;
			float q = dx * dx + dy * dy * .5625f;
			float w = c.mx >= 0 ? expf(-q * 90) + .02f : expf(-q * 5) + .2f;
			float l = MAX(v[1], MAX(v[0] * c.wb[0], v[2] * c.wb[2]) * .7f);

			light += w * powf(l, .6f);
			full += w * v[3];
			weights += w;
			/* Coloured and overexposed places say little about the colour of the light */
			if (v[3] < .05f && v[1] > .004f / c.gain * 4) {
				float cr = v[0] * c.wb[0] / v[1], cb = v[2] * c.wb[2] / v[1];
				float k = expf(-(powf(logf(MAX(cr, .01f)), 2) + powf(logf(MAX(cb, .01f)), 2)) * 1.6f) * sqrtf(v[1]);

				r += k * v[0] / v[1];
				g += k;
				b += k * v[2] / v[1];
			}
		}
	light = pow(light / weights, 1 / .6);
	full /= weights;
	if (g > 5) {
		float step = c.settle ? .6f : .12f;

		c.wb[0] += (CLAMP(g / r, 1.1f, 3.2f) - c.wb[0]) * step;
		c.wb[2] += (CLAMP(g / b, 1.1f, 3.6f) - c.wb[2]) * step;
	}

	/* Everything together: time x gain x digital level. The darker the place, the darker the picture may stay */
	float total = c.lines * c.gain * c.level, scene = light / (c.lines * c.gain) * lens->flash / 548;
	float goal = .20f * CLAMP(powf(scene / 1e-6f, .12f), .62f, 1.f) * exp2f(c.bias);
	float ask = light > 1e-5f ? goal / (light / (c.lines * c.gain)) : total * 4;

	if (full > .04f)
		ask = MIN(ask, total * (1 - MIN(full, .5f)));
	float change = CLAMP(log2f(ask / total), -2.5f, 2.5f);

	if (fabsf(change) < .07f && !c.settle)
		return;
	total *= exp2f(change * (c.settle ? 1.f : .4f));
	total = CLAMP(total, 4, lens->lines_max * lens->most * 4);
	/* Up to 8x gain at full speed first, then longer exposure, then the rest */
	c.lines = CLAMP(total, 4, lens->lines_30);
	/* Lamps flicker at 120 Hz: whole flashes (8.33 ms) avoid stripes */
	if (c.lines > lens->flash)
		c.lines = c.lines / lens->flash * lens->flash;
	c.gain = CLAMP(total / c.lines, 1, 8);
	if (total > c.lines * 8.f)
		c.lines = CLAMP((int)(total / 8) / lens->flash * lens->flash, c.lines, lens->lines_max);
	c.gain = CLAMP(total / c.lines, 1, lens->most);
	c.level = CLAMP(total / (c.lines * c.gain), 1, 4);
	set_exposure();
	if (c.settle)
		c.settle--;
}

/* ---------------------------------------------------------------- photos */

struct photo { guchar *data; int w, h; char *path; GdkTexture *small; };

static void show_last(GdkTexture *t)
{
	GtkWidget *p = gtk_image_new_from_paintable(GDK_PAINTABLE(t));

	gtk_image_set_pixel_size(GTK_IMAGE(p), 56);
	gtk_widget_set_overflow(thumb, GTK_OVERFLOW_HIDDEN);
	gtk_button_set_child(GTK_BUTTON(thumb), p);
	gtk_widget_set_sensitive(thumb, TRUE);
}

static GdkTexture *small_of(GdkPixbuf *b)
{
	int w = gdk_pixbuf_get_width(b), h = gdk_pixbuf_get_height(b), n = MIN(w, h);
	g_autoptr(GdkPixbuf) part = gdk_pixbuf_new_subpixbuf(b, (w - n) / 2, (h - n) / 2, n, n);
	g_autoptr(GdkPixbuf) s = gdk_pixbuf_scale_simple(part, 168, 168, GDK_INTERP_BILINEAR);

	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	return gdk_texture_new_for_pixbuf(s);
	G_GNUC_END_IGNORE_DEPRECATIONS
}

static void save_photo(GTask *task, gpointer self, gpointer data, GCancellable *x)
{
	struct photo *p = data;
	g_autoptr(GdkPixbuf) b = gdk_pixbuf_new_from_data(p->data, GDK_COLORSPACE_RGB, TRUE, 8, p->w, p->h, p->w * 4, NULL, NULL);
	g_autofree char *part = g_strconcat(p->path, ".part", NULL);
	GError *e = NULL;

	p->small = small_of(b);
	/* Finished under another name first, so no half photo is ever seen */
	if (!gdk_pixbuf_save(b, part, "jpeg", &e, "quality", "94", NULL))
		g_task_return_error(task, e);
	else if (g_rename(part, p->path))
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", g_strerror(errno));
	else
		g_task_return_boolean(task, TRUE);
}

static void photo_saved(GObject *self, GAsyncResult *res, gpointer data)
{
	struct photo *p = data;
	g_autoptr(GError) e = NULL;

	if (g_task_propagate_boolean(G_TASK(res), &e)) {
		g_free(c.last);
		c.last = g_steal_pointer(&p->path);
		show_last(p->small);
		message(NULL);
	} else {
		g_autofree char *t = g_strdup_printf("The photo was not saved: %s", e->message);

		message(t);
	}
	g_clear_object(&p->small);
	g_free(p->data);
	g_free(p->path);
	g_free(p);
}

static char *photo_folder(void)
{
	const char *pics = g_get_user_special_dir(G_USER_DIRECTORY_PICTURES);

	return pics ? g_build_filename(pics, "Camera", NULL) : g_build_filename(g_get_home_dir(), "Pictures", "Camera", NULL);
}

static void take(void)
{
	static const char *names[BURST] = { "f0", "f1", "f2", "f3" };
	GLuint tex[3], fbo[3];
	struct photo *p = g_new0(struct photo, 1);
	gint64 begin = g_get_monotonic_time();

	fbo[0] = target(GL_R16F, W, H, &tex[0]);
	glUseProgram(c.merge);
	for (int i = 0; i < BURST; i++) {
		glActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, c.tex[c.burst[i]]);
		glUniform1i(glGetUniformLocation(c.merge, names[i]), i);
	}
	glActiveTexture(GL_TEXTURE0);
	glUniform1f(glGetUniformLocation(c.merge, "gain"), c.gain);
	draw(W, H);

	fbo[1] = target(GL_RGBA8, W, H, &tex[1]);
	glBindTexture(GL_TEXTURE_2D, tex[0]);
	glUseProgram(c.develop);
	colours(c.develop);
	draw(W, H);

	p->w = H;
	p->h = W;
	fbo[2] = target(GL_RGBA8, p->w, p->h, &tex[2]);
	glBindTexture(GL_TEXTURE_2D, tex[1]);
	glUseProgram(c.finish);
	turn(c.finish, FALSE);
	glUniform1f(glGetUniformLocation(c.finish, "soft"), CLAMP(.0016f * c.gain * c.level, .002f, .03f));
	draw(p->w, p->h);
	guchar *up = g_malloc((gsize)p->w * p->h * 4);
	glReadPixels(0, 0, p->w, p->h, GL_RGBA, GL_UNSIGNED_BYTE, up);
	glDeleteFramebuffers(3, fbo);
	glDeleteTextures(3, tex);
	/* The graphics chip counts lines from the bottom */
	p->data = g_malloc((gsize)p->w * p->h * 4);
	for (int y = 0; y < p->h; y++)
		memcpy(p->data + (gsize)y * p->w * 4, up + (gsize)(p->h - 1 - y) * p->w * 4, p->w * 4);
	g_free(up);
	for (int i = 0; i < BURST; i++)
		if (c.burst[i] != c.now && c.burst[i] != c.before)
			give_back(c.burst[i]);
	c.nburst = 0;
	c.want = FALSE;
	if (g_getenv("CAMERA_LOG"))
		g_message("photo developed in %.0f ms, %d lines, gain %.1f, level %.2f", (g_get_monotonic_time() - begin) / 1000., c.lines, c.gain, c.level);

	g_autofree char *dir = photo_folder();
	g_autoptr(GDateTime) now = g_date_time_new_now_local();
	g_autofree char *name = g_date_time_format(now, "IMG_%Y%m%d_%H%M%S");
	g_mkdir_with_parents(dir, 0755);
	p->path = g_strdup_printf("%s/%s.jpg", dir, name);
	for (int i = 2; g_file_test(p->path, G_FILE_TEST_EXISTS); i++) {
		g_free(p->path);
		p->path = g_strdup_printf("%s/%s_%d.jpg", dir, name, i);
	}
	GTask *t = g_task_new(NULL, NULL, photo_saved, p);
	g_task_set_task_data(t, p, NULL);
	g_task_run_in_thread(t, save_photo);
	g_object_unref(t);
	gtk_widget_set_sensitive(shutter, TRUE);
}

static gboolean render(GtkGLArea *a, GdkGLContext *ctx, gpointer data)
{
	GLint screen;
	int k = gtk_widget_get_scale_factor(GTK_WIDGET(a));

	glClearColor(0, 0, 0, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	if (!c.ready || c.now < 0)
		return TRUE;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screen);
	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_STENCIL_TEST);
	glBindVertexArray(c.vao);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, c.tex[c.now]);
	/* A new exposure needs a few frames to arrive. While a photo is taken nothing changes */
	if (c.frames % 5 == 0 && !c.want)
		measure();
	if (c.want && c.nburst == BURST) {
		take();
		c.shown = g_get_monotonic_time();
	}
	glBindFramebuffer(GL_FRAMEBUFFER, screen);
	glBindTexture(GL_TEXTURE_2D, c.tex[c.now]);
	glUseProgram(c.preview);
	turn(c.preview, lens->mirror);
	colours(c.preview);
	glUniform1f(glGetUniformLocation(c.preview, "dark"), c.want ? .25f : 1.f);
	draw(gtk_widget_get_width(GTK_WIDGET(a)) * k, gtk_widget_get_height(GTK_WIDGET(a)) * k);
	if (g_getenv("CAMERA_LOG") && c.frames % 60 == 0) {
		gint64 t = g_get_monotonic_time();

		g_message("%.1f pictures/s, %d lines, gain %.2f, level %.2f, white %.2f %.2f", 60e6 / (t - c.since), c.lines, c.gain, c.level, c.wb[0], c.wb[2]);
		c.since = t;
	}
	return TRUE;
}

/* ---------------------------------------------------------------- window */

static void shoot(void)
{
	if (!c.streaming || c.want)
		return;
	gtk_widget_set_sensitive(shutter, FALSE);
	c.nburst = 0;
	c.want = TRUE;
}

static gboolean tick(gpointer data)
{
	g_autofree char *t = NULL;

	if (!c.count)
		return G_SOURCE_REMOVE;
	if (--c.count) {
		t = g_strdup_printf("%d", c.count);
		gtk_label_set_text(GTK_LABEL(countdown), t);
		return G_SOURCE_CONTINUE;
	}
	gtk_widget_set_visible(countdown, FALSE);
	shoot();
	return G_SOURCE_REMOVE;
}

static void press(void)
{
	if (c.count) {		/* a second press stops the timer */
		c.count = 0;
		gtk_widget_set_visible(countdown, FALSE);
		return;
	}
	if (!c.timer) {
		shoot();
		return;
	}
	g_autofree char *t = g_strdup_printf("%d", c.timer);

	c.count = c.timer;
	gtk_label_set_text(GTK_LABEL(countdown), t);
	gtk_widget_set_visible(countdown, TRUE);
	g_timeout_add_seconds(1, tick, NULL);
}

static void next_timer(void)
{
	c.timer = c.timer == 0 ? 3 : c.timer == 3 ? 10 : 0;
	g_autofree char *t = g_strdup_printf("%d s", c.timer);

	gtk_button_set_label(GTK_BUTTON(timer_button), c.timer ? t : "Timer");
	if (c.timer)
		gtk_widget_add_css_class(timer_button, "on");
	else
		gtk_widget_remove_css_class(timer_button, "on");
}

static void open_last(void)
{
	if (!c.last)
		return;
	g_autofree char *uri = g_filename_to_uri(c.last, NULL, NULL);
	g_autoptr(GError) e = NULL;

	if (!g_app_info_launch_default_for_uri(uri, NULL, &e))
		message(e->message);
}

static guint hide_id;

static gboolean hide_bright(gpointer data)
{
	hide_id = 0;
	gtk_widget_set_visible(bright, FALSE);
	gtk_widget_set_visible(ring, FALSE);
	return G_SOURCE_REMOVE;
}

static void keep_bright(void)
{
	g_clear_handle_id(&hide_id, g_source_remove);
	hide_id = g_timeout_add_seconds(4, hide_bright, NULL);
}

static void tapped(GtkGestureClick *click, int n, double x, double y, gpointer data)
{
	c.mx = x / gtk_widget_get_width(area);
	c.my = 1 - y / gtk_widget_get_height(area);
	gtk_range_set_value(GTK_RANGE(bright), 0);
	gtk_widget_set_margin_start(ring, CLAMP(x - 36, 0, gtk_widget_get_width(area) - 72));
	gtk_widget_set_margin_top(ring, CLAMP(y - 36, 0, gtk_widget_get_height(area) - 72));
	gtk_widget_set_visible(ring, TRUE);
	gtk_widget_set_visible(bright, TRUE);
	keep_bright();
}

static void bias_changed(GtkRange *r, gpointer data)
{
	c.bias = gtk_range_get_value(r);
	keep_bright();
}

static guint leave_id;

static gboolean left(gpointer data)
{
	leave_id = 0;
	stream(FALSE);
	return G_SOURCE_REMOVE;
}

/* Hidden: off at once. Another app in front, which Denial does not call hidden: off after a moment, as a glance at the
 * quick settings looks the same */
static void seen(GObject *w, GParamSpec *s, gpointer data)
{
	g_clear_handle_id(&leave_id, g_source_remove);
	if (gtk_window_is_suspended(GTK_WINDOW(window)))
		stream(FALSE);
	else if (gtk_window_is_active(GTK_WINDOW(window)))
		stream(TRUE);
	else
		leave_id = g_timeout_add(1500, left, NULL);
}

static gboolean key(GtkEventControllerKey *k, guint v, guint code, GdkModifierType m, gpointer data)
{
	if (v != GDK_KEY_space && v != GDK_KEY_Return)
		return FALSE;
	press();
	return TRUE;
}

static gboolean closing(GtkWindow *w, gpointer data)
{
	stream(FALSE);
	/* Other apps expect the front camera */
	if (lens != lenses) {
		close(c.video);
		close(c.sensor);
		g_spawn_command_line_async("/usr/local/sbin/camera-setup front", NULL);
	}
	return FALSE;
}

/* The newest photo of an earlier time is offered at once */
static void find_last(void)
{
	g_autofree char *dir = photo_folder();
	g_autoptr(GDir) d = g_dir_open(dir, 0, NULL);
	g_autofree char *best = NULL;
	const char *n;

	while (d && (n = g_dir_read_name(d)))
		if (g_str_has_suffix(n, ".jpg") && g_strcmp0(n, best) > 0) {
			g_free(best);
			best = g_strdup(n);
		}
	if (!best)
		return;
	c.last = g_build_filename(dir, best, NULL);
	g_autoptr(GdkPixbuf) b = gdk_pixbuf_new_from_file_at_size(c.last, 400, 400, NULL);
	if (b) {
		g_autoptr(GdkTexture) t = small_of(b);

		show_last(t);
	}
}

static const char CSS[] =
"window { background: #0d0a0b; color: #f7e9ea; } .view { border-radius: 32px; }"
".shutter { min-width: 76px; min-height: 76px; padding: 0; border-radius: 42px; background: #f5d1cf; border: 5px solid #0d0a0b; outline: 3px solid #f5d1cf; outline-offset: 0; transition: border-radius 180ms cubic-bezier(.3,1.6,.6,1); }"
".shutter:active { border-radius: 24px; } .shutter:disabled { opacity: .5; }"
".thumb { min-width: 56px; min-height: 56px; padding: 0; border-radius: 20px; background: #2b1e21; border: none; } .thumb:disabled { opacity: 1; }"
".timer { min-width: 56px; min-height: 56px; padding: 0 6px; border-radius: 28px; background: #2b1e21; color: #f5d1cf; border: none; font-weight: 600; transition: border-radius 180ms cubic-bezier(.3,1.6,.6,1); }"
"overlay .timer { min-height: 40px; border-radius: 20px; background: rgba(13,10,11,.6); }"
".timer.on, overlay .timer.on { background: #f5d1cf; color: #2a1519; border-radius: 18px; }"
".count { color: #f7e9ea; font-size: 120px; font-weight: 700; } .note { background: #2b1e21; color: #f7e9ea; border-radius: 24px; padding: 14px 18px; margin: 20px; }"
".ring { border: 2px solid #f5d1cf; border-radius: 24px; min-width: 68px; min-height: 68px; }"
"scale { padding: 0 10px; } scale trough { min-height: 10px; border-radius: 5px; background: rgba(13,10,11,.55); } scale trough, scale highlight { border-color: transparent; outline: none; } scale highlight { background: none; } scale slider { background: #f5d1cf; min-width: 26px; min-height: 26px; border-radius: 13px; }";

static void activate(GtkApplication *app, gpointer data)
{
	if (window) {
		gtk_window_present(GTK_WINDOW(window));
		return;
	}
	GtkCssProvider *css = gtk_css_provider_new();

	gtk_css_provider_load_from_string(css, CSS);
	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_USER + 1);

	window = gtk_application_window_new(app);
	gtk_window_set_title(GTK_WINDOW(window), "Camera");
	gtk_window_set_decorated(GTK_WINDOW(window), FALSE);
	gtk_window_set_default_size(GTK_WINDOW(window), 360, 700);

	area = gtk_gl_area_new();
	gtk_gl_area_set_allowed_apis(GTK_GL_AREA(area), GDK_GL_API_GLES);
	gtk_gl_area_set_required_version(GTK_GL_AREA(area), 3, 1);
	gtk_gl_area_set_auto_render(GTK_GL_AREA(area), FALSE);
	g_signal_connect(area, "realize", G_CALLBACK(realized), NULL);
	g_signal_connect(area, "render", G_CALLBACK(render), NULL);
	GtkGesture *click = gtk_gesture_click_new();
	g_signal_connect(click, "pressed", G_CALLBACK(tapped), NULL);
	gtk_widget_add_controller(area, GTK_EVENT_CONTROLLER(click));

	countdown = gtk_label_new("");
	gtk_widget_add_css_class(countdown, "count");
	gtk_widget_set_can_target(countdown, FALSE);
	gtk_widget_set_visible(countdown, FALSE);
	note = gtk_label_new("");
	gtk_label_set_wrap(GTK_LABEL(note), TRUE);
	gtk_label_set_justify(GTK_LABEL(note), GTK_JUSTIFY_CENTER);
	gtk_widget_add_css_class(note, "note");
	gtk_widget_set_valign(note, GTK_ALIGN_CENTER);
	gtk_widget_set_visible(note, FALSE);
	ring = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	gtk_widget_add_css_class(ring, "ring");
	gtk_widget_set_halign(ring, GTK_ALIGN_START);
	gtk_widget_set_valign(ring, GTK_ALIGN_START);
	gtk_widget_set_can_target(ring, FALSE);
	gtk_widget_set_visible(ring, FALSE);
	bright = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, -2, 2, .1);
	gtk_scale_set_draw_value(GTK_SCALE(bright), FALSE);
	gtk_widget_set_valign(bright, GTK_ALIGN_END);
	gtk_widget_set_margin_bottom(bright, 18);
	gtk_widget_set_margin_start(bright, 40);
	gtk_widget_set_margin_end(bright, 40);
	gtk_widget_set_tooltip_text(bright, "Brightness");
	gtk_widget_set_visible(bright, FALSE);
	g_signal_connect(bright, "value-changed", G_CALLBACK(bias_changed), NULL);

	GtkWidget *over = gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(over), area);
	gtk_overlay_add_overlay(GTK_OVERLAY(over), ring);
	gtk_overlay_add_overlay(GTK_OVERLAY(over), bright);
	gtk_overlay_add_overlay(GTK_OVERLAY(over), countdown);
	gtk_overlay_add_overlay(GTK_OVERLAY(over), note);
	gtk_widget_add_css_class(over, "view");
	gtk_widget_set_overflow(over, GTK_OVERFLOW_HIDDEN);
	GtkWidget *frame = gtk_aspect_frame_new(.5, .5, (float)H / W, FALSE);
	gtk_aspect_frame_set_child(GTK_ASPECT_FRAME(frame), over);
	gtk_widget_set_vexpand(frame, TRUE);
	gtk_widget_set_hexpand(frame, TRUE);

	shutter = gtk_button_new();
	gtk_widget_add_css_class(shutter, "shutter");
	gtk_widget_set_tooltip_text(shutter, "Take a photo");
	gtk_widget_set_valign(shutter, GTK_ALIGN_CENTER);
	gtk_widget_set_sensitive(shutter, FALSE);
	g_signal_connect(shutter, "clicked", G_CALLBACK(press), NULL);
	thumb = gtk_button_new();
	gtk_widget_add_css_class(thumb, "thumb");
	gtk_widget_set_tooltip_text(thumb, "Open the last photo");
	gtk_widget_set_sensitive(thumb, FALSE);
	gtk_widget_set_valign(thumb, GTK_ALIGN_CENTER);
	g_signal_connect(thumb, "clicked", G_CALLBACK(open_last), NULL);
	timer_button = gtk_button_new_with_label("Timer");
	gtk_widget_add_css_class(timer_button, "timer");
	gtk_widget_set_valign(timer_button, GTK_ALIGN_START);
	gtk_widget_set_halign(timer_button, GTK_ALIGN_END);
	gtk_widget_set_margin_top(timer_button, 14);
	gtk_widget_set_margin_end(timer_button, 14);
	g_signal_connect(timer_button, "clicked", G_CALLBACK(next_timer), NULL);

	gtk_overlay_add_overlay(GTK_OVERLAY(over), timer_button);
	flip_button = gtk_button_new_from_icon_name("camera-switch-symbolic");
	gtk_image_set_pixel_size(GTK_IMAGE(gtk_button_get_child(GTK_BUTTON(flip_button))), 26);
	gtk_widget_add_css_class(flip_button, "timer");
	gtk_widget_set_tooltip_text(flip_button, "Use the rear camera");
	gtk_widget_set_valign(flip_button, GTK_ALIGN_CENTER);
	g_signal_connect(flip_button, "clicked", G_CALLBACK(flip), NULL);

	GtkWidget *bar = gtk_center_box_new();
	gtk_center_box_set_start_widget(GTK_CENTER_BOX(bar), thumb);
	gtk_center_box_set_center_widget(GTK_CENTER_BOX(bar), shutter);
	gtk_center_box_set_end_widget(GTK_CENTER_BOX(bar), flip_button);
	gtk_widget_set_margin_start(bar, 34);
	gtk_widget_set_margin_end(bar, 34);
	gtk_widget_set_margin_top(bar, 22);
	gtk_widget_set_margin_bottom(bar, 34);
	GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_widget_set_margin_top(page, 12);
	gtk_box_append(GTK_BOX(page), frame);
	gtk_box_append(GTK_BOX(page), bar);
	gtk_window_set_child(GTK_WINDOW(window), page);

	GtkEventController *k = gtk_event_controller_key_new();
	g_signal_connect(k, "key-pressed", G_CALLBACK(key), NULL);
	gtk_widget_add_controller(window, k);
	g_signal_connect(window, "notify::suspended", G_CALLBACK(seen), NULL);
	g_signal_connect(window, "notify::is-active", G_CALLBACK(seen), NULL);
	g_signal_connect(window, "close-request", G_CALLBACK(closing), NULL);
	find_last();
	gtk_window_present(GTK_WINDOW(window));
}

int main(int argc, char **argv)
{
	g_unsetenv("LD_PRELOAD");
	g_autoptr(GtkApplication) app = gtk_application_new("local.a9.Camera", G_APPLICATION_DEFAULT_FLAGS);

	g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
	return g_application_run(G_APPLICATION(app), argc, argv);
}
