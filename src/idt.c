#include "idt.h"
#include "printf.h"
#include "serial.h"

#define IDT_ENTRIES 256

static struct idt_entry  idt[IDT_ENTRIES];
static struct idt_ptr    idtp;

extern void isr0(void);
extern void isr1(void);
extern void isr2(void);
extern void isr3(void);
extern void isr4(void);
extern void isr5(void);
extern void isr6(void);
extern void isr7(void);
extern void isr8(void);
extern void isr9(void);
extern void isr10(void);
extern void isr11(void);
extern void isr12(void);
extern void isr13(void);
extern void isr14(void);
extern void isr15(void);
extern void isr16(void);
extern void isr17(void);
extern void isr18(void);
extern void isr19(void);
extern void isr20(void);
extern void isr21(void);
extern void isr22(void);
extern void isr23(void);
extern void isr24(void);
extern void isr25(void);
extern void isr26(void);
extern void isr27(void);
extern void isr28(void);
extern void isr29(void);
extern void isr30(void);
extern void isr31(void);

static void *isr_stubs[] = {
    isr0,  isr1,  isr2,  isr3,  isr4,  isr5,  isr6,  isr7,
    isr8,  isr9,  isr10, isr11, isr12, isr13, isr14, isr15,
    isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23,
    isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31,
};

static void idt_set_entry(int idx, u64 base, u16 selector, u8 flags)
{
    idt[idx].base_low  = base & 0xFFFF;
    idt[idx].base_mid  = (base >> 16) & 0xFFFF;
    idt[idx].base_high = (base >> 32) & 0xFFFFFFFF;
    idt[idx].selector  = selector;
    idt[idx].ist       = 0;
    idt[idx].flags     = flags;
    idt[idx].zero      = 0;
}

void isr_handler(u64 isr_num, u64 error_code)
{
    printf("EXCEPTION %d (err=%x), halting\n", (int)isr_num, (u32)error_code);
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

void idt_init(void)
{
    for (int i = 0; i < 32; i++) {
        idt_set_entry(i, (u64)isr_stubs[i], 0x08, 0x8E);
    }

    idtp.limit = sizeof(idt) - 1;
    idtp.base  = (u64)&idt;
    __asm__ volatile ("lidt (%0)" : : "r"(&idtp));
}
