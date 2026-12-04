/* Bake the desktop menu faces on the build host. The Vita only uploads an atlas. */
#include <ft2build.h>
#include FT_FREETYPE_H
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc != 4) return 1;
    FT_Library lib;
    FT_Face face;
    unsigned px = (unsigned)atoi(argv[2]);
    if (!px || px > 64 || FT_Init_FreeType(&lib) || FT_New_Face(lib, argv[1], 0, &face) ||
        FT_Set_Pixel_Sizes(face, 0, px)) return 1;
    FILE *out = fopen(argv[3], "wb");
    if (!out) return 1;
    fputc(px, out);
    for (int c = 32; c < 127; ++c) {
        if (FT_Load_Char(face, c, FT_LOAD_RENDER)) return 1;
        FT_GlyphSlot g = face->glyph;
        FT_Bitmap *b = &g->bitmap;
        if (b->width > 64 || b->rows > 64 || b->pixel_mode != FT_PIXEL_MODE_GRAY) return 1;
        unsigned char metrics[] = { b->width, b->rows, g->bitmap_left + 64,
                                    g->bitmap_top + 64, (g->advance.x + 32) / 64 };
        if (fwrite(metrics, 1, sizeof(metrics), out) != sizeof(metrics)) return 1;
        for (unsigned y = 0; y < b->rows; ++y)
            if (fwrite(b->buffer + y*b->pitch, 1, b->width, out) != b->width) return 1;
    }
    FT_Done_Face(face);
    FT_Done_FreeType(lib);
    return fclose(out) != 0;
}
