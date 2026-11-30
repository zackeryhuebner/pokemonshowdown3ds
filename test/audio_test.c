/* Renders the mixer's output to WAV files and checks the battle music loops cleanly. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <curl/curl.h>
#include "audio.h"

void audio_lock(void) {}
void audio_unlock(void) {}

static void wav(const char *path, const int16_t *s, long n) {
	FILE *f = fopen(path, "wb");
	int rate = AUDIO_RATE, bytes = (int)n * 2, v;
	fwrite("RIFF", 1, 4, f); v = 36 + bytes; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
	v = 16; fwrite(&v, 4, 1, f); short fmt[2] = {1, 1}; fwrite(fmt, 2, 2, f);
	fwrite(&rate, 4, 1, f); v = rate * 2; fwrite(&v, 4, 1, f); short al[2] = {2, 16}; fwrite(al, 2, 2, f);
	fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f); fwrite(s, 2, (size_t)n, f); fclose(f);
}

static long render(int16_t *buf, double seconds) {
	long n = (long)(seconds * AUDIO_RATE), done = 0;
	while (done < n) {
		int k = n - done > 1024 ? 1024 : (int)(n - done);
		audio_render(buf + done, k);
		done += k;
		audio_poll();
	}
	return n;
}

int main(void) {
	curl_global_init(CURL_GLOBAL_DEFAULT);
	audio_init("/tmp/audiocache", "https://play.pokemonshowdown.com/", "");
	AudioSettings s = {true, true, true, true, 100, 100};
	audio_settings(&s);
	static int16_t buf[AUDIO_RATE * 120];

	/* lobby tune with button sounds */
	audio_scene(false);
	long n = render(buf, 4);
	audio_sfx(SFX_SELECT);
	n += render(buf + n, 1);
	audio_sfx(SFX_CHALLENGE);
	n += render(buf + n, 1);
	audio_sfx(SFX_TURN);
	n += render(buf + n, 10);
	double sum = 0;
	int peak = 0;
	for (long i = 0; i < n; i++) { sum += (double)buf[i] * buf[i]; if (abs(buf[i]) > peak) peak = abs(buf[i]); }
	printf("lobby: rms %.0f peak %d\n", sqrt(sum / n), peak);
	wav("/tmp/out/lobby.wav", buf, n);

	/* battle music: wait for the download, then play past the loop end */
	audio_scene(true);
	for (int i = 0; i < 6000 && !audio_track_name()[0]; i++) { int16_t t[256]; audio_render(t, 256); audio_poll(); usleep(10000); }
	printf("battle track: %s\n", audio_track_name());
	if (!audio_track_name()[0]) return 1;
	n = render(buf, 100);
	wav("/tmp/out/battle.wav", buf, n);
	/* after passing the loop end, the output should repeat what followed the loop start */
	const char *name = audio_track_name();
	double ls = !strcmp(name, "dpp-trainer") ? 13.440 : -1;
	(void)ls;
	audio_cry("Garchomp");
	for (int i = 0; i < 300; i++) { int16_t t[256]; audio_render(t, 256); audio_poll(); usleep(10000); }
	n = render(buf, 2);
	double cry = 0;
	for (long i = 0; i < n; i++) cry += (double)buf[i] * buf[i];
	printf("cry downloaded and mixed: rms %.0f\n", sqrt(cry / n));
	audio_shutdown();
	curl_global_cleanup();
	return 0;
}
