/* The battle on the top screen: background, sprites, move effects, weather, hazards, badges,
   teams, the colored battle log, and the hold-Y info panel. */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "anims.h"
#include "dex.h"
#include "sprites.h"
#include "uikit.h"

#define FIELD_TOP 20.0f
#define FIELD_BOTTOM 198.0f

/* ---------------- backgrounds: the website's sets, by generation ---------------- */

static const char *const BG_THREE[] = {"fx/bg-gen3.png", "fx/bg-gen3-cave.png", "fx/bg-gen3-ocean.png", "fx/bg-gen3-sand.png", "fx/bg-gen3-forest.png", "fx/bg-gen3-arena.png"};
static const char *const BG_FOUR[] = {"fx/bg-gen4.png", "fx/bg-gen4-cave.png", "fx/bg-gen4-snow.png", "fx/bg-gen4-indoors.png", "fx/bg-gen4-water.png"};
static const char *const BG_FIVE[] = {"fx/bg-beach.png", "fx/bg-beachshore.png", "fx/bg-desert.png", "fx/bg-meadow.png", "fx/bg-thunderplains.png",
	"fx/bg-city.png", "fx/bg-earthycave.png", "fx/bg-mountain.png", "fx/bg-volcanocave.png", "fx/bg-dampcave.png", "fx/bg-forest.png",
	"fx/bg-river.png", "fx/bg-deepsea.png", "fx/bg-icecave.png", "fx/bg-route.png"};
static const char *const BG_SIX[] = {"sprites/gen6bgs/bg-aquacordetown.jpg", "sprites/gen6bgs/bg-beach.jpg", "sprites/gen6bgs/bg-city.jpg",
	"sprites/gen6bgs/bg-dampcave.jpg", "sprites/gen6bgs/bg-darkbeach.jpg", "sprites/gen6bgs/bg-darkcity.jpg", "sprites/gen6bgs/bg-darkmeadow.jpg",
	"sprites/gen6bgs/bg-deepsea.jpg", "sprites/gen6bgs/bg-desert.jpg", "sprites/gen6bgs/bg-earthycave.jpg", "sprites/gen6bgs/bg-elite4drake.jpg",
	"sprites/gen6bgs/bg-forest.jpg", "sprites/gen6bgs/bg-icecave.jpg", "sprites/gen6bgs/bg-leaderwallace.jpg", "sprites/gen6bgs/bg-library.jpg",
	"sprites/gen6bgs/bg-meadow.jpg", "sprites/gen6bgs/bg-orasdesert.jpg", "sprites/gen6bgs/bg-orassea.jpg", "sprites/gen6bgs/bg-skypillar.jpg"};
#define N(a) (int)(sizeof(a) / sizeof *(a))

const char *const BACKGROUNDS[] = {
	"sprites/gen6bgs/bg-aquacordetown.jpg", "sprites/gen6bgs/bg-beach.jpg", "sprites/gen6bgs/bg-city.jpg", "sprites/gen6bgs/bg-dampcave.jpg",
	"sprites/gen6bgs/bg-darkbeach.jpg", "sprites/gen6bgs/bg-darkcity.jpg", "sprites/gen6bgs/bg-darkmeadow.jpg", "sprites/gen6bgs/bg-deepsea.jpg",
	"sprites/gen6bgs/bg-desert.jpg", "sprites/gen6bgs/bg-earthycave.jpg", "sprites/gen6bgs/bg-elite4drake.jpg", "sprites/gen6bgs/bg-forest.jpg",
	"sprites/gen6bgs/bg-icecave.jpg", "sprites/gen6bgs/bg-leaderwallace.jpg", "sprites/gen6bgs/bg-library.jpg", "sprites/gen6bgs/bg-meadow.jpg",
	"sprites/gen6bgs/bg-orasdesert.jpg", "sprites/gen6bgs/bg-orassea.jpg", "sprites/gen6bgs/bg-skypillar.jpg",
	"fx/bg-beach.png", "fx/bg-beachshore.png", "fx/bg-desert.png", "fx/bg-meadow.png", "fx/bg-thunderplains.png", "fx/bg-city.png",
	"fx/bg-earthycave.png", "fx/bg-mountain.png", "fx/bg-volcanocave.png", "fx/bg-dampcave.png", "fx/bg-forest.png", "fx/bg-river.png",
	"fx/bg-deepsea.png", "fx/bg-icecave.png", "fx/bg-route.png",
	"fx/bg-gen4.png", "fx/bg-gen4-cave.png", "fx/bg-gen4-snow.png", "fx/bg-gen4-indoors.png", "fx/bg-gen4-water.png",
	"fx/bg-gen3.png", "fx/bg-gen3-cave.png", "fx/bg-gen3-ocean.png", "fx/bg-gen3-sand.png", "fx/bg-gen3-forest.png", "fx/bg-gen3-arena.png",
	"fx/bg-gen2.png", "fx/bg-gen1.png",
};
const int NBACKGROUNDS = N(BACKGROUNDS);

/* "sprites/gen6bgs/bg-orasdesert.jpg" -> "ORAS Desert", "fx/bg-gen4-snow.png" -> "Gen 4 Snow" */
void background_label(const char *path, char *out, size_t n) {
	static const char *const WORDS[][2] = {
		{"aquacordetown", "Aquacorde Town"}, {"darkbeach", "Dark Beach"}, {"darkcity", "Dark City"},
		{"darkmeadow", "Dark Meadow"}, {"dampcave", "Damp Cave"}, {"deepsea", "Deep Sea"}, {"earthycave", "Earthy Cave"},
		{"elite4drake", "Elite Four Drake"}, {"icecave", "Ice Cave"}, {"leaderwallace", "Leader Wallace"},
		{"orasdesert", "ORAS Desert"}, {"orassea", "ORAS Sea"}, {"skypillar", "Sky Pillar"}, {"beachshore", "Beach Shore"},
		{"thunderplains", "Thunder Plains"}, {"volcanocave", "Volcano Cave"}, {"gen1", "Gen 1"}, {"gen2", "Gen 2"},
		{"gen3", "Gen 3"}, {"gen4", "Gen 4"},
	};
	const char *slash = strrchr(path, '/');
	char base[48], label[96] = "";
	snprintf(base, sizeof base, "%s", slash ? slash + 1 : path);
	if (!strncmp(base, "bg-", 3)) memmove(base, base + 3, strlen(base + 3) + 1);
	char *dot = strrchr(base, '.');
	if (dot) *dot = 0;
	/* each dash-separated word: a known spelling, or just capitalized */
	for (char *w = strtok(base, "-"); w; w = strtok(NULL, "-")) {
		char word[32];
		snprintf(word, sizeof word, "%s", w);
		for (size_t k = 0; k < N(WORDS); k++) if (!strcmp(w, WORDS[k][0])) snprintf(word, sizeof word, "%s", WORDS[k][1]);
		word[0] = (char)toupper((unsigned char)word[0]);
		size_t len = strlen(label);
		snprintf(label + len, sizeof label - len, "%s%s", len ? " " : "", word);
	}
	/* the gen 5 pixel arenas share names with the modern scenes */
	bool pixel = !strstr(path, "gen6bgs") && strncmp(label, "Gen ", 4);
	snprintf(out, n, "%s%s", label, pixel ? " (pixel)" : "");
}

void field_background(const Settings *s, const PSBattle *b, char *out, size_t n) {
	if (s->background[0]) { snprintf(out, n, "%s", s->background); return; }
	/* like the website: a set per generation, picked by the battle's number */
	/* the number at the end of the room ("battle-gen9ou-1234", "battle-gen9ou-offline5") */
	const char *num = b->room + strlen(b->room);
	while (num > b->room && num[-1] >= '0' && num[-1] <= '9') num--;
	unsigned id = (unsigned)strtoul(num, NULL, 10);
	const char *p = b->gen <= 1 ? "fx/bg-gen1.png" : b->gen <= 2 ? "fx/bg-gen2.png" :
		b->gen <= 3 ? BG_THREE[id % N(BG_THREE)] : b->gen <= 4 ? BG_FOUR[id % N(BG_FOUR)] :
		b->gen <= 5 ? BG_FIVE[id % N(BG_FIVE)] : BG_SIX[id % N(BG_SIX)];
	snprintf(out, n, "%s", p);
}

/* ---------------- the scene, laid out like the website's ---------------- */

/* The website's battle is a 640x360 frame; the field here shows its rows 56-341 at 5/8 scale,
   which is everything that's drawn there apart from a strip of sky. Pokemon, effects, hazards and
   weather all use the website's own geometry (anims.c), so its animations line up. */
#define WEB_K 0.625f
#define WEB_Y0 56.0f
#define WEB_BOTTOM (WEB_Y0 + (FIELD_BOTTOM - FIELD_TOP) / WEB_K)
static float wx(float l) { return l * WEB_K; }
static float wy(float t) { return FIELD_TOP + (t - WEB_Y0) * WEB_K; }

static uint32_t with_alpha(uint32_t c, float a) {
	if (a < 0) a = 0;
	if (a > 1) a = 1;
	return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFF) * a);
}

/* an image at a rectangle of the frame */
static void web_image(const Sprite *s, AnimRect r) {
	if (!s || r.width < 1 || r.height < 1 || r.opacity <= 0.004f) return;
	g_image_part(s->tex, 0, 0, 1, 1, wx(r.left), wy(r.top), r.width * WEB_K, r.height * WEB_K, r.opacity);
}

/* a 700x500 layer whose top-left is at (left, top) of the frame, as much of it as the field shows */
static void web_layer(const Sprite *s, float left, float top, float alpha, float y_shift) {
	if (!s || alpha <= 0.004f) return;
	float ow = (float)(s->full_w ? s->full_w : s->w), oh = (float)(s->full_h ? s->full_h : s->h);
	float y0 = WEB_Y0 + y_shift, y1 = WEB_BOTTOM;          /* frame rows to draw */
	float iy0 = y0 - top, iy1 = y1 - top, ix0 = -left, ix1 = 640 - left;
	if (iy0 < 0) { y0 -= iy0; iy0 = 0; }
	if (iy1 > oh) { y1 -= iy1 - oh; iy1 = oh; }
	if (ix1 > ow) ix1 = ow;
	if (iy1 <= iy0 || ix1 <= ix0) return;
	g_image_part(s->tex, ix0 / ow, iy0 / oh, ix1 / ow, iy1 / oh, wx(0), wy(y0), (ix1 - ix0) * WEB_K, (y1 - y0) * WEB_K, alpha);
}

/* the 640x360 frame, from row 56 down: where full-frame colors and gradients go */
static void web_fill(uint32_t color, float alpha) { g_rect(0, FIELD_TOP, TOP_W, FIELD_BOTTOM - FIELD_TOP, with_alpha(color, alpha)); }

static float anim_time(const PSClient *c) {
	const PSAnim *a = &c->anim;
	if (a->kind == ANIM_NONE || !a->length) return -1;
	uint32_t now = ps_now_ms();
	if ((int32_t)(now - a->start) < 0 || now - a->start >= a->length) return -1;
	/* the recordings run in their own time; the speed setting stretches them */
	return (float)(now - a->start) * (a->kind == ANIM_REC ? (float)a->rec_length / (float)a->length : 1.0f);
}

static float progress(const PSAnim *a) {
	if (a->kind == ANIM_NONE || !a->length) return -1;
	uint32_t now = ps_now_ms();
	if ((int32_t)(now - a->start) < 0) return -1;
	float p = (float)(now - a->start) / (float)a->length;
	return p >= 1 ? -1 : p;
}

/* the playing recording, if any */
static const AnimRec *playing(const PSClient *c, float *t) {
	if (c->anim.kind != ANIM_REC) return NULL;
	*t = anim_time(c);
	return *t >= 0 ? anims_get(c->anim.rec, (AnimVariant)c->anim.variant) : NULL;
}

/* which participant of the playing recording a field slot is, or -1 */
static int part_of(const PSClient *c, int half, int slot) {
	const PSAnim *a = &c->anim;
	if (a->kind != ANIM_REC) return -1;
	for (int i = 0; i < a->nparts && i < 4; i++) if (a->part_half[i] == half && a->part_slot[i] == slot) return i;
	return -1;
}

typedef struct { const Sprite *img, *sub; float w, h, yoff; } Look;

static Look look_of(const PSMon *m, bool far) {
	Look l = {sprite_get_animated(m->species, !far, m->shiny), NULL, 96, 96, 0};
	if (l.img) { l.w = (float)l.img->w; l.h = (float)l.img->h; }
	if (m->dynamax) { l.w *= 2; l.h *= 2; l.yoff = -22; }  /* as the website draws it */
	if (m->substitute) l.sub = image_get(far ? "sprites/substitutes/gen5/substitute.png" : "sprites/substitutes/gen5-back/substitute.png");
	return l;
}

/* everyone's place in the scene, for the recording's participants */
static void parts_of(const PSClient *c, int me, int per, AnimPart *parts) {
	const PSAnim *a = &c->anim;
	for (int i = 0; i < 4; i++) {
		int h = i < a->nparts ? a->part_half[i] : !me, k = i < a->nparts ? a->part_slot[i] : 0;
		bool far = h != me;
		anims_place(far, k, per, &parts[i].x, &parts[i].y, &parts[i].z);
		parts[i].w = parts[i].h = 96;
		if (k >= 0 && k < PS_SLOTS && c->battle.field[h][k].species[0]) {
			Look l = look_of(&c->battle.field[h][k], far);
			parts[i].w = l.w;
			parts[i].h = l.h;
		}
	}
}

static void mon_image(const PSMon *m, const Look *l, AnimRect r, bool far) {
	if (l->img) { web_image(l->img, r); return; }
	if (r.opacity < 0.3f) return;
	float cx = wx(r.left + r.width / 2), cy = wy(r.top + r.height / 2);
	g_ellipse(cx - 20, cy - 20, 40, 40, 0xA8A87880);
	fit(cx, cy - 6, 11, 80, BLACK, ALIGN_CENTER, m->species);
	(void)far;
}

/* one Pokemon: at rest, or wherever the playing animation puts it; behind its substitute */
static void draw_mon(const PSClient *c, int me, int per, int half, int slot, const AnimPart *parts, const AnimRec *rec, float t) {
	const PSMon *m = &c->battle.field[half][slot];
	if (!m->species[0]) return;
	bool far = half != me;
	Look l = look_of(m, far);
	float x, y, z;
	anims_place(far, slot, per, &x, &y, &z);
	AnimRect rest = anims_pos(x, y, z, 1, 1, 1, 1, l.w, l.h, l.yoff, true), r = rest;
	int p = part_of(c, half, slot);
	bool moved = rec && p >= 0 && anims_mon(rec, p, parts, t, &r);
	if (moved && l.yoff) r.top -= floorf(-l.yoff * 2 * (r.height / l.h) / 2); /* the recordings don't know the dynamax lift */
	if (ps_fainted(m->condition) && !moved) return;
	if (!m->substitute) { mon_image(m, &l, r, far); return; }
	/* with a substitute: the Pokemon waits behind it, faded, and steps out to use a move */
	bool user = moved && p == 0 && c->anim.rec >= 0 && !strchr(anims_name(c->anim.rec), ':');
	float bz = z + (far ? 30.0f : -30.0f), sx = x + (far ? -50.0f : 50.0f);
	Look sub = l;
	sub.img = l.sub;
	if (l.sub) { sub.w = (float)l.sub->w; sub.h = (float)l.sub->h; }
	sub.yoff = 0;
	if (user) {
		mon_image(m, &sub, anims_pos(sx, y, z, 1, 1, 1, 0.5f, sub.w, sub.h, 0, true), far);
		mon_image(m, &l, r, far);
	} else {
		mon_image(m, &l, anims_pos(x, y, bz, 1, 1, 1, 0.3f, l.w, l.h, l.yoff, true), far);
		AnimRect sr = anims_pos(x, y, z, 1, 1, 1, 1, sub.w, sub.h, 0, true);
		if (moved) { /* the animation moves the doll instead */
			sr.left += r.left - rest.left + (rest.width - r.width) / 2;
			sr.top += r.top - rest.top + (rest.height - r.height) / 2;
			sr.opacity = r.opacity;
		}
		mon_image(m, &sub, sr, far);
	}
}

/* ---------------- weather, terrain, hazards ---------------- */

static bool has(const char *a, const char *b) { return strstr(a, b) != NULL; }

/* the website's weather and terrain layers: an image and a color, by condition */
static const char *weather_image(const char *w, uint32_t *color, float *alpha) {
	char id[32];
	ps_toid(w, id, sizeof id);
	*alpha = 0.5f;
	if (!strcmp(id, "desolateland") || !strcmp(id, "primordialsea") || !strcmp(id, "deltastream")) *alpha = 0.9f;
	if (has(id, "sun") || !strcmp(id, "desolateland")) { *color = 0xFFEEBBFF; return "fx/weather-sunnyday.jpg"; }
	if (has(id, "rain") || !strcmp(id, "primordialsea")) { *color = 0x99BBFFFF; return "fx/weather-raindance.jpg"; }
	if (has(id, "sand")) { *color = 0xE6E0ACFF; return "fx/weather-sandstorm.png"; }
	if (has(id, "hail") || has(id, "snow")) { *color = 0xAADDEEFF; return "fx/weather-hail.png"; }
	if (!strcmp(id, "deltastream")) { *color = 0xAAAAAAFF; return "fx/weather-strongwind.png"; }
	return NULL;
}

static const char *terrain_image(const char *f, uint32_t *color) {
	char id[32];
	ps_toid(f, id, sizeof id);
	static const struct { const char *id, *path; uint32_t color; } T[] = {
		{"mistyterrain", "fx/weather-mistyterrain.png", 0xEEAACCFF}, {"electricterrain", "fx/weather-electricterrain.png", 0xEEEEAAFF},
		{"grassyterrain", "fx/weather-grassyterrain.png", 0xCCEEAAFF}, {"psychicterrain", "fx/weather-psychicterrain.png", 0xCCAAEEFF},
		{"gravity", "fx/weather-gravity.png", 0xDDAAEEFF}, {"magicroom", "fx/weather-magicroom.png", 0xDDAAEEFF},
		{"trickroom", "fx/weather-trickroom.png", 0xDDAAEEFF}, {"wonderroom", "fx/weather-wonderroom.png", 0xDDAAEEFF},
	};
	for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (!strcmp(id, T[i].id)) { *color = T[i].color; return T[i].path; }
	return NULL;
}

/* changes fade in like the website's: weather over 300 ms, terrain rising into place over 400 ms */
static char shown_weather[24], shown_terrain[24];
static uint32_t weather_at, terrain_at;

static void weather_layers(const PSBattle *b) {
	uint32_t now = ps_now_ms();
	const char *terrain = b->nfields ? b->fields[b->nfields - 1] : "";
	if (strcmp(shown_weather, b->weather)) { snprintf(shown_weather, sizeof shown_weather, "%s", b->weather); weather_at = now; }
	if (strcmp(shown_terrain, terrain)) { snprintf(shown_terrain, sizeof shown_terrain, "%s", terrain); terrain_at = now; }
	uint32_t color;
	float alpha;
	const char *path = terrain_image(terrain, &color);
	if (path) {
		float k = (float)(now - terrain_at) / 400.0f;
		if (k > 1) k = 1;
		float lift = (1 - k) * (WEB_BOTTOM - WEB_Y0);
		g_rect(0, wy(WEB_Y0 + lift), TOP_W, (WEB_BOTTOM - WEB_Y0 - lift) * WEB_K, with_alpha(color, k));
		web_layer(image_get(path), 0, lift, k, lift);
	}
	path = weather_image(b->weather, &color, &alpha);
	if (path) {
		float k = (float)(now - weather_at) / 300.0f;
		if (k > 1) k = 1;
		web_fill(color, alpha * k);
		web_layer(image_get(path), 0, 0, alpha * k, 0);
	}
}

/* Reflect, Light Screen and the like: tinted panels in front of a side (BattleScene.addSideCondition) */
static void panel(float x, float y, float z, uint32_t fill, uint32_t border) {
	AnimRect r = anims_pos(x, y, z, 1, 1, 1, 0.3f, 100, 50, 0, false);
	float sx = wx(r.left), sy = wy(r.top), w = r.width * WEB_K, h = r.height * WEB_K;
	g_rect(sx, sy, w, h, with_alpha(fill, 0.3f));
	g_rect(sx, sy, w, 1, with_alpha(border, 0.3f));
	g_rect(sx, sy + h - 1, w, 1, with_alpha(border, 0.3f));
	g_rect(sx, sy, 1, h, with_alpha(border, 0.3f));
	g_rect(sx + w - 1, sy, 1, h, with_alpha(border, 0.3f));
}

static void fx_at(const char *path, float x, float y, float z, float scale, float opacity, float w, float h) {
	web_image(image_get(path), anims_pos(x, y, z, scale, scale, scale, opacity, w, h, 0, false));
}

/* hazards and screens on one side, placed where the website puts them */
static void side_conditions(const PSBattle *b, int half, bool far) {
	float z = far ? 200 : 0, x = 0, y = 0;
	float lo = far ? 1.0f : -1.0f;                 /* Side.leftof */
	float bh = far ? 1.0f : -1.0f;                 /* Side.behind */
	for (int s = half; s < 4; s += 2) {
		for (int i = 0; i < b->nconditions[s]; i++) {
			const char *c = b->conditions[s][i];
			int layers = b->condition_layers[s][i];
			if (has(c, "Stealth Rock")) {
				fx_at("fx/rock1.png", x + lo * -40, y - 10, z, 0.2f, 0.5f, 64, 80);
				fx_at("fx/rock2.png", x + lo * -20, y - 40, z, 0.2f, 0.5f, 66, 72);
				fx_at("fx/rock1.png", x + lo * 30, y - 20, z, 0.2f, 0.5f, 64, 80);
				fx_at("fx/rock2.png", x + lo * 10, y - 30, z, 0.2f, 0.5f, 66, 72);
			} else if (has(c, "Steelsurge")) {
				fx_at("fx/greenmetal1.png", x + lo * -30, y - 20, z, 0.8f, 0.5f, 45, 45);
				fx_at("fx/greenmetal2.png", x + lo * 35, y - 15, z, 0.8f, 0.5f, 45, 45);
				fx_at("fx/greenmetal1.png", x + lo * 50, y - 10, z, 0.8f, 0.5f, 45, 45);
			} else if (has(c, "Toxic Spikes")) {
				if (layers >= 1) fx_at("fx/poisoncaltrop.png", x + 5, y - 40, z, 0.3f, 1, 80, 80);
				if (layers >= 2) fx_at("fx/poisoncaltrop.png", x - 15, y - 35, z, 0.3f, 1, 80, 80);
			} else if (has(c, "Spikes")) {
				if (layers >= 1) fx_at("fx/caltrop.png", x - 25, y - 40, z, 0.3f, 1, 80, 80);
				if (layers >= 2) fx_at("fx/caltrop.png", x + 30, y - 45, z, 0.3f, 1, 80, 80);
				if (layers >= 3) fx_at("fx/caltrop.png", x + 50, y - 40, z, 0.3f, 1, 80, 80);
			} else if (has(c, "Sticky Web")) fx_at("fx/web.png", x + 15, y - 35, z, 0.7f, 0.4f, 120, 122);
			else if (has(c, "Aurora Veil")) panel(x, y, z + bh * -14, 0x88EEFFFF, 0x55BBCCFF);
			else if (has(c, "Reflect")) panel(x, y, z + bh * -17, 0xEEEEEEFF, 0x888888FF);
			else if (has(c, "Safeguard")) panel(x, y, z + bh * -20, 0xDD88DDFF, 0xAA66AAFF);
			else if (has(c, "Light Screen")) panel(x, y, z + bh * -23, 0xCCCC00FF, 0xAAAA00FF);
			else if (has(c, "Mist")) panel(x, y, z + bh * -27, 0xAACCFFFF, 0x5577CCFF);
		}
	}
}

/* ---------------- move animations ---------------- */

/* the background flashes of the playing animation */
static void anim_backgrounds(const AnimRec *rec, float t) {
	for (int i = 0; i < anims_backgrounds(rec); i++) {
		const AnimBg *bg;
		float a;
		if (!anims_background(rec, i, t, &bg, &a)) continue;
		if (bg->kind == ABG_COLOR) web_fill(bg->c1, a);
		else if (bg->kind == ABG_IMAGE) web_layer(image_get(bg->path), 0, 0, a, 0);
		else { /* a gradient: c1 down to `stop` percent of the frame, then into c2 at the bottom */
			float stop = wy((float)bg->stop * 3.6f), top = stop < FIELD_TOP ? FIELD_TOP : stop;
			if (top > FIELD_TOP) g_rect(0, FIELD_TOP, TOP_W, top - FIELD_TOP, with_alpha(bg->c1, a));
			float k = stop < FIELD_TOP ? (FIELD_TOP - stop) / (wy(360) - stop) : 0;
			uint32_t from = bg->c1;
			if (k > 0) { /* the part of the gradient above the field is cut off */
				uint32_t mixc = 0;
				for (int sh = 8; sh < 32; sh += 8) {
					float ca = (float)((bg->c1 >> sh) & 0xFF), cb = (float)((bg->c2 >> sh) & 0xFF);
					mixc |= (uint32_t)(ca + (cb - ca) * k) << sh;
				}
				from = mixc | 0xFF;
			}
			g_grad(0, top, TOP_W, FIELD_BOTTOM - top, with_alpha(from, a), with_alpha(bg->c2, a));
		}
	}
}

/* the effect images of the playing animation, over everything on the field */
static void anim_effects(const PSClient *c, int me, int per, const AnimPart *parts, const AnimRec *rec, float t) {
	for (int i = 0; i < anims_elements(rec); i++) {
		AnimRect r;
		int fx;
		if (!anims_element(rec, i, parts, t, &r, &fx)) continue;
		const char *path = anims_fx_path(fx);
		if (path[0] == '@') { /* a participant's own sprite: Double Team and the like */
			int n = path[1] - '0';
			const PSAnim *a = &c->anim;
			int h = n < a->nparts ? a->part_half[n] : !me, k = n < a->nparts ? a->part_slot[n] : 0;
			if (k < 0 || k >= PS_SLOTS || !c->battle.field[h][k].species[0]) continue;
			Look l = look_of(&c->battle.field[h][k], h != me);
			web_image(l.img, r);
		} else if (path[0] == '#') { /* Protect and the side-condition boxes */
			uint32_t fill = has(path, "lightscreen") ? 0xCCCC00FF : has(path, "auroraveil") ? 0x88EEFFFF :
				has(path, "reflect") ? 0xEEEEEEFF : has(path, "mist") ? 0xAACCFFFF : 0xDD88DDFF;
			g_rect(wx(r.left), wy(r.top), r.width * WEB_K, r.height * WEB_K, with_alpha(fill, r.opacity));
		} else web_image(image_get(path), r);
	}
	(void)per;
}

/* the field's own pictures: weather, terrain, hazards, the Substitute doll */
static const char *const MORE[] = {"fx/weather-sunnyday.jpg", "fx/weather-raindance.jpg", "fx/weather-sandstorm.png",
		"fx/weather-hail.png", "fx/weather-strongwind.png", "fx/weather-mistyterrain.png", "fx/weather-electricterrain.png",
		"fx/weather-grassyterrain.png", "fx/weather-psychicterrain.png", "fx/weather-gravity.png", "fx/weather-magicroom.png",
		"fx/weather-trickroom.png", "fx/weather-wonderroom.png", "fx/rock1.png", "fx/rock2.png", "fx/caltrop.png",
		"fx/poisoncaltrop.png", "fx/web.png", "fx/greenmetal1.png", "fx/greenmetal2.png", "fx/pokeball.png",
		"sprites/substitutes/gen5/substitute.png", "sprites/substitutes/gen5-back/substitute.png", "fx/bg-space.jpg"};

/* the images the animations use, fetched ahead of time so offline battles have them too */
void field_prefetch(void) {
	for (int i = 0; i < anims_fx_count(); i++) {
		const char *p = anims_fx_path(i);
		if (p[0] != '@' && p[0] != '#') sprites_prefetch(p);
	}
	for (int i = 0; i < N(MORE); i++) sprites_prefetch(MORE[i]);
}

/* every picture the battle screen can show, besides the Pokemon: animation effects and backgrounds,
   the field's own pictures and the battle backgrounds (for the offline download); repeats are left in */
int field_files(const char **out, int max) {
	int n = 0;
#define ADD(p) do { const char *p_ = (p); if (p_[0] && p_[0] != '@' && p_[0] != '#' && n < max) out[n++] = p_; } while (0)
	for (int i = 0; i < anims_fx_count(); i++) ADD(anims_fx_path(i));
	for (int i = 0; i < anims_bg_count(); i++) ADD(anims_bg_path(i));
	for (int i = 0; i < N(MORE); i++) ADD(MORE[i]);
	for (int i = 0; i < NBACKGROUNDS; i++) ADD(BACKGROUNDS[i]);
#undef ADD
	return n;
}

/* ---------------- info boxes and badges ---------------- */

static const char *const BOOST_NAMES[7] = {"Atk", "Def", "SpA", "SpD", "Spe", "Acc", "Eva"};

/* boosts and conditions as small chips in a row; returns the x after the last (draw false: just measure) */
static float chips(const PSMon *m, float x, float y, float right, bool compact, bool draw) {
	char t[40];
	for (int i = 0; i < 7; i++) {
		if (!m->boosts[i]) continue;
		uformat(t, sizeof t, "%+d %s", m->boosts[i], BOOST_NAMES[i]);
		float w = g_text_width(9, t) + 6;
		if (x + w > right) return x;
		if (draw) { g_rect(x, y, w, 11, m->boosts[i] > 0 ? 0x2E8B3DE0 : 0xB03A3AE0); g_text(x + 3, y, 9, WHITE, ALIGN_LEFT, t); }
		x += w + 2;
	}
	if (m->substitute) {
		float w = g_text_width(9, "Sub") + 6;
		if (x + w <= right) {
			if (draw) { g_rect(x, y, w, 11, 0x606060E0); g_text(x + 3, y, 9, WHITE, ALIGN_LEFT, "Sub"); }
			x += w + 2;
		}
	}
	for (int i = 0; i < m->nvolatiles && !compact; i++) {
		float w = g_text_width(9, m->volatiles[i]) + 6;
		if (x + w > right) break;
		if (draw) { g_rect(x, y, w, 11, 0x505868E0); g_text(x + 3, y, 9, WHITE, ALIGN_LEFT, m->volatiles[i]); }
		x += w + 2;
	}
	return x;
}

static float badges(const PSMon *m, float x, float y, float right, bool compact) { return chips(m, x, y, right, compact, true); }

/* compact boxes sit 30px apart, so their chips go beside the box: right of it, or ending at its left edge */
static void side_badges(const PSMon *m, float box_x, float box_w, float y, bool left) {
	const float room = 96;
	if (!left) { badges(m, box_x + box_w + 2, y, box_x + box_w + 2 + room, true); return; }
	float end = chips(m, 0, y, room, true, false);
	if (end > 0) badges(m, box_x - end, y, box_x, true);
}

static void info_box(float x, float y, const PSMon *m, bool compact, float shown) {
	int pct;
	char status[16], line[80];
	hp_of(m->condition, &pct, status, sizeof status);
	if (shown >= 0) pct = (int)(shown + 0.5f);
	float w = compact ? 110 : 128, h = compact ? 25 : 32;
	g_grad(x, y, w, h, 0xFAFAF2EE, 0xE2E4DCEE);
	g_rect(x, y + h - 1, w, 1, 0x00000050);
	uformat(line, sizeof line, "%s L%d", m->species, m->level);
	fit(x + 4, y + 1, compact ? 10 : 12, w - 8, BLACK, ALIGN_LEFT, line);
	float by = y + (compact ? 14 : 17);
	hp_bar(x + 4, by, w - 40, 5, pct);
	uformat(line, sizeof line, "%d%%", pct);
	g_text(x + w - 3, by - 4, 10, BLACK, ALIGN_RIGHT, line);
	float bx = x + 4, ty = y + h - (compact ? 5 : 8);
	if (status[0] && strcmp(status, "fnt")) {
		upper(status);
		char low[16];
		ps_toid(status, low, sizeof low);
		g_rect(bx, ty, 24, 9, status_color(low));
		g_text(bx + 12, ty - 1, 9, WHITE, ALIGN_CENTER, status);
		bx += 27;
	}
	if (m->tera[0]) {
		g_rect(bx, ty, 44, 9, type_color(m->tera));
		fit(bx + 22, ty - 1, 9, 42, WHITE, ALIGN_CENTER, m->tera);
		bx += 47;
	}
	if (m->dynamax) {
		g_rect(bx, ty, 26, 9, 0xC02060FF);
		g_text(bx + 13, ty - 1, 9, WHITE, ALIGN_CENTER, "DMAX");
	}
	if (compact) side_badges(m, x, w, y + 1, x > TOP_W / 2);
	else badges(m, x, y + h + 2, x + w + 60, false);
}

/* the player's name, then their team: revealed Pokemon as icons, the rest as balls */
static void team_panel(const PSBattle *b, int side, float x, float y, bool icons) {
	int total = b->teamsize[side] ? b->teamsize[side] : b->npreview[side];
	if (total > 6 && !icons) total = 6;
	float w = 62, h = icons ? 46 : 18;
	g_rect(x, y, w, h, 0x101820A0);
	fit(x + w / 2, y + 1, 10, w - 4, WHITE, ALIGN_CENTER, b->players[side]);
	if (!icons) return;
	int shown = total > 6 ? 6 : total;
	for (int i = 0; i < shown; i++) {
		float ix = x + 2 + (float)(i % 3) * 20, iy = y + 13 + (float)(i / 3) * 16;
		if (i < b->nknown[side]) {
			const PSKnown *k = &b->known[side][i];
			draw_sprite(k->species, false, k->shiny, ix, iy - 4, 20, k->fainted);
		} else {
			g_ellipse(ix + 5, iy + 3, 10, 10, 0xD84040FF);
			g_rect(ix + 5, iy + 7.5f, 10, 1, 0x202020FF);
		}
	}
}

/* ---------------- the field ---------------- */

void field_draw(UI *ui, PSClient *c) {
	PSBattle *b = &c->battle;
	int me = b->side >= 0 ? b->side % 2 : 0, per = ps_per_half(b);
	float t = 0;
	const AnimRec *rec = playing(c, &t);
	AnimPart parts[4];
	parts_of(c, me, per, parts);

	/* the backdrop, as the website shows it: 700x500 at (-50, -90), 80% over a pale grey */
	char bg[96];
	field_background(&ui->settings, b, bg, sizeof bg);
	g_rect(0, FIELD_TOP, TOP_W, FIELD_BOTTOM - FIELD_TOP, 0xCFD5DAFF);
	float shake = rec ? anims_shake(rec, t) : 0;
	const Sprite *back = image_get(bg);
	if (back) web_layer(back, -50, -90 + shake, 0.8f, 0);
	else {
		g_grad(0, FIELD_TOP, TOP_W, 70, 0x8FB4D8FF, 0xE8D2A8FF);
		g_grad(0, 90, TOP_W, 108, 0xD9AE74FF, 0xB98550FF);
	}
	weather_layers(b);
	if (rec) anim_backgrounds(rec, t);

	/* HP bars slide toward the real value */
	uint32_t now = ps_now_ms();
	float dt = ui->last_frame ? (float)(now - ui->last_frame) / 1000.0f : 1;
	if (dt > 1) dt = 1;
	ui->last_frame = now;
	for (int h = 0; h < 2; h++) {
		for (int k = 0; k < PS_SLOTS; k++) {
			const PSMon *m = &b->field[h][k];
			int pct;
			char status[16];
			hp_of(m->condition, &pct, status, sizeof status);
			if (strcmp(ui->hp_species[h][k], m->species) || !c->anim_speed) {
				snprintf(ui->hp_species[h][k], sizeof ui->hp_species[h][k], "%s", m->species);
				ui->hp_shown[h][k] = (float)pct;
			}
			float step = 120.0f * dt * (float)c->anim_speed / 100.0f, d = (float)pct - ui->hp_shown[h][k];
			ui->hp_shown[h][k] += d > step ? step : d < -step ? -step : d;
		}
	}

	/* far side, its hazards, then the near side's hazards and Pokemon (the website's layers) */
	for (int k = per - 1; k >= 0; k--) draw_mon(c, me, per, !me, k, parts, rec, t);
	side_conditions(b, !me, true);
	side_conditions(b, me, false);
	for (int k = 0; k < per; k++) draw_mon(c, me, per, me, k, parts, rec, t);

	if (c->anim.kind == ANIM_DAMAGE && c->anim.strong) { /* a flash on super-effective and critical hits */
		float p = progress(&c->anim);
		if (p >= 0 && p < 0.25f) g_rect(0, FIELD_TOP, TOP_W, FIELD_BOTTOM - FIELD_TOP, with_alpha(0xFFFFFFFF, (0.25f - p) * 2));
	}

	for (int h = 0; h < 2; h++) {
		bool mine = h == me;
		for (int letter = 0; letter < per; letter++) {
			const PSMon *m = &b->field[h][letter];
			if (!m->species[0]) continue;
			float shown = ui->hp_shown[h][letter];
			if (per == 1) info_box(mine ? 216 : 66, mine ? 140 : 34, m, false, shown);
			else {
				int row = mine ? letter : per - 1 - letter;
				info_box(mine ? 286 : 4, (mine ? 192 - (float)per * 30 : 44) + (float)row * 30, m, true, shown);
			}
		}
	}
	if (rec) anim_effects(c, me, per, parts, rec, t);
	if (b->turn) {
		char tt[24];
		uformat(tt, sizeof tt, "Turn %d", b->turn);
		g_rect(4, 23, 58, 17, 0x00000090);
		g_text(33, 24, 13, WHITE, ALIGN_CENTER, tt);
	}
	/* player names and teams */
	for (int s = 0; s < 4; s++) {
		if (!b->players[s][0]) continue;
		bool mine = s % 2 == me, second = s >= 2;
		bool icons = per == 1 || !second;
		float x = mine ? 3 : TOP_W - 66, y = mine ? (second ? 100 : 150) : (second ? 70 : 23);
		if (per > 1 && !mine) y = second ? 92 : 23;
		team_panel(b, s, x, y, icons && (per == 1 || mine || !second));
	}
	if (b->spectating) {
		g_rect(TOP_W / 2 - 40, 23, 80, 15, 0x000000A0);
		g_text(TOP_W / 2, 24, 11, GOLD, ALIGN_CENTER, "Watching");
	}
}

/* ---------------- the battle log, colored like the website's ---------------- */

static bool is_name_char(char ch) { return isalnum((unsigned char)ch) || ch == ' ' || ch == '-' || ch == '.' || ch == '\'' || ch == '%'; }

/* fills one color per character of a log line */
static void colorize(const char *s, uint32_t *col, size_t n) {
	for (size_t i = 0; i < n; i++) col[i] = TEXT;
	const char *p;
	if (!strncmp(s, "--- Turn", 8)) { for (size_t i = 0; i < n; i++) col[i] = GOLD; return; }
	if (!strcmp(s, "It's super effective!")) { for (size_t i = 0; i < n; i++) col[i] = 0x7CE07CFF; return; }
	if (!strcmp(s, "It's not very effective.")) { for (size_t i = 0; i < n; i++) col[i] = 0xE0A060FF; return; }
	if (!strcmp(s, "A critical hit!")) { for (size_t i = 0; i < n; i++) col[i] = 0xF0C040FF; return; }
	if (strstr(s, "won the battle") || strstr(s, "Battle started")) { for (size_t i = 0; i < n; i++) col[i] = 0xF0E080FF; return; }
	/* the Pokemon's name at the start: red for the opponent's, blue for yours */
	size_t name_end = 0;
	bool foe = !strncmp(s, "Foe ", 4);
	if ((p = strstr(s, " used ")) || (p = strstr(s, " was sent out")) || (p = strstr(s, " fainted")) || (p = strchr(s, ':')) ||
			(p = strstr(s, "'s "))) {
		name_end = (size_t)(p - s);
		bool plain = true;
		for (size_t i = 0; i < name_end; i++) plain &= is_name_char(s[i]);
		if (plain && name_end < 40)
			for (size_t i = 0; i < name_end && i < n; i++) col[i] = foe ? 0xF08A8AFF : 0x8AB4F8FF;
	}
	if (strstr(s, " fainted")) for (size_t i = 0; i < n; i++) col[i] = 0xA0A0A0FF;
	/* the move's name in its type's color */
	if ((p = strstr(s, " used ")) != NULL) {
		const char *mv = p + 6;
		size_t len = strcspn(mv, "!");
		char id[48];
		snprintf(id, sizeof id, "%.*s", (int)(len < 47 ? len : 47), mv);
		char key[48];
		ps_toid(id, key, sizeof key);
		MoveInfo mi;
		uint32_t mc = dex_move(key, 9, &mi) ? pale(type_color(mi.type), 30) : WHITE;
		for (size_t i = (size_t)(mv - s); i < (size_t)(mv - s) + len && i < n; i++) col[i] = mc;
	}
	if (!strncmp(s, "[PM]", 4) || !strncmp(s, "Friend request", 14)) for (size_t i = 0; i < n; i++) col[i] = 0xC8A0F0FF;
}

static void draw_colored(float x, float y, float px, const char *s, size_t n, const uint32_t *col) {
	size_t i = 0;
	char run[PS_LOG_WIDTH];
	while (i < n) {
		size_t j = i;
		while (j < n && col[j] == col[i]) j++;
		snprintf(run, sizeof run, "%.*s", (int)(j - i), s + i);
		g_text(x, y, px, col[i], ALIGN_LEFT, run);
		x += g_text_width(px, run);
		i = j;
	}
}

void log_draw(const PSClient *c, float y, float bottom, float px, float x, float w) {
	/* newest lines at the bottom, wrapped to the width */
	int oldest = c->log_count > PS_LOG_LINES ? c->log_count - PS_LOG_LINES : 0;
	float cursor = bottom;
	for (int i = c->log_count - 1; i >= oldest; i--) {
		const char *s = c->log[i % PS_LOG_LINES];
		size_t len = strlen(s);
		uint32_t col[PS_LOG_WIDTH];
		colorize(s, col, len);
		size_t starts[4], lens[4];
		int n = 0;
		size_t at = 0;
		char row[PS_LOG_WIDTH];
		while (at < len && n < 4) {
			size_t take = len - at;
			snprintf(row, sizeof row, "%s", s + at);
			if (g_text_width(px, row) > w) { /* longest prefix that fits, broken at a space */
				size_t lo = 1, hi = take;
				while (lo < hi) {
					size_t mid = (lo + hi + 1) / 2;
					snprintf(row, sizeof row, "%.*s", (int)mid, s + at);
					if (g_text_width(px, row) <= w) lo = mid;
					else hi = mid - 1;
				}
				take = lo;
				size_t k = take;
				while (k > take / 2 && s[at + k] != ' ') k--;
				if (s[at + k] == ' ') take = k + 1;
			}
			starts[n] = at;
			lens[n++] = take;
			at += take;
		}
		if (cursor - (float)n * px < y) break;
		cursor -= (float)n * px;
		for (int k = 0; k < n; k++) draw_colored(x, cursor + (float)k * px, px, s + starts[k], lens[k], col + starts[k]);
	}
}

/* ---------------- hold Y: details ---------------- */

/* weaknesses and resistances as rows of type chips */
static float matchups(const char *types, int gen, float x, float y, float w) {
	static const struct { int m; const char *label; uint32_t col; } rows[] = {
		{16, "4x", 0xE05050FF}, {8, "2x", 0xF08A60FF}, {2, "1/2", 0x70B070FF}, {1, "1/4", 0x50A050FF}, {0, "0x", 0x909090FF}};
	for (size_t r = 0; r < sizeof rows / sizeof *rows; r++) {
		float cx = x + 30;
		bool any = false;
		for (int t = 0; t < 18; t++) {
			if (dex_effectiveness(DEX_TYPES[t], types, gen) != rows[r].m) continue;
			if (gen < 6 && !strcmp(DEX_TYPES[t], "Fairy")) continue;
			if (!any) g_text(x, y, 11, rows[r].col, ALIGN_LEFT, rows[r].label);
			any = true;
			float tw = g_text_width(9, DEX_TYPES[t]) + 6;
			if (cx + tw > x + w) { cx = x + 30; y += 12; }
			g_rect(cx, y + 1, tw, 11, type_color(DEX_TYPES[t]));
			g_text(cx + 3, y + 1, 9, WHITE, ALIGN_LEFT, DEX_TYPES[t]);
			cx += tw + 2;
		}
		if (any) y += 14;
	}
	return y;
}

static void panel_head(const char *species, bool shiny, const char *title, const char *types, const char *sub) {
	g_rect(0, FIELD_TOP, TOP_W, SCREEN_H - FIELD_TOP, 0x141A24F4);
	draw_sprite(species, false, shiny, 4, 22, 72, 0);
	fit(80, 24, 15, 230, WHITE, ALIGN_LEFT, title);
	float x = 80;
	for (const char *p = types; *p;) {
		size_t len = strcspn(p, "/");
		char t[16];
		snprintf(t, sizeof t, "%.*s", (int)len, p);
		g_rect(x, 42, 52, 13, type_color(t));
		g_text(x + 26, 42, 10, WHITE, ALIGN_CENTER, t);
		x += 56;
		p += len;
		if (*p) p++;
	}
	if (sub) fit(80, 58, 11, 310, MUTED, ALIGN_LEFT, sub);
}

static void own_panel(const PSClient *c, const PSMember *t) {
	const PSBattle *b = &c->battle;
	SpeciesInfo si;
	const char *types = dex_species(t->species, b->gen, &si) ? si.types : "";
	char sub[96];
	uformat(sub, sizeof sub, "L%d   HP %s", t->level, t->condition);
	panel_head(t->species, t->shiny, t->species, types, sub);
	char line[120];
	uformat(line, sizeof line, "Item: %s   Ability: %s", t->item[0] ? t->item : "none", t->ability);
	fit(8, 78, 12, 384, TEXT, ALIGN_LEFT, line);
	if (t->stats[0]) {
		uformat(line, sizeof line, "Atk %d  Def %d  SpA %d  SpD %d  Spe %d", t->stats[0], t->stats[1], t->stats[2], t->stats[3], t->stats[4]);
		fit(8, 94, 12, 384, TEXT, ALIGN_LEFT, line);
	}
	for (int i = 0; i < 4 && t->moves[i][0]; i++) {
		MoveInfo mi;
		bool known = dex_move(t->moves[i], b->gen, &mi);
		float x = 8 + (float)(i % 2) * 196, y = 110 + (float)(i / 2) * 16;
		if (known) g_rect(x, y + 1, 5, 12, type_color(mi.type));
		fit(x + 8, y, 12, 180, TEXT, ALIGN_LEFT, known ? mi.name : t->moves[i]);
	}
	if (t->tera[0]) { uformat(line, sizeof line, "Tera type: %s", t->tera); g_text(8, 142, 11, MUTED, ALIGN_LEFT, line); }
	matchups(types, b->gen, 8, 158, 384);
}

static void foe_panel(const PSClient *c, const PSMon *m, int side) {
	const PSBattle *b = &c->battle;
	const PSKnown *k = NULL;
	for (int s = side % 2; s < 4 && !k; s += 2)
		for (int i = 0; i < b->nknown[s]; i++) if (!strcmp(b->known[s][i].name, m->name)) k = &b->known[s][i];
	int si_index = dex_find_species(m->species);
	TBSpeciesInfo sp;
	bool known_species = si_index >= 0;
	if (known_species) dex_species_at(si_index, &sp);
	SpeciesInfo si;
	const char *types = m->tera[0] ? m->tera : dex_species(m->species, b->gen, &si) ? si.types : "";
	int pct;
	char status[16], sub[120];
	hp_of(m->condition, &pct, status, sizeof status);
	uformat(sub, sizeof sub, "L%d   HP %d%%%s%s%s", m->level, pct, status[0] ? "  " : "", status, m->tera[0] ? "   (Terastallized)" : "");
	panel_head(m->species, m->shiny, m->species, types, sub);
	char line[160];
	float y = 76;
	/* item and ability: what's been revealed, otherwise what's possible */
	if (k && k->item[0]) uformat(line, sizeof line, "Item: %s%s", k->item, k->item_gone ? " (gone)" : "");
	else uformat(line, sizeof line, "Item: unknown");
	fit(8, y, 12, 384, TEXT, ALIGN_LEFT, line);
	y += 15;
	if (k && k->ability[0]) uformat(line, sizeof line, "Ability: %s", k->ability);
	else if (known_species) {
		char opts[120] = "";
		for (int a = 0; a < 4; a++) {
			if (sp.abilities[a] < 0) continue;
			TBAbilityInfo ab;
			dex_ability_at(sp.abilities[a], &ab);
			size_t len = strlen(opts);
			snprintf(opts + len, sizeof opts - len, "%s%s", len ? ", " : "", ab.name);
		}
		uformat(line, sizeof line, "Possible abilities: %s", opts);
	} else line[0] = 0;
	fit(8, y, 12, 384, TEXT, ALIGN_LEFT, line);
	y += 15;
	if (known_species) {
		/* speed: the website's range, from no investment to a boosting nature and full EVs */
		int base = sp.base[5], L = m->level ? m->level : 100;
		int lo = ((2 * base + 31) * L / 100 + 5) * 90 / 100, hi = ((2 * base + 31 + 63) * L / 100 + 5) * 110 / 100;
		if (strstr(c->battle.room, "random")) {
			int v = (2 * base + 31 + 21) * L / 100 + 5;
			uformat(line, sizeof line, "Speed about %d (random set)   base %d", v, base);
		} else uformat(line, sizeof line, "Speed %d to %d   base %d", lo, hi, base);
		if (m->boosts[4]) {
			size_t len = strlen(line);
			snprintf(line + len, sizeof line - len, "   %+d", m->boosts[4]);
		}
		fit(8, y, 12, 384, TEXT, ALIGN_LEFT, line);
		y += 15;
	}
	if (k && k->nmoves) {
		g_text(8, y, 11, MUTED, ALIGN_LEFT, "Moves seen:");
		for (int i = 0; i < k->nmoves && i < 6; i++) {
			char id[48];
			ps_toid(k->moves[i], id, sizeof id);
			MoveInfo mi;
			bool kn = dex_move(id, b->gen, &mi);
			float x = 80 + (float)(i % 3) * 106, yy = y + (float)(i / 3) * 14;
			if (kn) g_rect(x, yy + 1, 4, 11, type_color(mi.type));
			fit(x + 7, yy, 11, 96, TEXT, ALIGN_LEFT, k->moves[i]);
		}
		y += k->nmoves > 3 ? 30 : 16;
	}
	matchups(types, b->gen, 8, y + 2, 384);
}

static void move_panel(const PSClient *c, int index) {
	const PSBattle *b = &c->battle;
	const PSSlot *s = &b->slot[b->cur];
	if (index < 0 || index >= s->nmoves) return;
	const PSMove *mv = &s->moves[index];
	g_rect(0, FIELD_TOP, TOP_W, SCREEN_H - FIELD_TOP, 0x141A24F4);
	int i = dex_find_move(mv->id);
	TBMoveInfo m;
	if (i < 0) { fit(10, 28, 16, 380, WHITE, ALIGN_LEFT, mv->name); return; }
	dex_move_at(i, &m);
	MoveInfo gm;
	const char *type = dex_move(mv->id, b->gen, &gm) ? gm.type : m.type;
	if (!strncmp(mv->name, "Hidden Power ", 13)) type = mv->name + 13;
	fit(10, 26, 17, 380, WHITE, ALIGN_LEFT, mv->name);
	g_rect(10, 48, 64, 15, type_color(type));
	char t[32];
	snprintf(t, sizeof t, "%.*s", (int)strcspn(type, " "), type);
	g_text(42, 49, 11, WHITE, ALIGN_CENTER, t);
	char line[120], pw[12] = "--", ac[12] = "--";
	if (gm.power || m.power) uformat(pw, sizeof pw, "%d", gm.power ? gm.power : m.power);
	if (m.acc) uformat(ac, sizeof ac, "%d%%", m.acc);
	uformat(line, sizeof line, "%s   Power %s   Accuracy %s   PP %d/%d", m.cat == 'P' ? "Physical" : m.cat == 'S' ? "Special" : "Status",
		pw, ac, mv->pp, mv->maxpp);
	fit(82, 49, 12, 310, TEXT, ALIGN_LEFT, line);
	float y = wrap(10, 70, 12, 380, TEXT, m.desc, 5) + 6;
	if (m.cat == '-') return;
	/* how it does against each opposing Pokemon */
	int me = b->side >= 0 ? b->side % 2 : 0;
	g_text(10, y, 11, MUTED, ALIGN_LEFT, "Against:");
	y += 14;
	for (int k = 0; k < ps_per_half(b); k++) {
		const PSMon *foe = &b->field[!me][k];
		if (!foe->species[0] || ps_fainted(foe->condition)) continue;
		SpeciesInfo si;
		const char *types = foe->tera[0] ? foe->tera : dex_species(foe->species, b->gen, &si) ? si.types : "";
		int e = dex_effectiveness(t, types, b->gen);
		const char *label = e == 0 ? "no effect" : e == 1 ? "1/4x" : e == 2 ? "1/2x" : e == 4 ? "1x" : e == 8 ? "2x" : e == 16 ? "4x" : "?";
		uint32_t col = e == 0 ? 0x909090FF : e < 4 ? 0x70B070FF : e == 4 ? TEXT : 0xF08A60FF;
		uformat(line, sizeof line, "%s  %s", foe->species, label);
		fit(20, y, 13, 370, col, ALIGN_LEFT, line);
		y += 16;
	}
}

void inspect_draw(UI *ui, PSClient *c) {
	PSBattle *b = &c->battle;
	int per = ps_per_half(b), me = b->side >= 0 ? b->side % 2 : 0;
	g_screen(0);
	/* L/R picked a Pokemon on the field */
	if (ui->inspect_target >= 0) {
		int n = 0;
		for (int h = 0; h < 2; h++) {
			int half = h ? me : !me;
			for (int k = 0; k < per; k++) {
				const PSMon *m = &b->field[half][k];
				if (!m->species[0] || ps_fainted(m->condition)) continue;
				if (n++ != ui->inspect_target % 6) continue;
				if (half == me && !b->spectating) {
					for (int t = 0; t < b->nteam; t++)
						if (b->team[t].active && !strcmp(b->team[t].species, m->species)) { own_panel(c, &b->team[t]); goto done; }
				}
				foe_panel(c, m, m->side);
				goto done;
			}
		}
	}
	int arg;
	if ((arg = cursor_arg(ui, ACT_MOVE)) >= 0) move_panel(c, arg);
	else if ((arg = cursor_arg(ui, ACT_SWITCH)) >= 0 || (arg = cursor_arg(ui, ACT_PREVIEW)) >= 0) own_panel(c, &b->team[arg]);
	else {
		/* default: the first opposing Pokemon */
		for (int k = 0; k < per; k++) {
			const PSMon *m = &b->field[!me][k];
			if (m->species[0] && !ps_fainted(m->condition)) { foe_panel(c, m, m->side); goto done; }
		}
		g_rect(0, FIELD_TOP, TOP_W, SCREEN_H - FIELD_TOP, 0x141A24F4);
	}
done:
	g_rect(0, SCREEN_H - 14, TOP_W, 14, 0x000000C0);
	g_text(TOP_W / 2, SCREEN_H - 13, 10, MUTED, ALIGN_CENTER, "Holding Y: L / R to look at each Pokemon on the field");
	g_screen(1);
}
