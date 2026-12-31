// SPDX-License-Identifier: GPL-3.0-or-later
// Native bindings for HIDAPI, libusb and the platform clock.
#define _DEFAULT_SOURCE
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <wchar.h>
#include <hidapi/hidapi.h>
#include <libusb-1.0/libusb.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#endif

void lr_sleep(uint64_t ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    while (ms >= 1000) { sleep(1); ms -= 1000; }
    usleep(ms * 1000);
#endif
}

void lr_warn(const uint8_t *s, size_t n) {
    fwrite(s, 1, n, stderr);
    fputc('\n', stderr);
}

// 0 = redirected, 1 = plain console, 2 = ANSI-capable console.
int32_t lr_tty(int32_t fd) {
#ifdef _WIN32
    HANDLE handle = GetStdHandle(fd == 2 ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode;
    if (!GetConsoleMode(handle, &mode)) return 0;
    DWORD ansi = ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    return ((mode & ansi) == ansi || SetConsoleMode(handle, mode | ansi)) ? 2 : 1;
#else
    return isatty(fd) ? 2 : 0;
#endif
}

// Each scan owns its enumeration lists. An open connection borrows them
// until the caller finishes the operation and releases the scan.
typedef struct Scan {
    uint64_t token;
    struct Scan *next;
    struct hid_device_info *hids, *hid;
    libusb_context *ctx;
    libusb_device **devices;
    ptrdiff_t count, index;
    hid_device *file;
    libusb_device_handle *usb;
    int interface;
    uint8_t endpoint;
    bool bulk;
} Scan;

typedef struct {
    int32_t interface;
    uint16_t vendor, product, release, page, usage;
    uint8_t bus, address;
} Info;

// Live transports never expose a pointer. A copy retained past the callback
// or used on a different thread must fail even after an address is reused.
static _Thread_local Scan *open_scans;
static _Atomic uint64_t next_token = 1;

static Scan *scan(uint64_t h) {
    for (Scan *s = open_scans; s; s = s->next) {
        if (s->token == h) return s;
    }
    return NULL;
}

void lr_close(uint64_t h) {
    Scan *s = scan(h);
    if (!s) return;
    Scan **link = &open_scans;
    while (*link != s) link = &(*link)->next;
    *link = s->next;
    if (s->usb) {
        if (s->interface >= 0) libusb_release_interface(s->usb, s->interface);
        libusb_close(s->usb);
    }
    if (s->file) hid_close(s->file);
    if (s->hids) hid_free_enumeration(s->hids);
    if (s->devices) libusb_free_device_list(s->devices, 1);
    if (s->ctx) libusb_exit(s->ctx);
    free(s);
}

static int usb_list(Scan *s) {
    if (s->devices) return 0;
#ifdef __linux__
    if (access("/dev/bus/usb", F_OK)) return 0;
#endif
    if (libusb_init(&s->ctx)) return -1;
    s->count = libusb_get_device_list(s->ctx, &s->devices);
    return s->count < 0 ? -1 : 0;
}

uint64_t lr_scan(bool bulk) {
    Scan *s = calloc(1, sizeof *s);
    if (!s) return 0;
    s->token = atomic_fetch_add(&next_token, 1);
    s->next = open_scans;
    open_scans = s;
    s->bulk = bulk;
    s->index = -1;
    s->interface = -1;
    if (bulk ? usb_list(s) : hid_init()) { lr_close(s->token); return 0; }
    if (!bulk) s->hids = hid_enumerate(0, 0);
    return s->token;
}

int32_t lr_next(uint64_t h, Info *out) {
    Scan *s = scan(h);
    if (!s) return 0;
    if (!s->bulk) {
        s->hid = s->hid ? s->hid->next : s->hids;
        if (!s->hid) return 0;
        struct hid_device_info *p = s->hid;
        *out = (Info){p->interface_number, p->vendor_id, p->product_id,
                      p->release_number, p->usage_page, p->usage, 0, 0};
        return 1;
    }
    while (++s->index < s->count) {
        libusb_device *dev = s->devices[s->index];
        struct libusb_device_descriptor d;
        if (libusb_get_device_descriptor(dev, &d)) continue;
        *out = (Info){0, d.idVendor, d.idProduct, d.bcdDevice, 0, 0,
                      libusb_get_bus_number(dev), libusb_get_device_address(dev)};
        return 1;
    }
    return 0;
}

static int serial(libusb_device *dev, uint8_t *buf, size_t len) {
    struct libusb_device_descriptor d;
    libusb_device_handle *handle;
    if (libusb_get_device_descriptor(dev, &d) || !d.iSerialNumber ||
        libusb_open(dev, &handle)) return -1;
    int n = libusb_get_string_descriptor_ascii(handle, d.iSerialNumber, buf, len);
    libusb_close(handle);
    return n;
}

int32_t lr_field(uint64_t h, uint8_t field, uint8_t *buf, size_t len) {
    Scan *s = scan(h);
    if (!s || !len || len > INT_MAX) return -1;
    if (s->bulk) {
        if (s->index < 0 || s->index >= s->count) return -1;
        libusb_device *dev = s->devices[s->index];
        return field == 1 ? serial(dev, buf, len) : libusb_get_port_numbers(dev, buf, len);
    }
    if (!s->hid) return -1;
    if (field == 0) {
        const char *path = s->hid->path;
        if (!path || strlen(path) >= len) return -1;
        memcpy(buf, path, strlen(path));
        return (int)strlen(path);
    }
    if (!s->hid->serial_number) return -1;
    size_t n = wcstombs((char *)buf, s->hid->serial_number, len);
    return n >= len ? -1 : (int)n;
}

static int claim(Scan *s) {
    if (!s || (s->bulk ? (s->index < 0 || s->index >= s->count) : !s->hid)) return -1;
    if (s->interface >= 0) return 0;
    if (s->usb || !s->endpoint) return -1;
    libusb_device *target = NULL;
    if (s->bulk) {
        target = s->devices[s->index];
    } else {
        if (usb_list(s)) return -1;
        uint8_t wanted[1024], found[1024];
        int n = lr_field(s->token, 1, wanted, sizeof wanted);
        for (ptrdiff_t i = 0; i < s->count; ++i) {
            libusb_device *dev = s->devices[i];
            struct libusb_device_descriptor d;
            if (libusb_get_device_descriptor(dev, &d) ||
                d.idVendor != s->hid->vendor_id || d.idProduct != s->hid->product_id) continue;
            if (n >= 0 && (serial(dev, found, sizeof found) != n || memcmp(wanted, found, n))) continue;
            if (target) return -1;
            target = dev;
        }
    }
    if (!target || libusb_open(target, &s->usb)) return -1;
    int active;
    struct libusb_config_descriptor *config;
    if (libusb_get_configuration(s->usb, &active)) return -1;
    if (!active) {
        if (libusb_get_config_descriptor(target, 0, &config)) return -1;
        int rc = libusb_set_configuration(s->usb, config->bConfigurationValue);
        libusb_free_config_descriptor(config);
        if (rc) return rc;
    }
    if (libusb_get_active_config_descriptor(target, &config)) return -1;
    int iface = -1;
    for (int i = 0; i < config->bNumInterfaces && iface < 0; ++i) {
        const struct libusb_interface *item = &config->interface[i];
        for (int j = 0; j < item->num_altsetting; ++j) {
            const struct libusb_interface_descriptor *alt = &item->altsetting[j];
            if (alt->bAlternateSetting) continue;
            for (int k = 0; k < alt->bNumEndpoints; ++k) {
                const struct libusb_endpoint_descriptor *ep = &alt->endpoint[k];
                if (ep->bEndpointAddress == s->endpoint &&
                    (ep->bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) == LIBUSB_TRANSFER_TYPE_BULK)
                    iface = alt->bInterfaceNumber;
            }
        }
    }
    libusb_free_config_descriptor(config);
#ifdef __linux__
    if (libusb_set_auto_detach_kernel_driver(s->usb, 1)) return -1;
#endif
    if (iface < 0 || libusb_claim_interface(s->usb, iface)) return -1;
    s->interface = iface;
    return 0;
}

void lr_endpoint(uint64_t h, uint8_t ep) {
    Scan *s = scan(h);
    if (s) s->endpoint = ep;
}

static int hid_ready(Scan *s) {
    if (!s->file && s->hid) s->file = hid_open_path(s->hid->path);
    return s->file != NULL;
}

static int bulk_io(Scan *s, bool input, uint8_t *data, size_t len) {
    if (claim(s) || len > INT_MAX) return -1;
    int n = 0;
    int rc = libusb_bulk_transfer(s->usb, s->endpoint | (input ? 0x80 : 0), data, len, &n, 5000);
    return rc ? rc : n;
}

int32_t lr_receive(uint64_t h, uint8_t kind, uint8_t *data, size_t len) {
    Scan *s = scan(h);
    if (!s || !len) return -1;
    if (s->bulk && !kind) return bulk_io(s, true, data, len);
    if (!hid_ready(s)) return -1;
    if (kind == 1) return hid_get_feature_report(s->file, data, len);
    if (kind == 2) return hid_get_input_report(s->file, data, len);
    return hid_read_timeout(s->file, data, len, kind == 3 ? 0 : 5000);
}

int32_t lr_send(uint64_t h, uint8_t kind, const uint8_t *data, size_t len) {
    Scan *s = scan(h);
    if (!s) return -1;
    if (kind == 3) return claim(s);
    if (kind == 2 || (s->bulk && !kind)) return bulk_io(s, false, (uint8_t *)data, len);
    if (!hid_ready(s)) return -1;
    return kind == 1 ? hid_send_feature_report(s->file, data, len) : hid_write(s->file, data, len);
}

int32_t lr_control(uint64_t h, uint8_t kind, uint8_t request, uint16_t value) {
    Scan *s = scan(h);
    if (!s || !s->bulk || claim(s)) return -1;
    return libusb_control_transfer(s->usb, kind, request, value, 0, NULL, 0, 5000);
}
