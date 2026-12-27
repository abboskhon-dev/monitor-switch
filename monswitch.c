/* monswitch: send the Hansung monitor to the other computer, using DDC/CI.
 *
 * Run on Linux, it switches the monitor to the Mac.
 * Run on the Mac (Apple Silicon), it switches the monitor to Linux.
 * Bind it to the same hotkey on both.
 *
 *   monswitch      switch now
 *   monswitch -n   dry run: find the monitor, change nothing
 *
 * Build with `make`.
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define DDC_ADDR 0x37    /* the monitor's I2C address for DDC/CI */
#define VCP_INPUT 0x60   /* the "input source" setting */
#define INPUT_MAC 0x05   /* found by testing on this monitor */
#define INPUT_LINUX 0x07 /* what the monitor reports while showing Linux */
#define MSG_LEN 7
#define TRIES 3

/* Each system provides these two. Both return 0 on success, -1 on failure.
 * ddc_open finds the monitor and prints its own error. */
static int ddc_open(void);
static int ddc_write(const unsigned char msg[MSG_LEN]);

#if defined(__linux__)

#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>

#define OTHER_INPUT INPUT_MAC
#define OTHER_NAME "Mac"
#define EDID_MAKER "\x22\x6e" /* "HSN", as packed in EDID bytes 8 and 9 */

static int fd = -1;
static char where[32] = "the monitor";

/* The I2C bus number of one display connector, or -1.
 * DisplayPort has its own bus inside the connector directory.
 * HDMI and DVI only have the "ddc" link. */
static int connector_bus(const char *dir) {
  char path[PATH_MAX], target[PATH_MAX];
  glob_t found;
  int bus = -1;

  snprintf(path, sizeof path, "%s/i2c-*", dir);
  if (glob(path, 0, NULL, &found) == 0) {
    sscanf(strrchr(found.gl_pathv[0], '/'), "/i2c-%d", &bus);
    globfree(&found);
    return bus;
  }

  snprintf(path, sizeof path, "%s/ddc", dir);
  ssize_t len = readlink(path, target, sizeof target - 1);
  if (len > 0) {
    target[len] = '\0';
    char *name = strrchr(target, '/');
    sscanf(name ? name + 1 : target, "i2c-%d", &bus);
  }
  return bus;
}

/* Find the monitor by its EDID, so a renumbered bus does not break us. */
static int find_bus(void) {
  glob_t edids;
  int bus = -1;

  if (glob("/sys/class/drm/card*-*/edid", 0, NULL, &edids) != 0)
    return -1;

  for (size_t i = 0; i < edids.gl_pathc && bus < 0; i++) {
    char *path = edids.gl_pathv[i];
    unsigned char head[10];
    int edid = open(path, O_RDONLY);
    ssize_t len = edid < 0 ? -1 : read(edid, head, sizeof head);

    if (edid >= 0)
      close(edid);
    if (len != (ssize_t)sizeof head || memcmp(head + 8, EDID_MAKER, 2) != 0)
      continue;

    *strrchr(path, '/') = '\0'; /* now the connector directory */
    bus = connector_bus(path);
  }

  globfree(&edids);
  return bus;
}

static int ddc_open(void) {
  int bus = find_bus();
  if (bus < 0) {
    fprintf(stderr, "monswitch: no Hansung monitor found\n");
    return -1;
  }

  snprintf(where, sizeof where, "/dev/i2c-%d", bus);
  fd = open(where, O_RDWR);
  if (fd < 0 || ioctl(fd, I2C_SLAVE, DDC_ADDR) < 0) {
    perror(where);
    return -1;
  }
  return 0;
}

static int ddc_write(const unsigned char msg[MSG_LEN]) {
  return write(fd, msg, MSG_LEN) == MSG_LEN ? 0 : -1;
}

#elif defined(__APPLE__)

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

#define OTHER_INPUT INPUT_LINUX
#define OTHER_NAME "Linux"

/* Private IOKit calls. Apple Silicon has no public API for DDC. */
typedef CFTypeRef IOAVServiceRef;
extern IOAVServiceRef IOAVServiceCreateWithService(CFAllocatorRef allocator,
                                                   io_service_t service);
extern IOReturn IOAVServiceWriteI2C(IOAVServiceRef service, uint32_t address,
                                    uint32_t first_byte, void *rest,
                                    uint32_t rest_len);

static IOAVServiceRef display;
static const char where[] = "the external display";

/* Use the first external display. Fine while the Mac has only one. */
static int ddc_open(void) {
  io_iterator_t services;
  io_service_t service;

  if (IOServiceGetMatchingServices(MACH_PORT_NULL,
                                   IOServiceMatching("DCPAVServiceProxy"),
                                   &services) != KERN_SUCCESS)
    services = IO_OBJECT_NULL;

  while (!display && services && (service = IOIteratorNext(services))) {
    CFTypeRef location = IORegistryEntryCreateCFProperty(
        service, CFSTR("Location"), kCFAllocatorDefault, 0);

    if (location && CFEqual(location, CFSTR("External")))
      display = IOAVServiceCreateWithService(kCFAllocatorDefault, service);
    if (location)
      CFRelease(location);
    IOObjectRelease(service);
  }
  if (services)
    IOObjectRelease(services);

  if (!display) {
    fprintf(stderr, "monswitch: no external display found\n");
    return -1;
  }
  return 0;
}

/* macOS wants the first byte passed separately from the rest. */
static int ddc_write(const unsigned char msg[MSG_LEN]) {
  IOReturn result = IOAVServiceWriteI2C(display, DDC_ADDR, msg[0],
                                        (void *)(msg + 1), MSG_LEN - 1);
  return result == kIOReturnSuccess ? 0 : -1;
}

#else
#error "monswitch only supports Linux and macOS"
#endif

/* Build the DDC/CI message that changes one monitor setting. */
static void set_vcp_msg(unsigned char msg[MSG_LEN], unsigned char code,
                        unsigned char value) {
  msg[0] = 0x51; /* sender: the computer */
  msg[1] = 0x84; /* 0x80 + 4 bytes of data */
  msg[2] = 0x03; /* command: set a setting */
  msg[3] = code;
  msg[4] = 0x00;  /* new value, high byte */
  msg[5] = value; /* new value, low byte */

  msg[6] = DDC_ADDR << 1; /* checksum: XOR of the address and every byte */
  for (int i = 0; i < 6; i++)
    msg[6] ^= msg[i];
}

int main(int argc, char **argv) {
  int dry_run = argc == 2 && strcmp(argv[1], "-n") == 0;
  unsigned char msg[MSG_LEN];

  if (argc > 1 && !dry_run) {
    fprintf(stderr, "usage: monswitch [-n]\n");
    return 2;
  }

  if (ddc_open() < 0)
    return 1;

  if (dry_run) {
    printf("would switch %s to the %s (input 0x%02x)\n", where, OTHER_NAME,
           OTHER_INPUT);
    return 0;
  }

  /* DDC writes sometimes get lost, so try a few times. */
  set_vcp_msg(msg, VCP_INPUT, OTHER_INPUT);
  for (int i = 0; i < TRIES; i++) {
    if (ddc_write(msg) == 0)
      return 0;
    usleep(50 * 1000);
  }

  fprintf(stderr, "monswitch: %s did not take the command\n", where);
  return 1;
}
