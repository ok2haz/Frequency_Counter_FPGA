/**
 * @file test_text.c
 * @brief Smoke test for text rendering with a tiny inline font (no libui).
 */

#include <prim/prim.h>
#undef NDEBUG            /* `zig cc -O2` a CMake Release ho definuji -> assert by tise nic nekontroloval */
#include <assert.h>
#include <string.h>

#define W 32
#define H 16

static prim_pixel_t buf[W * H];
static prim_fb_t fb;

/* 'X' (0x58): 4x4 fully-opaque box, bpp8. 'Y' (0x59) = slozeny znak: zaklad 'X' + pruh 4x1 o dva
 * pixely nad nim (sdili tytez bajty obrazku, jina vyska). 'Z' (0x5A) = slozeny ze slozeneho 'Y'. */
static const uint8_t glyph_bmp[16] = {
    255, 255, 255, 255,  255, 255, 255, 255,
    255, 255, 255, 255,  255, 255, 255, 255,
};
static const prim_glyph_t glyphs[3] = {
    {0x58, 0, 4, 4, 0, 4, 6, 0},   /* cp, off, w, h, ox, oy(top above baseline), adv, base */
    {0x59, 0, 4, 1, 0, 6, 7, 1},   /* base = poradi 'X' + 1 */
    {0x5A, 0, 1, 1, 5, 1, 8, 2},   /* base = poradi 'Y' + 1 */
};
static const prim_font_t font = {
    .bitmap_data = glyph_bmp, .glyphs = glyphs, .glyph_count = 3,
    .line_height = 8, .baseline = 6, .ascent = 6, .descent = 2, .bpp = 8,
};

int main(void)
{
    memset(buf, 0, sizeof(buf));
    prim_fb_init(&fb, buf, W, H, W * sizeof(prim_pixel_t));
    prim_set_target(&fb);
    prim_reset_clip();

    /* Width = advance per glyph. */
    assert(prim_text_width("XX", &font) == 12);
    assert(prim_text_width("", &font) == 0);
    assert(prim_text_height(&font) == 8);

    /* Draw 'X' at baseline y=10; glyph top = 10 - oy(4) = 6. */
    prim_color_t white = PRIM_RGB(0xFF, 0xFF, 0xFF);
    prim_draw_text((prim_point_t){2, 10}, "X", &font, white, PRIM_ALIGN_LEFT);
    assert(buf[6 * W + 2] != 0);     /* top-left of the box painted */
    assert(buf[9 * W + 5] != 0);     /* bottom-right of the 4x4 box */
    assert(buf[0] == 0);             /* origin untouched */

    /* Slozeny znak: posuv je jeho vlastni, nakresli se zaklad i zbytek, mezera mezi nimi zustane. */
    assert(prim_text_width("XYZ", &font) == 6 + 7 + 8);
    memset(buf, 0, sizeof(buf));
    prim_draw_text((prim_point_t){2, 10}, "Z", &font, white, PRIM_ALIGN_LEFT);
    assert(buf[6 * W + 2] != 0 && buf[9 * W + 5] != 0);   /* zaklad X */
    assert(buf[4 * W + 2] != 0 && buf[4 * W + 5] != 0);   /* pruh z Y */
    assert(buf[5 * W + 2] == 0);                          /* mezera */
    assert(buf[9 * W + 7] != 0);                          /* bod ze Z */

    /* Poloprusvitna barva: pixel zakladu ve slozenem znaku == pixel samotneho zakladu (nic se nemicha 2x). */
    prim_color_t half = 0x80FFFFFFu;
    memset(buf, 0, sizeof(buf));
    prim_draw_text((prim_point_t){2, 10}, "X", &font, half, PRIM_ALIGN_LEFT);
    prim_pixel_t ref = buf[7 * W + 3];
    memset(buf, 0, sizeof(buf));
    prim_draw_text((prim_point_t){2, 10}, "Z", &font, half, PRIM_ALIGN_LEFT);
    assert(ref != 0 && buf[7 * W + 3] == ref && buf[4 * W + 3] == ref);

    return 0;
}
