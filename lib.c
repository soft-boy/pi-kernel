#include "kernel.h"

void *memset(void *d, int c, u64 n)
{
    u8 *p = d;
    while (n--)
        *p++ = (u8)c;
    return d;
}

void *memcpy(void *d, const void *s, u64 n)
{
    u8 *p = d;
    const u8 *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return (u8)*a - (u8)*b;
}

/* ---- formatted output: %s %c %d %u %x %p, with l, width and 0 padding ---- */
typedef void (*putfn)(char c, void *ctx);

static void put_num(putfn put, void *ctx, u64 v, int base, int width, char pad, int neg)
{
    char tmp[24];
    int n = 0;

    do {
        tmp[n++] = "0123456789abcdef"[v % base];
        v /= base;
    } while (v);
    if (neg)
        width--;
    if (neg && pad == '0')
        put('-', ctx);
    for (int i = n; i < width; i++)
        put(pad, ctx);
    if (neg && pad != '0')
        put('-', ctx);
    while (n)
        put(tmp[--n], ctx);
}

static void kvfmt(putfn put, void *ctx, const char *fmt, va_list ap)
{
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            put(*fmt, ctx);
            continue;
        }
        fmt++;
        char pad = ' ';
        int width = 0, lng = 0;
        if (*fmt == '0') {
            pad = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');
        while (*fmt == 'l') {
            lng = 1;
            fmt++;
        }
        switch (*fmt) {
        case 'd': {
            s64 v = lng ? va_arg(ap, s64) : va_arg(ap, int);
            put_num(put, ctx, v < 0 ? -(u64)v : (u64)v, 10, width, pad, v < 0);
            break;
        }
        case 'u':
            put_num(put, ctx, lng ? va_arg(ap, u64) : va_arg(ap, u32), 10, width, pad, 0);
            break;
        case 'x':
            put_num(put, ctx, lng ? va_arg(ap, u64) : va_arg(ap, u32), 16, width, pad, 0);
            break;
        case 'p':
            put('0', ctx);
            put('x', ctx);
            put_num(put, ctx, va_arg(ap, u64), 16, 0, pad, 0);
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            int n = 0;
            if (!s)
                s = "(null)";
            for (; *s; s++, n++)
                put(*s, ctx);
            for (; n < width; n++)      /* strings are left-justified */
                put(' ', ctx);
            break;
        }
        case 'c':
            put((char)va_arg(ap, int), ctx);
            break;
        case '%':
            put('%', ctx);
            break;
        case 0:
            return;
        default:
            put('%', ctx);
            put(*fmt, ctx);
        }
    }
}

static void console_put(char c, void *ctx)
{
    (void)ctx;
    uart_putc(c);
    fb_putc(c);
}

/* Output goes to both the serial port and the screen. Interrupts stay off
 * for the whole message so two tasks cannot interleave their text. */
void kprintf(const char *fmt, ...)
{
    va_list ap;
    u64 f = irq_save();

    va_start(ap, fmt);
    kvfmt(console_put, 0, fmt, ap);
    va_end(ap);
    irq_restore(f);
}

void kputs(const char *s)
{
    kprintf("%s", s);
}

struct sbuf {
    char *p, *end;
    int n;
};

static void sbuf_put(char c, void *ctx)
{
    struct sbuf *b = ctx;
    if (b->p < b->end)
        *b->p++ = c;
    b->n++;
}

int ksnprintf(char *buf, u64 size, const char *fmt, ...)
{
    struct sbuf b = { buf, buf + size - 1, 0 };
    va_list ap;

    va_start(ap, fmt);
    kvfmt(sbuf_put, &b, fmt, ap);
    va_end(ap);
    *b.p = 0;
    return b.n;
}

void panic(const char *msg)
{
    irq_save();
    kprintf("\nKERNEL PANIC: %s\nSystem halted.\n", msg);
    for (;;)
        asm volatile("wfi");
}
