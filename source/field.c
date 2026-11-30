/* The battle on the top screen: background, sprites, move effects, weather, hazards, badges,
   teams, the colored battle log, and the hold-Y info panel. */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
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

/* ---------------- layout ---------------- */

/* position of one field slot: the player's half is drawn near the viewer */
static void sprite_spot(bool mine, int letter, int per, float *x, float *y, float *size) {
	if (per == 1) {
		*size = mine ? 118 : 104;
		*x = mine ? 62 : 236;
		*y = mine ? 82 : 22;
	} else if (per == 2) {
		*size = mine ? 96 : 84;
		/* the opposing side is mirrored: its first slot stands on the right */
		*x = mine ? 66 + (float)letter * 84 : 272 - (float)letter * 72;
		*y = mine ? 94 + (float)letter * 8 : 30 + (float)(1 - letter) * 8;
	} else {
		*size = mine ? 76 : 68;
		*x = mine ? 68 + (float)letter * 64 : 286 - (float)letter * 52;
		*y = mine ? 112 : 38;
	}
}

static void spot_center(bool mine, int letter, int per, float *cx, float *cy) {
	float x, y, s;
	sprite_spot(mine, letter, per, &x, &y, &s);
	*cx = x + s / 2;
	*cy = y + s * 0.62f;
}

static float progress(const PSAnim *a) {
	if (a->kind == ANIM_NONE || !a->length) return -1;
	uint32_t now = ps_now_ms();
	if ((int32_t)(now - a->start) < 0) return -1;
	float p = (float)(now - a->start) / (float)a->length;
	return p >= 1 ? -1 : p;
}

/* offset and visibility of a Pokemon while an animation plays */
static bool anim_pose(const PSClient *c, int half, int slot, bool mine, float size, float *dx, float *dy, int *dim) {
	*dx = *dy = 0;
	*dim = 0;
	const PSAnim *a = &c->anim;
	float p = progress(a);
	if (p < 0) return false;
	float dir = mine ? 1.0f : -1.0f;
	MoveInfo mi = {0};
	if (a->kind == ANIM_MOVE && a->half == half && a->slot == slot) {
		bool physical = dex_move(a->move, c->battle.gen, &mi) && mi.cat == 'P';
		float reach = physical ? 0.30f : 0.08f;          /* specials just lean in */
		float k = p < 0.45f ? p / 0.45f : p < 0.6f ? 1 : (1 - p) / 0.4f;
		*dx = dir * k * size * reach;
		*dy = -dir * k * size * reach * 0.4f;
	} else if (a->half != half || a->slot != slot) return false;
	else if (a->kind == ANIM_SWITCH) {
		float k = 1 - p;
		*dx = -dir * k * k * 140;
	} else if (a->kind == ANIM_DAMAGE) {
		float amp = a->strong ? 7 : 4;
		*dx = (float)((int)(p * 14) % 2 ? amp : -amp) * (1 - p);
		*dim = p < 0.5f && (int)(p * 10) % 2;
	} else if (a->kind == ANIM_HEAL) {
		*dy = -5 * (p < 0.5f ? p : 1 - p);
	} else if (a->kind == ANIM_FAINT) {
		*dy = p * size * 0.6f;
		*dim = 1;
		return true;                             /* still drawn while it falls */
	}
	return false;
}

/* ---------------- move effects ---------------- */

static uint32_t with_alpha(uint32_t c, float a) {
	if (a < 0) a = 0;
	if (a > 1) a = 1;
	return (c & 0xFFFFFF00u) | (uint32_t)(a * 255.0f);
}

static uint32_t lighter(uint32_t c) { return pale(c, 45); }

static void burst(float cx, float cy, float r, uint32_t color, float alpha) {
	/* an eight-pointed star */
	for (int i = 0; i < 8; i++) {
		float a = (float)i * 0.785f, b = a + 0.2f, d = a - 0.2f;
		float len = i % 2 ? r : r * 0.6f;
		g_tri(cx, cy, cx + cosf(b) * r * 0.25f, cy + sinf(b) * r * 0.25f, cx + cosf(a) * len, cy + sinf(a) * len, with_alpha(color, alpha));
		g_tri(cx, cy, cx + cosf(d) * r * 0.25f, cy + sinf(d) * r * 0.25f, cx + cosf(a) * len, cy + sinf(a) * len, with_alpha(color, alpha));
	}
	g_ellipse(cx - r * 0.3f, cy - r * 0.3f, r * 0.6f, r * 0.6f, with_alpha(0xFFFFFFFF, alpha * 0.8f));
}

static void orb(float x, float y, float r, uint32_t color, float alpha) {
	g_ellipse(x - r * 1.6f, y - r * 1.6f, r * 3.2f, r * 3.2f, with_alpha(color, alpha * 0.35f));
	g_ellipse(x - r, y - r, r * 2, r * 2, with_alpha(color, alpha));
	g_ellipse(x - r * 0.45f, y - r * 0.45f, r * 0.9f, r * 0.9f, with_alpha(0xFFFFFFFF, alpha));
}

static void beam(float x1, float y1, float x2, float y2, float width, uint32_t color, float alpha) {
	float dx = x2 - x1, dy = y2 - y1, len = sqrtf(dx * dx + dy * dy);
	if (len < 1) return;
	float nx = -dy / len * width / 2, ny = dx / len * width / 2;
	uint32_t c = with_alpha(color, alpha);
	g_tri(x1 + nx, y1 + ny, x1 - nx, y1 - ny, x2 + nx, y2 + ny, c);
	g_tri(x1 - nx, y1 - ny, x2 - nx, y2 - ny, x2 + nx, y2 + ny, c);
	nx *= 0.35f;
	ny *= 0.35f;
	c = with_alpha(0xFFFFFFFF, alpha);
	g_tri(x1 + nx, y1 + ny, x1 - nx, y1 - ny, x2 + nx, y2 + ny, c);
	g_tri(x1 - nx, y1 - ny, x2 - nx, y2 - ny, x2 + nx, y2 + ny, c);
}

static void bolt(float x, float top, float bottom, uint32_t color, float alpha) {
	float y = top, px = x;
	for (int i = 0; i < 6 && y < bottom; i++) {
		float ny = y + (bottom - top) / 6, nx = x + (i % 2 ? 8.0f : -8.0f);
		beam(px, y, nx, ny, 5, color, alpha);
		px = nx;
		y = ny;
	}
}

static float shake_x, shake_y; /* the whole field shakes on big hits */

static void move_effect(const PSClient *c, int me, int per) {
	const PSAnim *a = &c->anim;
	float p = progress(a);
	if (p < 0 || a->kind != ANIM_MOVE || !a->move[0]) return;
	int i = dex_find_move(a->move);
	TBMoveInfo m;
	if (i < 0) return;
	dex_move_at(i, &m);
	uint32_t col = type_color(m.type), light = lighter(col);
	bool mine = a->half == me;
	float ax, ay, tx, ty;
	spot_center(mine, a->slot, per, &ax, &ay);
	/* the target, or the middle of the other side for spread moves and moves with no target */
	bool has_target = a->target_half >= 0 && !(a->target_half == a->half && a->target_slot == a->slot);
	if (has_target) spot_center(a->target_half == me, a->target_slot, per, &tx, &ty);
	else { spot_center(!mine, per / 2, per, &tx, &ty); }
	char id[40];
	snprintf(id, sizeof id, "%s", m.id);
	bool is_beam = strstr(id, "beam") || strstr(id, "ray") || strstr(id, "cannon") || strstr(id, "laser") || strstr(id, "pulse");

	if (m.cat == '-') {
		/* status moves: rings of sparkles on the user, then on the target if it's someone else */
		float cx = has_target && p > 0.5f ? tx : ax, cy = has_target && p > 0.5f ? ty : ay;
		float q = has_target ? fmodf(p * 2, 1) : p;
		for (int k = 0; k < 8; k++) {
			float ang = (float)k * 0.785f + q * 3.0f, r = 14 + q * 22;
			g_ellipse(cx + cosf(ang) * r - 3, cy + sinf(ang) * r * 0.7f - 3, 6, 6, with_alpha(k % 2 ? light : col, 1 - q));
		}
		return;
	}
	if (!strcmp(m.type, "Electric")) {
		if (p > 0.2f && p < 0.8f) {
			bolt(tx, FIELD_TOP, ty, light, 1 - fabsf(p - 0.5f) * 2);
			if (a->spread) for (int k = 0; k < per; k++) { float x, y; spot_center(!mine, k, per, &x, &y); bolt(x, FIELD_TOP, y, light, 0.7f); }
		}
	} else if (!strcmp(m.type, "Ground") && m.cat == 'P') {
		if (p > 0.3f) {
			shake_x = sinf(p * 60) * 5 * (1 - p);
			for (int k = 0; k < 6; k++) g_ellipse(tx - 40 + k * 14, ty + 18 - (p - 0.3f) * 30 * (k % 3 + 1), 10, 8, with_alpha(0xA08050FF, 1 - p));
		}
	} else if (!strcmp(m.type, "Rock") && m.cat == 'P') {
		for (int k = 0; k < 4; k++) {
			float fall = (p - k * 0.1f) / 0.5f;
			if (fall < 0 || fall > 1.2f) continue;
			float x = tx - 24 + k * 16, y = FIELD_TOP + (ty - FIELD_TOP) * (fall > 1 ? 1 : fall);
			g_tri(x, y - 10, x - 9, y + 6, x + 9, y + 6, with_alpha(0x8A7A60FF, 1.2f - fall));
		}
	} else if (m.cat == 'S') {
		if (is_beam && p > 0.1f && p < 0.65f) {
			float grow = (p - 0.1f) / 0.25f;
			if (grow > 1) grow = 1;
			beam(ax, ay, ax + (tx - ax) * grow, ay + (ty - ay) * grow, 12, col, p < 0.5f ? 0.9f : (0.65f - p) / 0.15f);
		} else if (!is_beam && p > 0.1f && p < 0.6f) {
			float t = (p - 0.1f) / 0.5f;
			for (int k = 3; k >= 0; k--) {
				float tt = t - (float)k * 0.07f;
				if (tt < 0) continue;
				orb(ax + (tx - ax) * tt, ay + (ty - ay) * tt - sinf(tt * 3.14f) * 14, 7 - (float)k * 1.4f, col, 1 - (float)k * 0.2f);
			}
		}
	}
	/* the hit itself */
	if (p > 0.55f && p < 0.95f) {
		float q = (p - 0.55f) / 0.4f;
		if (a->spread) {
			for (int k = 0; k < per; k++) {
				float x, y;
				spot_center(!mine, k, per, &x, &y);
				burst(x, y, 12 + q * 22, col, 1 - q);
			}
		} else burst(tx, ty, 12 + q * 24, col, 1 - q);
	}
}

/* ---------------- weather, terrain, hazards ---------------- */

static bool has(const char *a, const char *b) { return strstr(a, b) != NULL; }

static void weather_overlay(const PSBattle *b) {
	float t = (float)(ps_now_ms() % 100000) / 1000.0f;
	const char *w = b->weather;
	if (has(w, "Rain") || has(w, "Primordial")) {
		g_rect(0, FIELD_TOP, TOP_W, FIELD_BOTTOM - FIELD_TOP, 0x30509038);
		for (int k = 0; k < 40; k++) {
			float x = fmodf((float)(k * 53) + t * 160, 440) - 20, y = FIELD_TOP + fmodf((float)(k * 37) + t * 300, 178);
			g_tri(x, y, x + 1.5f, y, x - 4, y + 12, 0xB0C8F0B0);
		}
	} else if (has(w, "Sun") || has(w, "Desolate")) {
		g_rect(0, FIELD_TOP, TOP_W, FIELD_BOTTOM - FIELD_TOP, 0xFFC84022);
		g_ellipse(330, FIELD_TOP - 40, 120, 120, 0xFFF0A040);
	} else if (has(w, "Sand")) {
		g_rect(0, FIELD_TOP, TOP_W, FIELD_BOTTOM - FIELD_TOP, 0xC8A05038);
		for (int k = 0; k < 50; k++) {
			float x = fmodf((float)(k * 71) + t * 220, 420) - 10, y = FIELD_TOP + fmodf((float)(k * 29) + t * 25, 178);
			g_ellipse(x, y, 3, 2, 0xE0C080C0);
		}
	} else if (has(w, "Hail") || has(w, "Snow")) {
		g_rect(0, FIELD_TOP, TOP_W, FIELD_BOTTOM - FIELD_TOP, 0xD0E8FF28);
		for (int k = 0; k < 40; k++) {
			float x = fmodf((float)(k * 61) + t * 30, 410), y = FIELD_TOP + fmodf((float)(k * 43) + t * 60, 178);
			g_ellipse(x, y, 4, 4, 0xFFFFFFD0);
		}
	}
	for (int i = 0; i < b->nfields; i++) {
		const char *f = b->fields[i];
		uint32_t c = has(f, "Electric") ? 0xF0D03040 : has(f, "Grassy") ? 0x50C05040 : has(f, "Misty") ? 0xF0A0D040 :
			has(f, "Psychic") ? 0xB060E040 : 0;
		if (c) g_grad(0, 120, TOP_W, FIELD_BOTTOM - 120, c & 0xFFFFFF00u, c);
		if (has(f, "Trick Room")) {
			g_rect(0, FIELD_TOP, TOP_W, FIELD_BOTTOM - FIELD_TOP, 0xA060C028);
			for (int x = 0; x < TOP_W; x += 40) g_rect((float)x, FIELD_TOP, 1, FIELD_BOTTOM - FIELD_TOP, 0xC090E060);
		}
	}
}

/* hazards on the ground in front of a side, screens as colored walls */
static void side_conditions(const PSBattle *b, int half, bool mine) {
	float gx = mine ? 70 : 250, gy = mine ? 186 : 104, wx = mine ? 40 : 222, wy = mine ? 80 : 20, ww = mine ? 170 : 150, wh = mine ? 110 : 90;
	for (int s = half; s < 4; s += 2) {
		for (int i = 0; i < b->nconditions[s]; i++) {
			const char *c = b->conditions[s][i];
			int layers = b->condition_layers[s][i];
			if (has(c, "Stealth Rock")) {
				for (int k = 0; k < 3; k++) { float x = gx + (float)k * 16; g_tri(x, gy - 9, x - 7, gy + 3, x + 7, gy + 3, 0x8C8070FF); }
			} else if (has(c, "Toxic Spikes")) {
				for (int k = 0; k < layers; k++) { float x = gx + 56 + (float)k * 12; g_tri(x, gy - 7, x - 5, gy + 3, x + 5, gy + 3, 0xA040C0FF); }
			} else if (has(c, "Spikes")) {
				for (int k = 0; k < layers; k++) { float x = gx + 84 + (float)k * 12; g_tri(x, gy - 7, x - 5, gy + 3, x + 5, gy + 3, 0x404040FF); }
			} else if (has(c, "Sticky Web")) {
				for (int k = 0; k < 4; k++) g_rect(gx - 10 + (float)k * 10, gy - 12, 1, 18, 0xF0F0F0C0);
				g_rect(gx - 12, gy - 4, 42, 1, 0xF0F0F0C0);
			} else if (has(c, "Reflect")) g_rect(wx, wy, ww, wh, 0xF080C030);
			else if (has(c, "Light Screen")) g_rect(wx, wy, ww, wh, 0xF0E06030);
			else if (has(c, "Aurora Veil")) g_rect(wx, wy, ww, wh, 0x80E0F030);
		}
	}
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

static void draw_mon_sprite(const PSMon *m, bool back, float x, float y, float size, int dim) {
	const Sprite *s = m->substitute ? image_get(back ? "sprites/substitutes/gen5-back/substitute.png" : "sprites/substitutes/gen5/substitute.png")
		: sprite_get_animated(m->species, back, m->shiny);
	if (!s) {
		g_ellipse(x + size / 4, y + size / 3, size / 2, size / 2, 0xA8A87880);
		fit(x + size / 2, y + size / 2, 11, size, BLACK, ALIGN_CENTER, m->species);
		return;
	}
	/* animated frames vary in size; keep the scale of a 96px sprite so everything matches */
	float scale = size / 96.0f;
	float w = (float)s->w * scale, h = (float)s->h * scale;
	g_image(s->tex, x + (size - w) / 2, y + (size - h), w, h, dim);
}

void field_draw(UI *ui, PSClient *c) {
	PSBattle *b = &c->battle;
	int me = b->side >= 0 ? b->side % 2 : 0, per = ps_per_half(b);
	shake_x = shake_y = 0;
	if (c->anim.kind == ANIM_DAMAGE && c->anim.strong) {
		float p = progress(&c->anim);
		if (p >= 0) shake_x = sinf(p * 50) * 4 * (1 - p);
	}

	/* background: the website's, or a plain arena while it downloads */
	char bg[96];
	field_background(&ui->settings, b, bg, sizeof bg);
	const Sprite *back = image_get(bg);
	if (back) {
		float scale = TOP_W / (float)back->w, h = (float)back->h * scale;
		g_image(back->tex, shake_x, FIELD_BOTTOM - h + (h - (FIELD_BOTTOM - FIELD_TOP)) * 0.25f, TOP_W, h, 0);
	} else {
		g_grad(0, FIELD_TOP, TOP_W, 70, 0x8FB4D8FF, 0xE8D2A8FF);
		g_grad(0, 90, TOP_W, 108, 0xD9AE74FF, 0xB98550FF);
		g_ellipse(206, 100, 168, 36, 0xE8C690FF);
		g_ellipse(34, 170, 196, 44, 0xE8C690FF);
	}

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

	side_conditions(b, !me, false);
	for (int h = 0; h < 2; h++) {
		int half = h ? me : !me;          /* far side first, so the near side overlaps it */
		bool mine = half == me;
		for (int k = 0; k < per; k++) {
			const PSMon *m = &b->field[half][k];
			float x, y, size, dx, dy;
			int dim;
			sprite_spot(mine, k, per, &x, &y, &size);
			if (!m->species[0]) continue;
			bool falling = anim_pose(c, half, k, mine, size, &dx, &dy, &dim);
			if (ps_fainted(m->condition) && !falling) continue;
			if (m->dynamax) { x -= size * 0.1f; y -= size * 0.2f; size *= 1.2f; }
			g_ellipse(x + size * 0.18f + shake_x, y + size * 0.86f, size * 0.64f, size * 0.16f, 0x00000040);
			draw_mon_sprite(m, mine, x + dx + shake_x, y + dy + shake_y, size, dim);
		}
		if (!mine) side_conditions(b, me, true);
	}
	weather_overlay(b);
	move_effect(c, me, per);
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
	if (b->turn) {
		char t[24];
		uformat(t, sizeof t, "Turn %d", b->turn);
		g_rect(4, 23, 58, 17, 0x00000090);
		g_text(33, 24, 13, WHITE, ALIGN_CENTER, t);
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
