// See usb.h.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "usb.h"
#include "s61_assert.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/usbdevice_fs.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define DEVICES "/sys/bus/usb/devices"
#define VENDOR 0x17CC
#define READS 32                             /* reads waiting together so no report is missed */
#define READ_SIZE 64                         /* the longest report is 51 bytes */
#define READ_MAX 1024
#define WRITE_MS 5000
#define ERRORS_MS 1000                       /* reads failing this long mean keyboard is gone */
#define ERROR_GAP_MS 300                     /* after a pause of this length, count anew */
#define ERROR_REST_MS 20                     /* after every round of failed reads */

enum {
    USB_DESCRIPTORS_MAX = 4096,
    USB_DIR_ENTRIES_MAX = 4096,
    USB_SYSFS_PATH_MAX = 400,
    USB_SYSFS_TEXT_MAX = 32
};

static const struct keyboard_model models[] = {
    {0x1620, 61, "S61", "KOMPLETE KONTROL S61 MK2"},
    {0x1610, 49, "S49", "KOMPLETE KONTROL S49 MK2"},
};
const struct keyboard_model *volatile keyboard_model = &models[0];

S61_STATIC_ASSERT(READS > 0 && READS <= 64, "READS must be within [1, 64]");
S61_STATIC_ASSERT(READ_SIZE > 0 && READ_SIZE <= READ_MAX, "READ_SIZE must fit READ_MAX");
S61_STATIC_ASSERT(READ_MAX <= USB_DESCRIPTORS_MAX, "READ_MAX must be bounded");
S61_STATIC_ASSERT(sizeof(models) / sizeof(models[0]) == 2U, "expected S61 and S49 models");

static volatile sig_atomic_t interface = -1; /* HID interface of the controls (signal-safe) */
static volatile sig_atomic_t in = 0;         /* interrupt IN endpoint (signal-safe) */
static volatile sig_atomic_t out = 0;        /* interrupt OUT endpoint (signal-safe) */
static int read_size = READ_SIZE;            /* at least one packet */
static _Alignas(struct usbdevfs_urb) unsigned char
    reads_storage[READS][sizeof(struct usbdevfs_urb)];
static unsigned char read_data[READS][READ_MAX];
static unsigned char usb_descriptors[USB_DESCRIPTORS_MAX];
static int waiting;                          /* how many URBs the kernel holds */
static long long first_error, last_error;    /* since the last good report, or 0 */
static unsigned failed_reads;                /* failed reads since last reset */
static const usb_io_ops_t *io_ops = NULL;    /* NULL uses real Linux sysfs/usbdevfs backend */
static void *io_ctx = NULL;

void usb_set_io_ops(const usb_io_ops_t *ops, void *ctx) {
    io_ops = ops;
    io_ctx = (ops != NULL) ? ctx : NULL;
}

void usb_reset_state(void) {
    keyboard_model = &models[0];
    interface = -1;
    in = 0;
    out = 0;
    read_size = READ_SIZE;
    memset(reads_storage, 0, sizeof(reads_storage));
    memset(read_data, 0, sizeof(read_data));
    memset(usb_descriptors, 0, sizeof(usb_descriptors));
    waiting = 0;
    first_error = 0;
    last_error = 0;
    failed_reads = 0;
    io_ops = NULL;
    io_ctx = NULL;
}

static int do_open_device(const char *path) {
    s61_assert(path != NULL);
    const usb_io_ops_t *ops = io_ops;
    if (ops != NULL && ops->open_device != NULL) {
        return ops->open_device(io_ctx, path);
    }
    return open(path, O_RDWR | O_CLOEXEC);
}

static int do_close_device(int fd) {
    s61_assert(fd >= 0);
    const usb_io_ops_t *ops = io_ops;
    if (ops != NULL && ops->close_device != NULL) {
        return ops->close_device(io_ctx, fd);
    }
    return close(fd);
}

static ssize_t do_read_descriptors(int fd, void *buf, size_t cap) {
    s61_assert(fd >= 0);
    s61_assert(buf != NULL);
    s61_assert(cap > 0U);
    const usb_io_ops_t *ops = io_ops;
    if (ops != NULL && ops->read_descriptors != NULL) {
        return ops->read_descriptors(io_ctx, fd, buf, cap);
    }
    return read(fd, buf, cap);
}

/* Signal-safe when io_ops == NULL (production). */
static int do_ioctl(int fd, unsigned long request, void *arg) {
    const usb_io_ops_t *ops = io_ops;
    if (ops != NULL && ops->ioctl_cmd != NULL) {
        return ops->ioctl_cmd(io_ctx, fd, request, arg);
    }
    return ioctl(fd, request, arg);
}

static long long do_monotonic_ms(void) {
    const usb_io_ops_t *ops = io_ops;
    if (ops != NULL && ops->monotonic_ms != NULL) {
        long long now = ops->monotonic_ms(io_ctx);
        s61_assert(now > 0);
        return now;
    }
    struct timespec t;
    int rc = clock_gettime(CLOCK_MONOTONIC, &t);
    s61_assert(rc == 0);
    (void)rc;
    long long now = (long long)t.tv_sec * 1000LL + (long long)(t.tv_nsec / 1000000L) + 1;
    s61_assert(now > 0);
    return now;
}

static void do_sleep_us(unsigned int usec) {
    const usb_io_ops_t *ops = io_ops;
    if (ops != NULL && ops->sleep_us != NULL) {
        ops->sleep_us(io_ctx, usec);
        return;
    }
    (void)usleep(usec);
}

static struct usbdevfs_urb *urb_at(int index) {
    s61_assert(index >= 0);
    s61_assert(index < READS);
    return (struct usbdevfs_urb *)(void *)reads_storage[index];
}

static int urb_index(const struct usbdevfs_urb *request) {
    s61_assert(request != NULL);
    const unsigned char *base = &reads_storage[0][0];
    const unsigned char *ptr = (const unsigned char *)request;
    s61_assert(ptr >= base);
    s61_assert(ptr < base + sizeof(reads_storage));
    ptrdiff_t offset = ptr - base;
    s61_assert((size_t)offset % sizeof(struct usbdevfs_urb) == 0U);
    int index = (int)((size_t)offset / sizeof(struct usbdevfs_urb));
    s61_assert(index >= 0);
    s61_assert(index < READS);
    return index;
}

// A number from one of the device's sysfs files, or -1.
static int number_of(const char *folder, const char *name, int base) {
    s61_assert(folder != NULL);
    s61_assert(name != NULL);
    s61_assert(base == 10 || base == 16);

    static const char digits[] = "0123456789abcdef";
    char path[USB_SYSFS_PATH_MAX];
    char text[USB_SYSFS_TEXT_MAX] = "";
    int written = snprintf(path, sizeof(path), DEVICES "/%s/%s", folder, name);
    if (written < 0 || (size_t)written >= sizeof(path)) {
        return -1;
    }

    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return -1;
    }
    const char *c = fgets(text, sizeof(text), f);
    (void)fclose(f);

    int number = -1;
    for (size_t i = 0; i < sizeof(text) && c != NULL && c[i] != '\0'; i++) {
        const char *digit = strchr(digits, c[i]);
        if (digit == NULL || digit - digits >= base) {
            break;
        }
        number = (number < 0 ? 0 : number * base) + (int)(digit - digits);
    }
    return number;
}

static const struct keyboard_model *model_for_ids(int vendor, int product) {
    s61_assert(sizeof(models) / sizeof(models[0]) > 0U);
    if (vendor != VENDOR) {
        return NULL;
    }
    for (size_t i = 0; i < sizeof(models) / sizeof(models[0]); i++) {
        if (models[i].product == product) {
            return &models[i];
        }
    }
    return NULL;
}

static const struct keyboard_model *model_of(const char *folder) {
    s61_assert(folder != NULL);
    int vendor = number_of(folder, "idVendor", 16);
    int product = number_of(folder, "idProduct", 16);
    return model_for_ids(vendor, product);
}

static int usb_open_injected(char *path, size_t n) {
    s61_assert(path != NULL);
    s61_assert(n > 0U);
    s61_assert(io_ops != NULL && io_ops->find_device != NULL);

    int fd = -1;
    int error = ENODEV;
    for (size_t i = 0; i < USB_DIR_ENTRIES_MAX && fd < 0; i++) {
        usb_device_entry_t entry;
        memset(&entry, 0, sizeof(entry));
        int rc = io_ops->find_device(io_ctx, i, &entry);
        if (rc < 0) {
            return -1;
        }
        if (rc == 0) {
            break;
        }
        const struct keyboard_model *model = model_for_ids(entry.vendor, entry.product);
        if (model == NULL || entry.bus < 0 || entry.device < 0) {
            continue;
        }
        int written = snprintf(path, n, "/dev/bus/usb/%03d/%03d", entry.bus, entry.device);
        if (written < 0 || (size_t)written >= n) {
            continue;
        }
        fd = do_open_device(path);
        error = errno;
        if (fd >= 0) {
            keyboard_model = model;
        }
    }
    errno = error;
    return fd;
}

static int usb_open_sysfs(char *path, size_t n) {
    s61_assert(path != NULL);
    s61_assert(n > 0U);

    DIR *d = opendir(DEVICES);
    if (d == NULL) {
        return -1;
    }

    int fd = -1;
    int error = ENODEV;
    for (int entries = 0; entries < USB_DIR_ENTRIES_MAX && fd < 0; entries++) {
        struct dirent *e = readdir(d);
        if (e == NULL) {
            break;
        }
        const struct keyboard_model *model = model_of(e->d_name);
        if (model == NULL) {
            continue;
        }
        int bus = number_of(e->d_name, "busnum", 10);
        int device = number_of(e->d_name, "devnum", 10);
        if (bus < 0 || device < 0) {
            continue;  // unplugged at this moment
        }
        int written = snprintf(path, n, "/dev/bus/usb/%03d/%03d", bus, device);
        if (written < 0 || (size_t)written >= n) {
            continue;
        }
        fd = do_open_device(path);
        error = errno;
        if (fd >= 0) {
            keyboard_model = model;
        }
    }
    (void)closedir(d);
    errno = error;
    return fd;
}

int usb_open(char *path, size_t n) {
    s61_assert(path != NULL);
    s61_assert(n > 0U);

    path[0] = '\0';
    if (io_ops != NULL && io_ops->find_device != NULL) {
        return usb_open_injected(path, n);
    }
    return usb_open_sysfs(path, n);
}

// Find the HID interface and its two interrupt endpoints in the device's descriptors.
static int find_controls(const unsigned char *d, size_t length) {
    s61_assert(d != NULL);
    s61_assert(length <= USB_DESCRIPTORS_MAX);

    int hid = -1;
    int ep_in = 0;
    int ep_out = 0;
    int packet_size = READ_SIZE;
    interface = -1;
    in = 0;
    out = 0;

    for (size_t i = 0; i + 2 <= length && d[i] >= 2 && i + d[i] <= length; i += d[i]) {
        if (d[i + 1] == 4 && d[i] >= 9) {  // interface descriptor: class 3 is HID
            hid = (d[i + 5] == 3 && d[i + 3] == 0) ? (int)d[i + 2] : -1;
            ep_in = 0;
            ep_out = 0;
            packet_size = READ_SIZE;
        }
        if (d[i + 1] != 5 || d[i] < 7 || hid < 0 || (d[i + 3] & 3) != 3) {
            continue;
        }
        if ((d[i + 2] & 0x80) != 0) {
            int packet = ((int)d[i + 4] | ((int)d[i + 5] << 8)) & 0x7FF;
            ep_in = (int)d[i + 2];
            packet_size = packet > READ_SIZE ? packet : READ_SIZE;
        } else {
            ep_out = (int)d[i + 2];
        }
        if (ep_in != 0 && ep_out != 0 && packet_size <= READ_MAX) {
            read_size = packet_size;
            in = ep_in;
            out = ep_out;
            interface = hid;
            return 1;
        }
    }
    return 0;
}

static int start_read(int fd, struct usbdevfs_urb *request) {
    s61_assert(fd >= 0);
    s61_assert(request != NULL);
    s61_assert(read_size >= READ_SIZE);
    s61_assert(read_size <= READ_MAX);
    s61_assert(in > 0);

    int i = urb_index(request);
    memset(request, 0, sizeof(*request));
    request->type = USBDEVFS_URB_TYPE_INTERRUPT;
    request->endpoint = (unsigned char)in;
    request->buffer = read_data[i];
    request->buffer_length = read_size;
    if (do_ioctl(fd, USBDEVFS_SUBMITURB, request) != 0) {
        return -1;
    }
    waiting++;
    s61_assert(waiting > 0);
    s61_assert(waiting <= READS);
    return 0;
}

// Whether the reads have failed for too long. A bad cable or interference passes.
static int fails_for_good(void) {
    long long now = do_monotonic_ms();
    s61_assert(now > 0);
    if (first_error == 0 || now - last_error > ERROR_GAP_MS) {
        first_error = now;
    }
    last_error = now;
    return now - first_error > ERRORS_MS;
}

void keyboard_release(int fd) {
    sig_atomic_t iface = interface;
    if (fd < 0 || iface < 0) {
        return;
    }
    unsigned number = (unsigned)iface;
    struct usbdevfs_ioctl connect = {
        .ifno = (int)iface,
        .ioctl_code = USBDEVFS_CONNECT,
    };
    (void)do_ioctl(fd, USBDEVFS_RELEASEINTERFACE, &number);
    (void)do_ioctl(fd, USBDEVFS_IOCTL, &connect);
}

void keyboard_close(int fd) {
    s61_assert(fd >= 0);
    keyboard_release(fd);
    int rc = do_close_device(fd);
    (void)rc;
}

// Take the controls from the system's own driver. Another program that uses them keeps them.
static int claim(int fd) {
    s61_assert(fd >= 0);

    ssize_t length = do_read_descriptors(fd, usb_descriptors, sizeof(usb_descriptors));
    if (length < 0) {
        return -1;
    }
    s61_assert((size_t)length <= sizeof(usb_descriptors));
    if (!find_controls(usb_descriptors, (size_t)length)) {
        errno = ENXIO;
        return -1;
    }
    s61_assert(interface >= 0);
    s61_assert(in > 0);
    s61_assert(out > 0);

    struct usbdevfs_disconnect_claim wanted = {
        .interface = (unsigned)interface,
        .flags = USBDEVFS_DISCONNECT_CLAIM_EXCEPT_DRIVER,
        .driver = "usbfs",
    };
    if (do_ioctl(fd, USBDEVFS_DISCONNECT_CLAIM, &wanted) != 0) {
        return -1;
    }
    waiting = 0;
    first_error = 0;
    for (int i = 0; i < READS; i++) {
        if (start_read(fd, urb_at(i)) == 0) {
            continue;
        }
        int error = errno;
        keyboard_release(fd);
        errno = error;
        return -1;
    }
    return 0;
}

int keyboard_open(char *path, size_t n) {
    s61_assert(path != NULL);
    s61_assert(n > 0U);

    int fd = usb_open(path, n);
    if (fd < 0 || claim(fd) == 0) {
        return fd;
    }
    int error = errno;
    (void)do_close_device(fd);
    errno = error;
    return -1;
}

ssize_t keyboard_read(int fd, void *data, size_t size) {
    s61_assert(fd >= 0);
    s61_assert(data != NULL);
    s61_assert(size > 0U);

    struct usbdevfs_urb *done = NULL;
    if (do_ioctl(fd, USBDEVFS_REAPURBNDELAY, &done) != 0) {
        return -1;
    }
    s61_assert(done != NULL);
    (void)urb_index(done);
    s61_assert(waiting > 0);

    waiting--;
    int status = done->status;
    int length = done->actual_length;
    if (status == 0) {
        s61_assert(length >= 0);
        first_error = 0;
        if ((size_t)length > size) {
            length = (int)size;
        }
        memcpy(data, done->buffer, (size_t)length);
    } else {
        if (status == -ENODEV || status == -ESHUTDOWN || status == -ENOENT || fails_for_good()) {
            errno = -status;
            return -1;
        }
        unsigned endpoint = (unsigned)in;
        if (status == -EPIPE) {
            (void)do_ioctl(fd, USBDEVFS_CLEAR_HALT, &endpoint);
        }
        if (++failed_reads % READS == 0) {
            do_sleep_us(ERROR_REST_MS * 1000U);
        }
    }
    if (start_read(fd, done) != 0 && waiting == 0) {
        return -1;  // the others go on without it
    }
    if (status == 0) {
        return length;
    }
    errno = EAGAIN;
    return -1;
}

ssize_t keyboard_write(int fd, const void *data, size_t size) {
    sig_atomic_t ep_out = out;
    if (fd < 0 || data == NULL || ep_out <= 0 || size > (size_t)UINT_MAX) {
        errno = EINVAL;
        return -1;
    }
    struct usbdevfs_bulktransfer report = {  // works for interrupt endpoints too
        .ep = (unsigned)ep_out,
        .len = (unsigned)size,
        .timeout = WRITE_MS,
        .data = (void *)(uintptr_t)data,
    };
    int sent = do_ioctl(fd, USBDEVFS_BULK, &report);
    if (sent < 0 && errno == EPIPE) {
        unsigned endpoint = (unsigned)ep_out;
        (void)do_ioctl(fd, USBDEVFS_CLEAR_HALT, &endpoint);
        errno = EPIPE;
    }
    return sent;
}
