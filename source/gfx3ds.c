/* citro2d implementation of gfx.h */
#include <3ds.h>
#include <citro2d.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"
#include "gfx3ds.h"

static float LINE_PX = 30.0f; /* height of the system font at scale 1 */
static float advance[128];     /* glyph widths at scale 1 */

typedef struct { C3D_Tex tex; Tex3DS_SubTexture sub; } Texture;

static C3D_RenderTarget *target[2];
static C2D_TextBuf text_buf;

bool gfx3ds_init(void) {
	if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) return false;
	if (!C2D_Init(8192)) return false;
	C2D_Prepare();
	fontEnsureMapped();
	LINE_PX = fontGetInfo(NULL)->lineFeed;
	for (int ch = 32; ch < 128; ch++) {
		charWidthInfo_s *w = fontGetCharWidthInfo(NULL, fontGlyphIndexFromCodePoint(NULL, (u32)ch));
		advance[ch] = w ? w->charWidth : LINE_PX / 2;
	}
	target[0] = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	target[1] = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
	text_buf = C2D_TextBufNew(8192);
	return target[0] && target[1] && text_buf;
}

void gfx3ds_exit(void) {
	if (text_buf) C2D_TextBufDelete(text_buf);
	C2D_Fini();
	C3D_Fini();
}

void gfx3ds_begin(void) {
	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	C2D_TextBufClear(text_buf);
	for (int i = 0; i < 2; i++) C2D_TargetClear(target[i], C2D_Color32(0, 0, 0, 255));
}

void gfx3ds_end(void) { C3D_FrameEnd(0); }

static u32 rgba(uint32_t c) { return C2D_Color32(c >> 24, (c >> 16) & 255, (c >> 8) & 255, c & 255); }

void g_screen(int bottom) { C2D_SceneBegin(target[bottom != 0]); }
void g_rect(float x, float y, float w, float h, uint32_t c) {
	if (w > 0 && h > 0) C2D_DrawRectSolid(x, y, 0.5f, w, h, rgba(c));
}
void g_grad(float x, float y, float w, float h, uint32_t a, uint32_t b) {
	C2D_DrawRectangle(x, y, 0.5f, w, h, rgba(a), rgba(a), rgba(b), rgba(b));
}
void g_ellipse(float x, float y, float w, float h, uint32_t c) { C2D_DrawEllipseSolid(x, y, 0.5f, w, h, rgba(c)); }

static bool parse(C2D_Text *t, const char *s) {
	if (!s[0] || C2D_TextBufGetNumGlyphs(text_buf) + strlen(s) >= 8192) return false;
	C2D_TextParse(t, text_buf, s);
	return true;
}

/* summed from a table, because it runs many times per frame */
float g_text_width(float px, const char *s) {
	float w = 0;
	for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
		if (*p < 128) w += *p >= 32 ? advance[*p] : 0;
		else if ((*p & 0xC0) != 0x80) w += LINE_PX * 0.6f; /* other characters: an estimate */
	}
	return w * px / LINE_PX;
}

void g_text(float x, float y, float px, uint32_t color, Align align, const char *s) {
	C2D_Text t;
	if (!parse(&t, s)) return;
	C2D_TextOptimize(&t);
	u32 flags = C2D_WithColor;
	if (align == ALIGN_CENTER) flags |= C2D_AlignCenter;
	if (align == ALIGN_RIGHT) flags |= C2D_AlignRight;
	C2D_DrawText(&t, flags, x, y, 0.5f, px / LINE_PX, px / LINE_PX, rgba(color));
}

void *g_tex_create(const unsigned char *src, int w, int h) {
	int tw = 8, th = 8;
	while (tw < w) tw *= 2;
	while (th < h) th *= 2;
	Texture *t = calloc(1, sizeof *t);
	if (!t || !C3D_TexInit(&t->tex, tw, th, GPU_RGBA8)) { free(t); return NULL; }
	u8 *dst = t->tex.data;
	memset(dst, 0, (size_t)tw * th * 4);
	/* the GPU wants 8x8 tiles in Morton order, with bytes as ABGR */
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			int morton = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3);
			u8 *d = dst + ((((y >> 3) * (tw >> 3) + (x >> 3)) << 6) + morton) * 4;
			const unsigned char *s = src + (y * w + x) * 4;
			d[0] = s[3];
			d[1] = s[2];
			d[2] = s[1];
			d[3] = s[0];
		}
	}
	C3D_TexFlush(&t->tex);
	C3D_TexSetFilter(&t->tex, GPU_LINEAR, GPU_LINEAR);
	t->sub = (Tex3DS_SubTexture){(u16)w, (u16)h, 0.0f, 1.0f, (float)w / tw, 1.0f - (float)h / th};
	return t;
}

void *g_tex_create16(int w, int h) {
	int tw = 8, th = 8;
	while (tw < w) tw *= 2;
	while (th < h) th *= 2;
	Texture *t = calloc(1, sizeof *t);
	if (!t || !C3D_TexInit(&t->tex, tw, th, GPU_RGBA5551)) { free(t); return NULL; }
	memset(t->tex.data, 0, (size_t)tw * th * 2);
	C3D_TexSetFilter(&t->tex, GPU_NEAREST, GPU_NEAREST);
	t->sub = (Tex3DS_SubTexture){(u16)w, (u16)h, 0.0f, 1.0f, (float)w / tw, 1.0f - (float)h / th};
	return t;
}

void g_tex_update16(void *tex, const uint16_t *src, int w, int h) {
	Texture *t = tex;
	int tw = t->tex.width;
	u16 *dst = t->tex.data;
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			int morton = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3);
			dst[(((y >> 3) * (tw >> 3) + (x >> 3)) << 6) + morton] = src[y * w + x];
		}
	}
	C3D_TexFlush(&t->tex);
}

void g_tri(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c) {
	C2D_DrawTriangle(x1, y1, rgba(c), x2, y2, rgba(c), x3, y3, rgba(c), 0.5f);
}

void g_tex_free(void *tex) {
	Texture *t = tex;
	C3D_TexDelete(&t->tex);
	free(t);
}

void g_image(void *tex, float x, float y, float w, float h, int dim) {
	Texture *t = tex;
	C2D_Image img = {&t->tex, &t->sub};
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(40, 40, 40, 255), 0.65f);
	C2D_DrawImageAt(img, x, y, 0.5f, dim ? &tint : NULL, w / t->sub.width, h / t->sub.height);
}

void g_image_part(void *tex, float u0, float v0, float u1, float v1, float x, float y, float w, float h, float alpha) {
	Texture *t = tex;
	if (w <= 0 || h <= 0 || alpha <= 0) return;
	float sw = t->sub.right - t->sub.left, sh = t->sub.top - t->sub.bottom;
	Tex3DS_SubTexture sub = {(u16)((u1 - u0) * t->sub.width), (u16)((v1 - v0) * t->sub.height),
		t->sub.left + u0 * sw, t->sub.top - v0 * sh, t->sub.left + u1 * sw, t->sub.top - v1 * sh};
	if (!sub.width || !sub.height) return;
	C2D_Image img = {&t->tex, &sub};
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha > 1 ? 1 : alpha);
	C2D_DrawImageAt(img, x, y, 0.5f, alpha < 1 ? &tint : NULL, w / sub.width, h / sub.height);
}
