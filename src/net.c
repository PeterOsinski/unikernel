#include "net.h"
#include "http.h"
#include "printf.h"

struct net_state net;

static inline u16 ntohs(u16 x) { return __builtin_bswap16(x); }
static inline u32 ntohl(u32 x) { return __builtin_bswap32(x); }
#define htons(x) ntohs(x)
#define htonl(x) ntohl(x)

#define IP(a,b,c,d) ((u32)((a) | ((b)<<8) | ((c)<<16) | ((d)<<24)))

u16 ip_checksum(const void *data, u32 len)
{
    u32 sum = 0;
    const u16 *ptr = (const u16 *)data;
    while (len > 1) {
        sum += *ptr++;
        len -= 2;
    }
    if (len) {
        sum += *(const u8 *)ptr;
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    return (u16)~sum;
}

static u16 calc_tcp_checksum(const struct ip_hdr *ip, const struct tcp_hdr *tcp,
                              u16 data_len)
{
    u16 tcp_total = htons(sizeof(struct tcp_hdr) + data_len);

    u32 sum = 0;
    sum += (ip->src_ip >> 16) + (ip->src_ip & 0xFFFF);
    sum += (ip->dst_ip >> 16) + (ip->dst_ip & 0xFFFF);
    sum += htons(IPPROTO_TCP);
    sum += tcp_total;

    const u16 *tcp_ptr = (const u16 *)tcp;
    u16 tcp_words = (sizeof(struct tcp_hdr) + data_len + 1) / 2;
    for (u16 i = 0; i < tcp_words; i++) {
        sum += tcp_ptr[i];
    }

    while (sum >> 16) {
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    return (u16)~sum;
}

void net_init(struct net_state *ns, const u8 *mac, u32 ip)
{
    for (int i = 0; i < 6; i++) ns->mac[i] = mac[i];
    ns->ip           = ip;
    ns->tcp_state    = TCP_STATE_LISTEN;
    ns->tcp_my_seq   = 1000;
    ns->tcp_peer_seq = 0;
    ns->tcp_peer_ip  = 0;
    ns->http_req_len = 0;
    printf("net: listening on %d.%d.%d.%d:80\n",
           (ip >> 24) & 0xFF, (ip >> 16) & 0xFF,
           (ip >> 8) & 0xFF, ip & 0xFF);
}

u32 net_process(struct net_state *ns, const u8 *buf, u32 len,
                u8 *tx_buf, u32 *tx_len)
{
    u8 *tx_eth = tx_buf + 10;

    if (len < sizeof(struct eth_hdr)) return 0;

    const struct eth_hdr *eth = (const struct eth_hdr *)buf;
    u16 etype = ntohs(eth->ethertype);

    u32 off = sizeof(struct eth_hdr);

    if (etype != ETHERTYPE_IP && etype != ETHERTYPE_ARP) {
        buf += 10;
        len -= 10;
        if (len < sizeof(struct eth_hdr)) return 0;
        eth = (const struct eth_hdr *)buf;
        etype = ntohs(eth->ethertype);
    }

    if (etype == ETHERTYPE_ARP) {
        if (len < off + sizeof(struct arp_pkt)) return 0;
        const struct arp_pkt *arp = (const struct arp_pkt *)(buf + off);

        u16 oper = ntohs(arp->oper);
        u32 tpa  = ntohl(arp->tpa);

        if (oper == 1 && tpa == ns->ip) {
            struct eth_hdr *re = (struct eth_hdr *)tx_eth;
            struct arp_pkt *ra = (struct arp_pkt *)(tx_eth + sizeof(struct eth_hdr));

            for (int i = 0; i < 6; i++) re->dst[i] = eth->src[i];
            for (int i = 0; i < 6; i++) re->src[i] = ns->mac[i];
            re->ethertype = htons(ETHERTYPE_ARP);

            ra->htype   = htons(1);
            ra->ptype   = htons(ETHERTYPE_IP);
            ra->hlen    = 6;
            ra->plen    = 4;
            ra->oper    = htons(2);
            for (int i = 0; i < 6; i++) ra->sha[i] = ns->mac[i];
            ra->spa     = htonl(ns->ip);
            for (int i = 0; i < 6; i++) ra->tha[i] = arp->sha[i];
            ra->tpa     = arp->spa;

            *tx_len = 10 + sizeof(struct eth_hdr) + sizeof(struct arp_pkt);
            return 1;
        }
        return 0;
    }

    if (etype != ETHERTYPE_IP) return 0;

    if (len < off + sizeof(struct ip_hdr)) return 0;
    const struct ip_hdr *ip = (const struct ip_hdr *)(buf + off);

    if (ip->protocol != IPPROTO_TCP) return 0;
    if (ntohl(ip->dst_ip) != ns->ip) return 0;

    u8 ip_hdr_len = (ip->ver_ihl & 0x0F) * 4;
    off += ip_hdr_len;

    if (len < off + sizeof(struct tcp_hdr)) return 0;
    const struct tcp_hdr *tcp = (const struct tcp_hdr *)(buf + off);

    u16 dst_port = ntohs(tcp->dst_port);
    if (dst_port != 80) return 0;

    u8 tcp_hdr_len = (tcp->data_off >> 4) * 4;
    u32 data_off = off + tcp_hdr_len;
    u16 data_len = 0;
    if (len > data_off) data_len = len - data_off;

    u32 seq  = ntohl(tcp->seq_num);
    u8  flags = tcp->flags;

    switch (ns->tcp_state) {
    case TCP_STATE_LISTEN:
        if (flags & TCP_FLAG_SYN) {
            ns->tcp_peer_seq  = seq;
            ns->tcp_peer_ip   = ntohl(ip->src_ip);
            ns->tcp_peer_port = ntohs(tcp->src_port);
            ns->tcp_my_seq    = 1000;
            ns->http_req_len  = 0;

            struct eth_hdr *eo = (struct eth_hdr *)tx_eth;
            struct ip_hdr  *io = (struct ip_hdr *)(tx_eth + sizeof(struct eth_hdr));
            struct tcp_hdr *to = (struct tcp_hdr *)(tx_eth + sizeof(struct eth_hdr) + sizeof(struct ip_hdr));

            for (int i = 0; i < 6; i++) eo->dst[i] = eth->src[i];
            for (int i = 0; i < 6; i++) eo->src[i] = ns->mac[i];
            eo->ethertype = htons(ETHERTYPE_IP);

            io->ver_ihl      = 0x45;
            io->dscp_ecn     = 0;
            io->total_len    = htons(sizeof(struct ip_hdr) + sizeof(struct tcp_hdr));
            io->id           = htons(42);
            io->flags_offset = 0;
            io->ttl          = 64;
            io->protocol     = IPPROTO_TCP;
            io->src_ip       = htonl(ns->ip);
            io->dst_ip       = ip->src_ip;
            io->checksum     = 0;
            io->checksum     = ip_checksum(io, sizeof(struct ip_hdr));

            to->src_port  = htons(80);
            to->dst_port  = htons(ns->tcp_peer_port);
            to->seq_num   = htonl(ns->tcp_my_seq);
            to->ack_num   = htonl(seq + 1);
            to->data_off  = 0x50;
            to->flags     = TCP_FLAG_SYN | TCP_FLAG_ACK;
            to->window    = htons(65535);
            to->checksum  = 0;
            to->urgent    = 0;
            to->checksum  = calc_tcp_checksum(io, to, 0);

            *tx_len = 10 + sizeof(struct eth_hdr) + sizeof(struct ip_hdr) + sizeof(struct tcp_hdr);
            ns->tcp_my_seq = 1001;
            ns->tcp_state  = TCP_STATE_SYN_RCVD;
            return 1;
        }
        break;

    case TCP_STATE_SYN_RCVD:
        if ((flags & TCP_FLAG_ACK) && ntohl(ip->src_ip) == ns->tcp_peer_ip) {
            if (data_len > 0) {
                const u8 *data = buf + data_off;
                u32 copy = data_len < 2048 ? data_len : 2047;
                for (u32 i = 0; i < copy; i++) ns->http_req_data[i] = data[i];
                ns->http_req_data[copy] = 0;
                ns->http_req_len = copy;
            }
            ns->tcp_peer_seq = seq + data_len;
            ns->tcp_state    = TCP_STATE_ESTABLISHED;

            if (ns->http_req_len > 0) {
                u8 resp_data[2048];
                u32 resp_len = 0;
                http_handle_request(ns->http_req_data, ns->http_req_len,
                                    resp_data, &resp_len);

                struct eth_hdr *eo = (struct eth_hdr *)tx_eth;
                struct ip_hdr  *io = (struct ip_hdr *)(tx_eth + sizeof(struct eth_hdr));
                struct tcp_hdr *to = (struct tcp_hdr *)(tx_eth + sizeof(struct eth_hdr) + sizeof(struct ip_hdr));
                u8 *td = (u8 *)(to + 1);

                for (u32 i = 0; i < resp_len; i++) td[i] = resp_data[i];

                for (int i = 0; i < 6; i++) eo->dst[i] = eth->src[i];
                for (int i = 0; i < 6; i++) eo->src[i] = ns->mac[i];
                eo->ethertype = htons(ETHERTYPE_IP);

                io->ver_ihl      = 0x45;
                io->dscp_ecn     = 0;
                io->total_len    = htons(sizeof(struct ip_hdr) + sizeof(struct tcp_hdr) + resp_len);
                io->id           = htons(43);
                io->flags_offset = 0;
                io->ttl          = 64;
                io->protocol     = IPPROTO_TCP;
                io->src_ip       = htonl(ns->ip);
                io->dst_ip       = htonl(ns->tcp_peer_ip);
                io->checksum     = 0;
                io->checksum     = ip_checksum(io, sizeof(struct ip_hdr));

                to->src_port  = htons(80);
                to->dst_port  = htons(ns->tcp_peer_port);
                to->seq_num   = htonl(ns->tcp_my_seq);
                to->ack_num   = htonl(ns->tcp_peer_seq);
                to->data_off  = 0x50;
                to->flags     = TCP_FLAG_ACK | TCP_FLAG_PSH | TCP_FLAG_FIN;
                to->window    = htons(65535);
                to->checksum  = 0;
                to->urgent    = 0;
                to->checksum  = calc_tcp_checksum(io, to, resp_len);

                *tx_len = 10 + sizeof(struct eth_hdr) + sizeof(struct ip_hdr)
                        + sizeof(struct tcp_hdr) + resp_len;
                ns->tcp_my_seq += (1 + resp_len);
                ns->tcp_state = TCP_STATE_FIN_WAIT_1;
                return 1;
            }
            return 0;
        }
        break;

    case TCP_STATE_ESTABLISHED:
        if ((flags & TCP_FLAG_ACK) && ntohl(ip->src_ip) == ns->tcp_peer_ip) {
            if (data_len > 0) {
                const u8 *data = buf + data_off;
                u32 copy = data_len < 2048 ? data_len : 2047;
                for (u32 i = 0; i < copy; i++) ns->http_req_data[i] = data[i];
                ns->http_req_data[copy] = 0;
                ns->http_req_len = copy;
            }
            ns->tcp_peer_seq = seq + data_len;

            if (ns->http_req_len > 0) {
                u8 resp_data[2048];
                u32 resp_len = 0;
                http_handle_request(ns->http_req_data, ns->http_req_len,
                                    resp_data, &resp_len);

                struct eth_hdr *eo = (struct eth_hdr *)tx_eth;
                struct ip_hdr  *io = (struct ip_hdr *)(tx_eth + sizeof(struct eth_hdr));
                struct tcp_hdr *to = (struct tcp_hdr *)(tx_eth + sizeof(struct eth_hdr) + sizeof(struct ip_hdr));
                u8 *td = (u8 *)(to + 1);

                for (u32 i = 0; i < resp_len; i++) td[i] = resp_data[i];

                for (int i = 0; i < 6; i++) eo->dst[i] = eth->src[i];
                for (int i = 0; i < 6; i++) eo->src[i] = ns->mac[i];
                eo->ethertype = htons(ETHERTYPE_IP);

                io->ver_ihl      = 0x45;
                io->dscp_ecn     = 0;
                io->total_len    = htons(sizeof(struct ip_hdr) + sizeof(struct tcp_hdr) + resp_len);
                io->id           = htons(43);
                io->flags_offset = 0;
                io->ttl          = 64;
                io->protocol     = IPPROTO_TCP;
                io->src_ip       = htonl(ns->ip);
                io->dst_ip       = htonl(ns->tcp_peer_ip);
                io->checksum     = 0;
                io->checksum     = ip_checksum(io, sizeof(struct ip_hdr));

                to->src_port  = htons(80);
                to->dst_port  = htons(ns->tcp_peer_port);
                to->seq_num   = htonl(ns->tcp_my_seq);
                to->ack_num   = htonl(ns->tcp_peer_seq);
                to->data_off  = 0x50;
                to->flags     = TCP_FLAG_ACK | TCP_FLAG_PSH | TCP_FLAG_FIN;
                to->window    = htons(65535);
                to->checksum  = 0;
                to->urgent    = 0;
                to->checksum  = calc_tcp_checksum(io, to, resp_len);

                *tx_len = 10 + sizeof(struct eth_hdr) + sizeof(struct ip_hdr)
                        + sizeof(struct tcp_hdr) + resp_len;
                ns->tcp_my_seq += (1 + resp_len);
                ns->tcp_state = TCP_STATE_FIN_WAIT_1;
                return 1;
            }
            return 0;
        }
        break;

    case TCP_STATE_FIN_WAIT_1:
        if ((flags & TCP_FLAG_ACK) && ntohl(ip->src_ip) == ns->tcp_peer_ip) {
            ns->tcp_state    = TCP_STATE_CLOSED;
            ns->http_req_len = 0;
            return 0;
        }
        break;
    }

    if (flags & TCP_FLAG_RST) {
        ns->tcp_state = TCP_STATE_LISTEN;
        return 0;
    }

    return 0;
}
