#ifndef V4L2_CAP__H_
#define V4L2_CAP__H_

#include <stddef.h> 
#include <stdint.h>  

#define V4L2_BUF_COUNT 4

struct v4l2_device {
    int fd;
    struct buffer_map { void *start; size_t length; } bufs[V4L2_BUF_COUNT];
    unsigned int buf_count;
};

struct v4l2_frame {
    void *data;
    size_t size;
    uint32_t index;
};

int v4l2_init(struct v4l2_device *dev, const char *dev_path, int width, int height);

int v4l2_get_frame(struct v4l2_device *dev, struct v4l2_frame *frame);

int v4l2_put_frame(struct v4l2_device *dev, const struct v4l2_frame *frame);

void v4l2_close(struct v4l2_device *dev);

#endif