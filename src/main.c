#include "types.h"
#include "serial.h"
#include "printf.h"
#include "gdt.h"
#include "idt.h"
#include "mmu.h"
#include "virtio.h"
#include "net.h"

extern u32 multiboot_magic;
extern u32 multiboot_info;

static struct virtio_net_dev vnet;
static u8 rx_buf[2048];
static u8 tx_buf[4096];

void kernel_main(void)
{
    serial_init();
    printf("unikernel: booting...\n");

    gdt_init();
    printf("gdt: initialized\n");

    idt_init();
    printf("idt: initialized\n");

    mmu_init();
    printf("mmu: initialized\n");

    if (virtio_net_init(&vnet) < 0) {
        printf("fatal: virtio init failed\n");
        for (;;) { __asm__ volatile ("hlt"); }
    }

    net_init(&net, vnet.mac, 0x0a00020f);

    printf("unikernel: ready\n");

    for (;;) {
        u32 len = 0;
        int rc = virtio_net_rx(&vnet, rx_buf, &len);
        if (rc > 0) {
            u32 tx_len = 0;
            u32 action = net_process(&net, rx_buf, len, tx_buf, &tx_len);
            if (action > 0) {
                virtio_net_tx(&vnet, tx_buf, tx_len);
            }
        }
    }
}
