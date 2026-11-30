/* Offline engine on its own: battles in every generation at each CPU level, the player's side
   playing the engine's default choice. Times the load and each battle, and reports memory.
   Usage: engine_test [packed engine folder] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "engine.h"

static int rqid, ended, turns, requests, errors;
static char winner[64];

static double now(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void on_emit(void *data, char *m) {
	(void)data;
	char *r;
	if (getenv("DEBUG")) printf("EMIT[%.400s]\n", m);
	if ((r = strstr(m, "|request|"))) {
		char *q = strstr(r, "\"rqid\":");
		rqid = strstr(r, "\"wait\":true") ? -1 : q ? atoi(q + 7) : 0;
		requests++;
	}
	if ((r = strstr(m, "|win|"))) { ended = 1; snprintf(winner, sizeof winner, "%.*s", (int)strcspn(r + 5, "\n"), r + 5); }
	if (strstr(m, "\n|tie\n") || (strlen(m) >= 5 && !strcmp(m + strlen(m) - 5, "\n|tie"))) ended = 1;
	for (r = m; (r = strstr(r, "|turn|")); r++) turns = atoi(r + 6);
	if ((r = strstr(m, "|error|"))) { printf("  error: %.120s\n", r); errors++; }
}

/* lets the engine thread work, delivering its messages */
static void settle(void) {
	for (int i = 0; i < 20000; i++) {
		engine_poll();
		if (!engine_busy()) { engine_poll(); return; }
		usleep(200);
	}
}

static bool play(const char *json, double *secs) {
	ended = turns = requests = 0;
	rqid = 0;
	winner[0] = 0;
	double t = now();
	engine_start(json);
	settle();
	if (getenv("FIRST")) printf("  first request after %.3f s\n", now() - t);
	for (int guard = 0; !ended && guard < 2000; guard++) {
		if (rqid <= 0) { printf("  stuck: no request (%s)\n", engine_error()); break; }
		char cmd[64];
		snprintf(cmd, sizeof cmd, "/choose default|%d", rqid);
		int before = requests;
		engine_send(cmd);
		settle();
		if (requests == before && !ended) { printf("  no new request after %s (%s)\n", cmd, engine_error()); break; }
	}
	*secs = now() - t;
	return ended;
}

int main(int argc, char **argv) {
	const char *dir = argc > 1 ? argv[1] : "romfs/sim";
	double t0 = now();
	engine_set_emit(on_emit, NULL);
	if (!engine_open(dir, 0, 0)) { printf("open failed\n"); return 1; }
	while (engine_state() == ENGINE_LOADING) usleep(1000);
	if (engine_state() != ENGINE_READY) { printf("load failed: %s\n", engine_error()); return 1; }
	printf("engine ready in %.2f s\n", now() - t0);
	const char *levels[] = {"easy", "normal", "hard"};
	int failures = 0;
	for (int gen = 1; gen <= 9; gen++) {
		for (int l = 0; l < 3; l++) {
			char json[240];
			snprintf(json, sizeof json, "{\"room\":\"battle-gen%drandombattle-offline%d\",\"format\":\"gen%drandombattle\",\"p1\":{\"name\":\"Tester\"},"
				"\"p2\":{\"name\":\"CPU\"},\"level\":\"%s\",\"seed\":[%d,2,3,4]}", gen, gen * 3 + l, gen, levels[l], gen * 10 + l);
			double dt;
			bool ok = play(json, &dt);
			printf("gen%d %-6s %-6s %3d turns, winner %-7s %.2f s (%.1f ms/turn), memory %.1f MB\n", gen, levels[l], ok ? "ended" : "STUCK",
				turns, winner, dt, turns ? dt * 1000 / turns : 0, engine_memory_used() / 1048576.0);
			failures += !ok;
		}
	}
	/* a battle with packed teams, the way the teambuilder saves them */
	engine_request_team("gen9ou");
	settle();
	char *t1 = engine_take_team();
	printf("random team: %.70s...\n", t1 ? t1 : "(none)");
	char *json = malloc(16384);
	snprintf(json, 16384, "{\"room\":\"battle-gen9customgame-offline99\",\"format\":\"gen9customgame\",\"p1\":{\"name\":\"Tester\",\"team\":\"%s\"},"
		"\"p2\":{\"name\":\"CPU\",\"team\":\"%s\"},\"level\":\"hard\"}", t1 ? t1 : "", t1 ? t1 : "");
	double dt;
	bool ok = play(json, &dt);
	printf("custom game: %s, %d turns, %.2f s\n", ok ? "ended" : "STUCK", turns, dt);
	failures += !ok;
	free(json);
	free(t1);
	printf("errors %d, failures %d, memory %.1f MB\n", errors, failures, engine_memory_used() / 1048576.0);
	engine_close();
	return failures != 0;
}
