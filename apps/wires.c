/* Moves the fingerprint sensor's four wires as fast as the pin registers allow, SPI mode 0, highest bit first. The processor's own
 * SPI port on these wires belongs to the phone's secure part and answers nothing to Linux.
 * Built as a library: gcc -O2 -shared -fPIC -o wires.so wires.c */
#include <fcntl.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>

enum { MISO = 85, CS = 86, MOSI = 87, CLK = 88, WORD = 2 };	/* all in the third group of 32 pins */
#define BIT(p) (1u << ((p) - 32 * WORD))
static volatile uint32_t *pins;

static void set(uint32_t which) { pins[(0x104 + 16 * WORD) / 4] = which; }
static void clear(uint32_t which) { pins[(0x108 + 16 * WORD) / 4] = which; }
static uint32_t get(void) { return pins[(0x200 + 16 * WORD) / 4]; }

int wires_open(void)
{
	int fd = open("/dev/mem", O_RDWR | O_SYNC);

	pins = fd < 0 ? MAP_FAILED : mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x10005000);
	if (fd >= 0)
		close(fd);
	return pins == MAP_FAILED ? -1 : 0;
}

static uint8_t byte(uint8_t send)
{
	uint8_t got = 0;

	for (int bit = 7; bit >= 0; bit--) {
		if (send >> bit & 1)
			set(BIT(MOSI));
		else
			clear(BIT(MOSI));
		set(BIT(CLK));
		got = got << 1 | !!(get() & BIT(MISO));
		clear(BIT(CLK));
	}
	return got;
}

/* The same without anything to send, which saves a third of the time */
static uint8_t listen_byte(void)
{
	uint8_t got = 0;

	for (int bit = 7; bit >= 0; bit--) {
		set(BIT(CLK));
		got = got << 1 | !!(get() & BIT(MISO));
		clear(BIT(CLK));
	}
	return got;
}

void wires_talk(const uint8_t *send, int sent, uint8_t *back, int more)
{
	clear(BIT(CLK) | BIT(CS));
	get();
	for (int i = 0; i < sent; i++)
		back[i] = byte(send[i]);
	clear(BIT(MOSI));
	for (int i = 0; i < more; i++)
		back[sent + i] = listen_byte();
	get();
	set(BIT(CS));
	get();
}
