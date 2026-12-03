/*
 * wrxcapture.h: USB video (UVC) capture for the WRX helpers, shared by
 * wrxui (VIDEO screen) and probe-src/test/capture_test.c (run on a Pi with
 * the same HDMI adapter).
 *
 * Only USB video devices are ever opened: cap_find() picks /dev/videoN whose
 * sysfs driver is uvcvideo. The head unit's own video devices (TI capture and
 * output) must never be opened; doing so broke the backup camera.
 *
 * The MS2109 adapter offers 720x480 at 30 fps in YUYV.
 * (YUYV only, as sent by the Pi's bulk camera too.)
 */
#ifndef WRXCAPTURE_H
#define WRXCAPTURE_H

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <linux/videodev2.h>

#define CAP_BUFFERS 4

struct capture {
    int fd;
    int width, height;          /* as granted by the driver */
    __u32 format;
    size_t frame_length;
    void *map[CAP_BUFFERS];
    size_t length[CAP_BUFFERS];
    int count;
    int held;                   /* buffer index we hold, or -1 */
    unsigned dropped_frames;
};

/* Finds a USB video device; writes its path to dev. Returns 0 on success. */
static int cap_find(char *dev, size_t size)
{
    for (int n = 0; n < 16; n++) {
        char link[96], target[256];
        snprintf(link, sizeof link, "/sys/class/video4linux/video%d/device/driver", n);
        ssize_t len = readlink(link, target, sizeof target - 1);
        if (len <= 0) continue;
        target[len] = '\0';
        if (strstr(target, "uvcvideo") == NULL) continue;   /* not USB video: never open */
        snprintf(dev, size, "/dev/video%d", n);
        /* Newer kernels add a metadata node per camera; keep the first node
         * that can capture. */
        int fd = open(dev, O_RDWR | O_NONBLOCK);
        if (fd < 0) continue;
        struct v4l2_capability cap;
        memset(&cap, 0, sizeof cap);
        int ok = ioctl(fd, VIDIOC_QUERYCAP, &cap) == 0 &&
                 (cap.capabilities & V4L2_CAP_VIDEO_CAPTURE) &&
                 strcmp((char *)cap.driver, "uvcvideo") == 0;
        close(fd);
        if (ok) return 0;
    }
    return -1;
}

static void cap_close(struct capture *c)
{
    if (c->fd < 0) return;
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ioctl(c->fd, VIDIOC_STREAMOFF, &type);
    for (int i = 0; i < c->count; i++)
        if (c->map[i] && c->map[i] != MAP_FAILED) munmap(c->map[i], c->length[i]);
    close(c->fd);
    c->fd = -1;
}

/* Opens dev for capture near width x height and starts streaming.
 * Returns 0 on success; on failure writes a reason to err. */
static int cap_open(struct capture *c, const char *dev, int width, int height, int fps,
                    char *err, size_t errsize)
{
    const __u32 format = V4L2_PIX_FMT_YUYV;
    memset(c, 0, sizeof *c);
    c->held = -1;
    c->fd = open(dev, O_RDWR | O_NONBLOCK);
    if (c->fd < 0) { snprintf(err, errsize, "open %s: %s", dev, strerror(errno)); return -1; }

    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof fmt);
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width = width;
    fmt.fmt.pix.height = height;
    fmt.fmt.pix.pixelformat = format;
    fmt.fmt.pix.field = V4L2_FIELD_ANY;
    if (ioctl(c->fd, VIDIOC_S_FMT, &fmt) < 0) {
        snprintf(err, errsize, "set video format: %s", strerror(errno));
        cap_close(c);
        return -1;
    }
    if (fmt.fmt.pix.pixelformat != format) {
        snprintf(err, errsize, "YUYV format refused");
        cap_close(c);
        return -1;
    }
    c->format = format;
    c->width = fmt.fmt.pix.width;
    c->height = fmt.fmt.pix.height;

    struct v4l2_streamparm parm;   /* frame rate: a request, not a guarantee */
    memset(&parm, 0, sizeof parm);
    parm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    parm.parm.capture.timeperframe.numerator = 1;
    parm.parm.capture.timeperframe.denominator = fps;
    ioctl(c->fd, VIDIOC_S_PARM, &parm);

    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof req);
    req.count = CAP_BUFFERS;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;
    if (ioctl(c->fd, VIDIOC_REQBUFS, &req) < 0 || req.count < 1) {
        snprintf(err, errsize, "buffer request failed: %s", strerror(errno));
        cap_close(c);
        return -1;
    }
    c->count = req.count > CAP_BUFFERS ? CAP_BUFFERS : (int)req.count;
    for (int i = 0; i < c->count; i++) {
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof buf);
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        if (ioctl(c->fd, VIDIOC_QUERYBUF, &buf) < 0) {
            snprintf(err, errsize, "buffer query failed: %s", strerror(errno));
            cap_close(c);
            return -1;
        }
        c->length[i] = buf.length;
        c->map[i] = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, c->fd, buf.m.offset);
        if (c->map[i] == MAP_FAILED || ioctl(c->fd, VIDIOC_QBUF, &buf) < 0) {
            snprintf(err, errsize, "buffer setup failed: %s", strerror(errno));
            cap_close(c);
            return -1;
        }
    }
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (ioctl(c->fd, VIDIOC_STREAMON, &type) < 0) {
        snprintf(err, errsize, "stream start failed: %s", strerror(errno));
        cap_close(c);
        return -1;
    }
    return 0;
}

/* Waits up to timeout_ms for a frame. Returns its bytes (valid until the
 * next call), or NULL if none arrived. The previous frame's buffer is handed
 * back to the driver first. */
static const unsigned char *cap_frame(struct capture *c, int timeout_ms)
{
    c->frame_length = 0;
    if (c->held >= 0) {
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof buf);
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = c->held;
        ioctl(c->fd, VIDIOC_QBUF, &buf);
        c->held = -1;
    }
    struct pollfd p = { c->fd, POLLIN, 0 };
    if (poll(&p, 1, timeout_ms) <= 0) return NULL;
    struct v4l2_buffer buf;
    memset(&buf, 0, sizeof buf);
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    if (ioctl(c->fd, VIDIOC_DQBUF, &buf) < 0) return NULL;
    if (buf.index >= (unsigned)c->count) return NULL;
    c->held = buf.index;
    size_t frame_bytes = (size_t)c->width * c->height * 2;
    if ((buf.flags & V4L2_BUF_FLAG_ERROR) || !buf.bytesused ||
        buf.bytesused > c->length[buf.index] ||
        (c->format == V4L2_PIX_FMT_YUYV && buf.bytesused != frame_bytes)) {
        ++c->dropped_frames;   /* Return the buffer on the next call. Keep the last good image. */
        return NULL;
    }
    c->frame_length = buf.bytesused;
    return c->map[buf.index];
}

/* YUYV (BT.601, limited range) to RGB for one pixel; the GPU shader in wrxui
 * uses the same formula. */
static void cap_yuv_to_rgb(int y, int u, int v, unsigned char *rgb)
{
    float yf = 1.164f * (y - 16), uf = u - 128.0f, vf = v - 128.0f;
    float r = yf + 1.596f * vf, g = yf - 0.392f * uf - 0.813f * vf, b = yf + 2.017f * uf;
    rgb[0] = r < 0 ? 0 : r > 255 ? 255 : (unsigned char)r;
    rgb[1] = g < 0 ? 0 : g > 255 ? 255 : (unsigned char)g;
    rgb[2] = b < 0 ? 0 : b > 255 ? 255 : (unsigned char)b;
}

#endif
