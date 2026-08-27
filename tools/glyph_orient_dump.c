#include "font_orient.h"
#include <stddef.h>
#include <stdio.h>
#include <stdint.h>

static const uint16_t CJK_CPS[] = {0x4E0B, 0x624B, 0x626B, 0x7528, 0x914D};
static const char ASCII_CHARS[] = {'4', 'F', 'L'};

static const uint16_t *cjk_bits(uint16_t cp)
{
    for (int i = 0; i < CJK_GLYPH_COUNT; i++) {
        if (CJK_GLYPHS[i].cp == cp) {
            return CJK_GLYPHS[i].bits;
        }
    }
    return NULL;
}

static void dump_ascii(char ch)
{
    const unsigned idx = (unsigned char)ch;
    printf("ASCII %c\n", ch);
    for (int gy = 0; gy < FONT_ASCII_H; gy++) {
        for (int gx = 0; gx < FONT_ASCII_W; gx++) {
            putchar(font_ascii_pixel(FONT_5X7[idx], gx, gy) ? '#' : '.');
        }
        putchar('\n');
    }
}

static void dump_cjk(uint16_t cp)
{
    const uint16_t *bits = cjk_bits(cp);
    printf("CJK %04X\n", cp);
    if (bits == NULL) {
        fprintf(stderr, "missing CJK U+%04X\n", cp);
        return;
    }
    for (int gy = 0; gy < CJK_GLYPH_SIZE; gy++) {
        for (int gx = 0; gx < CJK_GLYPH_SIZE; gx++) {
            putchar(font_cjk_pixel(bits, gx, gy) ? '#' : '.');
        }
        putchar('\n');
    }
}

int main(void)
{
    for (size_t i = 0; i < sizeof(ASCII_CHARS); i++) {
        dump_ascii(ASCII_CHARS[i]);
    }
    for (size_t i = 0; i < sizeof(CJK_CPS) / sizeof(CJK_CPS[0]); i++) {
        dump_cjk(CJK_CPS[i]);
    }
    return 0;
}
