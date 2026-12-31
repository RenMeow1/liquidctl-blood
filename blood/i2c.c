// Linux i2c-dev ABI shim. SMBus protocols and address policy live in Blood.
// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include <stdint.h>
#include <stddef.h>

#ifdef __linux__
#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int32_t lr_i2c_open(uint32_t number, uint8_t address) {
    char path[32];
    snprintf(path, sizeof path, "/dev/i2c-%u", number);
    int fd = open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return -errno;
    // I2C_SLAVE preserves kernel ownership checks.
    if (ioctl(fd, I2C_SLAVE, address) < 0) {
        int error = errno;
        close(fd);
        return -error;
    }
    return fd;
}

void lr_i2c_close(int32_t fd) { close(fd); }

int32_t lr_i2c_xfer(int32_t fd, uint8_t rw, uint8_t cmd, uint8_t size,
                     uint8_t *bytes, size_t len) {
    union i2c_smbus_data data = {0};
    if (rw > 1 || !len || len > I2C_SMBUS_BLOCK_MAX) return -EINVAL;
    switch (size) {
    case I2C_SMBUS_BYTE:
    case I2C_SMBUS_BYTE_DATA:
        data.byte = bytes[0];
        break;
    case I2C_SMBUS_WORD_DATA:
        if (len != 2) return -EINVAL;
        data.word = bytes[0] | ((uint16_t)bytes[1] << 8);
        break;
    case I2C_SMBUS_BLOCK_DATA:
        data.block[0] = (uint8_t)len;
        memcpy(data.block + 1, bytes, len);
        break;
    default:
        return -EINVAL;
    }
    struct i2c_smbus_ioctl_data request = { rw, cmd, size, &data };
    if (ioctl(fd, I2C_SMBUS, &request) < 0) return -errno;
    if (rw == I2C_SMBUS_WRITE) return 0;
    if (size == I2C_SMBUS_BLOCK_DATA) {
        if (data.block[0] > len) return -EOVERFLOW;
        memcpy(bytes, data.block + 1, data.block[0]);
        return data.block[0];
    }
    if (size == I2C_SMBUS_WORD_DATA) {
        bytes[0] = (uint8_t)data.word;
        bytes[1] = (uint8_t)(data.word >> 8);
        return 2;
    }
    bytes[0] = data.byte;
    return 1;
}
#else
int32_t lr_i2c_open(uint32_t number, uint8_t address) { return -1; }
void lr_i2c_close(int32_t fd) {}
int32_t lr_i2c_xfer(int32_t fd, uint8_t rw, uint8_t cmd, uint8_t size,
                     uint8_t *bytes, size_t len) { return -1; }
#endif
