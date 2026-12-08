/* The offline pack (see pack.h). Two threads of its own, below the main loop, each with one
   connection it keeps open; every file is written next to its final name and renamed into place,
   so the app never reads half a download. */
#include "pack.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <curl/curl.h>
#include "audio.h"
#include "dex.h"
#include "sprites.h"
#include "uikit.h"

#define WORKERS 2
#define STACK (128 * 1024)       /* TLS handshakes need room */
#define GIVE_UP 10               /* network errors in a row before deciding the connection is gone */

#ifdef __3DS__
#include <3ds.h>
static Thread threads[WORKERS];
static LightLock lock_;
static bool lock_ready;
static void lock(void) { LightLock_Lock(&lock_); }
static void unlock(void) { LightLock_Unlock(&lock_); }
#else
#include <pthread.h>
static pthread_t threads[WORKERS];
static bool running_thread[WORKERS];
static pthread_mutex_t lock_ = PTHREAD_MUTEX_INITIALIZER;
static void lock(void) { pthread_mutex_lock(&lock_); }
static void unlock(void) { pthread_mutex_unlock(&lock_); }
#endif

typedef enum { IT_FILE, IT_MUSIC, IT_CRY, IT_SPRITE } ItemKind;
typedef struct { const char *name; uint8_t kind, back, shiny, animated; } Item;

static char site[160], sprite_dir[200], audio_dir[200], ca[200];
static Item *items;
static int nitems, next_item, active_workers, errors_in_a_row;
static bool list_shinies;
static PackStatus st;                /* guarded by lock */
static bool stop;                     /* read during transfers without the lock: atomic */
#define STOP() __atomic_load_n(&stop, __ATOMIC_ACQUIRE)
#define SET_STOP(v) __atomic_store_n(&stop, (v), __ATOMIC_RELEASE)

/* rough sizes, measured on the site, for the estimate before starting */
#define KB 1024.0
static double guess(const Item *it) {
	switch (it->kind) {
	case IT_MUSIC: return 1800 * KB;
	case IT_CRY: return 7.5 * KB;
	case IT_FILE: return 12 * KB;
	default: return it->animated ? (it->back ? 38 * KB : 54 * KB) : 0.9 * KB;
	}
}

void pack_init(const char *site_url, const char *sprite_cache, const char *audio_cache, const char *cafile) {
	snprintf(site, sizeof site, "%s", site_url);
	snprintf(sprite_dir, sizeof sprite_dir, "%s", sprite_cache);
	snprintf(audio_dir, sizeof audio_dir, "%s", audio_cache);
	snprintf(ca, sizeof ca, "%s", cafile ? cafile : "");
#ifdef __3DS__
	if (!lock_ready) { LightLock_Init(&lock_); lock_ready = true; }
#endif
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

/* everything, most useful first: battle pictures and music, cries, still sprites, animations, then shinies */
static int build(bool shinies, Item *out) {
	int n = 0;
#define PUT(...) do { if (out) out[n] = (Item){__VA_ARGS__}; n++; } while (0)
	static const char *files[1024];
	int nf = field_files(files, 1024);
	qsort(files, (size_t)nf, sizeof *files, cmp_str);
	for (int i = 0; i < nf; i++) if (!i || strcmp(files[i - 1], files[i])) PUT(files[i], IT_FILE, 0, 0, 0);
	for (int i = 0; i < audio_track_count(); i++) PUT(audio_track_file(i), IT_MUSIC, 0, 0, 0);
	int ns = dex_species_count();
	const char **cries = malloc(sizeof *cries * (size_t)(ns ? ns : 1));
	int nc = 0;
	for (int i = 0; cries && i < ns; i++) {
		TBSpeciesInfo s;
		dex_species_at(i, &s);
		if (s.cry && s.cry[0]) cries[nc++] = s.cry;
	}
	if (cries) qsort(cries, (size_t)nc, sizeof *cries, cmp_str);
	for (int i = 0; i < nc; i++) if (!i || strcmp(cries[i - 1], cries[i])) PUT(cries[i], IT_CRY, 0, 0, 0);
	free(cries);
	static const char *ids[4096];
	int ni = dex_sprite_ids(ids, 4096);
	for (int shiny = 0; shiny <= (shinies ? 1 : 0); shiny++)
		for (int animated = 0; animated <= 1; animated++)
			for (int i = 0; i < ni; i++)
				for (int back = 0; back <= 1; back++) PUT(ids[i], IT_SPRITE, (uint8_t)back, (uint8_t)shiny, (uint8_t)animated);
#undef PUT
	return n;
}

void pack_estimate(bool shinies, int *files, double *megabytes) {
	int n = build(shinies, NULL);
	Item *list = malloc(sizeof *list * (size_t)(n ? n : 1));
	double b = 0;
	if (list) { build(shinies, list); for (int i = 0; i < n; i++) b += guess(&list[i]); }
	free(list);
	if (files) *files = n;
	if (megabytes) *megabytes = b / (1024.0 * 1024.0);
}

/* ---------- one download ---------- */

typedef struct { FILE *f; double bytes; } Sink;

static size_t on_data(char *p, size_t a, size_t b, void *u) {
	Sink *s = u;
	size_t n = a * b;
	if (fwrite(p, 1, n, s->f) != n) return 0;
	s->bytes += (double)n;
	return n;
}

static int on_progress(void *u, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d) {
	(void)u; (void)a; (void)b; (void)c; (void)d;
	return STOP();   /* nonzero cuts the transfer short when stopping */
}

/* 1: saved at path; 0: not on the site (404); -1: anything else */
static int fetch(CURL *h, const char *url, const char *path, double *bytes) {
	char part[320];
	snprintf(part, sizeof part, "%s.part", path);
	Sink s = {fopen(part, "wb"), 0};
	if (!s.f) return -1;
	curl_easy_setopt(h, CURLOPT_URL, url);
	curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, on_data);
	curl_easy_setopt(h, CURLOPT_WRITEDATA, &s);
	CURLcode r = curl_easy_perform(h);
	long code = 0;
	curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
	bool ok = fclose(s.f) == 0 && r == CURLE_OK && code == 200 && s.bytes > 0;
	if (ok && rename(part, path) == 0) { *bytes += s.bytes; return 1; }
	remove(part);
	return r == CURLE_OK && code == 404 ? 0 : -1;
}

static bool have(const char *path) {
	struct stat sb;
	return stat(path, &sb) == 0 && sb.st_size > 0;
}

/* result of one item: 'h' had it, 'f' fetched, 'm' missing on the site, 'e' error */
static char process(CURL *h, const Item *it, double *bytes) {
	char url[400], path[320], name[160];
	if (it->kind == IT_CRY || it->kind == IT_MUSIC) {
		bool cry = it->kind == IT_CRY;
		snprintf(path, sizeof path, "%.190s/%s/%.80s.mp3", audio_dir, cry ? "cries" : "music", it->name);
		if (have(path)) return 'h';
		snprintf(url, sizeof url, "%.160saudio/%s%.80s.mp3", site, cry ? "cries/" : "", it->name);
		int r = fetch(h, url, path, bytes);
		return r > 0 ? 'f' : r == 0 ? 'm' : 'e';
	}
	/* pictures: the same files, in the same order, as sprites.c would look for them */
	for (int n = 0;; n++) {
		if (it->kind == IT_FILE) {
			if (n) return 'm';
			snprintf(name, sizeof name, "%s", it->name);
		} else {
			/* shinies: only their own file; the rest of the chain is the plain sprite's, fetched already */
			if (it->shiny && n) return 'm';
			if (!sprites_candidate(it->name, it->back, it->shiny, it->animated, n, name, sizeof name)) return 'm';
		}
		sprites_cache_file(name, path, sizeof path);
		if (have(path)) return 'h';
		if (sprites_known_missing(name)) continue;
		snprintf(url, sizeof url, "%.160s%.200s", site, name);
		int r = fetch(h, url, path, bytes);
		if (r > 0) return 'f';
		if (r < 0) return 'e';
		sprites_mark_missing(name);   /* the app won't ask for it either */
	}
}

static void worker(void *arg) {
	(void)arg;
	CURL *h = curl_easy_init();
	if (h) {
		if (ca[0]) curl_easy_setopt(h, CURLOPT_CAINFO, ca);
		curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 20L);
		curl_easy_setopt(h, CURLOPT_LOW_SPEED_LIMIT, 256L);   /* stalled for 30 s: give up on that file */
		curl_easy_setopt(h, CURLOPT_LOW_SPEED_TIME, 30L);
		curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
		curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, on_progress);
		curl_easy_setopt(h, CURLOPT_USERAGENT, "PMSD3ds");
	}
	for (;;) {
		lock();
		int i = !h || STOP() ? -1 : next_item < nitems ? next_item++ : -1;
		unlock();
		if (i < 0) break;
		double bytes = 0;
		char r = process(h, &items[i], &bytes);
		lock();
		if (r == 'e' && STOP()) { unlock(); break; }   /* cut short by Stop: not a failure, and done next time */
		st.done++;
		st.bytes += bytes;
		if (r == 'h') st.saved++;
		else if (r == 'f') st.fetched++;
		else if (r == 'm') st.missing++;
		else st.failed++;
		errors_in_a_row = r == 'e' ? errors_in_a_row + 1 : 0;
		if (errors_in_a_row >= GIVE_UP && !STOP()) { SET_STOP(true); st.state = PACK_NO_NETWORK; }
		unlock();
	}
	if (h) curl_easy_cleanup(h);
	lock();
	if (--active_workers == 0) {
		if (st.state == PACK_STOPPING) st.state = PACK_STOPPED;
		else if (st.state == PACK_RUNNING) st.state = st.done >= st.total ? PACK_DONE : PACK_STOPPED;
	}
	unlock();
}

#ifndef __3DS__
static void *worker_pthread(void *arg) { worker(arg); return NULL; }
#endif

static void join(void) {
	for (int i = 0; i < WORKERS; i++) {
#ifdef __3DS__
		if (threads[i]) { threadJoin(threads[i], U64_MAX); threadFree(threads[i]); threads[i] = NULL; }
#else
		if (running_thread[i]) { pthread_join(threads[i], NULL); running_thread[i] = false; }
#endif
	}
}

bool pack_start(bool shinies) {
	lock();
	bool busy = active_workers > 0;
	unlock();
	if (busy || !site[0]) return false;
	join();
	if (!items || shinies != list_shinies) {
		free(items);
		nitems = build(shinies, NULL);
		items = malloc(sizeof *items * (size_t)(nitems ? nitems : 1));
		if (!items) { nitems = 0; return false; }
		build(shinies, items);
		list_shinies = shinies;
	}
	mkdir(sprite_dir, 0777);
	mkdir(audio_dir, 0777);
	char d[240];
	snprintf(d, sizeof d, "%.200s/cries", audio_dir);
	mkdir(d, 0777);
	snprintf(d, sizeof d, "%.200s/music", audio_dir);
	mkdir(d, 0777);
	lock();
	/* every start goes through the whole list: what's already saved is skipped quickly */
	st = (PackStatus){PACK_RUNNING, shinies, nitems, 0, 0, 0, 0, 0, 0};
	next_item = 0;
	errors_in_a_row = 0;
	SET_STOP(false);
	active_workers = 0;
	unlock();
	int started = 0;
	for (int i = 0; i < WORKERS; i++) {
		lock();
		active_workers++;
		unlock();
#ifdef __3DS__
		s32 prio = 0x30;
		svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
		threads[i] = threadCreate(worker, NULL, STACK, prio + 1, -2, false);
		bool ok = threads[i] != NULL;
#else
		pthread_attr_t a;
		pthread_attr_init(&a);
		pthread_attr_setstacksize(&a, STACK);
		bool ok = pthread_create(&threads[i], &a, worker_pthread, NULL) == 0;
		pthread_attr_destroy(&a);
		running_thread[i] = ok;
#endif
		if (ok) started++;
		else { lock(); active_workers--; unlock(); }
	}
	if (!started) { lock(); st.state = PACK_IDLE; unlock(); return false; }
	return true;
}

void pack_stop(void) {
	lock();
	if (st.state == PACK_RUNNING) { SET_STOP(true); st.state = PACK_STOPPING; }
	unlock();
}

PackStatus pack_status(void) {
	lock();
	PackStatus s = st;
	unlock();
	return s;
}

void pack_shutdown(void) {
#ifdef __3DS__
	if (!lock_ready) return;
#endif
	SET_STOP(true);
	join();
	free(items);
	items = NULL;
	nitems = 0;
}
