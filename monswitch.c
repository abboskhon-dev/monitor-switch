/* monswitch: send the monitor to the other computer, using DDC/CI.
 *
 * Run on the PC (Linux or Windows), it switches the monitor to the Mac.
 * Run on the Mac (Apple Silicon), it switches the monitor to the PC.
 * Bind it to the same hotkey on all of them.
 *
 *   monswitch      switch now
 *   monswitch -n   dry run: find the monitor, change nothing
 *
 * For another monitor, give its details instead of editing this file:
 *
 *   monswitch -m DEL -i 0x0f
 *
 * -m is the monitor's three-letter maker code. The Mac ignores it.
 * -i is the number of the input to switch to.
 *
 * Build with `make`. For Windows, see the README.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#define sleep_ms(ms) Sleep(ms)
#else
#include <unistd.h>
#define sleep_ms(ms) usleep((ms) * 1000)
#endif

#define DDC_ADDR 0x37  /* the monitor's I2C address for DDC/CI */
#define VCP_INPUT 0x60 /* the "input source" setting */
#define MAKER "HSN"    /* Hansung. Change it with -m */
#define INPUT_MAC 0x05 /* found by testing on this monitor */
#define INPUT_PC 0x07  /* what the monitor reports while showing Linux */
#define MSG_LEN 7
#define TRIES 3

/* Each system provides these two. Both return 0 on success, -1 on failure.
 * ddc_open finds the monitor and prints its own error.
 * ddc_set changes one monitor setting. */
static int ddc_open(void);
static int ddc_set(unsigned char code, unsigned char value);

static const char *maker = MAKER;

#ifndef _WIN32
/* Build the DDC/CI message that changes one monitor setting.
 * Linux and macOS send it themselves. Windows builds its own. */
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
#endif

#if defined(__linux__)

#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>

#define OTHER_INPUT INPUT_MAC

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

/* Find the monitor by its EDID, so a renumbered bus does not break us.
 * EDID packs the maker's three letters into bytes 8 and 9, 5 bits each. */
static int find_bus(void) {
  unsigned packed =
      (maker[0] - '@') << 10 | (maker[1] - '@') << 5 | (maker[2] - '@');
  unsigned char wanted[2] = {packed >> 8, packed & 0xff};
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
    if (len != (ssize_t)sizeof head || memcmp(head + 8, wanted, 2) != 0)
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
    fprintf(stderr, "monswitch: no %s monitor found\n", maker);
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

static int ddc_set(unsigned char code, unsigned char value) {
  unsigned char msg[MSG_LEN];

  set_vcp_msg(msg, code, value);
  return write(fd, msg, MSG_LEN) == MSG_LEN ? 0 : -1;
}

#elif defined(__APPLE__)

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

#define OTHER_INPUT INPUT_PC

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
static int ddc_set(unsigned char code, unsigned char value) {
  unsigned char msg[MSG_LEN];

  set_vcp_msg(msg, code, value);
  IOReturn result =
      IOAVServiceWriteI2C(display, DDC_ADDR, msg[0], msg + 1, MSG_LEN - 1);
  return result == kIOReturnSuccess ? 0 : -1;
}

#elif defined(_WIN32)

#include <lowlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>

#define OTHER_INPUT INPUT_MAC
#define MAX_PANELS 8

static HANDLE monitor;
static const char where[] = "the monitor";

/* Is our monitor plugged into this screen?
 * Windows names a monitor "MONITOR\" followed by its maker code. */
static BOOL is_ours(HMONITOR screen) {
  MONITORINFOEXA info;
  DISPLAY_DEVICEA device;
  char id[16];

  snprintf(id, sizeof id, "MONITOR\\%s", maker);

  info.cbSize = sizeof info;
  device.cb = sizeof device;
  if (!GetMonitorInfoA(screen, (MONITORINFO *)&info))
    return FALSE;

  for (DWORD i = 0; EnumDisplayDevicesA(info.szDevice, i, &device, 0); i++)
    if (strncmp(device.DeviceID, id, strlen(id)) == 0)
      return TRUE;
  return FALSE;
}

/* Windows calls this once per screen. Returning FALSE stops the search. */
static BOOL CALLBACK check_screen(HMONITOR screen, HDC dc, LPRECT area,
                                  LPARAM unused) {
  PHYSICAL_MONITOR panels[MAX_PANELS];
  DWORD count = 0;

  (void)dc;
  (void)area;
  (void)unused;

  /* A mirrored screen has several panels. We take the first. */
  if (is_ours(screen) &&
      GetNumberOfPhysicalMonitorsFromHMONITOR(screen, &count) && count >= 1 &&
      count <= MAX_PANELS &&
      GetPhysicalMonitorsFromHMONITOR(screen, count, panels))
    monitor = panels[0].hPhysicalMonitor;

  return monitor == NULL;
}

static int ddc_open(void) {
  EnumDisplayMonitors(NULL, NULL, check_screen, 0);
  if (!monitor) {
    fprintf(stderr, "monswitch: no %s monitor found\n", maker);
    return -1;
  }
  return 0;
}

static int ddc_set(unsigned char code, unsigned char value) {
  return SetVCPFeature(monitor, code, value) ? 0 : -1;
}

#else
#error "monswitch only supports Linux, macOS and Windows"
#endif

static int usage(void) {
  fprintf(stderr, "usage: monswitch [-n] [-m MAKER] [-i INPUT]\n");
  return 2;
}

int main(int argc, char **argv) {
  static char letters[4];
  long input = OTHER_INPUT;
  int dry_run = 0;

  for (int i = 1; i < argc; i++) {
    const char *value = i + 1 < argc ? argv[i + 1] : NULL;
    char *end;

    if (strcmp(argv[i], "-n") == 0) {
      dry_run = 1;
    } else if (strcmp(argv[i], "-m") == 0 && value && strlen(value) == 3) {
      /* Maker codes are three capital letters, like HSN or DEL. */
      for (int c = 0; c < 3; c++) {
        letters[c] = toupper((unsigned char)value[c]);
        if (letters[c] < 'A' || letters[c] > 'Z')
          return usage();
      }
      maker = letters;
      i++;
    } else if (strcmp(argv[i], "-i") == 0 && value && *value) {
      /* Accepts 15 or 0x0f. */
      input = strtol(value, &end, 0);
      if (*end || input < 0 || input > 255)
        return usage();
      i++;
    } else {
      return usage();
    }
  }

  if (ddc_open() < 0)
    return 1;

  if (dry_run) {
    printf("would switch %s to input 0x%02lx\n", where, input);
    return 0;
  }

  /* DDC writes sometimes get lost, so try a few times. */
  for (int i = 0; i < TRIES; i++) {
    if (ddc_set(VCP_INPUT, (unsigned char)input) == 0)
      return 0;
    sleep_ms(50);
  }

  fprintf(stderr, "monswitch: %s did not take the command\n", where);
  return 1;
}
