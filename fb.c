#include "kernel.h"
#include "font.h"

/* HDMI text console on a firmware-provided framebuffer.
 * Row 0 is a status bar; everything below it scrolls.
 *
 * The firmware does not always give what was asked for: the Pi 5 keeps the
 * monitor's native mode at 16 bits per pixel whatever we request, and echoes
 * the requested size back. So the real geometry is worked out from the pitch
 * and buffer size, which are reported truthfully. */

#ifndef FB_REQUEST_DEPTH
#define FB_REQUEST_DEPTH 32
#endif

u64 fb_addr, fb_bytes;
u32 fb_width, fb_height, fb_depth;
static u32 fb_pitch, fb_swap_rb;
static int fb_on;
static int scale, cw, ch;               /* glyph scale and cell size in pixels */
static int cols, rows, cx, cy = 1;
static u32 col_fg, col_bg, col_bar_fg, col_bar_bg;

static u32 rgb(u32 r, u32 g, u32 b)
{
    if (fb_depth == 16)
        return (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3);      /* RGB565 */
    return fb_swap_rb ? (0xff000000 | b << 16 | g << 8 | r)
                      : (0xff000000 | r << 16 | g << 8 | b);
}

static int plausible(u32 w, u32 h)
{
    return w >= 320 && h >= 200 && w >= h && w <= h * 4;
}

/* Must run before the MMU and caches are on: the firmware reads our message
 * straight from RAM. */
int fb_init(u32 width, u32 height)
{
    u32 *m = mbox_buf;

    m[0] = 35 * 4; m[1] = 0;
    m[2]  = 0x48003; m[3]  = 8; m[4]  = 8; m[5]  = width; m[6]  = height;   /* physical size */
    m[7]  = 0x48004; m[8]  = 8; m[9]  = 8; m[10] = width; m[11] = height;   /* virtual size */
    m[12] = 0x48009; m[13] = 8; m[14] = 8; m[15] = 0;     m[16] = 0;        /* offset */
    m[17] = 0x48005; m[18] = 4; m[19] = 4; m[20] = FB_REQUEST_DEPTH;        /* depth */
    m[21] = 0x48006; m[22] = 4; m[23] = 4; m[24] = 1;                       /* RGB order */
    m[25] = 0x40001; m[26] = 8; m[27] = 8; m[28] = 4096;  m[29] = 0;        /* allocate */
    m[30] = 0x40008; m[31] = 4; m[32] = 4; m[33] = 0;                       /* pitch */
    m[34] = 0;

    if (!mbox_call(m) || m[28] == 0 || m[33] == 0)
        return 0;

    u64 addr  = m[28] & 0x3fffffff;         /* strip the VideoCore bus alias */
    u32 bytes = m[29];
    u32 pitch = m[33];
    u32 w = m[5], h = m[6], depth = m[20];
    fb_swap_rb = m[24] == 1;

    /* Ask what we actually got. */
    m[0] = 17 * 4; m[1] = 0;
    m[2]  = 0x40003; m[3]  = 8; m[4]  = 0; m[5]  = 0; m[6] = 0;     /* get physical size */
    m[7]  = 0x40005; m[8]  = 4; m[9]  = 0; m[10] = 0;               /* get depth */
    m[11] = 0x40006; m[12] = 4; m[13] = 0; m[14] = 0;               /* get pixel order */
    m[15] = 0;
    if (mbox_call(m)) {
        if (m[5] && m[6]) {
            w = m[5];
            h = m[6];
        }
        if (m[10])
            depth = m[10];
        fb_swap_rb = m[14] == 1;
    }

    /* Cross-check against pitch and size, and trust those if they disagree. */
    if (bytes >= pitch && bytes / pitch < 8192)
        h = bytes / pitch;
    u32 try_depth[3] = { depth, 32, 16 };
    int ok = 0;
    for (int i = 0; i < 3 && !ok; i++) {
        u32 d = try_depth[i];
        if ((d == 16 || d == 32) && plausible(pitch / (d / 8), h)) {
            depth = d;
            w = pitch / (d / 8);
            ok = 1;
        }
    }
    if (!ok)
        return 0;

    fb_addr   = addr;
    fb_bytes  = bytes ? bytes : (u64)pitch * h;
    fb_pitch  = pitch;
    fb_width  = w;
    fb_height = h;
    fb_depth  = depth;

    scale = h / 360;                        /* about 22 text rows on any screen */
    if (scale < 1)
        scale = 1;
    cw = 8 * scale;
    ch = 16 * scale;
    cols = fb_width / cw;
    rows = fb_height / ch;

    col_fg     = rgb(0xd8, 0xde, 0xe9);
    col_bg     = rgb(0x12, 0x16, 0x1e);
    col_bar_fg = rgb(0x12, 0x16, 0x1e);
    col_bar_bg = rgb(0x8f, 0xd1, 0x8b);
    return 1;
}

/* Fill n pixels starting at pixel x of line y. */
static void span(u32 x, u32 y, u32 n, u32 color)
{
    u64 line = fb_addr + (u64)y * fb_pitch;

    if (fb_depth == 16) {
        unsigned short *p = (unsigned short *)line + x;
        while (n--)
            *p++ = (unsigned short)color;
    } else {
        u32 *p = (u32 *)line + x;
        while (n--)
            *p++ = color;
    }
}

static void glyph(int col, int row, char c, u32 fg, u32 bg)
{
    if (c < 32 || c > 126)
        c = '?';
    const u8 *g = font8x16[c - 32];

    for (int y = 0; y < 16; y++) {
        u8 bits = g[y];
        for (int sy = 0; sy < scale; sy++) {
            u32 py = row * ch + y * scale + sy;
            for (int x = 0; x < 8; x++)
                span(col * cw + x * scale, py, scale, (bits & (0x80 >> x)) ? fg : bg);
        }
    }
}

static void fill_lines(u32 y0, u32 y1, u32 color)
{
    for (u32 y = y0; y < y1 && y < fb_height; y++)
        span(0, y, fb_width, color);
}

void fb_clear(void)
{
    if (!fb_addr)
        return;
    fill_lines(0, fb_height, col_bg);
    cx = 0;
    cy = 1;
}

void fb_enable(void)
{
    if (!fb_addr)
        return;
    fb_clear();
    fb_on = 1;
}

static void scroll(void)
{
    u32 words = fb_width * (fb_depth / 8) / 4;

    for (u32 y = ch; y < (u32)(rows - 1) * ch; y++) {
        u32 *d = (u32 *)(fb_addr + (u64)y * fb_pitch);
        u32 *s = (u32 *)(fb_addr + (u64)(y + ch) * fb_pitch);
        for (u32 i = 0; i < words; i++)
            d[i] = s[i];
    }
    fill_lines((rows - 1) * ch, rows * ch, col_bg);
}

void fb_putc(char c)
{
    if (!fb_on)
        return;
    if (c == '\n') {
        cx = 0;
        cy++;
    } else if (c == '\r') {
        cx = 0;
    } else if (c == '\b') {
        if (cx > 0)
            glyph(--cx, cy, ' ', col_fg, col_bg);
    } else {
        if (cx >= cols) {
            cx = 0;
            cy++;
        }
        if (cy >= rows) {
            scroll();
            cy = rows - 1;
        }
        glyph(cx++, cy, c, col_fg, col_bg);
        return;
    }
    if (cy >= rows) {
        scroll();
        cy = rows - 1;
    }
}

/* Redraw the status bar on row 0. */
void fb_status(const char *s)
{
    if (!fb_on)
        return;
    u64 f = irq_save();
    for (int i = 0; i < cols; i++) {
        char c = *s ? *s++ : ' ';
        glyph(i, 0, c, col_bar_fg, col_bar_bg);
    }
    for (u32 y = 0; y < (u32)ch; y++)       /* any leftover pixels right of the last column */
        span(cols * cw, y, fb_width - cols * cw, col_bar_bg);
    irq_restore(f);
}
