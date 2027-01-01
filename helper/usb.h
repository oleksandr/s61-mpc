// The S61 or S49 through Linux's USB device files, /dev/bus/usb. Both MPC generations have these;
// Gen 2 has no /dev/hidraw.
//
// The controls and the screens each open the device on their own and claim one interface of it:
// here the HID interface with the buttons, knobs and lights, in display.c the screens. The MPC
// keeps the MIDI ports.

#ifndef USB_H
#define USB_H

#include <poll.h>
#include <stddef.h>
#include <sys/types.h>

#define KEYBOARD_READY POLLOUT               /* what poll() says when a report has arrived */

// Raw USB device descriptor entry returned by an injected find_device hook.
typedef struct {
    int vendor;
    int product;
    int bus;
    int device;
} usb_device_entry_t;

// Optional I/O backend for host unit testing without real USB hardware.
// Any NULL callback (or passing ops == NULL to usb_set_io_ops) falls back to the real
// Linux /sys/bus/usb/devices, /dev/bus/usb, and usbdevfs ioctl implementation.
typedef struct {
    int (*find_device)(void *ctx, size_t index, usb_device_entry_t *out);
    int (*open_device)(void *ctx, const char *path);
    int (*close_device)(void *ctx, int fd);
    ssize_t (*read_descriptors)(void *ctx, int fd, void *buf, size_t cap);
    int (*ioctl_cmd)(void *ctx, int fd, unsigned long request, void *arg);
    long long (*monotonic_ms)(void *ctx);
    void (*sleep_us)(void *ctx, unsigned int usec);
} usb_io_ops_t;

void usb_set_io_ops(const usb_io_ops_t *ops, void *ctx);
void usb_reset_state(void);

// Find the keyboard: returns an open fd, or -1 (errno is ENODEV if there is none).
int usb_open(char *path, size_t n);

// The S49 and the S61 differ in their number of keys and in their names. This is the one that was
// found last. client is the name of its MIDI ports.
struct keyboard_model {
    int product;
    int keys;
    const char *name;
    const char *client;
};
extern const struct keyboard_model *volatile keyboard_model;

int keyboard_open(char *path, size_t n);     /* find the keyboard and claim its controls */
void keyboard_close(int fd);
void keyboard_release(int fd);               /* give controls back. Safe in a signal handler */
ssize_t keyboard_read(int fd, void *data, size_t size);        /* report or -1 (EAGAIN: none yet) */
ssize_t keyboard_write(int fd, const void *data, size_t size); /* waits until sent. Signal-safe */

#endif
