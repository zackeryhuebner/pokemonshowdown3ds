/* Drawing interface: citro2d on the 3DS, a recorder on the PC. Colors are 0xRRGGBBAA. */
#ifndef GFX_H
#define GFX_H
#include <stdint.h>

#define TOP_W 400
#define BOT_W 320
#define SCREEN_H 240

typedef enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT } Align;

void g_screen(int bottom);
void g_rect(float x, float y, float w, float h, uint32_t color);
void g_grad(float x, float y, float w, float h, uint32_t top, uint32_t bottom);
void g_ellipse(float x, float y, float w, float h, uint32_t color);
/* y is the top of the line; px is the line height */
void g_text(float x, float y, float px, uint32_t color, Align align, const char *s);
float g_text_width(float px, const char *s);
void *g_tex_create(const unsigned char *rgba, int w, int h);
void g_tex_free(void *tex);
/* 16-bit RGBA5551 textures for animation frames, updated in place */
void *g_tex_create16(int w, int h);
void g_tex_update16(void *tex, const uint16_t *rgba5551, int w, int h);
void g_tri(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t color);
/* dim: 0 normal, 1 darkened */
void g_image(void *tex, float x, float y, float w, float h, int dim);
/* the part (u0,v0)-(u1,v1) of an image, as fractions of its size, drawn at x,y,w,h with an opacity */
void g_image_part(void *tex, float u0, float v0, float u1, float v1, float x, float y, float w, float h, float alpha);
#endif
