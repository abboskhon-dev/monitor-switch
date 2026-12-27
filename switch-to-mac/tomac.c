/* tomac: tell the Hansung monitor to switch to the Mac, using DDC/CI over I2C.
 */
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define BUS "/dev/i2c-13" /* from `ddcutil detect` */
#define DDC_ADDR 0x37     /* the monitor's I2C address for DDC/CI */
#define VCP_INPUT 0x60    /* the "input source" setting */
#define INPUT_MAC 0x05    /* found by testing on this monitor */

/* Change one monitor setting. Returns 0 on success, -1 on failure. */
static int set_vcp(int fd, unsigned char code, unsigned char value) {
  unsigned char msg[] = {
      0x51,              /* sender: the computer */
      0x84,              /* 0x80 + 4 bytes of data */
      0x03,              /* command: set a setting */
      code, 0x00, value, /* new value: high byte, low byte */
      0x00               /* checksum, filled in below */
  };
  size_t last = sizeof msg - 1;
  unsigned char sum = DDC_ADDR << 1;

  for (size_t i = 0; i < last; i++)
    sum ^= msg[i];
  msg[last] = sum;

  return write(fd, msg, sizeof msg) == (ssize_t)sizeof msg ? 0 : -1;
}

int main(void) {
  int fd = open(BUS, O_RDWR);
  if (fd < 0) {
    perror("open " BUS);
    return 1;
  }

  if (ioctl(fd, I2C_SLAVE, DDC_ADDR) < 0 ||
      set_vcp(fd, VCP_INPUT, INPUT_MAC) < 0) {
    perror("switch input");
    close(fd);
    return 1;
  }

  close(fd);
  return 0;
}
