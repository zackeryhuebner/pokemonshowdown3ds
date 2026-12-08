/* Plays back the website's battle animations from romfs/anims.bin (see tools/gen-anims.js).

   A recording is what one animation function did to the website's scene: effect images, each with
   a queue of steps (appear, wait, move, fade), a queue of steps per Pokemon sprite, background
   flashes and backdrop shakes. Positions are stored as a constant plus multiples of the
   participants' positions, so they work for any slot. Steps are played the way jQuery plays them:
   one after another, each one tweening the element's left/top/width/height/opacity in the
   640x360 frame with an easing per property. */
#include "anims.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float base; int8_t ref[2]; float coef[2]; } ACoord;
typedef struct { ACoord x, y; float z, scale, xscale, yscale, opacity; } ALoc;
typedef enum { ST_DELAY, ST_SET, ST_ANIM, ST_OPACITY } StepKind;
typedef struct { uint8_t kind, tr; bool hide; uint16_t dur; float value; ALoc loc; } AStep;
typedef struct { int n; AStep *s; } AQueue;
typedef struct { uint16_t fx; AQueue q; } AElem;
typedef struct { uint16_t bg, delay, dur; float opacity; } ABgUse;
typedef struct { uint8_t k; uint16_t dur; int16_t v; } AShake;

struct AnimRec {
	int id, variant;
	unsigned used;
	uint16_t duration;
	int nel, nmon, nbg, nshake;
	AElem *el;
	AQueue mon[4];
	ABgUse *bg;
	AShake *shake;
};

typedef struct { char *path; float w, h; bool gen5; } AFx;
typedef struct { char *name; uint32_t off[AV_COUNT]; } AName;

static FILE *file;
static AFx *fx;
static int nfx;
static AnimBg *bgs;
static int nbgs;
static AName *names;
static int nnames;

#define CACHE 6
static AnimRec *cache[CACHE];
static unsigned clock_;

/* ---------------- reading ---------------- */

typedef struct { const uint8_t *p, *end; bool bad; } Rd;
static bool need(Rd *r, size_t n) { if (r->bad || (size_t)(r->end - r->p) < n) { r->bad = true; return false; } return true; }
static uint8_t u8(Rd *r) { if (!need(r, 1)) return 0; return *r->p++; }
static int8_t i8(Rd *r) { return (int8_t)u8(r); }
static uint16_t u16(Rd *r) { if (!need(r, 2)) return 0; uint16_t v = (uint16_t)(r->p[0] | r->p[1] << 8); r->p += 2; return v; }
static int16_t i16(Rd *r) { return (int16_t)u16(r); }
static uint32_t u32(Rd *r) {
	if (!need(r, 4)) return 0;
	uint32_t v = (uint32_t)r->p[0] | (uint32_t)r->p[1] << 8 | (uint32_t)r->p[2] << 16 | (uint32_t)r->p[3] << 24;
	r->p += 4;
	return v;
}
static char *str(Rd *r) {
	uint8_t n = u8(r);
	if (!need(r, n)) return NULL;
	char *s = malloc((size_t)n + 1);
	if (!s) { r->bad = true; return NULL; }
	memcpy(s, r->p, n);
	s[n] = 0;
	r->p += n;
	return s;
}

static bool read_at(long off, size_t n, uint8_t *buf) {
	return file && fseek(file, off, SEEK_SET) == 0 && fread(buf, 1, n, file) == n;
}

void anims_close(void) {
	for (int i = 0; i < CACHE; i++) {
		AnimRec *r = cache[i];
		if (!r) continue;
		for (int k = 0; k < r->nel; k++) free(r->el[k].q.s);
		for (int k = 0; k < 4; k++) free(r->mon[k].s);
		free(r->el);
		free(r->bg);
		free(r->shake);
		free(r);
		cache[i] = NULL;
	}
	for (int i = 0; i < nfx; i++) free(fx[i].path);
	for (int i = 0; i < nnames; i++) free(names[i].name);
	free(fx);
	free(bgs);
	free(names);
	fx = NULL;
	bgs = NULL;
	names = NULL;
	nfx = nbgs = nnames = 0;
	if (file) fclose(file);
	file = NULL;
}

bool anims_open(const char *path) {
	anims_close();
	file = fopen(path, "rb");
	if (!file) return false;
	/* the header (images, backgrounds, the name table) is read whole; recordings on demand */
	fseek(file, 0, SEEK_END);
	long size = ftell(file);
	size_t head = size < (1 << 17) ? (size_t)size : (1 << 17);
	uint8_t *buf = malloc(head);
	if (!buf || !read_at(0, head, buf)) { free(buf); anims_close(); return false; }
	Rd r = {buf, buf + head, false};
	char *magic = str(&r);
	bool ok = magic && !strcmp(magic, "PSAN") && u32(&r) == 1;
	free(magic);
	if (ok) {
		nfx = (int)u32(&r);
		fx = calloc((size_t)nfx + 1, sizeof *fx);
		for (int i = 0; fx && i < nfx && !r.bad; i++) {
			fx[i].path = str(&r);
			fx[i].w = u16(&r);
			fx[i].h = u16(&r);
			fx[i].gen5 = u8(&r);
		}
		nbgs = (int)u32(&r);
		bgs = calloc((size_t)nbgs + 1, sizeof *bgs);
		for (int i = 0; bgs && i < nbgs && !r.bad; i++) {
			bgs[i].kind = (AnimBgKind)u8(&r);
			bgs[i].c1 = u32(&r);
			bgs[i].stop = u8(&r);
			bgs[i].c2 = u32(&r);
			char *p = str(&r);
			snprintf(bgs[i].path, sizeof bgs[i].path, "%s", p ? p : "");
			free(p);
		}
		nnames = (int)u32(&r);
		names = calloc((size_t)nnames + 1, sizeof *names);
		for (int i = 0; names && i < nnames && !r.bad; i++) {
			names[i].name = str(&r);
			for (int v = 0; v < AV_COUNT; v++) names[i].off[v] = u32(&r);
		}
		ok = fx && bgs && names && !r.bad;
	}
	free(buf);
	if (!ok) { anims_close(); return false; }
	return true;
}

int anims_find(const char *name) {
	int lo = 0, hi = nnames - 1;
	while (lo <= hi) {
		int mid = (lo + hi) / 2, c = strcmp(name, names[mid].name ? names[mid].name : "");
		if (!c) return mid;
		if (c < 0) hi = mid - 1;
		else lo = mid + 1;
	}
	return -1;
}

int anims_duration(int id, AnimVariant v) {
	if (id < 0 || id >= nnames || v >= AV_COUNT || !names[id].off[v]) return -1;
	uint8_t b[4];
	if (!read_at((long)names[id].off[v], 4, b)) return -1;
	return b[2] | b[3] << 8;
}

static void read_loc(Rd *r, ALoc *l) {
	ACoord *c[2] = {&l->x, &l->y};
	for (int k = 0; k < 2; k++) {
		c[k]->base = (float)i16(r) / 4;
		for (int j = 0; j < 2; j++) {
			uint8_t ref = u8(r);
			c[k]->ref[j] = ref == 0xFF || ref > 3 ? -1 : (int8_t)ref;
			c[k]->coef[j] = (float)i8(r) / 16;
		}
	}
	l->z = i16(r);
	l->scale = (float)i16(r) / 1000;
	l->xscale = (float)i16(r) / 1000;
	l->yscale = (float)i16(r) / 1000;
	l->opacity = (float)u16(r) / 1000;
}

static void read_queue(Rd *r, AQueue *q) {
	q->n = u8(r);
	q->s = q->n ? calloc((size_t)q->n, sizeof *q->s) : NULL;
	if (q->n && !q->s) { r->bad = true; q->n = 0; return; }
	for (int i = 0; i < q->n; i++) {
		AStep *s = &q->s[i];
		uint8_t k = u8(r);
		s->kind = k & 0x7F;
		s->hide = (k & 0x80) != 0;
		s->dur = u16(r);
		if (s->kind == ST_ANIM) s->tr = u8(r);
		if (s->kind == ST_OPACITY) s->value = (float)u16(r) / 1000;
		if (s->kind == ST_SET || s->kind == ST_ANIM) read_loc(r, &s->loc);
	}
}

static void free_rec(AnimRec *r) {
	if (!r) return;
	for (int k = 0; k < r->nel; k++) free(r->el[k].q.s);
	for (int k = 0; k < 4; k++) free(r->mon[k].s);
	free(r->el);
	free(r->bg);
	free(r->shake);
	free(r);
}

const AnimRec *anims_get(int id, AnimVariant v) {
	if (id < 0 || id >= nnames || v >= AV_COUNT || !names[id].off[v]) return NULL;
	int slot = 0;
	for (int i = 0; i < CACHE; i++) {
		if (cache[i] && cache[i]->id == id && cache[i]->variant == (int)v) { cache[i]->used = ++clock_; return cache[i]; }
		if (!cache[i] || (cache[slot] && cache[i]->used < cache[slot]->used)) slot = i;
	}
	uint8_t lenb[2];
	long off = (long)names[id].off[v];
	if (!read_at(off, 2, lenb)) return NULL;
	size_t len = (size_t)(lenb[0] | lenb[1] << 8);
	uint8_t *buf = malloc(len ? len : 1);
	if (!buf || !read_at(off + 2, len, buf)) { free(buf); return NULL; }
	AnimRec *rec = calloc(1, sizeof *rec);
	Rd r = {buf, buf + len, false};
	if (rec) {
		rec->id = id;
		rec->variant = (int)v;
		rec->duration = u16(&r);
		rec->nel = u8(&r);
		rec->el = calloc((size_t)rec->nel + 1, sizeof *rec->el);
		for (int i = 0; rec->el && i < rec->nel; i++) {
			rec->el[i].fx = u16(&r);
			u8(&r);
			read_queue(&r, &rec->el[i].q);
		}
		rec->nmon = u8(&r);
		for (int i = 0; i < rec->nmon; i++) {
			AQueue q;
			read_queue(&r, &q);
			if (i < 4) rec->mon[i] = q;
			else free(q.s);
		}
		if (rec->nmon > 4) rec->nmon = 4;
		rec->nbg = u8(&r);
		rec->bg = calloc((size_t)rec->nbg + 1, sizeof *rec->bg);
		for (int i = 0; rec->bg && i < rec->nbg; i++) {
			rec->bg[i].bg = u16(&r);
			rec->bg[i].delay = u16(&r);
			rec->bg[i].dur = u16(&r);
			rec->bg[i].opacity = (float)u16(&r) / 1000;
		}
		rec->nshake = u8(&r);
		rec->shake = calloc((size_t)rec->nshake + 1, sizeof *rec->shake);
		for (int i = 0; rec->shake && i < rec->nshake; i++) {
			rec->shake[i].k = u8(&r);
			rec->shake[i].dur = u16(&r);
			rec->shake[i].v = i16(&r);
		}
		if (r.bad || !rec->el || !rec->bg || !rec->shake) { free_rec(rec); rec = NULL; }
		else {
			for (int i = 0; i < rec->nel; i++) if (rec->el[i].fx >= nfx) rec->el[i].fx = 0;
			for (int i = 0; i < rec->nbg; i++) if (rec->bg[i].bg >= nbgs) rec->bg[i].bg = 0;
		}
	}
	free(buf);
	if (!rec) return NULL;
	free_rec(cache[slot]);
	rec->used = ++clock_;
	cache[slot] = rec;
	return rec;
}

/* ---------------- the website's geometry ---------------- */

AnimRect anims_pos(float x, float y, float z, float scale, float xscale, float yscale, float opacity,
		float w, float h, float yoff, bool gen5) {
	float s = gen5 ? 2.0f - z / 200 : 1.5f - 0.5f * (z / 200);
	if (s < 0.1f) s = 0.1f;
	float left = 210 + (410 - 190) * (z / 200), top = 245 + (135 - 245) * (z / 200);
	left += floorf(x * s);
	top -= floorf(y * s);
	(void)scale; /* only a default for xscale and yscale, already resolved */
	float width = floorf(w * s * xscale);
	float height = floorf(h * s * yscale);
	float hoffset = floorf((h - yoff * 2) * s * yscale);
	left -= floorf(width / 2);
	top -= floorf(hoffset / 2);
	return (AnimRect){left, top, width, height, opacity};
}

void anims_place(bool far, int slot, int per, float *x, float *y, float *z) {
	float dir = far ? 1.0f : -1.0f;
	*x = per == 2 ? (float)(slot * -100 + 18) * dir : per >= 3 ? (float)(slot * -70 + 20) * dir : 0;
	*y = far ? (float)slot * 7 : (float)slot * -10;
	*z = far ? 200 : 0;
}

/* ---------------- playing ---------------- */

static float coord(const ACoord *c, const AnimPart *parts, bool y) {
	float v = c->base;
	for (int j = 0; j < 2; j++) if (c->ref[j] >= 0) v += c->coef[j] * (y ? parts[c->ref[j]].y : parts[c->ref[j]].x);
	return v;
}

static AnimRect place(const ALoc *l, const AnimPart *parts, float w, float h, bool gen5) {
	return anims_pos(coord(&l->x, parts, false), coord(&l->y, parts, true), l->z, l->scale, l->xscale, l->yscale,
		l->opacity, w, h, 0, gen5);
}

/* jQuery's easings, as the client defines them */
typedef enum { E_LINEAR, E_SWING, E_QUAD_UP, E_QUAD_DOWN, E_BALL_UP, E_BALL_DOWN } Ease;
static float ease(Ease e, float p) {
	switch (e) {
	case E_SWING: return 0.5f - cosf(p * 3.14159265f) / 2;
	case E_QUAD_UP: return 1 - (1 - p) * (1 - p);
	case E_QUAD_DOWN: return p * p;
	case E_BALL_UP: return -3 * p * p + 4 * p;
	case E_BALL_DOWN: { float q = 1 - p; return 1 - (-3 * q * q + 4 * q); }
	default: return p;
	}
}

enum { TR_LINEAR, TR_SWING, TR_ACCEL, TR_DECEL, TR_BALLISTIC, TR_BALLISTIC_UNDER, TR_BALLISTIC2, TR_BALLISTIC2_BACK,
	TR_BALLISTIC2_UNDER, TR_ALL_SWING };

/* BattleScene.posT: an easing for left/top/width/height and one for opacity */
static void easings(int tr, const AnimRect *to, const AnimRect *old, float z, Ease *pos, Ease *top, Ease *opac) {
	*pos = *top = E_LINEAR;
	*opac = E_LINEAR;
	bool up = to->top < old->top;
	switch (tr) {
	case TR_SWING: *pos = *top = E_SWING; break;
	case TR_ACCEL: *pos = *top = E_QUAD_DOWN; break;
	case TR_DECEL: *pos = *top = E_QUAD_UP; break;
	case TR_BALLISTIC: *top = up ? E_BALL_UP : E_BALL_DOWN; break;
	case TR_BALLISTIC_UNDER: *top = up ? E_BALL_DOWN : E_BALL_UP; break;
	case TR_BALLISTIC2: *top = up ? E_QUAD_UP : E_QUAD_DOWN; break;
	case TR_BALLISTIC2_BACK: *top = z > 0 ? E_QUAD_UP : E_QUAD_DOWN; break;
	case TR_BALLISTIC2_UNDER: *top = up ? E_QUAD_DOWN : E_QUAD_UP; break;
	case TR_ALL_SWING: *pos = *top = *opac = E_SWING; break;
	default: break;
	}
}

static float mix(float a, float b, float k) { return a + (b - a) * k; }

/* runs a queue up to time t from a starting state. mon: oldLoc stays the rest position;
   effects measure ballistic arcs from where their segment started */
static AnimRect play(const AQueue *q, const AnimPart *parts, float w, float h, bool gen5, AnimRect state,
		AnimRect old, bool effect, float t) {
	float at = 0;
	for (int i = 0; i < q->n; i++) {
		const AStep *s = &q->s[i];
		switch (s->kind) {
		case ST_DELAY:
			if (t < at + s->dur) return state;
			at += s->dur;
			break;
		case ST_SET:
			state = place(&s->loc, parts, w, h, gen5);
			if (effect) old = state;
			if (s->hide) state.opacity = 0;
			break;
		case ST_ANIM: {
			AnimRect to = place(&s->loc, parts, w, h, gen5);
			if (t < at + s->dur) {
				Ease pe, te, oe;
				easings(s->tr, &to, &old, s->loc.z, &pe, &te, &oe);
				float p = s->dur ? (t - at) / s->dur : 1;
				if (p < 0) p = 0;
				float kp = ease(pe, p), kt = ease(te, p), ko = ease(oe, p);
				return (AnimRect){mix(state.left, to.left, kp), mix(state.top, to.top, kt), mix(state.width, to.width, kp),
					mix(state.height, to.height, kp), mix(state.opacity, to.opacity, ko)};
			}
			state = to;
			at += s->dur;
			break;
		}
		case ST_OPACITY:
			if (t < at + s->dur) {
				float p = s->dur ? (t - at) / s->dur : 1;
				state.opacity = mix(state.opacity, s->value, ease(E_SWING, p < 0 ? 0 : p));
				return state;
			}
			state.opacity = s->value;
			at += s->dur;
			break;
		}
	}
	return state;
}

int anims_elements(const AnimRec *r) { return r ? r->nel : 0; }

bool anims_element(const AnimRec *r, int i, const AnimPart *parts, float t, AnimRect *out, int *fxi) {
	if (!r || i < 0 || i >= r->nel || !r->el[i].q.n) return false;
	const AElem *e = &r->el[i];
	const AFx *f = &fx[e->fx];
	float w = f->w, h = f->h;
	bool gen5 = f->gen5;
	if (f->path && f->path[0] == '@') { /* a participant's own sprite */
		int n = f->path[1] - '0';
		if (n < 0 || n > 3) return false;
		w = parts[n].w;
		h = parts[n].h;
		gen5 = true;
	}
	AnimRect zero = {0, 0, 0, 0, 0};
	*out = play(&e->q, parts, w, h, gen5, zero, zero, true, t);
	*fxi = e->fx;
	return out->opacity > 0.004f && out->width >= 1 && out->height >= 1;
}

bool anims_mon(const AnimRec *r, int p, const AnimPart *parts, float t, AnimRect *out) {
	if (!r || p < 0 || p >= r->nmon || !r->mon[p].n) return false;
	const AnimPart *me = &parts[p];
	AnimRect rest = anims_pos(me->x, me->y, me->z, 1, 1, 1, 1, me->w, me->h, 0, true);
	*out = play(&r->mon[p], parts, me->w, me->h, true, rest, rest, false, t);
	return true;
}

int anims_backgrounds(const AnimRec *r) { return r ? r->nbg : 0; }

/* BattleScene.backgroundEffect: fade in over 250 ms, hold, fade out over 250 ms */
bool anims_background(const AnimRec *r, int i, float t, const AnimBg **bg, float *opacity) {
	if (!r || i < 0 || i >= r->nbg) return false;
	const ABgUse *u = &r->bg[i];
	float a = t - u->delay, hold = u->dur > 250 ? u->dur - 250 : 0;
	float k;
	if (a < 0) return false;
	if (a < 250) k = ease(E_SWING, a / 250);
	else if (a < 250 + hold) k = 1;
	else if (a < 500 + hold) k = 1 - ease(E_SWING, (a - 250 - hold) / 250);
	else return false;
	*bg = &bgs[u->bg];
	*opacity = k * u->opacity;
	return *opacity > 0.004f;
}

float anims_shake(const AnimRec *r, float t) {
	if (!r || !r->nshake) return 0;
	float at = 0, v = 0;
	for (int i = 0; i < r->nshake; i++) {
		const AShake *s = &r->shake[i];
		if (s->k == 0) { if (t < at + s->dur) return v; at += s->dur; continue; }
		if (t < at + s->dur) return mix(v, s->v, ease(E_SWING, s->dur ? (t - at) / s->dur : 1));
		v = s->v;
		at += s->dur;
	}
	return v;
}

const char *anims_fx_path(int i) { return i >= 0 && i < nfx && fx[i].path ? fx[i].path : ""; }
int anims_fx_count(void) { return nfx; }
int anims_bg_count(void) { return nbgs; }
const char *anims_bg_path(int i) { return i >= 0 && i < nbgs && bgs[i].kind == ABG_IMAGE ? bgs[i].path : ""; }
const char *anims_name(int id) { return id >= 0 && id < nnames && names[id].name ? names[id].name : ""; }
