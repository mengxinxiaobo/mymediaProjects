#ifndef PROTO__H_
#define PROTO__H_
#include <stdint.h>
/* * 自定义 UDP 视频分片协议头（固定 24 字节：4+4+2+2+4+8）
 * 注意：所有多字节字段在写入网络前必须转为网络大端序，接收后转回主机字节序
 */
#define PROTO_MAGIC       0x55AA1234U
#define MAX_FRAG_PAYLOAD  1400U
#define MAX_UDP_PKT_SIZE  (sizeof(struct video_pkt_hdr) + MAX_FRAG_PAYLOAD)
struct video_pkt_hdr {
    uint32_t magic;         // [4B] 协议魔数（如 0x55AA1234），用于过滤端口上的无关杂包（htonl）
    uint32_t frame_id;      // [4B] 递增帧序号（0, 1, 2...），用于区分不同帧的分片防花屏（htonl）
    uint16_t frag_idx;      // [2B] 当前分片在帧内的索引（0 ~ total_frags-1），用于按偏移重组（htons）
    uint16_t total_frags;   // [2B] 当前帧切分出的总分片数，用于判断何时收齐整帧（htons）
    uint32_t payload_len;   // [4B] 本包实际携带的图像字节数（普通包 1400，尾包 <= 1400）（htonl）
    uint64_t timestamp_us;  // [8B] 帧采集单调时钟时间戳（微秒），用于计算延迟与帧同步（htobe64）
} __attribute__((packed));

#endif