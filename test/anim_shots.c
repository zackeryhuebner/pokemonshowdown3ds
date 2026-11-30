/* Draws the battlefield at chosen moments of chosen animations, to look at them without a server.
   Usage: anim_shots <out dir> <case>...   case = anim[@variant]:t1,t2,...  (ms into the animation)
   variant: near-far (default), far-near, self-near, self-far, spread-near, spread-far, near-ally.
   Setup words before the cases: rain, sun, sand, snow, electric, trickroom, rocks, spikes, reflect,
   sub (the foe behind a substitute), doubles. Writes <out dir>/NN-anim-t.txt for test/render.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <curl/curl.h>
#include "anims.h"
#include "sprites.h"
#include "uikit.h"

extern FILE *gfxrec_out;
static PSClient c;
static UI ui;

static const char *VARIANTS[AV_COUNT] = {"near-far", "far-near", "near-ally", "far-ally", "self-near", "self-far", "spread-near", "spread-far"};

static void set_mon(int half, int slot, const char *species) {
	PSMon *m = &c.battle.field[half][slot];
	snprintf(m->species, sizeof m->species, "%s", species);
	snprintf(m->condition, sizeof m->condition, "%s", "100/100");
	m->level = 80;
}

static void draw(void) { g_screen(0); field_draw(&ui, &c); }

int main(int argc, char **argv) {
	if (argc < 3) return 1;
	curl_global_init(CURL_GLOBAL_DEFAULT);
	if (!anims_open("romfs/anims.bin")) { puts("no anims.bin"); return 1; }
	sprites_init("https://play.pokemonshowdown.com/", "/tmp/spritecache", "");
	ps_init(&c, "");
	c.anim_speed = 100;
	ui_init(&ui, "/tmp/testteams");
	PSBattle *b = &c.battle;
	snprintf(b->room, sizeof b->room, "battle-gen9randombattle-7");
	b->gen = 9;
	b->side = 0;
	b->turn = 3;
	snprintf(b->players[0], PS_NAME, "Tester");
	snprintf(b->players[1], PS_NAME, "Rival");
	int per = 1, first = 2;
	for (; first < argc && !strchr(argv[first], ':'); first++) {
		const char *w = argv[first];
		if (!strcmp(w, "doubles")) { per = 2; snprintf(b->gametype, sizeof b->gametype, "doubles"); }
		else if (!strcmp(w, "rain")) snprintf(b->weather, sizeof b->weather, "RainDance");
		else if (!strcmp(w, "sun")) snprintf(b->weather, sizeof b->weather, "SunnyDay");
		else if (!strcmp(w, "sand")) snprintf(b->weather, sizeof b->weather, "Sandstorm");
		else if (!strcmp(w, "snow")) snprintf(b->weather, sizeof b->weather, "Snow");
		else if (!strcmp(w, "electric")) snprintf(b->fields[b->nfields++], 24, "Electric Terrain");
		else if (!strcmp(w, "trickroom")) snprintf(b->fields[b->nfields++], 24, "Trick Room");
		else if (!strcmp(w, "rocks")) { snprintf(b->conditions[1][b->nconditions[1]++], 24, "Stealth Rock"); snprintf(b->conditions[0][b->nconditions[0]++], 24, "Stealth Rock"); }
		else if (!strcmp(w, "spikes")) { snprintf(b->conditions[1][b->nconditions[1]], 24, "Spikes"); b->condition_layers[1][b->nconditions[1]++] = 3;
			snprintf(b->conditions[1][b->nconditions[1]], 24, "Toxic Spikes"); b->condition_layers[1][b->nconditions[1]++] = 2; }
		else if (!strcmp(w, "reflect")) { snprintf(b->conditions[0][b->nconditions[0]++], 24, "Reflect"); snprintf(b->conditions[1][b->nconditions[1]++], 24, "Light Screen"); }
		else if (!strcmp(w, "web")) snprintf(b->conditions[1][b->nconditions[1]++], 24, "Sticky Web");
		else if (!strcmp(w, "sub")) b->field[1][0].substitute = true;
	}
	set_mon(0, 0, "Serperior");
	set_mon(1, 0, "Garchomp");
	if (per == 2) { set_mon(0, 1, "Pikachu"); set_mon(1, 1, "Dragonite"); }
	/* fetch every image the cases need */
	for (int k = 0; k < 600; k++) { draw(); sprites_poll(); usleep(5000); if (k > 50 && !sprites_pending()) break; }
	int n = 0;
	for (int i = first; i < argc; i++) {
		char name[64], var[24] = "near-far", times[128];
		const char *colon = strrchr(argv[i], ':');
		snprintf(name, sizeof name, "%.*s", (int)(colon - argv[i]), argv[i]);
		snprintf(times, sizeof times, "%s", colon + 1);
		char *at = strchr(name, '@');
		if (at) { snprintf(var, sizeof var, "%s", at + 1); *at = 0; }
		int v = 0;
		for (int k = 0; k < AV_COUNT; k++) if (!strcmp(VARIANTS[k], var)) v = k;
		int id = anims_find(name);
		int len = anims_duration(id, (AnimVariant)v);
		if (len < 0) { printf("%s@%s: none\n", name, var); continue; }
		bool user_far = v == AV_FAR_NEAR || v == AV_SELF_FAR || v == AV_SPREAD_FAR || v == AV_FAR_ALLY;
		int uh = user_far ? 1 : 0;
		PSAnim *a = &c.anim;
		memset(a, 0, sizeof *a);
		a->kind = ANIM_REC;
		a->rec = id;
		a->variant = v;
		a->length = a->rec_length = (uint16_t)len;
		a->part_half[0] = (int8_t)uh;
		a->part_slot[0] = 0;
		a->nparts = v == AV_SELF_NEAR || v == AV_SELF_FAR ? 1 : v >= AV_SPREAD_NEAR ? 3 : 2;
		if (a->nparts >= 2) { a->part_half[1] = (int8_t)(v == AV_NEAR_ALLY || v == AV_FAR_ALLY ? uh : !uh); a->part_slot[1] = (int8_t)(v == AV_NEAR_ALLY || v == AV_FAR_ALLY); }
		if (a->nparts >= 3) { a->part_half[2] = (int8_t)!uh; a->part_slot[2] = 1; }
		/* sprites the animation uses */
		for (char *t = strtok(times, ","); t; t = strtok(NULL, ",")) {
			int ms = atoi(t);
			a->start = ps_now_ms() - (uint32_t)ms;
			for (int k = 0; k < 400; k++) { draw(); sprites_poll(); usleep(3000); if (k > 20 && !sprites_pending()) break; }
			a->start = ps_now_ms() - (uint32_t)ms;
			char path[256];
			snprintf(path, sizeof path, "%s/%02d-%s-%s-%d.txt", argv[1], n++, name, var, ms);
			gfxrec_out = fopen(path, "w");
			draw();
			fclose(gfxrec_out);
			gfxrec_out = NULL;
		}
		printf("%s@%s: %d ms\n", name, var, len);
	}
	return 0;
}
