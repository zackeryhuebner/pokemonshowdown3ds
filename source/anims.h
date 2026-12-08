/* The website's battle animations, recorded by tools/gen-anims.js into romfs/anims.bin, and the
   website's scene geometry (BattleScene.pos) to place them. Portable: no drawing here. */
#ifndef ANIMS_H
#define ANIMS_H
#include <stdbool.h>
#include <stdint.h>

/* who does what to whom: the recordings come in these arrangements */
typedef enum {
	AV_NEAR_FAR, AV_FAR_NEAR, AV_NEAR_ALLY, AV_FAR_ALLY, AV_SELF_NEAR, AV_SELF_FAR, AV_SPREAD_NEAR, AV_SPREAD_FAR, AV_COUNT
} AnimVariant;

/* a rectangle in the website's 640x360 battle frame */
typedef struct { float left, top, width, height, opacity; } AnimRect;

/* one participant: its place in the scene and its sprite's size */
typedef struct { float x, y, z, w, h; } AnimPart;

typedef enum { ABG_COLOR, ABG_GRADIENT, ABG_IMAGE } AnimBgKind;
typedef struct { AnimBgKind kind; uint32_t c1, c2; int stop; char path[64]; } AnimBg;

typedef struct AnimRec AnimRec;

bool anims_open(const char *path);
void anims_close(void);
/* "thunderbolt", "solarbeam:prepare", "status:brn", "other:heal", "fx:summon"; -1 if none */
int anims_find(const char *name);
/* ms, or -1 when that recording doesn't exist */
int anims_duration(int id, AnimVariant v);
const AnimRec *anims_get(int id, AnimVariant v);

/* where an effect image is at time t (ms); false while it isn't there */
int anims_elements(const AnimRec *r);
bool anims_element(const AnimRec *r, int i, const AnimPart *parts, float t, AnimRect *out, int *fx);
/* a participant's sprite at time t; false when the recording doesn't move it then */
bool anims_mon(const AnimRec *r, int p, const AnimPart *parts, float t, AnimRect *out);
/* background flashes */
int anims_backgrounds(const AnimRec *r);
bool anims_background(const AnimRec *r, int i, float t, const AnimBg **bg, float *opacity);
/* the backdrop's vertical offset (Earthquake shakes it) */
float anims_shake(const AnimRec *r, float t);

/* effect images: "fx/fireball.png", "@1" (participant 1's own sprite), "#sidecondition-reflect" (a box) */
const char *anims_fx_path(int fx);
int anims_fx_count(void);
/* image backgrounds the animations use ("" for colors and gradients) */
int anims_bg_count(void);
const char *anims_bg_path(int i);
const char *anims_name(int id);

/* BattleScene.pos: a scene location as a rectangle in the frame. gen5: Pokemon sprites' scaling */
AnimRect anims_pos(float x, float y, float z, float scale, float xscale, float yscale, float opacity,
	float w, float h, float yoff, bool gen5);
/* where the website puts a Pokemon (PokemonSprite.recalculatePos): far = the opponent's side */
void anims_place(bool far, int slot, int per, float *x, float *y, float *z);
#endif
