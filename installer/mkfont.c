/* Runs on the PC: turns Roboto (Apache 2.0) into font.h, so that the Kindle program needs no font library.
   mkfont Regular.ttf Bold.ttf > font.h */
#include <stdio.h>
#include <ft2build.h>
#include FT_FREETYPE_H
int main(int c, char **v)
{
	static const struct { int file, px; const char *name; } F[] = { {1, 38, "f_text"}, {1, 31, "f_small"}, {2, 42, "f_bold"}, {2, 64, "f_title"} };
	FT_Library l; FT_Face f;
	if (c != 3 || FT_Init_FreeType(&l)) return 1;
	puts("struct glyph { short w, h, x, y, adv; int at; };\nstruct font { int px, asc; const struct glyph *g; const unsigned char *d; };");
	for (int i = 0; i < 4; i++) {
		int at = 0;
		if (FT_New_Face(l, v[F[i].file], 0, &f) || FT_Set_Pixel_Sizes(f, 0, F[i].px)) return 1;
		printf("static const unsigned char %s_d[] = {", F[i].name);
		for (int ch = 32; ch < 127; ch++) {
			if (FT_Load_Char(f, ch, FT_LOAD_RENDER)) return 1;
			FT_Bitmap *b = &f->glyph->bitmap;
			for (unsigned y = 0; y < b->rows; y++) for (unsigned x = 0; x < b->width; x++) printf("%d,", b->buffer[y * b->pitch + x]);
		}
		printf("0};\nstatic const struct glyph %s_g[] = {", F[i].name);
		for (int ch = 32; ch < 127; ch++) {
			FT_Load_Char(f, ch, FT_LOAD_RENDER);
			FT_GlyphSlot g = f->glyph;
			printf("{%d,%d,%d,%d,%d,%d},", g->bitmap.width, g->bitmap.rows, g->bitmap_left, g->bitmap_top, (int)(g->advance.x >> 6), at);
			at += g->bitmap.width * g->bitmap.rows;
		}
		printf("};\nstatic const struct font %s = {%d,%d,%s_g,%s_d};\n", F[i].name, F[i].px, (int)(f->size->metrics.ascender >> 6), F[i].name, F[i].name);
	}
	return 0;
}
