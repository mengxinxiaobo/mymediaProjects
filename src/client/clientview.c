#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <endian.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#include "proto.h"

/* 网络与重组参数配置 */
#define LISTEN_PORT     8888
#define MAX_SLOTS       3
#define MAX_PAYLOAD     1400
#define MAX_PKT_SIZE    (sizeof(struct video_pkt_hdr) + MAX_PAYLOAD)
#define MAX_FRAME_SIZE  (256 * 1024)       /* 单帧最大缓存 256 KB */
#define SLOT_TIMEOUT_US 100000ULL          /* 残缺帧超时淘汰阈值：100 ms */
#define RCVBUF_SIZE     (2 * 1024 * 1024)  /* 内核 UDP 接收缓冲区：2 MB */
#define PROTO_MAGIC     0x55AA1234U

/* 256-bit 位图操作宏（4 个 uint64_t 覆盖 0~255 号分片，支持最大 ~350 KB 单帧） */
#define BIT_TEST(bm, idx) (((bm)[(idx) >> 6] >> ((idx) & 63)) & 1ULL)
#define BIT_SET(bm, idx)  ((bm)[(idx) >> 6] |= (1ULL << ((idx) & 63)))

/* 单个帧重组槽位（拼图工作台） */
struct reasm_slot {
    int active;                         /* 0: 空闲, 1: 正在重组 */
    uint32_t frame_id;                  /* 当前槽位处理的帧序号 */
    uint16_t total_frags;               /* 该帧总分片数 */
    uint16_t received_frags;            /* 已收到的不重复分片数 */
    uint32_t total_len;                 /* 已拼出的图像有效总字节数 */
    uint64_t create_us;                 /* 收到首片时的单调时钟微秒时间戳 */
    uint64_t bitmap[4];                 /* 分片到达状态位图（防重复包） */
    uint8_t frame_buf[MAX_FRAME_SIZE];  /* 连续图像重组缓冲区 */
};

static volatile sig_atomic_t g_running = 1;

static void sig_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* 获取单调递增时钟（微秒） */
static uint64_t now_monotonic_us(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) < 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

/* 创建并初始化调优后的 UDP 接收套接字 */
static int init_udp_socket(uint16_t port)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    /* 1. 开启端口复用，防止调试重启时 bind 报 Address already in use */
    int reuse = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        perror("setsockopt(SO_REUSEADDR)");
        close(fd);
        return -1;
    }

    /* 2. 扩大内核接收缓冲区至 2MB，防止写盘或日志 I/O 波动导致内核丢包 */
    int rcvbuf = RCVBUF_SIZE;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf)) < 0) {
        perror("setsockopt(SO_RCVBUF)");
        close(fd);
        return -1;
    }

    /* 3. 绑定本地监听端口 */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        return -1;
    }

    return fd;
}

/* 将完整 JPEG 帧写入本地文件（用于画质验收） */
static void save_jpeg_file(const char *path, const uint8_t *data, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        perror("fopen");
        return;
    }
    if (fwrite(data, 1, len, fp) != len) {
        perror("fwrite");
    }
    fclose(fp);
}

int main(int argc, char *argv[])
{
    int stream_mode = 0;
    if (argc > 1 && strcmp(argv[1], "--stream") == 0) {
        stream_mode = 1;
    }

    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    static struct reasm_slot slots[MAX_SLOTS];
    uint8_t pkt_buf[MAX_PKT_SIZE + 64];

    int sock_fd = init_udp_socket(LISTEN_PORT);
    if (sock_fd < 0) {
        fprintf(stderr, "[ERROR] Failed to initialize receiver on port %d\n", LISTEN_PORT);
        return EXIT_FAILURE;
    }

    fprintf(stderr, "[INFO] client_viewer started on UDP :%d (mode=%s)\n",
            LISTEN_PORT, stream_mode ? "stdout-stream" : "file-verify");

    uint64_t completed_frames = 0;
    uint64_t dropped_frames = 0;
    double latency_sum_ms = 0.0;
    double latency_max_ms = 0.0;

    while (g_running) {
        ssize_t n = recvfrom(sock_fd, pkt_buf, sizeof(pkt_buf), 0, NULL, NULL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("recvfrom");
            break;
        }

        /* 第二步：包长校验、字节序还原与协议头安检 */
        if ((size_t)n < sizeof(struct video_pkt_hdr)) {
            continue;
        }

        struct video_pkt_hdr hdr;
        memcpy(&hdr, pkt_buf, sizeof(hdr));

        uint32_t magic        = ntohl(hdr.magic);
        uint32_t frame_id     = ntohl(hdr.frame_id);
        uint16_t frag_idx     = ntohs(hdr.frag_idx);
        uint16_t total_frags  = ntohs(hdr.total_frags);
        uint32_t payload_len  = ntohl(hdr.payload_len);
        /* 若发送端直接写入主机字节序，请将此处改为 hdr.timestamp_us */
        uint64_t timestamp_us = be64toh(hdr.timestamp_us);

        if (magic != PROTO_MAGIC ||
            total_frags == 0 || total_frags > 256 ||
            frag_idx >= total_frags ||
            payload_len == 0 || payload_len > MAX_PAYLOAD ||
            (size_t)n != sizeof(hdr) + payload_len) {
            continue;
        }

        uint64_t now_us = now_monotonic_us();

        /* 第三步：双维度淘汰过期残缺帧（帧距领先超 2 帧 或 停留超 100ms） */
        for (int i = 0; i < MAX_SLOTS; i++) {
            if (!slots[i].active) {
                continue;
            }
            int32_t frame_diff = (int32_t)(frame_id - slots[i].frame_id);
            uint64_t age_us = (now_us >= slots[i].create_us) ? (now_us - slots[i].create_us) : 0;

            if (frame_diff > 2 || age_us > SLOT_TIMEOUT_US) {
                fprintf(stderr, "[WARN] Drop incomplete frame %u (%u/%u frags, age=%.1f ms)\n",
                        slots[i].frame_id, slots[i].received_frags,
                        slots[i].total_frags, age_us / 1000.0);
                slots[i].active = 0;
                dropped_frames++;
            }
        }

        /* 第四步：查找所属帧槽位，或分配空闲槽位建档 */
        struct reasm_slot *target = NULL;
        int free_idx = -1;

        for (int i = 0; i < MAX_SLOTS; i++) {
            if (slots[i].active && slots[i].frame_id == frame_id) {
                target = &slots[i];
                break;
            }
            if (!slots[i].active && free_idx < 0) {
                free_idx = i;
            }
        }

        if (!target) {
            if (free_idx < 0) {
                /* 3 个槽位全满且均未超时，丢弃当前包 */
                continue;
            }
            target = &slots[free_idx];
            target->active = 1;
            target->frame_id = frame_id;
            target->total_frags = total_frags;
            target->received_frags = 0;
            target->total_len = 0;
            target->create_us = now_us;
            memset(target->bitmap, 0, sizeof(target->bitmap));
        }

        /* 防止同一帧号出现矛盾的总分片数 */
        if (target->total_frags != total_frags) {
            continue;
        }

        /* 第五步：位图去重与偏移量直接落位 */
        if (BIT_TEST(target->bitmap, frag_idx)) {
            continue; /* 重复分片，直接忽略 */
        }

        size_t offset = (size_t)frag_idx * MAX_PAYLOAD;
        if (offset + payload_len > MAX_FRAME_SIZE) {
            fprintf(stderr, "[ERROR] Frame %u exceeds MAX_FRAME_SIZE, dropping\n", frame_id);
            target->active = 0;
            dropped_frames++;
            continue;
        }

        memcpy(target->frame_buf + offset, pkt_buf + sizeof(hdr), payload_len);
        BIT_SET(target->bitmap, frag_idx);
        target->received_frags++;
        target->total_len += payload_len;

        /* 第六步：整帧集齐验收、延迟遥测与双模式输出 */
        if (target->received_frags == target->total_frags) {
            double latency_ms = (now_us >= timestamp_us)
                                ? (double)(now_us - timestamp_us) / 1000.0
                                : 0.0;

            completed_frames++;
            latency_sum_ms += latency_ms;
            if (latency_ms > latency_max_ms) {
                latency_max_ms = latency_ms;
            }

            if (stream_mode) {
                /* 流模式：直接输出原始 MJPEG 帧供管道对接 ffplay */
                fwrite(target->frame_buf, 1, target->total_len, stdout);
                fflush(stdout);
            } else {
                /* 验收模式：每 30 帧保存一次 JPEG 供看图软件检查 */
                if (completed_frames % 30 == 1) {
                    save_jpeg_file("capture_verify.jpg", target->frame_buf, target->total_len);
                }
            }

            if (completed_frames % 30 == 0) {
                fprintf(stderr, "[STAT] Frames: %lu | Dropped: %lu | Last: %u B | "
                                "Latency: %.2f ms (avg %.2f ms, max %.2f ms)\n",
                        completed_frames, dropped_frames, target->total_len,
                        latency_ms, latency_sum_ms / (double)completed_frames, latency_max_ms);
            }

            target->active = 0;
        }
    }

    fprintf(stderr, "[INFO] Shutting down. Total completed: %lu, dropped: %lu\n",
            completed_frames, dropped_frames);
    close(sock_fd);
    return EXIT_SUCCESS;
}