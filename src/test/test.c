#include<stdio.h>
#include<string.h>
#include<unistd.h>
#include<linux/videodev2.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include<sys/mman.h>

#define VIDEO "/dev/video0"


// 用这个结构体数组保存 mmap 映射出来的用户态首地址和大小
struct buffer_map {
    void   *start;
    size_t  length;
};
static struct buffer_map user_bufs[4];

static int requestbuf(int fd) {
    // 向内核申请空间，向内核申请四个地方，进行映射
    struct v4l2_requestbuffers req;
    // 将这四个地方置0
    memset(&req, 0, sizeof(req));
    req.count  = 4;
    req.type   = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;

    // cpu从用户转为内核，把req申请表给fd的驱动程序，VIDIOC_REQBUFS请求缓存空间
    if (ioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
        perror("VIDIOC_REQBUFS");
        return -1;
    }

    for (unsigned int i = 0; i < req.count; i++) {
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof(buf));
        buf.type   = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index  = i;

        // 动作 A：向内核查询第 i 块缓冲区的大小和物理偏移量
        if (ioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
            perror("VIDIOC_QUERYBUF");
            return -1;
        }

        // 动作 B：把这块内核内存映射到用户空间，并将返回的指针和长度存进 user_bufs[i]
        user_bufs[i].length = buf.length;
        user_bufs[i].start  = mmap(NULL,
                                   buf.length,
                                   PROT_READ | PROT_WRITE,
                                   MAP_SHARED,
                                   fd,
                                   buf.m.offset);

        if (user_bufs[i].start == MAP_FAILED) {
            perror("mmap");
            return -1;
        }

        // 动作 C：把这块映射好的空缓冲区推进驱动的“待填充队列”
        if (ioctl(fd, VIDIOC_QBUF, &buf) < 0) {
            perror("VIDIOC_QBUF");
            return -1;
        }
    }

    return 0;
}

int main(){
    int fd = open(VIDEO,O_RDWR);
    if(fd < 0){
        perror("open()");
        exit(1);
    }
    // 设置采集格式的结构体
    struct v4l2_format v4l2_st;
    memset(&v4l2_st,0,sizeof(v4l2_st));
    v4l2_st.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    v4l2_st.fmt.pix.width = 640;
    v4l2_st.fmt.pix.height = 480;
    v4l2_st.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;
    if((ioctl(fd,VIDIOC_S_FMT,&v4l2_st)) < 0){
        perror("ioctl()");
        exit(1);
    }
    printf("width:%d,heigh:%d,pixeformat:%d\n",v4l2_st.fmt.pix.width,v4l2_st.fmt.pix.height,v4l2_st.fmt.pix.pixelformat);
    requestbuf(fd);
    // 开始填写数据，V4L2_BUF_TYPE_VIDEO_CAPTURE单平面视频采集这条流
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ioctl(fd, VIDIOC_STREAMON, &type);

    // 描述"某一块 buffer"的状态，用于QUERYBUF/QBUF/DQBUF
    struct v4l2_buffer buf;
    memset(&buf,0,sizeof(buf));
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    if((ioctl(fd,VIDIOC_DQBUF,&buf)) < 0){
        perror("ioctl()");
        exit(1);
    }
    // 读取图片
    FILE *pic_fd = fopen("test.jpg","wb");
    if(pic_fd == NULL){
        perror("fopen()");
        exit(1);

    }
    fwrite(user_bufs[buf.index].start,1,buf.bytesused,pic_fd);
    fclose(pic_fd);
    ioctl(fd, VIDIOC_QBUF, &buf);
    ioctl(fd, VIDIOC_STREAMOFF, &type);
    for (int i = 0; i < 4; i++){
        munmap(user_bufs[i].start, user_bufs[i].length);
    }
    
    close(fd);
    exit(0);
}