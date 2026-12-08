#include "audio.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <curl/curl.h>
#include <mpg123.h>
#include "dex.h"
#include "ps.h"

/* The web client's battle tracks, with its loop points in milliseconds. */
static const struct { const char *file; int loop_start, loop_end; } TRACKS[] = {
	{"dpp-trainer", 13440, 96959}, {"dpp-rival", 13888, 66352}, {"hgss-johto-trainer", 23731, 125086},
	{"hgss-kanto-trainer", 13003, 94656}, {"bw-trainer", 14629, 110109}, {"bw-rival", 19180, 57373},
	{"bw-subway-trainer", 15503, 110984}, {"bw2-kanto-gym-leader", 14626, 58986}, {"bw2-rival", 7152, 68708},
	{"xy-trainer", 7802, 82469}, {"xy-rival", 7802, 58634}, {"oras-trainer", 13579, 91548},
	{"oras-rival", 14303, 69149}, {"sm-trainer", 8323, 89230}, {"sm-rival", 11389, 62158},
};
#define NTRACKS (int)(sizeof TRACKS / sizeof *TRACKS)
#define LOBBY -1
#define SILENT -2

/* ---------- shared between threads (guarded by audio_lock) ---------- */
static AudioSettings settings = {true, true, true, true, 70, 80};
static int want_music = SILENT;      /* track index, LOBBY or SILENT */
static char want_cry[260];           /* a cached cry file to start */
static int want_sfx[8], nwant_sfx;

/* ---------- main thread ---------- */
static char cache[200], base[160], cafile[200];
static bool in_battle, ready;
static int battle_track = -1;        /* chosen for this battle */
static CURLM *multi;
typedef struct { CURL *h; FILE *f; char path[260], temp[270]; int track; char cry[64]; uint32_t asked; } Download;
static Download downloads[3];

static void track_path(int t, char *out, size_t n) { snprintf(out, n, "%.150s/music/%s.mp3", cache, TRACKS[t].file); }
static void cry_path(const char *id, char *out, size_t n) { snprintf(out, n, "%.150s/cries/%.60s.mp3", cache, id); }

static bool exists(const char *path) {
	struct stat st;
	return !stat(path, &st) && st.st_size > 1024;
}

static size_t write_file(char *p, size_t a, size_t b, void *u) { return fwrite(p, a, b, (FILE *)u) * a; }

static bool downloading(int track, const char *cry) {
	for (int i = 0; i < 3; i++) {
		Download *d = &downloads[i];
		if (!d->h) continue;
		if (track >= 0 && d->track == track) return true;
		if (cry && !strcmp(d->cry, cry)) return true;
	}
	return false;
}

static void fetch(const char *url, const char *path, int track, const char *cry) {
	if (!multi || downloading(track, cry)) return;
	for (int i = 0; i < 3; i++) {
		Download *d = &downloads[i];
		if (d->h) continue;
		/* music only on one slot, so a long download can't hold up cries */
		if (track >= 0 && i) return;
		snprintf(d->path, sizeof d->path, "%s", path);
		snprintf(d->temp, sizeof d->temp, "%s.part", path);
		d->f = fopen(d->temp, "wb");
		if (!d->f) return;
		d->h = curl_easy_init();
		if (!d->h) { fclose(d->f); return; }
		d->track = track;
		snprintf(d->cry, sizeof d->cry, "%s", cry ? cry : "");
		d->asked = ps_now_ms();
		curl_easy_setopt(d->h, CURLOPT_URL, url);
		if (cafile[0]) curl_easy_setopt(d->h, CURLOPT_CAINFO, cafile);
		curl_easy_setopt(d->h, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(d->h, CURLOPT_FAILONERROR, 1L);
		curl_easy_setopt(d->h, CURLOPT_LOW_SPEED_LIMIT, 256L);
		curl_easy_setopt(d->h, CURLOPT_LOW_SPEED_TIME, 30L);
		curl_easy_setopt(d->h, CURLOPT_WRITEFUNCTION, write_file);
		curl_easy_setopt(d->h, CURLOPT_WRITEDATA, d->f);
		curl_easy_setopt(d->h, CURLOPT_PRIVATE, d);
		curl_multi_add_handle(multi, d->h);
		return;
	}
}

static void fetch_track(int t) {
	char url[300], path[260];
	snprintf(url, sizeof url, "%saudio/%s.mp3", base, TRACKS[t].file);
	track_path(t, path, sizeof path);
	fetch(url, path, t, NULL);
}

/* picks the music for the current scene and tells the output thread */
static void choose_music(void) {
	int m = SILENT;
	if (in_battle && settings.battle_music && battle_track >= 0) {
		char path[260];
		track_path(battle_track, path, sizeof path);
		if (exists(path)) m = battle_track;
		else fetch_track(battle_track);
	} else if (!in_battle && settings.lobby_music) m = LOBBY;
	audio_lock();
	want_music = m;
	audio_unlock();
}

void audio_init(const char *cache_dir, const char *base_url, const char *ca) {
	snprintf(cache, sizeof cache, "%s", cache_dir);
	snprintf(base, sizeof base, "%s", base_url);
	snprintf(cafile, sizeof cafile, "%s", ca ? ca : "");
	char dir[260];
	mkdir(cache, 0777);
	snprintf(dir, sizeof dir, "%s/music", cache);
	mkdir(dir, 0777);
	snprintf(dir, sizeof dir, "%s/cries", cache);
	mkdir(dir, 0777);
	mpg123_init();
	multi = curl_multi_init();
	ready = true;
	srand(ps_now_ms());
	choose_music();
}

void audio_settings(const AudioSettings *s) {
	audio_lock();
	settings = *s;
	audio_unlock();
	if (ready) choose_music();
}

void audio_scene(bool battle) {
	if (battle && !in_battle) {
		/* prefer a track that's already downloaded, so music starts right away */
		int cached[NTRACKS], n = 0;
		char path[260];
		for (int t = 0; t < NTRACKS; t++) { track_path(t, path, sizeof path); if (exists(path)) cached[n++] = t; }
		battle_track = n && (rand() % 4) ? cached[rand() % n] : rand() % NTRACKS;
		if (n && !exists((track_path(battle_track, path, sizeof path), path))) {
			fetch_track(battle_track);           /* for next time */
			battle_track = cached[rand() % n];
		}
	}
	in_battle = battle;
	if (ready) choose_music();
}

void audio_cry(const char *species) {
	if (!ready || !settings.cries || !species || !species[0]) return;
	int i = dex_find_species(species);
	char id[64], path[260];
	if (i >= 0) { TBSpeciesInfo s; dex_species_at(i, &s); snprintf(id, sizeof id, "%s", s.cry); }
	else ps_toid(species, id, sizeof id);
	cry_path(id, path, sizeof path);
	if (exists(path)) {
		audio_lock();
		snprintf(want_cry, sizeof want_cry, "%s", path);
		audio_unlock();
		return;
	}
	char url[300];
	snprintf(url, sizeof url, "%saudio/cries/%s.mp3", base, id);
	fetch(url, path, -1, id);
}

void audio_sfx(Sfx s) {
	if (!settings.sfx) return;
	audio_lock();
	if (nwant_sfx < 8) want_sfx[nwant_sfx++] = s;
	audio_unlock();
}

int audio_track_count(void) { return (int)(sizeof TRACKS / sizeof *TRACKS); }
const char *audio_track_file(int i) { return i >= 0 && i < audio_track_count() ? TRACKS[i].file : ""; }

const char *audio_track_name(void) {
	return in_battle && battle_track >= 0 && want_music == battle_track ? TRACKS[battle_track].file : "";
}

void audio_poll(void) {
	if (!multi) return;
	static bool first = true;
	if (first) { /* get one battle track ready while the player is in the lobby */
		first = false;
		char path[260];
		bool any = false;
		for (int t = 0; t < NTRACKS; t++) { track_path(t, path, sizeof path); any |= exists(path); }
		if (!any && settings.battle_music) fetch_track(rand() % NTRACKS);
	}
	int running, left;
	curl_multi_perform(multi, &running);
	CURLMsg *m;
	while ((m = curl_multi_info_read(multi, &left))) {
		if (m->msg != CURLMSG_DONE) continue;
		Download *d = NULL;
		curl_easy_getinfo(m->easy_handle, CURLINFO_PRIVATE, (char **)&d);
		bool ok = m->data.result == CURLE_OK;
		curl_multi_remove_handle(multi, d->h);
		curl_easy_cleanup(d->h);
		d->h = NULL;
		if (fclose(d->f)) ok = false;
		if (ok) { remove(d->path); ok = !rename(d->temp, d->path); }
		if (!ok) remove(d->temp);
		if (ok && d->track >= 0) {
			/* a battle still waiting for music takes whichever track arrived */
			if (in_battle && want_music == SILENT) battle_track = d->track;
			choose_music();
		}
		/* a cry that arrives late is skipped: it would no longer match the screen */
		if (ok && d->cry[0] && ps_now_ms() - d->asked < 2500) {
			audio_lock();
			snprintf(want_cry, sizeof want_cry, "%s", d->path);
			audio_unlock();
		}
	}
}

void audio_shutdown(void) {
	for (int i = 0; i < 3; i++) {
		Download *d = &downloads[i];
		if (!d->h) continue;
		curl_multi_remove_handle(multi, d->h);
		curl_easy_cleanup(d->h);
		fclose(d->f);
		remove(d->temp);
		d->h = NULL;
	}
	if (multi) curl_multi_cleanup(multi);
	multi = NULL;
	ready = false;
}

/* ================= output thread ================= */

static mpg123_handle *music_mp3, *cry_mp3;
static int playing = SILENT;
static long music_pos;               /* output samples since the start of the track */
static float music_gain;             /* fades in when a track starts */

static mpg123_handle *open_mp3(const char *path) {
	int err;
	mpg123_handle *h = mpg123_new(NULL, &err);
	if (!h) return NULL;
	mpg123_param(h, MPG123_FORCE_RATE, AUDIO_RATE, 0);
	mpg123_param(h, MPG123_FLAGS, MPG123_FORCE_MONO | MPG123_QUIET, 0);
	mpg123_format_none(h);
	mpg123_format(h, AUDIO_RATE, MPG123_MONO, MPG123_ENC_SIGNED_16);
	if (mpg123_open(h, path) != MPG123_OK) { mpg123_delete(h); return NULL; }
	return h;
}

static void close_mp3(mpg123_handle **h) {
	if (!*h) return;
	mpg123_close(*h);
	mpg123_delete(*h);
	*h = NULL;
}

/* reads up to n samples; false at the end of the stream or on error */
static bool read_mp3(mpg123_handle *h, int16_t *out, int n, int *got) {
	size_t bytes = 0;
	int r = mpg123_read(h, (unsigned char *)out, (size_t)n * 2, &bytes);
	*got = (int)(bytes / 2);
	return r == MPG123_OK || r == MPG123_NEW_FORMAT || (r == MPG123_DONE && *got > 0);
}

/* ---- the lobby tune: an original 8-bar loop ---- */

#define BPM 116
#define STEP_SAMPLES (AUDIO_RATE * 60 / BPM / 4)
static const char *const LEAD =
	"E5 - - - G5 - E5 - D5 - C5 - D5 - E5 - "  "C5 - - - A4 - - - C5 - E5 - A5 - - - "
	"A5 - G5 - F5 - - - A5 - C6 - A5 - G5 - "  "G5 - - - D5 - G5 - B5 - - - A5 - G5 - "
	"E5 - G5 - C6 - - - B5 - C6 - D6 - C6 - "  "E6 - - - C6 - A5 - E5 - A5 - C6 - B5 - "
	"A5 - - - F5 - A5 - C6 - A5 - F5 - A5 - "  "G5 - - - - - - - D5 - F5 - B5 - - - ";
static const char ROOTS[] = "CAFGCAFG";           /* one chord per bar */
static const int CHORD[8][3] = {{0, 4, 7}, {9, 12, 16}, {5, 9, 12}, {7, 11, 14}, {0, 4, 7}, {9, 12, 16}, {5, 9, 12}, {7, 11, 14}};

typedef struct { float freq; int left; } Note;
static float lead_freq[128];
static int lead_steps;
static long tune_pos;
static uint32_t noise_state = 1;

static float note_freq(const char *n) {
	static const int semis[] = {9, 11, 0, 2, 4, 5, 7}; /* A B C D E F G */
	if (n[0] < 'A' || n[0] > 'G') return 0;
	int s = semis[n[0] - 'A'], i = 1;
	if (n[i] == '#') { s++; i++; }
	int octave = n[i] - '0';
	int midi = 12 * (octave + 1) + s;
	return 440.0f * powf(2.0f, (float)(midi - 69) / 12.0f);
}

static void tune_init(void) {
	if (lead_steps) return;
	const char *p = LEAD;
	float last = 0;
	while (*p && lead_steps < 128) {
		while (*p == ' ') p++;
		if (!*p) break;
		if (*p == '-') lead_freq[lead_steps++] = -last; /* held: negative keeps the note sounding */
		else lead_freq[lead_steps++] = last = note_freq(p);
		while (*p && *p != ' ') p++;
	}
}

static float midi_freq(int m) { return 440.0f * powf(2.0f, (float)(m - 69) / 12.0f); }

static float tune_sample(void) {
	long step = tune_pos / STEP_SAMPLES % lead_steps;
	long in_step = tune_pos % STEP_SAMPLES;
	int bar = (int)(step / 16) % 8, beat_step = (int)(step % 16);
	float t = (float)tune_pos / AUDIO_RATE;
	float out = 0;

	/* lead: 25% pulse, envelope restarts on each new note */
	float f = lead_freq[step];
	long since = in_step;
	for (long k = step; f < 0 && k > 0 && lead_freq[k] < 0; k--) since += STEP_SAMPLES;
	float lf = fabsf(f);
	if (lf > 0) {
		float env = expf(-(float)since / (AUDIO_RATE * 0.6f)) * 0.8f + 0.2f;
		float ph = fmodf(t * lf, 1.0f);
		out += (ph < 0.25f ? 1.0f : -0.33f) * 0.16f * env;
	}
	/* bass: triangle on the chord root, octave bounce every eighth note */
	int root_midi[] = {48, 45, 41, 43};
	const char *r = strchr("CAFG", ROOTS[bar]);
	int rm = root_midi[r - "CAFG"] + ((beat_step / 2) % 2 ? 12 : 0);
	float bp = fmodf(t * midi_freq(rm - 12), 1.0f);
	float benv = expf(-(float)(in_step + (beat_step % 2) * STEP_SAMPLES) / (AUDIO_RATE * 0.25f));
	out += (4.0f * fabsf(bp - 0.5f) - 1.0f) * 0.22f * (0.4f + 0.6f * benv);
	/* soft arpeggio on the chord */
	int am = 60 + CHORD[bar][beat_step % 3];
	float ap = fmodf(t * midi_freq(am), 1.0f);
	float aenv = expf(-(float)in_step / (AUDIO_RATE * 0.05f));
	out += (ap < 0.125f ? 1.0f : -0.14f) * 0.05f * aenv;
	/* drums: kick on 1 and 3, snare on 2 and 4, closed hat on eighths */
	float dt = (float)in_step / AUDIO_RATE;
	if (beat_step == 0 || beat_step == 8)
		out += sinf(2.0f * 3.14159f * (55.0f + 90.0f * expf(-dt * 30.0f)) * dt) * expf(-dt * 12.0f) * 0.35f;
	noise_state ^= noise_state << 13;
	noise_state ^= noise_state >> 17;
	noise_state ^= noise_state << 5;
	float noise = (float)(noise_state & 0xFFFF) / 32768.0f - 1.0f;
	if (beat_step == 4 || beat_step == 12) out += noise * expf(-dt * 18.0f) * 0.18f;
	if (beat_step % 2 == 0) out += noise * expf(-dt * 90.0f) * 0.06f;
	tune_pos++;
	return out;
}

/* ---- synthesized sound effects ---- */

typedef struct { int sfx; long pos; } Voice;
static Voice voices[4] = {{-1, 0}, {-1, 0}, {-1, 0}, {-1, 0}};

static float sfx_sample(Voice *v, bool *done) {
	float t = (float)v->pos / AUDIO_RATE, out = 0;
	static const float LENGTH[SFX_COUNT] = {0.07f, 0.07f, 0.22f, 0.36f, 0.5f, 0.12f, 0.9f, 0.9f, 0.3f};
	float len = LENGTH[v->sfx];
	if (t >= len) { *done = true; return 0; }
	float env = 1.0f - t / len;
	float f = 0;
	switch (v->sfx) {
	case SFX_SELECT: f = t < 0.035f ? 988 : 1319; break;
	case SFX_BACK: f = t < 0.035f ? 1319 : 784; break;
	case SFX_ERROR: f = 147; break;
	case SFX_TURN: f = t < 0.12f ? 784 : t < 0.24f ? 988 : 1175; break;
	case SFX_CHALLENGE: f = t < 0.12f ? 523 : t < 0.24f ? 659 : t < 0.36f ? 784 : 1047; break;
	case SFX_WIN: f = t < 0.15f ? 523 : t < 0.3f ? 659 : t < 0.45f ? 784 : 1047; break;
	case SFX_LOSE: f = t < 0.2f ? 392 : t < 0.4f ? 349 : t < 0.6f ? 330 : 262; break;
	case SFX_PM: f = t < 0.1f ? 1319 : 1760; break;
	case SFX_HIT: {
		noise_state ^= noise_state << 13;
		noise_state ^= noise_state >> 17;
		noise_state ^= noise_state << 5;
		float noise = (float)(noise_state & 0xFFFF) / 32768.0f - 1.0f;
		return noise * env * env * 0.5f + sinf(2 * 3.14159f * 90 * t) * env * 0.3f;
	}
	}
	float ph = fmodf(t * f, 1.0f);
	out = (ph < (v->sfx == SFX_ERROR ? 0.5f : 0.25f) ? 1.0f : -0.33f) * 0.3f * env;
	return out;
}

static void start_music(int m) {
	close_mp3(&music_mp3);
	playing = m;
	music_pos = 0;
	music_gain = 0;
	if (m >= 0) {
		char path[260];
		track_path(m, path, sizeof path);
		music_mp3 = open_mp3(path);
		if (!music_mp3) playing = SILENT;
	} else if (m == LOBBY) {
		tune_init();
		tune_pos = 0;
	}
}

void audio_render(int16_t *out, int frames) {
	static int16_t music[4096], cry[4096];
	if (frames > 4096) frames = 4096;
	audio_lock();
	AudioSettings s = settings;
	int m = want_music;
	char cry_file[260] = "";
	if (want_cry[0]) { snprintf(cry_file, sizeof cry_file, "%s", want_cry); want_cry[0] = 0; }
	for (int i = 0; i < nwant_sfx; i++) {
		int slot = 0;
		for (int v = 0; v < 4; v++) if (voices[v].sfx < 0 || voices[v].pos > voices[slot].pos) slot = v;
		voices[slot] = (Voice){want_sfx[i], 0};
	}
	nwant_sfx = 0;
	audio_unlock();

	if (m != playing) start_music(m);
	if (cry_file[0]) { close_mp3(&cry_mp3); cry_mp3 = open_mp3(cry_file); }

	/* music */
	memset(music, 0, (size_t)frames * 2);
	if (playing >= 0 && music_mp3) {
		long loop_start = (long)TRACKS[playing].loop_start * AUDIO_RATE / 1000;
		long loop_end = (long)TRACKS[playing].loop_end * AUDIO_RATE / 1000;
		int have = 0;
		for (int guard = 0; have < frames && guard < 8; guard++) {
			int want = frames - have, got = 0;
			if (music_pos + want > loop_end) want = (int)(loop_end - music_pos);
			bool more = want > 0 && read_mp3(music_mp3, music + have, want, &got);
			have += got;
			music_pos += got;
			if (!more || music_pos >= loop_end) {
				/* jump back to the loop point (also when the file ends early) */
				if (mpg123_seek(music_mp3, loop_start, SEEK_SET) < 0) { close_mp3(&music_mp3); break; }
				music_pos = loop_start;
			}
		}
	}
	/* cries */
	int cry_n = 0;
	if (cry_mp3 && !read_mp3(cry_mp3, cry, frames, &cry_n)) close_mp3(&cry_mp3);

	float music_vol = (float)s.volume / 100.0f, fx_vol = (float)s.sfx_volume / 100.0f;
	for (int i = 0; i < frames; i++) {
		if (music_gain < 1.0f) music_gain += 1.0f / (AUDIO_RATE * 0.8f);
		float v = 0;
		if (playing >= 0) v += (float)music[i] / 32768.0f * 0.85f * music_vol * music_gain;
		else if (playing == LOBBY) v += tune_sample() * music_vol * music_gain;
		if (i < cry_n) v += (float)cry[i] / 32768.0f * 0.7f * fx_vol;
		for (int k = 0; k < 4; k++) {
			if (voices[k].sfx < 0) continue;
			bool done = false;
			v += sfx_sample(&voices[k], &done) * fx_vol;
			voices[k].pos++;
			if (done) voices[k].sfx = -1;
		}
		if (v > 1.0f) v = 1.0f;
		if (v < -1.0f) v = -1.0f;
		out[i] = (int16_t)(v * 32000.0f);
	}
}

void audio_render_reset(void) {
	for (int k = 0; k < 4; k++) voices[k].sfx = -1;
	close_mp3(&music_mp3);
	close_mp3(&cry_mp3);
	playing = SILENT;
}
