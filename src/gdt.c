#include "gdt.h"

#define GDT_ENTRIES 3

static struct gdt_entry gdt[GDT_ENTRIES];
static struct gdt_ptr gdtp;

static void gdt_set_entry(int idx, u32 base, u32 limit, u8 access, u8 granularity)
{
    gdt[idx].base_low    = base & 0xFFFF;
    gdt[idx].base_mid    = (base >> 16) & 0xFF;
    gdt[idx].base_high   = (base >> 24) & 0xFF;
    gdt[idx].limit_low   = limit & 0xFFFF;
    gdt[idx].granularity = ((limit >> 16) & 0x0F) | (granularity & 0xF0);
    gdt[idx].access      = access;
}

void gdt_init(void)
{
    gdt_set_entry(0, 0, 0, 0, 0);
    gdt_set_entry(1, 0, 0xFFFFFFFF, 0x9A, 0xAF);
    gdt_set_entry(2, 0, 0xFFFFFFFF, 0x92, 0xCF);

    gdtp.limit = sizeof(gdt) - 1;
    gdtp.base  = (u64)&gdt;

    gdt_flush((u64)&gdtp);
}

void gdt_flush(u64 gdt_ptr_addr)
{
    __asm__ volatile (
        "lgdt (%0)\n"
        "mov $0x10, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "mov %%ax, %%fs\n"
        "mov %%ax, %%gs\n"
        "mov %%ax, %%ss\n"
        "pop %%rax\n"
        "push $0x08\n"
        "push %%rax\n"
        "retfq\n"
        :
        : "r"(gdt_ptr_addr)
        : "rax", "memory"
    );
}
