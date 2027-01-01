#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "s61_assert.h"
#include "usb.h"

#include <errno.h>
#include <linux/usbdevice_fs.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>

enum {
    MOCK_DEVICES_MAX = 8,
    MOCK_URBS_MAX = 32,
    MOCK_DESC_MAX = 4096,
    MOCK_WRITE_CAP = 256,
    MOCK_FD = 42,
    MOCK_VID_NI = 0x17CC,
    MOCK_PID_S61 = 0x1620,
    MOCK_PID_S49 = 0x1610,
    MOCK_IFACE = 3,
    MOCK_EP_IN = 0x81,
    MOCK_EP_OUT = 0x01
};

typedef struct {
    usb_device_entry_t devices[MOCK_DEVICES_MAX];
    size_t device_count;

    int open_fail_errno;
    int open_count;
    int close_count;
    int last_closed_fd;
    char last_opened_path[64];

    unsigned char desc[MOCK_DESC_MAX];
    size_t desc_len;
    int read_desc_fail_errno;

    int claim_fail_errno;
    int claim_count;
    unsigned last_claimed_iface;
    unsigned last_claimed_flags;
    char last_claimed_driver[USBDEVFS_MAXDRIVERNAME + 1];

    int submit_fail_at;   /* 1-based submit call index to fail, or 0 for none */
    int submit_fail_errno;
    int submit_count;
    struct usbdevfs_urb *submitted[MOCK_URBS_MAX];
    size_t submitted_head;
    size_t submitted_count;
    int last_urb_buf_len;
    unsigned char last_urb_ep;

    bool reap_ready;
    int reap_status;
    unsigned char reap_payload[1024];
    int reap_payload_len;

    int bulk_fail_errno;
    int bulk_count;
    unsigned last_bulk_ep;
    unsigned last_bulk_len;
    unsigned last_bulk_timeout;
    unsigned char last_bulk_data[MOCK_WRITE_CAP];

    int clear_halt_count;
    unsigned last_clear_halt_ep;
    int release_iface_count;
    unsigned last_released_iface;
    int connect_count;
    int last_connected_iface;

    long long now_ms;
    int sleep_count;
    unsigned int last_sleep_us;
} mock_usb_t;

static void mock_init(mock_usb_t *m) {
    s61_assert(m != NULL);
    memset(m, 0, sizeof(*m));
    m->last_closed_fd = -1;
    m->last_connected_iface = -1;
    m->now_ms = 100;
}

static size_t append_iface_desc(
    unsigned char *buf,
    size_t pos,
    unsigned char iface_num,
    unsigned char alt_setting,
    unsigned char iface_class)
{
    s61_assert(buf != NULL);
    s61_assert(pos + 9U <= MOCK_DESC_MAX);
    buf[pos + 0] = 9;
    buf[pos + 1] = 4; /* USB_DT_INTERFACE */
    buf[pos + 2] = iface_num;
    buf[pos + 3] = alt_setting;
    buf[pos + 4] = 2;
    buf[pos + 5] = iface_class;
    buf[pos + 6] = 0;
    buf[pos + 7] = 0;
    buf[pos + 8] = 0;
    return pos + 9U;
}

static size_t append_ep_desc(
    unsigned char *buf,
    size_t pos,
    unsigned char ep_addr,
    unsigned char attrs,
    uint16_t max_packet)
{
    s61_assert(buf != NULL);
    s61_assert(pos + 7U <= MOCK_DESC_MAX);
    buf[pos + 0] = 7;
    buf[pos + 1] = 5; /* USB_DT_ENDPOINT */
    buf[pos + 2] = ep_addr;
    buf[pos + 3] = attrs;
    buf[pos + 4] = (unsigned char)(max_packet & 0xFFU);
    buf[pos + 5] = (unsigned char)((max_packet >> 8) & 0xFFU);
    buf[pos + 6] = 1;
    return pos + 7U;
}

static void mock_set_standard_hid_desc(mock_usb_t *m, uint16_t in_packet_size) {
    s61_assert(m != NULL);
    size_t pos = 0;
    pos = append_iface_desc(m->desc, pos, 0, 0, 1); /* Audio/MIDI, ignored */
    pos = append_iface_desc(m->desc, pos, MOCK_IFACE, 0, 3); /* HID */
    pos = append_ep_desc(m->desc, pos, MOCK_EP_IN, 3, in_packet_size);
    pos = append_ep_desc(m->desc, pos, MOCK_EP_OUT, 3, 64);
    m->desc_len = pos;
}

static int mock_find_device(void *ctx, size_t index, usb_device_entry_t *out) {
    s61_assert(ctx != NULL);
    s61_assert(out != NULL);
    mock_usb_t *m = (mock_usb_t *)ctx;
    if (index >= m->device_count) {
        return 0;
    }
    *out = m->devices[index];
    return 1;
}

static int mock_open_device(void *ctx, const char *path) {
    s61_assert(ctx != NULL);
    s61_assert(path != NULL);
    mock_usb_t *m = (mock_usb_t *)ctx;
    m->open_count++;
    (void)snprintf(m->last_opened_path, sizeof(m->last_opened_path), "%s", path);
    if (m->open_fail_errno != 0) {
        errno = m->open_fail_errno;
        return -1;
    }
    return MOCK_FD;
}

static int mock_close_device(void *ctx, int fd) {
    s61_assert(ctx != NULL);
    mock_usb_t *m = (mock_usb_t *)ctx;
    m->close_count++;
    m->last_closed_fd = fd;
    return 0;
}

static ssize_t mock_read_descriptors(void *ctx, int fd, void *buf, size_t cap) {
    s61_assert(ctx != NULL);
    s61_assert(fd == MOCK_FD);
    s61_assert(buf != NULL);
    mock_usb_t *m = (mock_usb_t *)ctx;
    if (m->read_desc_fail_errno != 0) {
        errno = m->read_desc_fail_errno;
        return -1;
    }
    size_t n = (m->desc_len < cap) ? m->desc_len : cap;
    memcpy(buf, m->desc, n);
    return (ssize_t)n;
}

static int mock_ioctl_submit_urb(mock_usb_t *m, struct usbdevfs_urb *urb) {
    s61_assert(m != NULL);
    s61_assert(urb != NULL);
    m->submit_count++;
    m->last_urb_buf_len = urb->buffer_length;
    m->last_urb_ep = urb->endpoint;
    if (m->submit_fail_at > 0 && m->submit_count == m->submit_fail_at) {
        errno = (m->submit_fail_errno != 0) ? m->submit_fail_errno : ENOMEM;
        return -1;
    }
    s61_assert(m->submitted_count < MOCK_URBS_MAX);
    size_t tail = (m->submitted_head + m->submitted_count) % MOCK_URBS_MAX;
    m->submitted[tail] = urb;
    m->submitted_count++;
    return 0;
}

static int mock_ioctl_reap_urb(mock_usb_t *m, struct usbdevfs_urb **out_urb) {
    s61_assert(m != NULL);
    s61_assert(out_urb != NULL);
    if (!m->reap_ready || m->submitted_count == 0U) {
        errno = EAGAIN;
        return -1;
    }
    struct usbdevfs_urb *urb = m->submitted[m->submitted_head];
    m->submitted_head = (m->submitted_head + 1U) % MOCK_URBS_MAX;
    m->submitted_count--;
    urb->status = m->reap_status;
    if (m->reap_status == 0) {
        s61_assert(m->reap_payload_len >= 0);
        s61_assert(m->reap_payload_len <= urb->buffer_length);
        memcpy(urb->buffer, m->reap_payload, (size_t)m->reap_payload_len);
        urb->actual_length = m->reap_payload_len;
    } else {
        urb->actual_length = 0;
    }
    *out_urb = urb;
    return 0;
}

static int mock_ioctl_bulk(mock_usb_t *m, struct usbdevfs_bulktransfer *bt) {
    s61_assert(m != NULL);
    s61_assert(bt != NULL);
    m->bulk_count++;
    m->last_bulk_ep = bt->ep;
    m->last_bulk_len = bt->len;
    m->last_bulk_timeout = bt->timeout;
    size_t copy_len = (bt->len < MOCK_WRITE_CAP) ? (size_t)bt->len : MOCK_WRITE_CAP;
    if (copy_len > 0U && bt->data != NULL) {
        memcpy(m->last_bulk_data, bt->data, copy_len);
    }
    if (m->bulk_fail_errno != 0) {
        errno = m->bulk_fail_errno;
        return -1;
    }
    return (int)bt->len;
}

static int mock_ioctl_cmd(void *ctx, int fd, unsigned long request, void *arg) {
    s61_assert(ctx != NULL);
    s61_assert(fd == MOCK_FD);
    mock_usb_t *m = (mock_usb_t *)ctx;

    if (request == USBDEVFS_DISCONNECT_CLAIM) {
        struct usbdevfs_disconnect_claim *dc = (struct usbdevfs_disconnect_claim *)arg;
        m->claim_count++;
        m->last_claimed_iface = dc->interface;
        m->last_claimed_flags = dc->flags;
        (void)snprintf(m->last_claimed_driver, sizeof(m->last_claimed_driver), "%s", dc->driver);
        if (m->claim_fail_errno != 0) {
            errno = m->claim_fail_errno;
            return -1;
        }
        return 0;
    }
    if (request == USBDEVFS_SUBMITURB) {
        return mock_ioctl_submit_urb(m, (struct usbdevfs_urb *)arg);
    }
    if (request == USBDEVFS_REAPURBNDELAY) {
        return mock_ioctl_reap_urb(m, (struct usbdevfs_urb **)arg);
    }
    if (request == USBDEVFS_BULK) {
        return mock_ioctl_bulk(m, (struct usbdevfs_bulktransfer *)arg);
    }
    if (request == USBDEVFS_CLEAR_HALT) {
        m->clear_halt_count++;
        m->last_clear_halt_ep = *(unsigned *)arg;
        return 0;
    }
    if (request == USBDEVFS_RELEASEINTERFACE) {
        m->release_iface_count++;
        m->last_released_iface = *(unsigned *)arg;
        return 0;
    }
    if (request == USBDEVFS_IOCTL) {
        struct usbdevfs_ioctl *ctl = (struct usbdevfs_ioctl *)arg;
        s61_assert(ctl->ioctl_code == USBDEVFS_CONNECT);
        m->connect_count++;
        m->last_connected_iface = ctl->ifno;
        return 0;
    }
    s61_assert(false);
    return -1;
}

static long long mock_monotonic_ms(void *ctx) {
    s61_assert(ctx != NULL);
    mock_usb_t *m = (mock_usb_t *)ctx;
    return m->now_ms;
}

static void mock_sleep_us(void *ctx, unsigned int usec) {
    s61_assert(ctx != NULL);
    mock_usb_t *m = (mock_usb_t *)ctx;
    m->sleep_count++;
    m->last_sleep_us = usec;
}

static const usb_io_ops_t mock_ops = {
    .find_device = mock_find_device,
    .open_device = mock_open_device,
    .close_device = mock_close_device,
    .read_descriptors = mock_read_descriptors,
    .ioctl_cmd = mock_ioctl_cmd,
    .monotonic_ms = mock_monotonic_ms,
    .sleep_us = mock_sleep_us,
};

static int open_standard_keyboard(mock_usb_t *m, int pid, uint16_t packet_size) {
    usb_reset_state();
    mock_init(m);
    m->devices[0] = (usb_device_entry_t){MOCK_VID_NI, pid, 1, 5};
    m->device_count = 1;
    mock_set_standard_hid_desc(m, packet_size);
    usb_set_io_ops(&mock_ops, m);

    char path[64];
    int fd = keyboard_open(path, sizeof(path));
    s61_assert(fd == MOCK_FD);
    s61_assert(strcmp(path, "/dev/bus/usb/001/005") == 0);
    return fd;
}

static void test_model_detection_s61_and_s49(void) {
    mock_usb_t m;
    char path[64];

    /* S61 MK2 detection */
    usb_reset_state();
    mock_init(&m);
    m.devices[0] = (usb_device_entry_t){0x1234, MOCK_PID_S61, 1, 2};
    m.devices[1] = (usb_device_entry_t){MOCK_VID_NI, 0x9999, 1, 3};
    m.devices[2] = (usb_device_entry_t){MOCK_VID_NI, MOCK_PID_S61, -1, 4}; /* unplugged */
    m.devices[3] = (usb_device_entry_t){MOCK_VID_NI, MOCK_PID_S61, 2, 7};
    m.device_count = 4;
    usb_set_io_ops(&mock_ops, &m);

    int fd = usb_open(path, sizeof(path));
    s61_assert(fd == MOCK_FD);
    s61_assert(strcmp(path, "/dev/bus/usb/002/007") == 0);
    s61_assert(keyboard_model != NULL);
    s61_assert(keyboard_model->product == MOCK_PID_S61);
    s61_assert(keyboard_model->keys == 61);
    s61_assert(strcmp(keyboard_model->name, "S61") == 0);
    s61_assert(strcmp(keyboard_model->client, "KOMPLETE KONTROL S61 MK2") == 0);

    /* S49 MK2 detection */
    usb_reset_state();
    mock_init(&m);
    m.devices[0] = (usb_device_entry_t){MOCK_VID_NI, MOCK_PID_S49, 1, 12};
    m.device_count = 1;
    usb_set_io_ops(&mock_ops, &m);

    fd = usb_open(path, sizeof(path));
    s61_assert(fd == MOCK_FD);
    s61_assert(strcmp(path, "/dev/bus/usb/001/012") == 0);
    s61_assert(keyboard_model != NULL);
    s61_assert(keyboard_model->product == MOCK_PID_S49);
    s61_assert(keyboard_model->keys == 49);
    s61_assert(strcmp(keyboard_model->name, "S49") == 0);
    s61_assert(strcmp(keyboard_model->client, "KOMPLETE KONTROL S49 MK2") == 0);

    /* Unknown VID/PID rejection -> ENODEV */
    usb_reset_state();
    mock_init(&m);
    m.devices[0] = (usb_device_entry_t){0x046D, 0xC52B, 1, 1};
    m.devices[1] = (usb_device_entry_t){MOCK_VID_NI, 0x1630, 1, 2};
    m.device_count = 2;
    usb_set_io_ops(&mock_ops, &m);

    errno = 0;
    fd = usb_open(path, sizeof(path));
    s61_assert(fd == -1);
    s61_assert(errno == ENODEV);
    s61_assert(path[0] == '\0');
}

static void test_descriptor_packet_sizes(void) {
    mock_usb_t m;
    char path[64];

    /* Small packet (32) clamped up to READ_SIZE (64) */
    int fd = open_standard_keyboard(&m, MOCK_PID_S61, 32);
    s61_assert(m.submit_count == MOCK_URBS_MAX);
    s61_assert(m.last_urb_buf_len == 64);
    s61_assert(m.last_urb_ep == MOCK_EP_IN);
    keyboard_close(fd);

    /* Packet > READ_SIZE (256) */
    fd = open_standard_keyboard(&m, MOCK_PID_S49, 256);
    s61_assert(m.last_urb_buf_len == 256);
    keyboard_close(fd);

    /* Packet == READ_MAX (1024) */
    fd = open_standard_keyboard(&m, MOCK_PID_S61, 1024);
    s61_assert(m.last_urb_buf_len == 1024);
    keyboard_close(fd);

    /* Packet > READ_MAX (1025) rejected with ENXIO */
    usb_reset_state();
    mock_init(&m);
    m.devices[0] = (usb_device_entry_t){MOCK_VID_NI, MOCK_PID_S61, 1, 1};
    m.device_count = 1;
    mock_set_standard_hid_desc(&m, 1025);
    usb_set_io_ops(&mock_ops, &m);

    errno = 0;
    fd = keyboard_open(path, sizeof(path));
    s61_assert(fd == -1);
    s61_assert(errno == ENXIO);
    s61_assert(m.close_count == 1);
    s61_assert(m.claim_count == 0);
}

static void test_descriptor_missing_hid_and_fuzz(void) {
    mock_usb_t m;
    char path[64];

    /* Missing HID interface (only audio class + bulk endpoints) -> ENXIO */
    usb_reset_state();
    mock_init(&m);
    m.devices[0] = (usb_device_entry_t){MOCK_VID_NI, MOCK_PID_S61, 1, 2};
    m.device_count = 1;
    size_t pos = append_iface_desc(m.desc, 0, 0, 0, 1);
    pos = append_ep_desc(m.desc, pos, 0x81, 2, 64);
    pos = append_ep_desc(m.desc, pos, 0x01, 2, 64);
    m.desc_len = pos;
    usb_set_io_ops(&mock_ops, &m);

    errno = 0;
    s61_assert(keyboard_open(path, sizeof(path)) == -1);
    s61_assert(errno == ENXIO);
    s61_assert(m.close_count == 1);

    /* Deterministic fuzzing of truncated/corrupt descriptors */
    uint32_t rng = 0xDEADBEEFU;
    for (int iter = 0; iter < 400; iter++) {
        usb_reset_state();
        mock_init(&m);
        m.devices[0] = (usb_device_entry_t){MOCK_VID_NI, MOCK_PID_S61, 1, 3};
        m.device_count = 1;
        size_t len = (iter < 16) ? (size_t)iter : (size_t)(rng % 128U);
        for (size_t j = 0; j < len; j++) {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            m.desc[j] = (unsigned char)(rng & 0xFFU);
        }
        if (iter == 0) {
            m.desc_len = 0;
        } else if (iter == 1) {
            m.desc[0] = 0; /* zero-length descriptor guard */
            m.desc_len = 16;
        } else {
            m.desc_len = len;
        }
        usb_set_io_ops(&mock_ops, &m);
        int fd = keyboard_open(path, sizeof(path));
        if (fd >= 0) {
            keyboard_close(fd);
        } else {
            s61_assert(errno == ENXIO);
            s61_assert(m.close_count == 1);
        }
    }
}

static void test_open_claim_and_urb_rollback(void) {
    mock_usb_t m;
    char path[64];

    /* Successful claim + 32 URBs */
    int fd = open_standard_keyboard(&m, MOCK_PID_S61, 64);
    s61_assert(m.claim_count == 1);
    s61_assert(m.last_claimed_iface == MOCK_IFACE);
    s61_assert(m.last_claimed_flags == USBDEVFS_DISCONNECT_CLAIM_EXCEPT_DRIVER);
    s61_assert(strcmp(m.last_claimed_driver, "usbfs") == 0);
    s61_assert(m.submit_count == MOCK_URBS_MAX);
    s61_assert(m.submitted_count == MOCK_URBS_MAX);
    keyboard_close(fd);

    /* DISCONNECT_CLAIM failure -> returns -1/EBUSY, closes fd, no URBs submitted */
    usb_reset_state();
    mock_init(&m);
    m.devices[0] = (usb_device_entry_t){MOCK_VID_NI, MOCK_PID_S61, 1, 5};
    m.device_count = 1;
    mock_set_standard_hid_desc(&m, 64);
    m.claim_fail_errno = EBUSY;
    usb_set_io_ops(&mock_ops, &m);

    errno = 0;
    s61_assert(keyboard_open(path, sizeof(path)) == -1);
    s61_assert(errno == EBUSY);
    s61_assert(m.submit_count == 0);
    s61_assert(m.release_iface_count == 0);
    s61_assert(m.close_count == 1);

    /* Partial URB submission failure (fails on 10th URB) -> rollback + close */
    usb_reset_state();
    mock_init(&m);
    m.devices[0] = (usb_device_entry_t){MOCK_VID_NI, MOCK_PID_S61, 1, 5};
    m.device_count = 1;
    mock_set_standard_hid_desc(&m, 64);
    m.submit_fail_at = 10;
    m.submit_fail_errno = ENOMEM;
    usb_set_io_ops(&mock_ops, &m);

    errno = 0;
    s61_assert(keyboard_open(path, sizeof(path)) == -1);
    s61_assert(errno == ENOMEM);
    s61_assert(m.submit_count == 10);
    s61_assert(m.release_iface_count == 1);
    s61_assert(m.last_released_iface == MOCK_IFACE);
    s61_assert(m.connect_count == 1);
    s61_assert(m.last_connected_iface == MOCK_IFACE);
    s61_assert(m.close_count == 1);
}

static void test_read_normal_and_truncation(void) {
    mock_usb_t m;
    int fd = open_standard_keyboard(&m, MOCK_PID_S61, 64);

    /* No URB ready -> -1 / EAGAIN */
    unsigned char buf[64];
    m.reap_ready = false;
    errno = 0;
    s61_assert(keyboard_read(fd, buf, sizeof(buf)) == -1);
    s61_assert(errno == EAGAIN);

    /* Normal packet reap + resubmit */
    for (int i = 0; i < 51; i++) {
        m.reap_payload[i] = (unsigned char)(0xA0 + (i & 0x3F));
    }
    m.reap_payload_len = 51;
    m.reap_status = 0;
    m.reap_ready = true;
    int submits_before = m.submit_count;

    ssize_t n = keyboard_read(fd, buf, sizeof(buf));
    s61_assert(n == 51);
    s61_assert(memcmp(buf, m.reap_payload, 51U) == 0);
    s61_assert(m.submit_count == submits_before + 1);
    s61_assert(m.submitted_count == MOCK_URBS_MAX);

    /* Truncation when actual_length > size */
    unsigned char small[20];
    memset(small, 0xCC, sizeof(small));
    m.reap_payload_len = 64;
    for (int i = 0; i < 64; i++) {
        m.reap_payload[i] = (unsigned char)(i + 1);
    }
    n = keyboard_read(fd, small, 16);
    s61_assert(n == 16);
    s61_assert(memcmp(small, m.reap_payload, 16U) == 0);
    s61_assert(small[16] == 0xCC && small[19] == 0xCC);
    keyboard_close(fd);
}

static void test_read_epipe_and_transient_errors(void) {
    mock_usb_t m;
    int fd = open_standard_keyboard(&m, MOCK_PID_S61, 64);
    unsigned char buf[64];

    /* EPIPE triggers USBDEVFS_CLEAR_HALT and returns EAGAIN */
    m.reap_ready = true;
    m.reap_status = -EPIPE;
    m.now_ms = 200;
    errno = 0;
    s61_assert(keyboard_read(fd, buf, sizeof(buf)) == -1);
    s61_assert(errno == EAGAIN);
    s61_assert(m.clear_halt_count == 1);
    s61_assert(m.last_clear_halt_ep == MOCK_EP_IN);
    s61_assert(m.submitted_count == MOCK_URBS_MAX);

    /* Transient errors within ERRORS_MS (1000ms) return EAGAIN; 32nd error triggers sleep */
    m.reap_status = -EPROTO;
    for (int i = 0; i < 31; i++) {
        m.now_ms += 10;
        errno = 0;
        s61_assert(keyboard_read(fd, buf, sizeof(buf)) == -1);
        s61_assert(errno == EAGAIN);
    }
    s61_assert(m.sleep_count == 1);
    s61_assert(m.last_sleep_us == 20000U);

    /* Pause > ERROR_GAP_MS (300ms) resets error window so error at +900ms still returns EAGAIN */
    m.now_ms += 400;
    errno = 0;
    s61_assert(keyboard_read(fd, buf, sizeof(buf)) == -1);
    s61_assert(errno == EAGAIN);

    m.now_ms += 250;
    s61_assert(keyboard_read(fd, buf, sizeof(buf)) == -1);
    s61_assert(errno == EAGAIN);

    m.now_ms += 250;
    s61_assert(keyboard_read(fd, buf, sizeof(buf)) == -1);
    s61_assert(errno == EAGAIN);

    m.now_ms += 250;
    s61_assert(keyboard_read(fd, buf, sizeof(buf)) == -1);
    s61_assert(errno == EAGAIN);

    /* Sustained error exceeding ERRORS_MS (total 1050ms > 1000ms) fails permanently */
    m.now_ms += 300;
    errno = 0;
    s61_assert(keyboard_read(fd, buf, sizeof(buf)) == -1);
    s61_assert(errno == EPROTO);
    keyboard_close(fd);
}

static void test_read_fatal_errors(void) {
    static const int fatal_statuses[] = {-ENODEV, -ESHUTDOWN, -ENOENT};
    for (size_t i = 0; i < sizeof(fatal_statuses) / sizeof(fatal_statuses[0]); i++) {
        mock_usb_t m;
        int fd = open_standard_keyboard(&m, MOCK_PID_S49, 64);
        unsigned char buf[64];

        m.reap_ready = true;
        m.reap_status = fatal_statuses[i];
        int submits_before = m.submit_count;
        errno = 0;
        s61_assert(keyboard_read(fd, buf, sizeof(buf)) == -1);
        s61_assert(errno == -fatal_statuses[i]);
        s61_assert(m.submit_count == submits_before);
        s61_assert(m.clear_halt_count == 0);
        keyboard_close(fd);
    }
}

static void test_write_and_release_close(void) {
    mock_usb_t m;
    unsigned char payload[4] = {0xA0, 0x01, 0x02, 0x03};

    /* Invalid args before open (out == 0) */
    usb_reset_state();
    mock_init(&m);
    usb_set_io_ops(&mock_ops, &m);
    errno = 0;
    s61_assert(keyboard_write(MOCK_FD, payload, sizeof(payload)) == -1);
    s61_assert(errno == EINVAL);
    s61_assert(m.bulk_count == 0);

    /* Release before open is a safe no-op */
    keyboard_release(MOCK_FD);
    keyboard_release(-1);
    s61_assert(m.release_iface_count == 0);

    /* Normal write */
    int fd = open_standard_keyboard(&m, MOCK_PID_S61, 64);
    ssize_t sent = keyboard_write(fd, payload, sizeof(payload));
    s61_assert(sent == (ssize_t)sizeof(payload));
    s61_assert(m.bulk_count == 1);
    s61_assert(m.last_bulk_ep == MOCK_EP_OUT);
    s61_assert(m.last_bulk_len == sizeof(payload));
    s61_assert(m.last_bulk_timeout == 5000U);
    s61_assert(memcmp(m.last_bulk_data, payload, sizeof(payload)) == 0);

    /* Invalid fd and NULL data */
    errno = 0;
    s61_assert(keyboard_write(-1, payload, sizeof(payload)) == -1);
    s61_assert(errno == EINVAL);
    errno = 0;
    s61_assert(keyboard_write(fd, NULL, sizeof(payload)) == -1);
    s61_assert(errno == EINVAL);

    /* EPIPE triggers CLEAR_HALT on OUT endpoint */
    m.bulk_fail_errno = EPIPE;
    errno = 0;
    s61_assert(keyboard_write(fd, payload, sizeof(payload)) == -1);
    s61_assert(errno == EPIPE);
    s61_assert(m.clear_halt_count == 1);
    s61_assert(m.last_clear_halt_ep == MOCK_EP_OUT);

    /* keyboard_close issues RELEASEINTERFACE + CONNECT + close_device */
    keyboard_close(fd);
    s61_assert(m.release_iface_count == 1);
    s61_assert(m.last_released_iface == MOCK_IFACE);
    s61_assert(m.connect_count == 1);
    s61_assert(m.last_connected_iface == MOCK_IFACE);
    s61_assert(m.close_count == 1);
    s61_assert(m.last_closed_fd == MOCK_FD);
    usb_reset_state();
}

int main(void) {
    test_model_detection_s61_and_s49();
    test_descriptor_packet_sizes();
    test_descriptor_missing_hid_and_fuzz();
    test_open_claim_and_urb_rollback();
    test_read_normal_and_truncation();
    test_read_epipe_and_transient_errors();
    test_read_fatal_errors();
    test_write_and_release_close();
    (void)printf("test_usb: all tests passed\n");
    return 0;
}
