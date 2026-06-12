CC      = gcc
AS      = as
LD      = ld

CFLAGS  = -ffreestanding -nostdlib -nostartfiles -nodefaultlibs
CFLAGS += -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -mgeneral-regs-only
CFLAGS += -Wall -Wextra -O2 -Isrc
CFLAGS += -fno-pic -fno-pie -mcmodel=small

SRCS_C   = $(wildcard src/*.c)
ASMS_64  = src/boot64.asm src/idt_vectors.asm

OBJS_C   = $(SRCS_C:.c=.o)
OBJS_64  = $(ASMS_64:.asm=.o)

.PHONY: all run debug pcap clean

all: unikernel.bin

kernel64.elf: $(OBJS_64) $(OBJS_C) linker64.ld
	$(LD) -T linker64.ld -nostdlib -no-pie -o $@ $(OBJS_64) $(OBJS_C)

kernel64.flat: kernel64.elf
	objcopy -O binary $< $@

unikernel.bin: src/boot_stub.o kernel64.flat linker32.ld
	$(LD) -T linker32.ld -nostdlib -m elf_i386 -o $@ src/boot_stub.o

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

src/%.o: src/%.asm
	$(AS) --64 -o $@ $<

src/boot_stub.o: src/boot_stub.asm kernel64.flat
	$(AS) --32 -o $@ $<

run: unikernel.bin
	qemu-system-x86_64 \
		-kernel unikernel.bin \
		-nographic \
		-m 64M \
		-netdev user,id=n0,hostfwd=tcp::18080-:80 \
		-device virtio-net-pci,netdev=n0 \
		-no-reboot

debug: unikernel.bin
	qemu-system-x86_64 \
		-kernel unikernel.bin \
		-nographic \
		-m 64M \
		-netdev user,id=n0,hostfwd=tcp::18080-:80 \
		-device virtio-net-pci,netdev=n0 \
		-no-reboot \
		-s -S

pcap: unikernel.bin
	qemu-system-x86_64 \
		-kernel unikernel.bin \
		-nographic \
		-m 64M \
		-netdev user,id=n0,hostfwd=tcp::18080-:80 \
		-object filter-dump,id=dump,netdev=n0,file=/tmp/unikernel.pcap \
		-device virtio-net-pci,netdev=n0 \
		-no-reboot

clean:
	rm -f src/*.o unikernel.bin kernel64.elf kernel64.flat
