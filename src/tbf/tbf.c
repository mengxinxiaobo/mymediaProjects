#define _POSIX_C_SOURCE 200809L
#include "tbf.h"

int tbf_init(struct tbf *tbf, uint64_t rate_bps, uint64_t burst_bytes){

    if(tbf == NULL || rate_bps == 0 || burst_bytes == 0){
        return -1;
    }
    tbf->rate_bps = rate_bps;
    tbf->burst_bytes = burst_bytes;
    tbf->tokens = 0.0;
    clock_gettime(CLOCK_MONOTONIC, &tbf->last_ts);
    return 0;
}
//记录消耗的
int tbf_consume(struct tbf *tbf,size_t bytes){
    if(tbf == NULL || bytes > tbf->burst_bytes){
        return -1;
    }
    else if(bytes == 0){
        return 0;
    }
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    double elapsed = (double)(now.tv_sec - tbf->last_ts.tv_sec) + (double)(now.tv_nsec - tbf->last_ts.tv_nsec) / 1e9;
    if(elapsed > 0.0){
        tbf->tokens += elapsed * (double)tbf->rate_bps;
        if(tbf->tokens > tbf->burst_bytes) tbf->tokens = tbf->burst_bytes;
        tbf->last_ts = now;
    }
    if (tbf->tokens >= (double)bytes){
        tbf->tokens -= (double)bytes; return 0;
    }else{
        double deficit = (double)bytes - tbf->tokens;
        double wait_sec = deficit / (double)tbf->rate_bps;
        struct timespec req;
        req.tv_sec = (time_t)wait_sec;
        req.tv_nsec = (long)((wait_sec - (double)req.tv_sec) * 1e9);
        if (req.tv_nsec >= 1000000000L) {
            req.tv_sec += 1;
            req.tv_nsec -= 1000000000L;
        }
        clock_nanosleep(CLOCK_MONOTONIC, 0, &req, NULL);
        tbf->tokens = 0.0; 
        clock_gettime(CLOCK_MONOTONIC, &tbf->last_ts); 
        return 0;
    }
}