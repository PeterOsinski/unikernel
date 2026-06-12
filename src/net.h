#pragma once
#include "types.h"

#define ETHERTYPE_IP  0x0800
#define ETHERTYPE_ARP 0x0806
#define IPPROTO_TCP   6

#define TCP_FLAG_FIN 0x01
#define TCP_FLAG_SYN 0x02
#define TCP_FLAG_RST 0x04
#define TCP_FLAG_PSH 0x08
#define TCP_FLAG_ACK 0x10

#define TCP_STATE_CLOSED     0
#define TCP_STATE_LISTEN     1
#define TCP_STATE_SYN_RCVD   2
#define TCP_STATE_ESTABLISHED 3
#define TCP_STATE_FIN_WAIT_1 4

struct eth_hdr {
    u8  dst[6];
    u8  src[6];
    u16 ethertype;
} __attribute__((packed));

struct arp_pkt {
    u16 htype;
    u16 ptype;
    u8  hlen;
    u8  plen;
    u16 oper;
    u8  sha[6];
    u32 spa;
    u8  tha[6];
    u32 tpa;
} __attribute__((packed));

struct ip_hdr {
    u8  ver_ihl;
    u8  dscp_ecn;
    u16 total_len;
    u16 id;
    u16 flags_offset;
    u8  ttl;
    u8  protocol;
    u16 checksum;
    u32 src_ip;
    u32 dst_ip;
} __attribute__((packed));

struct tcp_hdr {
    u16 src_port;
    u16 dst_port;
    u32 seq_num;
    u32 ack_num;
    u8  data_off;
    u8  flags;
    u16 window;
    u16 checksum;
    u16 urgent;
} __attribute__((packed));

struct net_state {
    u8  mac[6];
    u32 ip;
    int tcp_state;
    u32 tcp_my_seq;
    u32 tcp_peer_seq;
    u16 tcp_peer_port;
    u32 tcp_peer_ip;
    u8  http_req_data[2048];
    u32 http_req_len;
};

extern struct net_state net;

void net_init(struct net_state *ns, const u8 *mac, u32 ip);
u32  net_process(struct net_state *ns, const u8 *buf, u32 len,
                 u8 *tx_buf, u32 *tx_len);
u16  ip_checksum(const void *data, u32 len);
