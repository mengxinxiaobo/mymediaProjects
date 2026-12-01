#ifndef UDP_SENDER__H_
#define UDP_SENDER__H_
#include <netinet/in.h>
#include <stdint.h>
#include <stddef.h>
struct udp_sender{
    int sockfd;
    struct sockaddr_in dest_addr;
    uint32_t frame_id;
};

int udp_sender_init(struct udp_sender * udp_sender,const char *ip,uint16_t port);
int udp_send_frame(struct udp_sender *udp_sender,const void *data,size_t len);
void udp_sender_close(struct udp_sender *);
#endif