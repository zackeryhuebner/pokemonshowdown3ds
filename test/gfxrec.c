/* PC stand-in for gfx.h: records draw calls so test/render.py can draw a picture. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "gfx.h"

FILE *gfxrec_out;   /* set by the test; NULL draws nothing */
static int next_tex = 1;
typedef struct { int id, w, h; unsigned char *px; bool dirty; } Tex;

void g_screen(int bottom) { if (gfxrec_out) fprintf(gfxrec_out, "S %d\n", bottom); }
void g_rect(float x, float y, float w, float h, uint32_t c) { if (gfxrec_out) fprintf(gfxrec_out, "R %g %g %g %g %08x\n", x, y, w, h, c); }
void g_grad(float x, float y, float w, float h, uint32_t a, uint32_t b) { if (gfxrec_out) fprintf(gfxrec_out, "G %g %g %g %g %08x %08x\n", x, y, w, h, a, b); }
void g_ellipse(float x, float y, float w, float h, uint32_t c) { if (gfxrec_out) fprintf(gfxrec_out, "E %g %g %g %g %08x\n", x, y, w, h, c); }
/* close to the 3DS system font's average advance */
float g_text_width(float px, const char *s) { return px * 0.52f * (float)strlen(s); }
void g_text(float x, float y, float px, uint32_t c, Align a, const char *s) {
	if (gfxrec_out) fprintf(gfxrec_out, "T %g %g %g %08x %d %s\n", x, y, px, c, (int)a, s);
}
void *g_tex_create(const unsigned char *rgba, int w, int h) {
	Tex *t = malloc(sizeof *t);
	if (!t) return NULL;
	*t = (Tex){next_tex++, w, h, NULL, false};
	char path[64];
	snprintf(path, sizeof path, "/tmp/gfxrec/%d.rgba", t->id);
	FILE *f = fopen(path, "wb");
	if (f) { fwrite(rgba, 4, (size_t)w * h, f); fclose(f); }
	return t;
}
void g_tex_free(void *tex) { if (tex) free(((Tex *)tex)->px); free(tex); }
void *g_tex_create16(int w, int h) {
	Tex *t = malloc(sizeof *t);
	if (!t) return NULL;
	*t = (Tex){next_tex++, w, h, calloc((size_t)w * h, 4), true};
	return t;
}
void g_tex_update16(void *tex, const uint16_t *src, int w, int h) {
	Tex *t = tex;
	if (!t->px) return;
	for (int y = 0; y < h && y < t->h; y++)
		for (int x = 0; x < w && x < t->w; x++) {
			uint16_t v = src[y * w + x];
			unsigned char *px = t->px + ((size_t)y * t->w + x) * 4;
			px[0] = (unsigned char)((v >> 11) << 3);
			px[1] = (unsigned char)(((v >> 6) & 31) << 3);
			px[2] = (unsigned char)(((v >> 1) & 31) << 3);
			px[3] = v & 1 ? 255 : 0;
		}
	t->dirty = true;
}
void g_tri(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c) {
	if (gfxrec_out) fprintf(gfxrec_out, "P %g %g %g %g %g %g %08x\n", x1, y1, x2, y2, x3, y3, c);
}
static void save_px(Tex *t) {
	if (gfxrec_out && t->px && t->dirty) { /* a 16-bit texture: save the pixels it has now */
		char path[64];
		snprintf(path, sizeof path, "/tmp/gfxrec/%d.rgba", t->id);
		FILE *f = fopen(path, "wb");
		if (f) { fwrite(t->px, 4, (size_t)t->w * t->h, f); fclose(f); t->dirty = false; }
	}
}
void g_image(void *tex, float x, float y, float w, float h, int dim) {
	Tex *t = tex;
	save_px(t);
	if (gfxrec_out) fprintf(gfxrec_out, "I %d %d %d %g %g %g %g %d\n", t->id, t->w, t->h, x, y, w, h, dim);
}
void g_image_part(void *tex, float u0, float v0, float u1, float v1, float x, float y, float w, float h, float alpha) {
	Tex *t = tex;
	if (w <= 0 || h <= 0 || alpha <= 0) return;
	save_px(t);
	if (gfxrec_out) fprintf(gfxrec_out, "J %d %d %d %g %g %g %g %g %g %g %g %g\n", t->id, t->w, t->h, u0, v0, u1, v1, x, y, w, h, alpha);
}
