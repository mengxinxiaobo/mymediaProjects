#ifndef TBF__H_
#define TBF__H_
#include <stdint.h>
#include <stddef.h>
#include <time.h>
/* 4 Mbps = 500,000 Bytes/s，默认桶容量 32 KB */
#define TBF_DEFAULT_RATE_BPS    (500000ULL)
#define TBF_DEFAULT_BURST_BYTES (32768ULL)
struct tbf{
    uint64_t rate_bps; // 令牌生成速率
    uint64_t burst_bytes; //桶的最大容量
    double tokens; //当前可用容量
    struct timespec last_ts; // 时间戳
};

//初始化
int tbf_init(struct tbf *tbf, uint64_t rate_bps, uint64_t burst_bytes);
//记录消耗的
int tbf_consume(struct tbf *tbf,size_t bytes);
#endif