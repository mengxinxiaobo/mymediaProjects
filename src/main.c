#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include "V4L2_cap.h"
#include "udp_sender.h"
#define VIDEO_DEV "/dev/video0"

static volatile sig_atomic_t g_running = 1;

static void sig_handler(int sig) {
    (void)sig;
    g_running = 0; // 收到 Ctrl+C 后通知主循环结束
}

int main(void) {
    signal(SIGINT, sig_handler);

    struct v4l2_device device;
    struct v4l2_frame frame;

    if (v4l2_init(&device, VIDEO_DEV, 640, 480) < 0) {
        return -1;
    }
    struct udp_sender sender;
    if (udp_sender_init(&sender, "127.0.0.1", 8888) < 0) {
        fprintf(stderr, "Failed to init udp_sender\n");
        v4l2_close(&device);
        return -1;
    }
    // 1. 预热：丢弃前 5 帧，等待传感器自动曝光(AE)和白平衡(AWB)稳定
    for (int i = 0; i < 5; i++) {
        if (v4l2_get_frame(&device, &frame) == 0) {
            v4l2_put_frame(&device, &frame);
        }
    }
    printf("Camera warmup done. Start capturing (Press Ctrl+C to stop)...\n");

    // 2. 连续采集主循环
    unsigned long frame_cnt = 0;
    while (g_running) {
        if (v4l2_get_frame(&device, &frame) < 0) {
            if (!g_running) {
                break; // 正常按下 Ctrl+C 退出
            }
            fprintf(stderr, "Capture error, exiting...\n");
            break;
        }

        frame_cnt++;
        // 每 30 帧打印一次状态（约每秒 1 次），验证连续采集是否流畅
        if (frame_cnt % 30 == 0) {
            // fopen("warm_30.jpg", "wb");
            printf("Captured frame #%lu, size = %zu bytes\n", frame_cnt, frame.size);
        }

        // 未来在这里插入 UDP 分片发送函数 udp_send_frame(...)
        if (udp_send_frame(&sender, frame.data, frame.size) < 0) {
            fprintf(stderr, "Failed to send frame\n");
        }


        // 用完立刻把缓冲区归还给内核队列！
        if (v4l2_put_frame(&device, &frame) < 0) {
            break;
        }
    }

    printf("\nStopping camera and releasing resources...\n");
    udp_sender_close(&sender);
    v4l2_close(&device);
    return 0;
}