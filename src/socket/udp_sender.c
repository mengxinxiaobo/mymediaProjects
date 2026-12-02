#include <sys/socket.h>
#include <arpa/inet.h>
#include <endian.h>
#include <time.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include "udp_sender.h"
#include "proto.h"

// #define MAX_FRAG_PAYLOAD 1400
// #define MAX_UDP_PKT_SIZE 1424
int udp_sender_init(struct udp_sender *udp_sender,const char *ip,uint16_t port){
    memset(udp_sender, 0, sizeof(*udp_sender));
    udp_sender->sockfd = socket(AF_INET,SOCK_DGRAM,0);
    if(udp_sender->sockfd  < 0){
        perror("socket()");
        return -1;
    }
    udp_sender->dest_addr.sin_family = AF_INET;
    udp_sender->dest_addr.sin_port = htons(port);
    
    if(inet_pton(AF_INET, ip,&udp_sender->dest_addr.sin_addr ) != 1){
        fprintf(stderr, "inet_pton(): 无效的ip地址 %s\n", ip);
        close(udp_sender->sockfd);
        return -1;
    }
    // tbf_init(&udp_sender->tbf_udp_sender, TBF_DEFAULT_RATE_BPS, TBF_DEFAULT_BURST_BYTES);


    // 在 tbf.h 或 udp_sender_init 中将桶上限改为 2048 字节（约 1 个数据包大小）
    tbf_init(&udp_sender->tbf_udp_sender, 500000, 2048);
    return 0;
}

int udp_send_frame(struct udp_sender *udp_sender, const void *data, size_t len) {
    if (!udp_sender || !data || len == 0) {
        return -1;
    }

    // 1. 获取整帧统一的微秒级单调时间戳（防止分片间时间不一致）
    struct timespec tim;
    if (clock_gettime(CLOCK_MONOTONIC, &tim) < 0) {
        perror("clock_gettime()");
        return -1;
    }
    uint64_t now_us = (uint64_t)tim.tv_sec * 1000000ULL + (uint64_t)tim.tv_nsec / 1000ULL;

    // 2. 本机字节序下计算总分片数（整数向上取整）
    uint16_t total_frags = (len + MAX_FRAG_PAYLOAD - 1) / MAX_FRAG_PAYLOAD;

    // 3. 在栈上开辟连续的发送缓冲区（24B 包头 + 最大 1400B 图像切片）
    uint8_t pkt_buf[MAX_UDP_PKT_SIZE];
    struct video_pkt_hdr *hdr = (struct video_pkt_hdr *)pkt_buf;
    uint8_t *payload_ptr = pkt_buf + sizeof(struct video_pkt_hdr);

    for (uint16_t frag_idx = 0; frag_idx < total_frags; frag_idx++) {
        size_t offset = (size_t)frag_idx * MAX_FRAG_PAYLOAD;
        size_t remain = len - offset;
        size_t chunk_len = (remain > MAX_FRAG_PAYLOAD) ? MAX_FRAG_PAYLOAD : remain;

        // 填充协议头并统一转换为网络大端字节序
        hdr->magic        = htonl(PROTO_MAGIC);
        hdr->frame_id     = htonl(udp_sender->frame_id);
        hdr->frag_idx     = htons(frag_idx);
        hdr->total_frags  = htons(total_frags);
        hdr->payload_len  = htonl((uint32_t)chunk_len);
        hdr->timestamp_us = htobe64(now_us);

        // 把对应偏移的图像切片紧挨着协议头拷贝进缓冲区
        memcpy(payload_ptr, (const uint8_t *)data + offset, chunk_len);

        // 发送实际有效长度（24B 包头 + 本片图像字节数）
        size_t pkt_len = sizeof(struct video_pkt_hdr) + chunk_len;
        tbf_consume(&udp_sender->tbf_udp_sender, pkt_len);
        ssize_t sent = sendto(udp_sender->sockfd, pkt_buf, pkt_len, 0,
                              (struct sockaddr *)&udp_sender->dest_addr,
                              sizeof(udp_sender->dest_addr));
        if (sent < 0) {
            perror("sendto()");
            return -1;
        }
    }

    // 4. 整帧所有分片发送完毕后，帧序号递增
    udp_sender->frame_id++;
    return 0;
}

void udp_sender_close(struct udp_sender *udp_sender) {
    if (udp_sender && udp_sender->sockfd >= 0) {
        close(udp_sender->sockfd);
        udp_sender->sockfd = -1;
    }
}