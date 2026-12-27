// Software renderer for the GPU command stream.
#include "psx.h"
#include <stdio.h>
#include <string.h>

typedef struct Vertex {
    int x, y, r, g, b, u, v;
} Vertex;

typedef struct Paint {
    bool textured, blend, raw;
    int clut_x, clut_y;
} Paint;

static uint16_t *pixel(Gpu *gpu, int x, int y)
{
    return &gpu->vram[(y & 511) * 1024 + (x & 1023)];
}

static int clamp(int value, int limit)
{
    return value < 0 ? 0 : (value > limit ? limit : value);
}

static uint16_t texel(Gpu *gpu, const Paint *paint, int u, int v)
{
    int base_x = (gpu->page & 15) * 64;
    int base_y = ((gpu->page >> 4) & 1) * 256;
    int depth = (gpu->page >> 7) & 3;

    u &= 255;
    v &= 255;

    if (depth == 0) {
        int index = (*pixel(gpu, base_x + u / 4, base_y + v) >> (4 * (u & 3))) & 15;
        return *pixel(gpu, paint->clut_x + index, paint->clut_y);
    }

    if (depth == 1) {
        int index = (*pixel(gpu, base_x + u / 2, base_y + v) >> (8 * (u & 1))) & 255;
        return *pixel(gpu, paint->clut_x + index, paint->clut_y);
    }

    return *pixel(gpu, base_x + u, base_y + v);
}

static void plot(Gpu *gpu, const Paint *paint, int x, int y, int r, int g, int b, int u, int v)
{
    if (x < gpu->left || x > gpu->right || y < gpu->top || y > gpu->bottom)
        return;

    bool blend = paint->blend;

    if (paint->textured) {
        uint16_t color = texel(gpu, paint, u, v);

        if (!color)
            return;

        blend = blend && (color & 0x8000u);
        int tr = color & 31, tg = (color >> 5) & 31, tb = (color >> 10) & 31;

        if (paint->raw) {
            r = tr << 3;
            g = tg << 3;
            b = tb << 3;
        } else {
            r = clamp(tr * r / 16, 255);
            g = clamp(tg * g / 16, 255);
            b = clamp(tb * b / 16, 255);
        }
    }

    int out[3] = { r >> 3, g >> 3, b >> 3 };
    uint16_t *target = pixel(gpu, x, y);

    if (blend) {
        int back[3] = { *target & 31, (*target >> 5) & 31, (*target >> 10) & 31 };

        for (int i = 0; i < 3; i++) {
            switch ((gpu->page >> 5) & 3) {
            case 0: out[i] = (back[i] + out[i]) / 2; break;
            case 1: out[i] = clamp(back[i] + out[i], 31); break;
            case 2: out[i] = clamp(back[i] - out[i], 31); break;
            default: out[i] = clamp(back[i] + out[i] / 4, 31); break;
            }
        }
    }

    *target = (uint16_t)(out[0] | (out[1] << 5) | (out[2] << 10));
}

static int64_t edge(const Vertex *a, const Vertex *b, int x, int y)
{
    return (int64_t)(b->x - a->x) * (y - a->y) - (int64_t)(b->y - a->y) * (x - a->x);
}

static int top_left(const Vertex *a, const Vertex *b)
{
    return (a->y == b->y && b->x > a->x) || b->y < a->y;
}

// Fills a triangle with interpolated color and texture coordinates.
static void triangle(Gpu *gpu, const Paint *paint, Vertex a, Vertex b, Vertex c)
{
    int64_t area = edge(&a, &b, c.x, c.y);

    if (!area)
        return;

    if (area < 0) {
        Vertex swap = b;
        b = c;
        c = swap;
        area = -area;
    }

    int min_x = a.x < b.x ? a.x : b.x, max_x = a.x > b.x ? a.x : b.x;
    int min_y = a.y < b.y ? a.y : b.y, max_y = a.y > b.y ? a.y : b.y;
    min_x = c.x < min_x ? c.x : min_x;
    max_x = c.x > max_x ? c.x : max_x;
    min_y = c.y < min_y ? c.y : min_y;
    max_y = c.y > max_y ? c.y : max_y;

    if (max_x - min_x > 1023 || max_y - min_y > 511)
        return;

    min_x = min_x < gpu->left ? gpu->left : min_x;
    max_x = max_x > gpu->right ? gpu->right : max_x;
    min_y = min_y < gpu->top ? gpu->top : min_y;
    max_y = max_y > gpu->bottom ? gpu->bottom : max_y;

    for (int y = min_y; y <= max_y; y++) {
        for (int x = min_x; x <= max_x; x++) {
            int64_t wa = edge(&b, &c, x, y), wb = edge(&c, &a, x, y), wc = edge(&a, &b, x, y);

            if (wa + (top_left(&b, &c) ? 0 : -1) < 0 || wb + (top_left(&c, &a) ? 0 : -1) < 0
                || wc + (top_left(&a, &b) ? 0 : -1) < 0)
                continue;

#define MIX(field) (int)((wa * a.field + wb * b.field + wc * c.field) / area)
            plot(gpu, paint, x, y, MIX(r), MIX(g), MIX(b), MIX(u), MIX(v));
#undef MIX
        }
    }
}

static int signed11(uint32_t value)
{
    return (int)((value & 0x7FFu) ^ 0x400u) - 0x400;
}

static void set_color(Vertex *vertex, uint32_t word)
{
    vertex->r = word & 255;
    vertex->g = (word >> 8) & 255;
    vertex->b = (word >> 16) & 255;
}

static void set_position(const Gpu *gpu, Vertex *vertex, uint32_t word)
{
    vertex->x = signed11(word) + gpu->offset_x;
    vertex->y = signed11(word >> 16) + gpu->offset_y;
}

static void polygon(Gpu *gpu)
{
    uint32_t *f = gpu->fifo;
    uint32_t code = f[0] >> 24;
    bool shaded = code & 16, textured = code & 4;
    int count = (code & 8) ? 4 : 3;
    Paint paint = { textured, code & 2, textured && (code & 1), 0, 0 };
    Vertex v[4] = { 0 };
    int at = 0;
    uint32_t color = f[0];

    for (int i = 0; i < count; i++) {
        if (shaded)
            color = f[at++];
        else if (i == 0)
            at++;
        set_color(&v[i], color);
        set_position(gpu, &v[i], f[at++]);

        if (textured) {
            v[i].u = f[at] & 255;
            v[i].v = (f[at] >> 8) & 255;

            if (i == 0) {
                paint.clut_x = ((f[at] >> 16) & 63) * 16;
                paint.clut_y = (f[at] >> 22) & 511;
            } else if (i == 1) {
                gpu->page = (gpu->page & ~0x1FFu) | ((f[at] >> 16) & 0x1FFu);
            }
            at++;
        }
    }

    triangle(gpu, &paint, v[0], v[1], v[2]);

    if (count == 4)
        triangle(gpu, &paint, v[1], v[2], v[3]);
}

static void rectangle(Gpu *gpu)
{
    uint32_t *f = gpu->fifo;
    uint32_t code = f[0] >> 24;
    bool textured = code & 4;
    Paint paint = { textured, code & 2, textured && (code & 1), 0, 0 };
    Vertex origin = { 0 };
    int at = 2, width, height;

    set_color(&origin, f[0]);
    set_position(gpu, &origin, f[1]);

    if (textured) {
        origin.u = f[at] & 255;
        origin.v = (f[at] >> 8) & 255;
        paint.clut_x = ((f[at] >> 16) & 63) * 16;
        paint.clut_y = (f[at] >> 22) & 511;
        at++;
    }

    switch ((code >> 3) & 3) {
    case 0: width = f[at] & 1023; height = (f[at] >> 16) & 511; break;
    case 1: width = height = 1; break;
    case 2: width = height = 8; break;
    default: width = height = 16; break;
    }

    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            plot(gpu, &paint, origin.x + x, origin.y + y, origin.r, origin.g, origin.b, origin.u + x, origin.v + y);
}

static int length_of(uint32_t code)
{
    if (code == 0x02u)
        return 3;

    if (code >= 0x20u && code < 0x40u) {
        int vertices = (code & 8u) ? 4 : 3;
        return 1 + vertices * ((code & 4u) ? 2 : 1) + ((code & 16u) ? vertices - 1 : 0);
    }

    if (code >= 0x40u && code < 0x60u)
        return (code & 16u) ? 4 : 3;

    if (code >= 0x60u && code < 0x80u)
        return 2 + ((code & 4u) ? 1 : 0) + (((code >> 3) & 3u) ? 0 : 1);

    if (code >= 0x80u && code < 0xA0u)
        return 4;

    if (code >= 0xA0u && code < 0xE0u)
        return 3;

    return 1;
}

static void execute(Gpu *gpu)
{
    uint32_t *f = gpu->fifo;
    uint32_t code = f[0] >> 24;

    gpu->commands++;

    if (code == 0x02u) {
        int x0 = f[1] & 0x3F0, y0 = (f[1] >> 16) & 511;
        int width = ((f[2] & 0x3FF) + 15) & ~15, height = (f[2] >> 16) & 511;
        Vertex color = { 0 };
        set_color(&color, f[0]);
        uint16_t value = (uint16_t)((color.r >> 3) | ((color.g >> 3) << 5) | ((color.b >> 3) << 10));

        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
                *pixel(gpu, x0 + x, y0 + y) = value;
    } else if (code >= 0x20u && code < 0x40u) {
        polygon(gpu);
    } else if (code >= 0x60u && code < 0x80u) {
        rectangle(gpu);
    } else if (code >= 0x80u && code < 0xA0u) {
        int width = (int)(((f[3] & 0xFFFF) - 1) & 1023) + 1;
        int height = (int)(((f[3] >> 16) - 1) & 511) + 1;

        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
                *pixel(gpu, (int)(f[2] & 1023) + x, (int)((f[2] >> 16) & 511) + y) =
                    *pixel(gpu, (int)(f[1] & 1023) + x, (int)((f[1] >> 16) & 511) + y);
    } else if (code >= 0xA0u && code < 0xC0u) {
        gpu->load_x = f[1] & 1023;
        gpu->load_y = (f[1] >> 16) & 511;
        gpu->load_width = (((f[2] & 0xFFFF) - 1) & 1023) + 1;
        gpu->load_height = (((f[2] >> 16) - 1) & 511) + 1;
        gpu->load_pos = 0;
        gpu->load_left = gpu->load_width * gpu->load_height;
    } else if (code == 0xE1u) {
        gpu->page = f[0] & 0x3FFFu;
    } else if (code == 0xE3u) {
        gpu->left = f[0] & 1023;
        gpu->top = (f[0] >> 10) & 511;
    } else if (code == 0xE4u) {
        gpu->right = f[0] & 1023;
        gpu->bottom = (f[0] >> 10) & 511;
    } else if (code == 0xE5u) {
        gpu->offset_x = signed11(f[0]);
        gpu->offset_y = signed11(f[0] >> 11);
    }
}

void gpu_gp0(Gpu *gpu, uint32_t word)
{
    if (gpu->load_left) {
        for (int half = 0; half < 2 && gpu->load_left; half++) {
            *pixel(gpu, (int)(gpu->load_x + gpu->load_pos % gpu->load_width),
                   (int)(gpu->load_y + gpu->load_pos / gpu->load_width)) = (uint16_t)(word >> (16 * half));
            gpu->load_pos++;
            gpu->load_left--;
        }
        return;
    }

    if (gpu->polyline) {
        if ((word & 0xF000F000u) == 0x50005000u)
            gpu->polyline = false;
        return;
    }

    gpu->fifo[gpu->fifo_count++] = word;

    uint32_t code = gpu->fifo[0] >> 24;

    if (gpu->fifo_count < length_of(code))
        return;

    execute(gpu);
    gpu->fifo_count = 0;
    gpu->polyline = code >= 0x40u && code < 0x60u && (code & 8u);
}

void gpu_gp1(Gpu *gpu, uint32_t word)
{
    switch (word >> 24) {
    case 0x00:
        gpu->fifo_count = 0;
        gpu->load_left = 0;
        gpu->display_x = gpu->display_y = 0;
        break;
    case 0x01:
        gpu->fifo_count = 0;
        gpu->load_left = 0;
        break;
    case 0x05:
        gpu->display_x = word & 1023;
        gpu->display_y = (word >> 10) & 511;
        break;
    case 0x08:
        gpu->display_mode = word & 255;
        break;
    default:
        break;
    }
}

bool gpu_save(const Gpu *gpu, const char *path, bool whole)
{
    static const int widths[4] = { 256, 320, 512, 640 };
    int width = whole ? 1024 : ((gpu->display_mode & 64) ? 368 : widths[gpu->display_mode & 3]);
    int height = whole ? 512 : ((gpu->display_mode & 4) ? 480 : 240);
    int x0 = whole ? 0 : (int)gpu->display_x, y0 = whole ? 0 : (int)gpu->display_y;
    FILE *file = fopen(path, "wb");

    if (!file)
        return false;

    fprintf(file, "P6\n%d %d\n255\n", width, height);

    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const uint16_t *row = &gpu->vram[((y0 + y) & 511) * 1024];

            if (!whole && (gpu->display_mode & 16)) {
                for (int i = 0; i < 3; i++) {
                    int at = x * 3 + i;
                    fputc((row[(x0 + at / 2) & 1023] >> (8 * (at & 1))) & 255, file);
                }
            } else {
                uint16_t color = row[(x0 + x) & 1023];
                fputc((color & 31) << 3, file);
                fputc(((color >> 5) & 31) << 3, file);
                fputc(((color >> 10) & 31) << 3, file);
            }
        }
    }

    fclose(file);
    return true;
}
