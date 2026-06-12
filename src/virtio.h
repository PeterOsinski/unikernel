#pragma once
#include "types.h"

#define VIRTIO_MMIO_MAGIC        0x000
#define VIRTIO_MMIO_VERSION      0x004
#define VIRTIO_MMIO_DEVICE_ID    0x008
#define VIRTIO_MMIO_VENDOR_ID    0x00C
#define VIRTIO_MMIO_DEV_FEAT     0x010
#define VIRTIO_MMIO_DEV_FEAT_SEL 0x014
#define VIRTIO_MMIO_DRV_FEAT     0x020
#define VIRTIO_MMIO_DRV_FEAT_SEL 0x024
#define VIRTIO_MMIO_QUEUE_SEL    0x030
#define VIRTIO_MMIO_QUEUE_NUM_MAX 0x034
#define VIRTIO_MMIO_QUEUE_NUM    0x038
#define VIRTIO_MMIO_QUEUE_READY  0x044
#define VIRTIO_MMIO_QUEUE_NOTIFY 0x050
#define VIRTIO_MMIO_INT_STATUS   0x060
#define VIRTIO_MMIO_INT_ACK      0x064
#define VIRTIO_MMIO_STATUS       0x070
#define VIRTIO_MMIO_DESC_LOW     0x080
#define VIRTIO_MMIO_DESC_HIGH    0x084
#define VIRTIO_MMIO_DRV_LOW      0x090
#define VIRTIO_MMIO_DRV_HIGH     0x094
#define VIRTIO_MMIO_DEV_LOW      0x0A0
#define VIRTIO_MMIO_DEV_HIGH     0x0A4
#define VIRTIO_MMIO_CONFIG_GEN   0x0FC
#define VIRTIO_MMIO_CONFIG       0x100

#define VIRTIO_MAGIC_VALUE       0x74726976
#define VIRTIO_DEVICE_NET        1

#define VIRTIO_STATUS_ACK        1
#define VIRTIO_STATUS_DRIVER     2
#define VIRTIO_STATUS_DRIVER_OK  4
#define VIRTIO_STATUS_FEAT_OK    8

#define VIRTQ_SIZE 256

struct virtq_desc {
    u64 addr;
    u32 len;
    u16 flags;
    u16 next;
} __attribute__((packed));

#define VIRTQ_DESC_F_NEXT  1
#define VIRTQ_DESC_F_WRITE 2

struct virtq_avail {
    u16 flags;
    u16 idx;
    u16 ring[VIRTQ_SIZE];
} __attribute__((packed));

struct virtq_used_elem {
    u32 id;
    u32 len;
} __attribute__((packed));

struct virtq_used {
    u16 flags;
    u16 idx;
    struct virtq_used_elem ring[VIRTQ_SIZE];
} __attribute__((packed));

struct virtio_net_dev {
    volatile u8 *mmio;
    u8  mac[6];
    struct virtq_desc  *desc_rx;
    struct virtq_avail *avail_rx;
    struct virtq_used  *used_rx;
    struct virtq_desc  *desc_tx;
    struct virtq_avail *avail_tx;
    struct virtq_used  *used_tx;
    u8  *rx_bufs[VIRTQ_SIZE];
    u16 qsize;
    u16 last_used_rx;
    u16 last_used_tx;
    u16 free_desc_tx;
    int ready;
};

int virtio_net_init(struct virtio_net_dev *dev);

int virtio_net_rx(struct virtio_net_dev *dev, u8 *buf, u32 *len);

int virtio_net_tx(struct virtio_net_dev *dev, const u8 *buf, u32 len);

