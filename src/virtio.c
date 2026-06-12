#include "virtio.h"
#include "mmu.h"
#include "printf.h"

static u8 rx_queue_mem[12288] __attribute__((aligned(4096)));
static u8 tx_queue_mem[12288] __attribute__((aligned(4096)));

static struct virtq_desc  *desc_rx;
static struct virtq_avail *avail_rx;
static struct virtq_used  *used_rx;

static struct virtq_desc  *desc_tx;
static struct virtq_avail *avail_tx;
static struct virtq_used  *used_tx;

static u8 rx_bufs[VIRTQ_SIZE][2048] __attribute__((aligned(16)));

static void setup_virtq(u8 *mem, int qsize,
                        struct virtq_desc **desc,
                        struct virtq_avail **avail,
                        struct virtq_used **used)
{
    *desc  = (struct virtq_desc *)mem;
    *avail = (struct virtq_avail *)(mem + qsize * 16);
    u32 avail_size = 4 + qsize * 2;
    u64 used_off = qsize * 16 + avail_size;
    used_off = (used_off + 4095) & ~4095;
    *used  = (struct virtq_used *)(mem + used_off);
    for (int i = 0; i < qsize; i++) {
        (*desc)[i].addr  = 0;
        (*desc)[i].len   = 0;
        (*desc)[i].flags = 0;
        (*desc)[i].next  = 0;
    }
    (*avail)->flags = 0;
    (*avail)->idx = 0;
    (*used)->flags = 0;
    (*used)->idx = 0;
}

static inline u32 inl(u16 port)
{
    u32 val;
    __asm__ volatile ("inl %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline void outl(u16 port, u32 val)
{
    __asm__ volatile ("outl %0, %1" : : "a"(val), "Nd"(port));
}

static inline u16 inw(u16 port)
{
    u16 val;
    __asm__ volatile ("inw %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline void outw(u16 port, u16 val)
{
    __asm__ volatile ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static inline u8 inb_pci(u16 port)
{
    u8 val;
    __asm__ volatile ("inb %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline void outb_pci(u16 port, u8 val)
{
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static u32 pci_config_read(u8 bus, u8 slot, u8 func, u8 off)
{
    u32 addr = 0x80000000 | ((u32)bus << 16) | ((u32)slot << 11)
             | ((u32)func << 8) | (off & 0xFC);
    outl(0xCF8, addr);
    return inl(0xCFC);
}

static u16 pci_config_read16(u8 bus, u8 slot, u8 func, u8 off)
{
    u32 v = pci_config_read(bus, slot, func, off);
    return (v >> ((off & 2) * 8)) & 0xFFFF;
}

static u8 pci_config_read8(u8 bus, u8 slot, u8 func, u8 off)
{
    u32 v = pci_config_read(bus, slot, func, off);
    return (v >> ((off & 3) * 8)) & 0xFF;
}

static void pci_config_write(u8 bus, u8 slot, u8 func, u8 off, u32 val)
{
    u32 addr = 0x80000000 | ((u32)bus << 16) | ((u32)slot << 11)
             | ((u32)func << 8) | (off & 0xFC);
    outl(0xCF8, addr);
    outl(0xCFC, val);
}

static void pci_config_write16(u8 bus, u8 slot, u8 func, u8 off, u16 val)
{
    u32 old = pci_config_read(bus, slot, func, off);
    u32 shift = (off & 2) * 8;
    u32 mask = 0xFFFF << shift;
    u32 new = (old & ~mask) | ((u32)val << shift);
    pci_config_write(bus, slot, func, off & 0xFC, new);
}

static int pci_find_virtio_net(u16 *io_base, u8 *out_bus, u8 *out_slot)
{
    for (int bus = 0; bus < 256; bus++) {
        for (int slot = 0; slot < 32; slot++) {
            u16 vendor = pci_config_read16(bus, slot, 0, 0);
            if (vendor == 0xFFFF) continue;
            u16 device = pci_config_read16(bus, slot, 0, 2);
            if (vendor == 0x1AF4 && (device == 0x1000 || device == 0x1041)) {
                u32 bar0 = pci_config_read(bus, slot, 0, 0x10);
                u32 bar1 = pci_config_read(bus, slot, 0, 0x14);

                if (device == 0x1041 && (bar1 & 1) == 0) {
                    u64 mmio_base = bar1 & ~0x0F;
                    mmio_base |= ((u64)pci_config_read(bus, slot, 0, 0x18)) << 32;
                    *io_base = (u16)mmio_base;
                    *out_bus = (u8)bus;
                    *out_slot = (u8)slot;
                    return 1;
                }

                if (bar0 & 1) {
                    *io_base = bar0 & ~0x03;
                    *out_bus = (u8)bus;
                    *out_slot = (u8)slot;
                    printf("virtio: found PCI device, IO base=0x%x bus=%d slot=%d\n",
                           *io_base, bus, slot);
                    return 0;
                }
            }
        }
    }
    return -1;
}

static volatile u8 *mmio_find_virtio_net(void)
{
    static const u64 scan_addrs[] = {
        0xFEB00000, 0xFEB01000, 0xFEB02000, 0xFEB03000,
        0xFEB04000, 0xFEB05000, 0xFEB06000, 0xFEB07000,
        0xFEB08000, 0xFEB09000, 0xFEB0A000, 0xFEB0B000,
        0xFEB0C000, 0xFEB0D000, 0xFEB0E000, 0xFEB0F000,
    };

    for (int i = 0; i < 16; i++) {
        mmu_map_mmio(scan_addrs[i]);
        volatile u32 *mmio = (volatile u32 *)(u64)scan_addrs[i];
        if (mmio[VIRTIO_MMIO_MAGIC / 4] == VIRTIO_MAGIC_VALUE
            && mmio[VIRTIO_MMIO_DEVICE_ID / 4] == VIRTIO_DEVICE_NET) {
            return (volatile u8 *)mmio;
        }
    }
    return NULL;
}

static inline u32 mmio_read32(volatile u8 *mmio, u32 off)
{
    return *(volatile u32 *)(mmio + off);
}

static inline void mmio_write32(volatile u8 *mmio, u32 off, u32 val)
{
    *(volatile u32 *)(mmio + off) = val;
}

static int use_pci;
static u16    pci_io_base;
static volatile u8 *pci_mmio_base;
static u8     pci_bus, pci_slot;

int virtio_net_init(struct virtio_net_dev *dev)
{
    u16 io_base;
    u8  bus, slot;
    int pci_type = pci_find_virtio_net(&io_base, &bus, &slot);

    if (pci_type < 0) {
        volatile u8 *mmio = mmio_find_virtio_net();
        if (!mmio) {
            printf("virtio: no device found (PCI or MMIO)\n");
            return -1;
        }
        printf("virtio: found MMIO device at %p\n", (void *)(u64)mmio);
        use_pci = 0;
        dev->mmio = mmio;
        goto mmio_init;
    }

    use_pci = 1;

    if (pci_type == 1) {
        u64 addr = io_base;
        mmu_map_mmio(addr);
        pci_mmio_base = (volatile u8 *)(u64)addr;
        dev->mmio = pci_mmio_base;
        printf("virtio: found PCI modern device, MMIO at %p\n", (void *)pci_mmio_base);
        goto mmio_init;
    }

    pci_io_base = io_base;
    pci_bus = bus;
    pci_slot = slot;

    u16 pci_cmd = pci_config_read16(bus, slot, 0, 0x04);
    if (!(pci_cmd & 0x04)) {
        pci_config_write16(bus, slot, 0, 0x04, pci_cmd | 0x04);
    }

mmio_init:
    setup_virtq(rx_queue_mem, VIRTQ_SIZE, &desc_rx, &avail_rx, &used_rx);
    setup_virtq(tx_queue_mem, VIRTQ_SIZE, &desc_tx, &avail_tx, &used_tx);

    dev->desc_rx     = desc_rx;
    dev->avail_rx    = avail_rx;
    dev->used_rx     = used_rx;
    dev->desc_tx     = desc_tx;
    dev->avail_tx    = avail_tx;
    dev->used_tx     = used_tx;
    dev->last_used_rx = 0;
    dev->last_used_tx = 0;
    dev->free_desc_tx = 0;
    dev->ready       = 0;
    dev->qsize       = VIRTQ_SIZE;

    if (use_pci && pci_type == 0) {
        outb_pci(pci_io_base + 0x12, 0);
        outb_pci(pci_io_base + 0x12, inb_pci(pci_io_base + 0x12) | VIRTIO_STATUS_ACK);
        outb_pci(pci_io_base + 0x12, inb_pci(pci_io_base + 0x12) | VIRTIO_STATUS_DRIVER);
        outl(pci_io_base + 0x00, 0);
        outl(pci_io_base + 0x04, 0);
        outb_pci(pci_io_base + 0x12, inb_pci(pci_io_base + 0x12) | VIRTIO_STATUS_FEAT_OK);

        outw(pci_io_base + 0x0E, 0);
        u16 qnum_max_rx = inw(pci_io_base + 0x0C);
        if (qnum_max_rx > 0 && qnum_max_rx < VIRTQ_SIZE) dev->qsize = qnum_max_rx;

        outl(pci_io_base + 0x08, (u32)((u64)desc_rx / 4096));

        outw(pci_io_base + 0x0E, 1);
        outl(pci_io_base + 0x08, (u32)((u64)desc_tx / 4096));
        outb_pci(pci_io_base + 0x12, inb_pci(pci_io_base + 0x12) | VIRTIO_STATUS_DRIVER_OK);

        for (int i = 0; i < dev->qsize; i++) {
            desc_rx[i].addr  = (u64)rx_bufs[i];
            desc_rx[i].len   = 2048;
            desc_rx[i].flags = VIRTQ_DESC_F_WRITE;
            desc_rx[i].next  = 0;
            avail_rx->ring[i] = i;
            dev->rx_bufs[i]   = rx_bufs[i];
        }
        avail_rx->idx = dev->qsize;
        for (int i = 0; i < 6; i++) {
            dev->mac[i] = inb_pci(pci_io_base + 0x14 + i);
        }
    } else if (!use_pci || pci_type == 1) {
        volatile u8 *mmio = dev->mmio;
        mmio_write32(mmio, VIRTIO_MMIO_STATUS, 0);
        mmio_write32(mmio, VIRTIO_MMIO_STATUS,
                     mmio_read32(mmio, VIRTIO_MMIO_STATUS) | VIRTIO_STATUS_ACK);
        mmio_write32(mmio, VIRTIO_MMIO_STATUS,
                     mmio_read32(mmio, VIRTIO_MMIO_STATUS) | VIRTIO_STATUS_DRIVER);
        mmio_write32(mmio, VIRTIO_MMIO_DEV_FEAT_SEL, 0);
        mmio_write32(mmio, VIRTIO_MMIO_DRV_FEAT_SEL, 0);
        mmio_write32(mmio, VIRTIO_MMIO_DRV_FEAT, 0);
        mmio_write32(mmio, VIRTIO_MMIO_STATUS,
                     mmio_read32(mmio, VIRTIO_MMIO_STATUS) | VIRTIO_STATUS_FEAT_OK);
        if (!(mmio_read32(mmio, VIRTIO_MMIO_STATUS) & VIRTIO_STATUS_FEAT_OK)) {
            printf("virtio: feature negotiation failed\n");
            return -1;
        }
        mmio_write32(mmio, VIRTIO_MMIO_QUEUE_SEL, 0);
        u32 qnum_max = mmio_read32(mmio, VIRTIO_MMIO_QUEUE_NUM_MAX);
        if (qnum_max < VIRTQ_SIZE) {
            printf("virtio: queue too small (%d < %d)\n", qnum_max, VIRTQ_SIZE);
            return -1;
        }
        mmio_write32(mmio, VIRTIO_MMIO_QUEUE_NUM, VIRTQ_SIZE);
        mmio_write32(mmio, VIRTIO_MMIO_DESC_LOW,  (u32)(u64)desc_rx);
        mmio_write32(mmio, VIRTIO_MMIO_DESC_HIGH, (u32)((u64)desc_rx >> 32));
        mmio_write32(mmio, VIRTIO_MMIO_DRV_LOW,   (u32)(u64)avail_rx);
        mmio_write32(mmio, VIRTIO_MMIO_DRV_HIGH,  (u32)((u64)avail_rx >> 32));
        mmio_write32(mmio, VIRTIO_MMIO_DEV_LOW,   (u32)(u64)used_rx);
        mmio_write32(mmio, VIRTIO_MMIO_DEV_HIGH,  (u32)((u64)used_rx >> 32));
        mmio_write32(mmio, VIRTIO_MMIO_QUEUE_READY, 1);
        mmio_write32(mmio, VIRTIO_MMIO_QUEUE_SEL, 1);
        qnum_max = mmio_read32(mmio, VIRTIO_MMIO_QUEUE_NUM_MAX);
        if (qnum_max < VIRTQ_SIZE) {
            printf("virtio: TX queue too small\n");
            return -1;
        }
        mmio_write32(mmio, VIRTIO_MMIO_QUEUE_NUM, VIRTQ_SIZE);
        mmio_write32(mmio, VIRTIO_MMIO_DESC_LOW,  (u32)(u64)desc_tx);
        mmio_write32(mmio, VIRTIO_MMIO_DESC_HIGH, (u32)((u64)desc_tx >> 32));
        mmio_write32(mmio, VIRTIO_MMIO_DRV_LOW,   (u32)(u64)avail_tx);
        mmio_write32(mmio, VIRTIO_MMIO_DRV_HIGH,  (u32)((u64)avail_tx >> 32));
        mmio_write32(mmio, VIRTIO_MMIO_DEV_LOW,   (u32)(u64)used_tx);
        mmio_write32(mmio, VIRTIO_MMIO_DEV_HIGH,  (u32)((u64)used_tx >> 32));
        mmio_write32(mmio, VIRTIO_MMIO_QUEUE_READY, 1);
        mmio_write32(mmio, VIRTIO_MMIO_STATUS,
                     mmio_read32(mmio, VIRTIO_MMIO_STATUS) | VIRTIO_STATUS_DRIVER_OK);

        for (int i = 0; i < dev->qsize; i++) {
            desc_rx[i].addr  = (u64)rx_bufs[i];
            desc_rx[i].len   = 2048;
            desc_rx[i].flags = VIRTQ_DESC_F_WRITE;
            desc_rx[i].next  = 0;
            avail_rx->ring[i] = i;
            dev->rx_bufs[i]   = rx_bufs[i];
        }
        avail_rx->idx = dev->qsize;
        for (int i = 0; i < 6; i++) {
            dev->mac[i] = *(volatile u8 *)(mmio + VIRTIO_MMIO_CONFIG + i);
        }
    }

    printf("virtio: mac=%02x:%02x:%02x:%02x:%02x:%02x\n",
           dev->mac[0], dev->mac[1], dev->mac[2],
           dev->mac[3], dev->mac[4], dev->mac[5]);

    dev->ready = 1;

    __asm__ volatile("" ::: "memory");
    if (use_pci && pci_type == 0) {
        outw(pci_io_base + 0x10, 0);
    } else if (!use_pci || pci_type == 1) {
        mmio_write32(dev->mmio, VIRTIO_MMIO_QUEUE_NOTIFY, 0);
    }
    printf("virtio: driver ready (PCI=%d)\n", use_pci);

    return 0;
}

int virtio_net_rx(struct virtio_net_dev *dev, u8 *buf, u32 *len)
{
    if (!dev->ready) return -1;

    u16 used_idx = dev->used_rx->idx;
    if (used_idx == dev->last_used_rx) return 0;

    u32 desc_id = dev->used_rx->ring[dev->last_used_rx % dev->qsize].id;
    u32 pkt_len = dev->used_rx->ring[dev->last_used_rx % dev->qsize].len;

    for (u32 i = 0; i < pkt_len && i < 2048; i++) {
        buf[i] = dev->rx_bufs[desc_id][i];
    }
    *len = pkt_len;
    dev->last_used_rx++;

    dev->avail_rx->ring[dev->avail_rx->idx % dev->qsize] = desc_id;
    dev->avail_rx->idx++;

    __asm__ volatile("" ::: "memory");
    if (use_pci) {
        outw(pci_io_base + 0x10, 0);
    } else {
        mmio_write32(dev->mmio, VIRTIO_MMIO_QUEUE_NOTIFY, 0);
    }

    return 1;
}

int virtio_net_tx(struct virtio_net_dev *dev, const u8 *buf, u32 len)
{
    if (!dev->ready) return -1;
    if (len > 2048) return -1;

    u16 desc_idx = dev->free_desc_tx;
    dev->desc_tx[desc_idx].addr  = (u64)buf;
    dev->desc_tx[desc_idx].len   = len;
    dev->desc_tx[desc_idx].flags = 0;
    dev->desc_tx[desc_idx].next  = 0;

    dev->avail_tx->ring[dev->avail_tx->idx % dev->qsize] = desc_idx;
    dev->avail_tx->idx++;

    __asm__ volatile("" ::: "memory");
    if (use_pci) {
        outw(pci_io_base + 0x10, 1);
    } else {
        mmio_write32(dev->mmio, VIRTIO_MMIO_QUEUE_NOTIFY, 1);
    }

    u16 used_idx;
    for (int w = 0; w < 200000; w++) {
        used_idx = dev->used_tx->idx;
        if (used_idx != dev->last_used_tx) {
            dev->last_used_tx++;
            dev->free_desc_tx = (dev->free_desc_tx + 1) % dev->qsize;
            return len;
        }
    }

    printf("virtio: TX timeout\n");
    return -1;
}


