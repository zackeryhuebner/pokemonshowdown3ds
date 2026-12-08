/* The offline pack against a fake site on this computer: fetches what's there, remembers what isn't,
   skips what's saved, stops and resumes, and gives up when the site can't be reached.
   Build: gcc -Isource test/pack_test.c source/pack.c source/sprites.c source/dex.c -lcurl -lpng -lgif -ljpeg -lpthread -o /tmp/pack_test
   Run:   /tmp/pack_test <empty work folder>   (serves the fake site itself with python3 -m http.server) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ctype.h>
#include <sys/stat.h>
#include <curl/curl.h>
#include "pack.h"
#include "sprites.h"
#include "dex.h"
#include "gfx.h"

/* ---- stand-ins for the parts of the app the pack only reads lists from ---- */
void ps_toid(const char *s, char *out, size_t n) {
	size_t k = 0;
	for (; *s && k + 1 < n; s++) if (isalnum((unsigned char)*s)) out[k++] = (char)tolower((unsigned char)*s);
	out[k] = 0;
}
uint32_t ps_now_ms(void) { return 0; }
int field_files(const char **out, int max) {
	static const char *f[] = {"fx/a.png", "fx/b.png", "fx/a.png", "sprites/gen6bgs/bg-beach.jpg"};
	int n = 0;
	for (int i = 0; i < 4 && n < max; i++) out[n++] = f[i];
	return n;
}
int audio_track_count(void) { return 2; }
const char *audio_track_file(int i) { return i == 0 ? "dpp-trainer" : "bw-rival"; }
/* sprites.c draws with these; the pack never decodes anything */
void *g_tex_create(const unsigned char *px, int w, int h) { (void)px; (void)w; (void)h; return NULL; }
void *g_tex_create16(int w, int h) { (void)w; (void)h; return NULL; }
void g_tex_update16(void *t, const uint16_t *px, int w, int h) { (void)t; (void)px; (void)w; (void)h; }
void g_tex_free(void *t) { (void)t; }

static int failures;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: %s: ", __LINE__, #c); printf(__VA_ARGS__); printf("\n"); failures++; } } while (0)
static char work[200], site_dir[260], cache[260], audio[260];

static void put(const char *rel, const char *text) {
	char p[400], cmd[500];
	snprintf(p, sizeof p, "%s/%s", site_dir, rel);
	snprintf(cmd, sizeof cmd, "mkdir -p \"$(dirname '%s')\"", p);
	if (system(cmd)) {}
	FILE *f = fopen(p, "wb");
	fputs(text, f);
	fclose(f);
}
static bool exists(const char *dir, const char *name) {
	char p[400]; struct stat sb;
	snprintf(p, sizeof p, "%s/%s", dir, name);
	return stat(p, &sb) == 0;
}
static PackStatus wait_done(void) {
	PackStatus s;
	for (int t = 0; t < 6000; t++) {
		s = pack_status();
		if (s.state != PACK_RUNNING && s.state != PACK_STOPPING) break;
		usleep(20000);
	}
	pack_shutdown();   /* joins the threads; the next start rebuilds the list */
	return pack_status();
}
static void show(const char *what, PackStatus s) {
	printf("%-22s state %d  total %d done %d saved %d fetched %d missing %d failed %d  %.0f bytes\n",
		what, s.state, s.total, s.done, s.saved, s.fetched, s.missing, s.failed, s.bytes);
}

int main(int argc, char **argv) {
	if (argc < 2) { printf("usage: pack_test <empty folder>\n"); return 2; }
	snprintf(work, sizeof work, "%s", argv[1]);
	snprintf(site_dir, sizeof site_dir, "%s/site", work);
	snprintf(cache, sizeof cache, "%s/sprites", work);
	snprintf(audio, sizeof audio, "%s/audio", work);
	mkdir(work, 0777);
	mkdir(site_dir, 0777);
	curl_global_init(CURL_GLOBAL_DEFAULT);

	int files; double mb, mb_shiny;
	pack_estimate(false, &files, &mb);
	printf("estimate: %d files, %.0f MB without shinies\n", files, mb);
	int files_shiny;
	pack_estimate(true, &files_shiny, &mb_shiny);
	printf("estimate: %d files, %.0f MB with shinies\n", files_shiny, mb_shiny);
	CHECK(files > 6000 && files < 8000, "%d", files);
	CHECK(mb > 120 && mb < 220, "%.0f", mb);
	CHECK(mb_shiny > mb * 1.6, "%.0f vs %.0f", mb_shiny, mb);

	/* the site: a few of everything; most sprites missing, like forms without animations */
	put("fx/a.png", "A");
	put("sprites/gen6bgs/bg-beach.jpg", "BEACH");
	put("audio/dpp-trainer.mp3", "MUSIC");
	put("audio/cries/pikachu.mp3", "CRY");
	put("sprites/gen5ani/pikachu.gif", "ANI");
	put("sprites/gen5ani-back/pikachu.gif", "ANIB");
	put("sprites/gen5/pikachu.png", "STILL");
	put("sprites/gen5-back/pikachu.png", "STILLB");
	put("sprites/gen5ani-shiny/pikachu.gif", "SHINY");
	put("sprites/gen5/venusaur.png", "VENU");          /* venusaur-mega's still falls back to this */
	put("sprites/dex/charizard-megax.png", "DEX");      /* a front still found in the dex folder */
	char cmd[800];
	snprintf(cmd, sizeof cmd, "cd '%s' && (python3 -m http.server 8123 --bind 127.0.0.1 >/dev/null 2>&1 &) ; sleep 1", site_dir);
	if (system(cmd)) {}

	sprites_init("http://127.0.0.1:8123/", cache, "");
	pack_init("http://127.0.0.1:8123/", cache, audio, "");

	CHECK(pack_start(false), "start");
	PackStatus s = wait_done();
	show("first run", s);
	CHECK(s.state == PACK_DONE, "%d", s.state);
	CHECK(s.done == s.total && s.total == files, "%d/%d", s.done, s.total);
	CHECK(s.failed == 0, "%d", s.failed);
	CHECK(exists(cache, "fx_a.png") && !exists(cache, "fx_a.png.part"), "fx");
	CHECK(exists(cache, "fx_b.png.none"), "404 marker for a picture");
	CHECK(exists(cache, "sprites_gen6bgs_bg-beach.jpg"), "background");
	CHECK(exists(audio, "music/dpp-trainer.mp3") && !exists(audio, "music/bw-rival.mp3"), "music");
	CHECK(exists(audio, "cries/pikachu.mp3"), "cry");
	CHECK(exists(cache, "sprites_gen5ani_pikachu.gif") && exists(cache, "sprites_gen5ani-back_pikachu.gif"), "animated");
	CHECK(exists(cache, "sprites_gen5_pikachu.png") && exists(cache, "sprites_gen5-back_pikachu.png"), "still");
	CHECK(!exists(cache, "sprites_gen5ani-shiny_pikachu.gif"), "no shinies unless asked");
	CHECK(exists(cache, "sprites_gen5_venusaur.png") && exists(cache, "sprites_gen5_venusaur-mega.png.none"), "forme fallback");
	CHECK(exists(cache, "sprites_dex_charizard-megax.png"), "dex fallback");
	CHECK(exists(cache, "sprites_gen5ani_bulbasaur.gif.none"), "missing animation remembered");
	CHECK(s.fetched == 10, "fetched %d", s.fetched);   /* everything above but the shiny */
	CHECK(s.bytes > 0, "bytes");

	/* again: nothing to fetch; only sounds the site lacks are asked for again (they leave no marker) */
	CHECK(pack_start(false), "restart");
	s = wait_done();
	show("second run", s);
	CHECK(s.state == PACK_DONE && s.fetched == 0 && s.failed == 0, "fetched %d failed %d", s.fetched, s.failed);
	CHECK(s.saved >= 10, "saved %d", s.saved);

	/* shinies on: the shiny file comes down, the rest is already there */
	CHECK(pack_start(true), "shiny start");
	s = wait_done();
	show("with shinies", s);
	CHECK(s.total == files_shiny && s.fetched == 1, "total %d fetched %d", s.total, s.fetched);
	CHECK(exists(cache, "sprites_gen5ani-shiny_pikachu.gif"), "shiny");

	/* stop partway, then start again: it carries on and finishes */
	snprintf(cmd, sizeof cmd, "rm -rf '%s' '%s'", cache, audio);
	if (system(cmd)) {}
	sprites_init("http://127.0.0.1:8123/", cache, "");
	CHECK(pack_start(false), "start for stop");
	usleep(150000);
	pack_stop();
	s = wait_done();
	show("stopped", s);
	CHECK(s.state == PACK_STOPPED && s.done < s.total && s.failed == 0, "state %d done %d failed %d", s.state, s.done, s.failed);
	CHECK(pack_start(false), "resume");
	s = wait_done();
	show("resumed", s);
	CHECK(s.state == PACK_DONE && s.failed == 0, "state %d failed %d", s.state, s.failed);
	CHECK(exists(cache, "sprites_gen5ani_pikachu.gif") && exists(audio, "cries/pikachu.mp3"), "complete after resume");

	/* no connection: gives up quickly instead of failing thousands of files */
	if (system("pkill -f 'http.server 8123'")) {}
	usleep(300000);
	snprintf(cmd, sizeof cmd, "rm -rf '%s' '%s'", cache, audio);
	if (system(cmd)) {}
	sprites_init("http://127.0.0.1:8123/", cache, "");
	CHECK(pack_start(false), "start offline");
	s = wait_done();
	show("no network", s);
	CHECK(s.state == PACK_NO_NETWORK && s.failed <= 12, "state %d failed %d", s.state, s.failed);

	printf(failures ? "%d FAILURES\n" : "all good\n", failures);
	return failures != 0;
}
