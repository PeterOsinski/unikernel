#pragma once
#include "types.h"

void mmu_init(void);
void mmu_map_mmio(u64 vaddr);
