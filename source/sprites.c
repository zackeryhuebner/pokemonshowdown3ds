#include "sprites.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <curl/curl.h>
#include <gif_lib.h>
#include <jpeglib.h>
#include <png.h>
#include "dex.h"
#include "gfx.h"
#include "ps.h"

#define SLOTS 128         /* images kept in memory */
#define ANIM_SLOTS 10     /* of which animated */
#define PARALLEL 2
#define MAX_FILE (1024 * 1024)
#define MAX_SIDE 512      /* bigger images are scaled down */
#define MAX_FRAMES 160

enum { EMPTY, QUEUED, LOADING, READY, MISSING };
enum { KIND_STILL, KIND_ANIMATED, KIND_FILE };

typedef struct {
	char key[128], id[64];
	int kind;
	bool back, shiny;
	int state, attempt;
	unsigned used;
	Sprite sprite;
	/* animation */
	uint16_t *frames;
	int nframes, frame, delays[MAX_FRAMES];
	uint32_t next;
	const Sprite *still;  /* animated slot with no animation: show this */
	CURL *http;
	unsigned char *data;
	size_t len;
} Slot;

static Slot slots[SLOTS];
static CURLM *multi;
static char base[160], cache[200], ca[200];
static unsigned frame_no = 1;
static int active;

void sprites_init(const char *base_url, const char *cache_dir, const char *cafile) {
	snprintf(base, sizeof base, "%s", base_url);
	snprintf(cache, sizeof cache, "%s", cache_dir);
	snprintf(ca, sizeof ca, "%s", cafile);
	mkdir(cache, 0777);
	multi = curl_multi_init();
	if (multi) curl_multi_setopt(multi, CURLMOPT_MAXCONNECTS, (long)PARALLEL);
}

/* Paths to try, most specific first. Returns false when out of options. */
static bool candidate(const Slot *s, int n, char *out, size_t size) {
	if (s->kind == KIND_FILE) {
		if (n) return false;
		snprintf(out, size, "%s", s->id);
		return true;
	}
	char plain[64];
	snprintf(plain, sizeof plain, "%.*s", (int)strcspn(s->id, "-"), s->id);
	bool forme = strcmp(plain, s->id) != 0;
	int i = 0;
#define OPTION(...) do { if (i++ == n) { snprintf(out, size, __VA_ARGS__); return true; } } while (0)
	if (s->kind == KIND_ANIMATED) {
		const char *folder = s->back ? "gen5ani-back" : "gen5ani";
		if (s->shiny) OPTION("sprites/%s-shiny/%s.gif", folder, s->id);
		OPTION("sprites/%s/%s.gif", folder, s->id);
		return false;
	}
	const char *folder = s->back ? "gen5-back" : "gen5";
	if (s->shiny) OPTION("sprites/%s-shiny/%s.png", folder, s->id);
	OPTION("sprites/%s/%s.png", folder, s->id);
	if (!s->back) OPTION("sprites/dex/%s.png", s->id);
	if (forme) OPTION("sprites/%s/%s.png", folder, plain);
	if (s->back) OPTION("sprites/gen5/%s.png", s->id);
#undef OPTION
	return false;
}

static void cache_path(const char *name, char *out, size_t n) {
	snprintf(out, n, "%.150s/%.100s", cache, name);
	for (char *p = out + strlen(cache) + 1; *p; p++)
		if (*p == '/') *p = '_';
}

/* the same, for the offline download (pack.c), which fills this cache ahead of time */
bool sprites_candidate(const char *id, bool back, bool shiny, bool animated, int n, char *out, size_t size) {
	Slot s;
	memset(&s, 0, sizeof s);
	snprintf(s.id, sizeof s.id, "%s", id);
	s.kind = animated ? KIND_ANIMATED : KIND_STILL;
	s.back = back;
	s.shiny = shiny;
	return candidate(&s, n, out, size);
}
void sprites_cache_file(const char *name, char *out, size_t n) { cache_path(name, out, n); }

/* ---------- decoders, all to RGBA ---------- */

static unsigned char *decode_png(const unsigned char *data, size_t len, int *w, int *h) {
	png_image img;
	memset(&img, 0, sizeof img);
	img.version = PNG_IMAGE_VERSION;
	if (!png_image_begin_read_from_memory(&img, data, len)) return NULL;
	img.format = PNG_FORMAT_RGBA;
	if (!img.width || !img.height || img.width > 2048 || img.height > 2048) { png_image_free(&img); return NULL; }
	unsigned char *px = malloc(PNG_IMAGE_SIZE(img));
	if (!px || !png_image_finish_read(&img, NULL, px, 0, NULL)) { png_image_free(&img); free(px); return NULL; }
	*w = (int)img.width;
	*h = (int)img.height;
	return px;
}

typedef struct { struct jpeg_error_mgr base; jmp_buf jump; } JpegError;
static void jpeg_fail(j_common_ptr cinfo) { longjmp(((JpegError *)cinfo->err)->jump, 1); }

static unsigned char *decode_jpg(const unsigned char *data, size_t len, int *w, int *h) {
	struct jpeg_decompress_struct cinfo;
	JpegError jerr;
	unsigned char *volatile px = NULL, *volatile row = NULL;
	cinfo.err = jpeg_std_error(&jerr.base);
	jerr.base.error_exit = jpeg_fail;   /* the default calls exit() */
	if (setjmp(jerr.jump)) {
		jpeg_destroy_decompress(&cinfo);
		free(px);
		free(row);
		return NULL;
	}
	jpeg_create_decompress(&cinfo);
	jpeg_mem_src(&cinfo, (unsigned char *)data, (unsigned long)len);
	if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK || cinfo.image_width > 2048 || cinfo.image_height > 2048) {
		jpeg_destroy_decompress(&cinfo);
		return NULL;
	}
	cinfo.out_color_space = JCS_RGB;
	jpeg_start_decompress(&cinfo);
	*w = (int)cinfo.output_width;
	*h = (int)cinfo.output_height;
	px = malloc((size_t)*w * *h * 4);
	row = malloc((size_t)*w * 3);
	if (!px || !row) longjmp(jerr.jump, 1);
	while (cinfo.output_scanline < cinfo.output_height) {
		int y = (int)cinfo.output_scanline;
		unsigned char *r = row;
		jpeg_read_scanlines(&cinfo, &r, 1);
		for (int x = 0; x < *w; x++) {
			unsigned char *d = px + ((size_t)y * *w + x) * 4;
			d[0] = row[x * 3];
			d[1] = row[x * 3 + 1];
			d[2] = row[x * 3 + 2];
			d[3] = 255;
		}
	}
	jpeg_finish_decompress(&cinfo);
	jpeg_destroy_decompress(&cinfo);
	free(row);
	return px;
}

typedef struct { const unsigned char *p; size_t len, pos; } Mem;
static int gif_read(GifFileType *g, GifByteType *buf, int n) {
	Mem *m = g->UserData;
	size_t k = (size_t)n > m->len - m->pos ? m->len - m->pos : (size_t)n;
	memcpy(buf, m->p + m->pos, k);
	m->pos += k;
	return (int)k;
}

static uint16_t to5551(const unsigned char *c) {
	return (uint16_t)(((c[0] >> 3) << 11) | ((c[1] >> 3) << 6) | ((c[2] >> 3) << 1) | (c[3] >= 128));
}

/* every frame composited onto the full canvas, as RGBA5551 */
static void release(Slot *s);
/* textures live in the small linear heap: when one can't be made, drop the image unused longest */
static bool make_room(const Slot *keep) {
	Slot *old = NULL;
	for (int i = 0; i < SLOTS; i++) {
		Slot *t = &slots[i];
		if (t != keep && t->state == READY && t->sprite.tex && t->used < frame_no && (!old || t->used < old->used)) old = t;
	}
	if (!old) return false;
	release(old);
	return true;
}

static bool decode_gif(Slot *s, const unsigned char *data, size_t len) {
	Mem m = {data, len, 0};
	int err = 0;
	GifFileType *g = DGifOpen(&m, gif_read, &err);
	if (!g) return false;
	if (DGifSlurp(g) != GIF_OK || g->ImageCount < 1 || g->SWidth > 256 || g->SHeight > 256) { DGifCloseFile(g, &err); return false; }
	int w = g->SWidth, h = g->SHeight, n = g->ImageCount < MAX_FRAMES ? g->ImageCount : MAX_FRAMES;
	unsigned char *canvas = calloc((size_t)w * h, 4), *saved = malloc((size_t)w * h * 4);
	s->frames = malloc((size_t)w * h * 2 * n);
	if (!canvas || !saved || !s->frames) { free(canvas); free(saved); free(s->frames); s->frames = NULL; DGifCloseFile(g, &err); return false; }
	for (int i = 0; i < n; i++) {
		SavedImage *im = &g->SavedImages[i];
		GifImageDesc *d = &im->ImageDesc;
		GraphicsControlBlock gcb = {DISPOSAL_UNSPECIFIED, false, 10, NO_TRANSPARENT_COLOR};
		DGifSavedExtensionToGCB(g, i, &gcb);
		ColorMapObject *map = d->ColorMap ? d->ColorMap : g->SColorMap;
		if (gcb.DisposalMode == DISPOSE_PREVIOUS) memcpy(saved, canvas, (size_t)w * h * 4);
		for (int y = 0; y < d->Height && map; y++) {
			for (int x = 0; x < d->Width; x++) {
				int cx = d->Left + x, cy = d->Top + y;
				if (cx < 0 || cy < 0 || cx >= w || cy >= h) continue;
				int idx = im->RasterBits[y * d->Width + x];
				if (idx == gcb.TransparentColor || idx >= map->ColorCount) continue;
				unsigned char *px = canvas + ((size_t)cy * w + cx) * 4;
				px[0] = map->Colors[idx].Red;
				px[1] = map->Colors[idx].Green;
				px[2] = map->Colors[idx].Blue;
				px[3] = 255;
			}
		}
		uint16_t *out = s->frames + (size_t)i * w * h;
		for (int k = 0; k < w * h; k++) out[k] = to5551(canvas + k * 4);
		s->delays[i] = gcb.DelayTime > 1 ? gcb.DelayTime * 10 : 100;
		if (gcb.DisposalMode == DISPOSE_BACKGROUND) {
			for (int y = d->Top; y < d->Top + d->Height && y < h; y++)
				for (int x = d->Left; x < d->Left + d->Width && x < w; x++)
					if (x >= 0 && y >= 0) memset(canvas + ((size_t)y * w + x) * 4, 0, 4);
		} else if (gcb.DisposalMode == DISPOSE_PREVIOUS) memcpy(canvas, saved, (size_t)w * h * 4);
	}
	free(canvas);
	free(saved);
	DGifCloseFile(g, &err);
	s->nframes = n;
	s->frame = 0;
	s->next = 0;
	s->sprite.w = s->sprite.full_w = w;
	s->sprite.h = s->sprite.full_h = h;
	s->sprite.tex = g_tex_create16(w, h);
	for (int k = 0; !s->sprite.tex && k < 16 && make_room(s); k++) s->sprite.tex = g_tex_create16(w, h);
	if (!s->sprite.tex) { free(s->frames); s->frames = NULL; return false; }
	g_tex_update16(s->sprite.tex, s->frames, w, h);
	return true;
}

/* box-filter downscale so a big background fits in a texture */
static unsigned char *shrink(unsigned char *px, int *w, int *h) {
	if (*w <= MAX_SIDE && *h <= MAX_SIDE) return px;
	int nw = *w, nh = *h;
	while (nw > MAX_SIDE || nh > MAX_SIDE) { nw = nw * 3 / 4; nh = nh * 3 / 4; }
	unsigned char *out = malloc((size_t)nw * nh * 4);
	if (!out) { free(px); return NULL; }
	for (int y = 0; y < nh; y++) {
		for (int x = 0; x < nw; x++) {
			int x0 = x * *w / nw, x1 = (x + 1) * *w / nw, y0 = y * *h / nh, y1 = (y + 1) * *h / nh;
			unsigned sum[4] = {0}, count = 0;
			for (int yy = y0; yy < y1; yy++)
				for (int xx = x0; xx < x1; xx++, count++)
					for (int k = 0; k < 4; k++) sum[k] += px[((size_t)yy * *w + xx) * 4 + k];
			for (int k = 0; k < 4; k++) out[((size_t)y * nw + x) * 4 + k] = (unsigned char)(count ? sum[k] / count : 0);
		}
	}
	free(px);
	*w = nw;
	*h = nh;
	return out;
}

static bool decode(Slot *s, const char *name, const unsigned char *data, size_t len) {
	const char *ext = strrchr(name, '.');
	if (ext && !strcmp(ext, ".gif")) return decode_gif(s, data, len);
	int w = 0, h = 0;
	unsigned char *px = ext && !strcmp(ext, ".jpg") ? decode_jpg(data, len, &w, &h) : decode_png(data, len, &w, &h);
	if (!px) return false;
	s->sprite.full_w = w;
	s->sprite.full_h = h;
	px = shrink(px, &w, &h);
	if (!px) return false;
	s->sprite.w = w;
	s->sprite.h = h;
	s->sprite.tex = g_tex_create(px, w, h);
	for (int k = 0; !s->sprite.tex && k < 16 && make_room(s); k++) s->sprite.tex = g_tex_create(px, w, h);
	free(px);
	return s->sprite.tex != NULL;
}

static bool load_cached(Slot *s, const char *name) {
	char path[300];
	cache_path(name, path, sizeof path);
	FILE *f = fopen(path, "rb");
	if (!f) return false;
	unsigned char *d = malloc(MAX_FILE);
	size_t n = d ? fread(d, 1, MAX_FILE, f) : 0;
	fclose(f);
	bool ok = n && decode(s, name, d, n);
	free(d);
	if (!ok) remove(path);
	return ok;
}

/* a 404 is remembered as an empty file, so missing animations aren't asked for again */
static bool known_missing(const char *name) {
	char path[300];
	cache_path(name, path, sizeof path);
	size_t n = strlen(path);
	if (n + 5 >= sizeof path) return false;
	strcpy(path + n, ".none");
	FILE *f = fopen(path, "rb");
	if (f) fclose(f);
	return f != NULL;
}

bool sprites_known_missing(const char *name) { return known_missing(name); }

static void mark_missing(const char *name) {
	char path[300];
	cache_path(name, path, sizeof path);
	size_t n = strlen(path);
	if (n + 5 >= sizeof path) return;
	strcpy(path + n, ".none");
	FILE *f = fopen(path, "wb");
	if (f) fclose(f);
}
void sprites_mark_missing(const char *name) { mark_missing(name); }

static size_t on_data(char *p, size_t a, size_t b, void *u) {
	Slot *s = u;
	size_t n = a * b;
	if (s->len + n > MAX_FILE) return 0;
	unsigned char *d = realloc(s->data, s->len + n);
	if (!d) return 0;
	memcpy(d + s->len, p, n);
	s->data = d;
	s->len += n;
	return n;
}

/* try the current candidate from disk, otherwise start downloading it */
static void start(Slot *s) {
	char name[128];
	for (;;) {
		if (!candidate(s, s->attempt, name, sizeof name)) { s->state = MISSING; return; }
		if (!known_missing(name)) break;
		s->attempt++;
	}
	if (load_cached(s, name)) { s->state = READY; return; }
	if (active >= PARALLEL) { s->state = QUEUED; return; }
	s->http = multi ? curl_easy_init() : NULL;
	if (!s->http) { s->state = MISSING; return; }
	char url[300];
	snprintf(url, sizeof url, "%s%s", base, name);
	curl_easy_setopt(s->http, CURLOPT_URL, url);
	if (ca[0]) curl_easy_setopt(s->http, CURLOPT_CAINFO, ca);
	curl_easy_setopt(s->http, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(s->http, CURLOPT_TIMEOUT, 40L);
	curl_easy_setopt(s->http, CURLOPT_WRITEFUNCTION, on_data);
	curl_easy_setopt(s->http, CURLOPT_WRITEDATA, s);
	curl_easy_setopt(s->http, CURLOPT_PRIVATE, s);
	curl_multi_add_handle(multi, s->http);
	s->state = LOADING;
	active++;
}

static void release(Slot *s) {
	if (s->sprite.tex) g_tex_free(s->sprite.tex);
	free(s->data);
	free(s->frames);
	memset(s, 0, sizeof *s);
}

static Slot *lookup(const char *key, int kind) {
	Slot *oldest = NULL;
	int animated = 0;
	for (int i = 0; i < SLOTS; i++) if (slots[i].state != EMPTY && slots[i].kind == KIND_ANIMATED) animated++;
	for (int i = 0; i < SLOTS; i++) {
		Slot *s = &slots[i];
		if (s->state != EMPTY && !strcmp(s->key, key)) { s->used = frame_no; return s; }
	}
	for (int i = 0; i < SLOTS; i++) {
		Slot *s = &slots[i];
		/* animations are big: when at the limit, an animation replaces an animation */
		if (kind == KIND_ANIMATED && animated >= ANIM_SLOTS && s->kind != KIND_ANIMATED) continue;
		/* never evict a download in progress or something drawn this frame */
		if (s->state != LOADING && (s->state == EMPTY || s->used < frame_no) &&
				(!oldest || s->state == EMPTY || (oldest->state != EMPTY && s->used < oldest->used)))
			oldest = s;
	}
	if (!oldest) return NULL;
	release(oldest);
	snprintf(oldest->key, sizeof oldest->key, "%s", key);
	oldest->kind = kind;
	oldest->used = frame_no;
	oldest->state = QUEUED;
	return oldest;
}

static void species_id(const char *species, char *id, size_t n) {
	SpeciesInfo info;
	if (dex_species(species, 9, &info)) snprintf(id, n, "%s", info.sprite);
	else ps_toid(species, id, n);
}

static const Sprite *get(const char *species, bool back, bool shiny, int kind) {
	if (!species || !species[0] || !base[0]) return NULL;
	char id[64], key[128];
	species_id(species, id, sizeof id);
	if (!id[0]) return NULL;
	snprintf(key, sizeof key, "%d%s%d%d", kind, id, back, shiny);
	Slot *s = lookup(key, kind);
	if (!s) return NULL;
	if (s->state == QUEUED && !s->id[0]) {
		snprintf(s->id, sizeof s->id, "%s", id);
		s->back = back;
		s->shiny = shiny;
	}
	return s->state == READY ? &s->sprite : NULL;
}

const Sprite *sprite_get(const char *species, bool back, bool shiny) { return get(species, back, shiny, KIND_STILL); }

const Sprite *sprite_get_animated(const char *species, bool back, bool shiny) {
	const Sprite *a = get(species, back, shiny, KIND_ANIMATED);
	char id[64], key[128];
	species_id(species ? species : "", id, sizeof id);
	snprintf(key, sizeof key, "%d%s%d%d", KIND_ANIMATED, id, back, shiny);
	Slot *s = NULL;
	for (int i = 0; i < SLOTS && !s; i++) if (slots[i].state != EMPTY && !strcmp(slots[i].key, key)) s = &slots[i];
	/* still loading, or no animation exists: the still sprite */
	if (!a || !s) return sprite_get(species, back, shiny);
	/* advance the animation by the clock */
	uint32_t now = ps_now_ms();
	if (s->nframes > 1 && (int32_t)(now - s->next) >= 0) {
		s->frame = (s->frame + 1) % s->nframes;
		s->next = now + (uint32_t)s->delays[s->frame];
		g_tex_update16(s->sprite.tex, s->frames + (size_t)s->frame * s->sprite.w * s->sprite.h, s->sprite.w, s->sprite.h);
	}
	return a;
}

const Sprite *image_get(const char *path) {
	if (!path || !path[0] || !base[0]) return NULL;
	char key[128];
	snprintf(key, sizeof key, "f%s", path);
	Slot *s = lookup(key, KIND_FILE);
	if (!s) return NULL;
	if (s->state == QUEUED && !s->id[0]) snprintf(s->id, sizeof s->id, "%s", path);
	return s->state == READY ? &s->sprite : NULL;
}

#define PREFETCH 128
static char prefetch[PREFETCH][64];
static int nprefetch, prefetched;

void sprites_prefetch(const char *path) {
	if (nprefetch >= PREFETCH || strlen(path) >= sizeof prefetch[0]) return;
	for (int i = 0; i < nprefetch; i++) if (!strcmp(prefetch[i], path)) return;
	snprintf(prefetch[nprefetch++], sizeof prefetch[0], "%s", path);
}

void sprites_poll(void) {
	frame_no++;
	if (!multi) return;
	/* one new start per frame keeps disk reads from stalling the screen */
	bool queued = false;
	for (int i = 0; i < SLOTS; i++) {
		if (slots[i].state != QUEUED || !slots[i].id[0]) continue;
		queued = true;
		start(&slots[i]);
		if (slots[i].state != QUEUED) break;
	}
	/* when nothing else is loading: the next image to keep on the SD card for later */
	if (!active && !queued && prefetched < nprefetch) {
		const char *path = prefetch[prefetched++];
		char file[300];
		struct stat st;
		cache_path(path, file, sizeof file);
		if (stat(file, &st) != 0 && !known_missing(path) && image_get(path) == NULL) {
			char key[128];
			snprintf(key, sizeof key, "f%s", path);
			for (int i = 0; i < SLOTS; i++) if (!strcmp(slots[i].key, key)) slots[i].used = 0; /* first to go */
		}
	}
	if (!active) return;
	int running, left;
	curl_multi_perform(multi, &running);
	CURLMsg *m;
	while ((m = curl_multi_info_read(multi, &left))) {
		if (m->msg != CURLMSG_DONE) continue;
		CURL *h = m->easy_handle;
		CURLcode result = m->data.result;
		Slot *s = NULL;
		long code = 0;
		curl_easy_getinfo(h, CURLINFO_PRIVATE, (char **)&s);
		curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
		curl_multi_remove_handle(multi, h);
		curl_easy_cleanup(h);
		s->http = NULL;
		active--;
		char name[128], path[300];
		candidate(s, s->attempt, name, sizeof name);
		if (result == CURLE_OK && code == 200 && decode(s, name, s->data, s->len)) {
			cache_path(name, path, sizeof path);
			FILE *f = fopen(path, "wb");
			if (f) {
				bool ok = fwrite(s->data, 1, s->len, f) == s->len;
				if (fclose(f) || !ok) remove(path);
			}
			s->state = READY;
		} else if (result == CURLE_OK && code == 404) { /* not there: remember, try the next one */
			mark_missing(name);
			s->attempt++;
			s->state = QUEUED;
		} else s->state = MISSING;
		free(s->data);
		s->data = NULL;
		s->len = 0;
	}
}

int sprites_pending(void) {
	int n = 0;
	for (int i = 0; i < SLOTS; i++) n += slots[i].state == QUEUED || slots[i].state == LOADING;
	return n;
}

void sprites_free(void) {
	for (int i = 0; i < SLOTS; i++) {
		if (slots[i].http) {
			curl_multi_remove_handle(multi, slots[i].http);
			curl_easy_cleanup(slots[i].http);
		}
		release(&slots[i]);
	}
	active = 0;
	if (multi) curl_multi_cleanup(multi);
	multi = NULL;
}
