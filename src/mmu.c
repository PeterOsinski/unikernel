#include "mmu.h"

extern u64 pdpt[];

static u64 pd_high[512] __attribute__((aligned(4096)));

void mmu_map_mmio(u64 vaddr)
{
    u64 paddr     = vaddr;
    int pdpt_idx  = (vaddr >> 30) & 0x1FF;
    int pd_idx    = (vaddr >> 21) & 0x1FF;
    u64 page_base = paddr & ~0x1FFFFFULL;

    pdpt[pdpt_idx]    = (u64)pd_high | 0x3;
    pd_high[pd_idx]   = page_base | 0x83;
    __asm__ volatile ("invlpg (%0)" : : "r"(vaddr) : "memory");
}

void mmu_init(void)
{
}
