/*
 * The small camera on the back as an eye for movement: writes upright pictures of 96 x 128 grey bytes to its output, one
 * after another, and keeps their brightness right by itself. Ends when nobody reads any more.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/v4l2-subdev.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

enum { W = 1600, H = 1200, COLS = 96, ROWS = 128, CELL = 12, BUFFERS = 4, FLASH = 312, LINES = 936, FRAME = 1240 };

static int by_name(const char *part)
{
	char path[64], name[64];

	for (int i = 0; i < 64; i++)
		for (int sub = 0; sub < 2; sub++) {
			const char *dev = sub ? "v4l-subdev" : "video";
			FILE *f;

			snprintf(path, sizeof(path), "/sys/class/video4linux/%s%d/name", dev, i);
			f = fopen(path, "r");
			if (!f)
				continue;
			int found = fgets(name, sizeof(name), f) && strstr(name, part);
			fclose(f);
			if (found) {
				snprintf(path, sizeof(path), "/dev/%s%d", dev, i);
				return open(path, O_RDWR | O_CLOEXEC);
			}
		}
	return -1;
}

static void set(int fd, unsigned int id, int value)
{
	struct v4l2_control c = { id, value };

	ioctl(fd, VIDIOC_S_CTRL, &c);
}

static void fail(const char *what)
{
	fprintf(stderr, "%s: %s\n", what, strerror(errno));
	exit(1);
}

int main(void)
{
	struct v4l2_format f = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE };
	struct v4l2_requestbuffers r = { .count = BUFFERS, .type = f.type, .memory = V4L2_MEMORY_MMAP };
	int video, sensor, type = f.type, wait = 0;
	unsigned char *mem[BUFFERS], out[ROWS * COLS];
	float total = 4000;

	signal(SIGPIPE, SIG_DFL);
	if (system("/usr/local/sbin/camera-setup small > /dev/null"))
		return fprintf(stderr, "another app is using the camera\n"), 1;
	video = by_name("camsv video stream");
	sensor = by_name("gc2375");
	if (video < 0 || sensor < 0)
		fail("no camera");
	f.fmt.pix_mp.width = W;
	f.fmt.pix_mp.height = H;
	f.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_SRGGB8;
	f.fmt.pix_mp.num_planes = 1;
	if (ioctl(video, VIDIOC_S_FMT, &f) || ioctl(video, VIDIOC_REQBUFS, &r))
		fail("another app is using the camera");
	for (unsigned int i = 0; i < r.count; i++) {
		struct v4l2_plane p = { 0 };
		struct v4l2_buffer b = { .type = type, .memory = V4L2_MEMORY_MMAP, .index = i, .m.planes = &p, .length = 1 };

		if (ioctl(video, VIDIOC_QUERYBUF, &b))
			fail("memory");
		mem[i] = mmap(NULL, p.length, PROT_READ, MAP_SHARED, video, p.m.mem_offset);
		if (mem[i] == MAP_FAILED || ioctl(video, VIDIOC_QBUF, &b))
			fail("memory");
	}
	set(sensor, V4L2_CID_VBLANK, FRAME - H);
	set(sensor, V4L2_CID_EXPOSURE, LINES);
	set(sensor, V4L2_CID_ANALOGUE_GAIN, 256);
	if (ioctl(video, VIDIOC_STREAMON, &type))
		fail("the camera does not answer");
	for (;;) {
		struct v4l2_plane p = { 0 };
		struct v4l2_buffer b = { .type = type, .memory = V4L2_MEMORY_MMAP, .m.planes = &p, .length = 1 };
		struct pollfd ready = { video, POLLIN, 0 };
		long light = 0;

		if (poll(&ready, 1, 3000) <= 0 || ioctl(video, VIDIOC_DQBUF, &b))
			fail("the camera stopped");
		if (!(b.flags & V4L2_BUF_FLAG_ERROR)) {
			/* The camera lies on its side: up on the screen is to the right in its picture */
			for (int y = 0; y < ROWS; y++)
				for (int x = 0; x < COLS; x++) {
					const unsigned char *at = mem[b.index] + (24 + x * CELL) * W + W - 32 - (y + 1) * CELL;
					int sum = 0;

					/* eight green dots spread over the cell */
					for (int v = 0; v < CELL; v += 6)
						sum += at[v * W + 1] + at[v * W + 5] + at[(v + 3) * W + 2] + at[(v + 3) * W + 8];
					out[y * COLS + x] = sum / 8;
					light += sum / 8;
				}
		}
		if (ioctl(video, VIDIOC_QBUF, &b))
			fail("memory");
		for (size_t n = 0; n < sizeof(out);) {
			ssize_t k = write(1, out + n, sizeof(out) - n);

			if (k <= 0)
				return 0;
			n += k;
		}
		/* Bright enough, but nothing at its limit; whole flashes of a lamp avoid stripes. Longer than a frame would blur */
		light = light / (ROWS * COLS) - 16;
		if (wait-- <= 0 && (light < 45 || light > 105)) {
			float k = 72.f / (light > 2 ? light : 2);

			total *= k < .3f ? .3f : k > 3 ? 3 : k;
			total = total < 8 ? 8 : total > LINES * 8 ? LINES * 8 : total;
			int lines = total > LINES ? LINES : total > FLASH ? (int)total / FLASH * FLASH : (int)total;
			int gain = 64 * total / lines;

			set(sensor, V4L2_CID_EXPOSURE, lines);
			set(sensor, V4L2_CID_ANALOGUE_GAIN, gain < 64 ? 64 : gain > 512 ? 512 : gain);
			wait = 4;
		}
	}
}
