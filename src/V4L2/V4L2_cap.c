#include<stdio.h>
#include<string.h>
#include<unistd.h>
#include<linux/videodev2.h>
#include <sys/types.h>
#include <errno.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include<sys/mman.h>
#include "V4L2_cap.h"

int v4l2_init(struct v4l2_device *dev, const char *dev_path, int width, int height){

    memset(dev, 0, sizeof(*dev));
    dev->fd = -1;
    
    dev->fd = open(dev_path,O_RDWR | O_NONBLOCK);
    if(dev->fd < 0){
        perror("open()");
        return -1;
    }
    
    // 设置采集格式的结构体
    struct v4l2_format v4l2_st;
    memset(&v4l2_st,0,sizeof(v4l2_st));
    v4l2_st.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    v4l2_st.fmt.pix.width = width;
    v4l2_st.fmt.pix.height = height;
    v4l2_st.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;
    if((ioctl(dev->fd,VIDIOC_S_FMT,&v4l2_st)) < 0){
        perror("ioctl()");
        close(dev->fd);
        return -1;
    }
    // 向内核申请空间，向内核申请四个地方，进行映射
    struct v4l2_requestbuffers req;
    // 将这四个地方置0
    memset(&req, 0, sizeof(req));
    req.count  = V4L2_BUF_COUNT;
    req.type   = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;
    // cpu从用户转为内核，把req申请表给fd的驱动程序，VIDIOC_REQBUFS请求缓存空间
    if (ioctl(dev->fd, VIDIOC_REQBUFS, &req) < 0) {
        perror("VIDIOC_REQBUFS");
        close(dev->fd);
        return -1;
    }
    dev->buf_count = req.count;
    for (unsigned int i = 0; i < dev->buf_count; i++) {
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof(buf));
        buf.type   = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index  = i;

        // 向内核查询第 i 块缓冲区的大小和物理偏移量
        if (ioctl(dev->fd, VIDIOC_QUERYBUF, &buf) < 0) {
            perror("VIDIOC_QUERYBUF");
            close(dev->fd);
            return -1;
        }

        // 把这块内核内存映射到用户空间，并将返回的指针和长度存进 user_bufs[i]
        dev->bufs[i].length = buf.length;
        dev->bufs[i].start  = mmap(NULL,
                                   buf.length,
                                   PROT_READ | PROT_WRITE,
                                   MAP_SHARED,
                                   dev->fd,
                                   buf.m.offset);

        if (dev->bufs[i].start == MAP_FAILED) {
            perror("mmap");
            close(dev->fd);
            return -1;
        }

        // 把这块映射好的空缓冲区推进驱动的“待填充队列”
        if (ioctl(dev->fd, VIDIOC_QBUF, &buf) < 0) {
            perror("VIDIOC_QBUF");
            close(dev->fd);
            return -1;
        }
    }

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if(ioctl(dev->fd, VIDIOC_STREAMON, &type) < 0){
        perror("VIDIOC_STREAMON");
        close(dev->fd);
        return -1;
    }

    return 0;
}

int v4l2_get_frame(struct v4l2_device *dev, struct v4l2_frame *frame){
    struct pollfd pfd;
    pfd.fd = dev->fd;
    pfd.events = POLLIN; // 监听“有视频帧可读”事件

    // 最多等待 2000 毫秒（2 秒）
    int ret = poll(&pfd, 1, 2000);
    if (ret < 0) {
        if (errno == EINTR) {
            return -1; // 被 Ctrl+C 信号打断，交给上层正常退出
        }
        perror("poll()");
        return -1;
    }
    if (ret == 0) {
        fprintf(stderr, "v4l2_get_frame: poll timeout (camera disconnected?)\n");
        return -1;
    }
    struct v4l2_buffer buf;
    memset(&buf,0,sizeof(buf));
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    if((ioctl(dev->fd,VIDIOC_DQBUF,&buf)) < 0){
        perror("ioctl()");
        return -1;
    }
    frame->data = dev->bufs[buf.index].start;
    frame->index = buf.index;
    frame->size = buf.bytesused;
    return 0;
}

int v4l2_put_frame(struct v4l2_device *dev, const struct v4l2_frame *frame){
    struct v4l2_buffer buf;
    memset(&buf, 0, sizeof(buf));
    buf.type   = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    buf.index  = frame->index; // 告诉内核归还的是哪一块缓冲区

    if (ioctl(dev->fd, VIDIOC_QBUF, &buf) < 0) {
            perror("VIDIOC_QBUF");
            return -1;
        }
    return 0;
}

void v4l2_close(struct v4l2_device *dev){
    if (dev->fd < 0) {
        return;
    }
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ioctl(dev->fd, VIDIOC_STREAMOFF, &type);
    for (unsigned int i = 0; i < dev->buf_count; i++) {
            if (dev->bufs[i].start != NULL && dev->bufs[i].start != MAP_FAILED) {
                munmap(dev->bufs[i].start, dev->bufs[i].length);
            }
        }
    close(dev->fd);
    dev->fd = -1;

}