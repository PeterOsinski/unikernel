#include "printf.h"
#include "serial.h"

static void print_unsigned(unsigned long long val, int base, int width, char pad)
{
    char buf[32];
    int i = 31;
    buf[i] = '\0';
    if (val == 0) {
        buf[--i] = '0';
    } else {
        while (val > 0) {
            int digit = val % base;
            buf[--i] = digit < 10 ? '0' + digit : 'a' + digit - 10;
            val /= base;
        }
    }
    while (width > 0 && (31 - i) < width) {
        serial_putc(pad);
        width--;
    }
    serial_puts(&buf[i]);
}

static void print_signed(long long val, int width, char pad)
{
    if (val < 0) {
        serial_putc('-');
        val = -val;
    }
    print_unsigned((unsigned long long)val, 10, width, pad);
}

void vprintf(const char *fmt, __builtin_va_list args)
{
    while (*fmt) {
        if (*fmt != '%') {
            serial_putc(*fmt++);
            continue;
        }
        fmt++;
        if (*fmt == '\0') break;

        int width = 0;
        char pad = ' ';
        if (*fmt == '0') {
            pad = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }

        switch (*fmt) {
        case 's': {
            const char *s = __builtin_va_arg(args, const char *);
            if (!s) s = "(null)";
            serial_puts(s);
            break;
        }
        case 'c':
            serial_putc((char)__builtin_va_arg(args, int));
            break;
        case 'd':
        case 'i':
            print_signed(__builtin_va_arg(args, int), width, pad);
            break;
        case 'u':
            print_unsigned(__builtin_va_arg(args, unsigned int), 10, width, pad);
            break;
        case 'x':
            print_unsigned(__builtin_va_arg(args, unsigned int), 16, width, pad);
            break;
        case 'p':
            serial_puts("0x");
            print_unsigned(__builtin_va_arg(args, unsigned long long), 16, 0, '0');
            break;
        case '%':
            serial_putc('%');
            break;
        default:
            serial_putc('%');
            serial_putc(*fmt);
            break;
        }
        fmt++;
    }
}

void printf(const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    vprintf(fmt, args);
    __builtin_va_end(args);
}
