#include<stdio.h>
#include<string.h>
#include<unistd.h>
#include<linux/videodev2.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#define VIDEO "/dev/video0"


int main(){
    int fd = open(VIDEO,O_RDWR);
    if(fd < 0){
        perror("open()");
        exit(0);
    }
    struct v4l2_format v4l2_st;
    struct v4l2_capability v4l2_st_cap;
    memset(&v4l2_st_cap,0,sizeof(v4l2_st_cap));
    if(ioctl(fd,VIDIOC_QUERYCAP,&v4l2_st_cap) < 0){
        perror("ioctl()");
        exit(1);
    }
    printf("%s\n", v4l2_st_cap.card);
    close(fd);
    exit(0);
}