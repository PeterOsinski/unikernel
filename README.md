# unikernel-fast

A unikernel PoC targeting sub-1ms boot on x86-64 bare metal (developed on QEMU/KVM).
Written in C + assembly, ~1600 lines, no external dependencies beyond gcc + GNU as + ld.

## Status (2026-06-11)

**Fully functional — HTTP server responds on port 80.**

| Component | Status |
|-----------|--------|
| Multiboot bootloader (32-bit → 64-bit handoff) | Working |
| GDT (64-bit code + data segments) | Working |
| IDT (32 exception handlers) | Working |
| MMU (identity paging 0–1GB, MMIO mapping) | Working |
| Serial output (COM1, printf) | Working |
| PCI bus scan (finds virtio-net device) | Working |
| Virtio-net PCI legacy init (reads MAC, sets up queues) | Working |
| RX packet reception | Working |
| TX packet transmission | Working |
| TCP/IP stack (ARP, IPv4, TCP state machine) | Working |
| HTTP server (GET parser, static response) | Working |

## Quick Start

```bash
# Dependencies
sudo apt install -y qemu-system-x86

# Build
make

# Run (serial output visible, HTTP forward on localhost:18080)
make run

# In another terminal:
curl http://localhost:18080/   # Hello from unikernel!
```

For reliable operation with slirp user-mode networking, use `disable-modern=on` on the
virtio-net-pci device (the default in `make run`). For TAP networking:

```bash
sudo ip tuntap add dev tap0 mode tap user $USER
sudo ip link set tap0 up
sudo ip addr add 10.0.2.2/24 dev tap0
make  # build unikernel.bin
qemu-system-x86_64 -kernel unikernel.bin -nographic -m 64M \
    -netdev tap,id=n0,ifname=tap0,script=no,downscript=no \
    -device virtio-net-pci,netdev=n0,disable-modern=on -no-reboot
```

## Architecture

```
QEMU -kernel unikernel.bin (32-bit multiboot ELF)
  │
  └─ boot_stub.asm (32-bit)
       ├─ Multiboot header
       ├─ Copy embedded 64-bit kernel to 0x200000
       ├─ Set up identity paging (0–1GB, 2MB huge pages)
       ├─ Enable long mode (PAE → LME → PG)
       └─ Far jump → 0x200000 (64-bit code)
            │
            └─ boot64.asm (64-bit entry)
                 ├─ Set up 64-bit stack
                 ├─ Zero BSS
                 └─ call kernel_main()
                      │
                      ├─ serial_init()    → COM1 output
                      ├─ gdt_init()       → 64-bit GDT, reload segments
                      ├─ idt_init()       → 32 exception handlers
                      ├─ mmu_init()       → no-op (paging already set up)
                      ├─ virtio_net_init() → PCI scan, bus mastering, queue setup
                      ├─ net_init()       → set IP=10.0.2.15, listen on :80
                      └─ poll loop
                           ├─ virtio_net_rx()  → check used ring
                           ├─ net_process()    → ARP / IP / TCP / HTTP
                           └─ virtio_net_tx()  → send response
```

## File Manifest

```
unikernel-fast/
├── src/
│   ├── boot_stub.asm      # 32-bit: multiboot header, long mode switch, copy kernel
│   ├── boot64.asm         # 64-bit: stack setup, BSS zero, call kernel_main
│   ├── main.c             # kernel_main(), subsystem init, poll loop
│   ├── types.h            # u8/u16/u32/u64/i8/i16/i32/i64
│   ├── serial.[ch]        # COM1 serial output (0x3F8)
│   ├── printf.[ch]        # Minimal printf (serial-backed, %s %d %x %p %c)
│   ├── gdt.[ch]           # 64-bit GDT (null + code + data segments)
│   ├── idt.[ch]           # IDT with 32 entries (exception handlers)
│   ├── idt_vectors.asm    # ISR stubs (64-bit, push errcode + call isr_handler)
│   ├── mmu.[ch]           # MMIO mapping (adds 2MB huge page for MMIO region)
│   ├── virtio.[ch]        # VirtIO driver: PCI scan, legacy PCI init, RX/TX
│   ├── net.[ch]           # ARP responder, IPv4 parser, minimal TCP stack
│   └── http.[ch]          # HTTP GET parser, static response builder
├── linker64.ld            # Linker script for 64-bit kernel (load at 0x200000)
├── linker32.ld            # Linker script for 32-bit wrapper (load at 0x100000)
├── Makefile               # Build system
└── README.md              # This file
```

## Build System Detail

```
make          → as --64 src/*.asm → .o
                 gcc -ffreestanding src/*.c → .o
                 ld -T linker64.ld → kernel64.elf
                 objcopy -O binary kernel64.elf → kernel64.flat
                 as --32 src/boot_stub.asm → .o (embeds kernel64.flat)
                 ld -T linker32.ld → unikernel.bin (32-bit multiboot ELF)

make run      → qemu-system-x86_64 -kernel unikernel.bin -nographic -m 64M
                 -netdev user,id=n0,hostfwd=tcp::18080-:80
                 -device virtio-net-pci,netdev=n0,disable-modern=on -no-reboot

make debug    → same + -s -S (GDB stub on :1234)
make pcap     → same + -object filter-dump,file=/tmp/unikernel.pcap
make clean    → rm -f src/*.o unikernel.bin kernel64.elf kernel64.flat
```

## Memory Layout After Boot

```
0x00000000  ─────────────────
            │ Identity mapped (0–1GB, 2MB huge pages)
0x00100000  │ 32-bit multiboot stub (.text + .data + page tables)
0x00104000  │ Embedded 64-bit kernel flat binary (kernel64.flat)
0x00200000  │ 64-bit kernel (.text, .rodata, .data, .bss)
            │   rx_queue_mem[12288] — page-aligned virtqueue memory
            │   tx_queue_mem[12288]
            │   rx_bufs[256][2048] — packet receive buffers (512KB)
            │   stack64[65536]  — 64-bit kernel stack
0x3FFFFFFF  ─────────────────  (end of identity map)
0xFEB00000  │ VirtIO PCI BAR1 MMIO region (modern device)
0xFEB91000  │ VirtIO PCI BAR1 (typical address on QEMU q35)
```

## TCP/IP Stack Detail

**ARP:** Responds to ARP who-has for 10.0.2.15 with hardcoded MAC.
**IPv4:** Parses header, checks destination IP, dispatches TCP (proto 6).
**TCP:** State machine — LISTEN → SYN_RCVD → ESTABLISHED → FIN_WAIT_1.
  - SYN → send SYN-ACK
  - ACK → ESTABLISHED, buffer HTTP request data
  - Data → HTTP handler → send response + FIN
  - ACK of FIN → back to LISTEN
**HTTP:** Parses `GET / HTTP/1.0`, responds with:
```
HTTP/1.0 200 OK
Content-Type: text/plain
Content-Length: 21
Connection: close

Hello from unikernel!
```

TCP checksum computed over pseudo-header + header + data (one's complement).
IP checksum computed over IP header only.
No retransmission, no congestion control, single connection at a time.
Virtio-net header (10 bytes) is prepended to TX and stripped from RX.

## Design Decisions

- **32-bit multiboot wrapper**: QEMU 9.2 rejects 64-bit ELFs in `-kernel` before
  checking multiboot. The 32-bit ELF wrapper with embedded 64-bit kernel works.
- **Custom TCP stack instead of lwIP**: Keeps the codebase under 2000 lines.
  ~500 lines for ARP + IPv4 + minimal TCP with single-connection state machine.
- **Legacy PCI over MMIO**: Legacy virtio over PCI IO ports avoids the
  complexity of PCI capability parsing needed for the modern interface.
- **No dynamic allocation**: All virtqueue memory, packet buffers, and kernel
  stack are static BSS arrays. Zero malloc.
- **Polling mode**: No interrupts. Main loop polls the used ring.
  Keeps code simple, no APIC/IOAPIC needed.

## Resolved Bug: RX Queue Not Receiving Packets

The original symptom was `used_rx->idx` staying at 0 and packets never reaching
the guest. Three root causes were identified and fixed:

1. **PCI bus mastering not enabled**: Writes to the PCI command register at
   offset 0x04 now set bit 2 (bus master enable), allowing the device to DMA.

2. **Queue size mismatch**: QEMU's default virtqueue size is 256 descriptors
   per queue, but the driver hardcoded 64. This caused the avail/used ring
   offsets to be misaligned — the device read the rings at wrong locations.
   The driver now uses the size reported by the device.

3. **Missing virtio-net header handling**: QEMU prepends a 10-byte
   virtio-net header to RX packets and expects one on TX packets. The driver
   now strips the header on RX and prepends zero-filled header on TX.

## Line Count

| Area | Lines |
|------|-------|
| Boot (asm) | ~150 |
| Platform (C + ISR stubs) | ~290 |
| VirtIO driver + PCI scan | ~400 |
| TCP/IP stack | ~510 |
| HTTP server | ~30 |
| Headers + types | ~150 |
| Build system (linker + Makefile) | ~100 |
| **Total** | **~1630** |
