/* Offline battles against the computer: the setup screen, starting a battle on the engine
   (engine.c), and saving opponents' teams after online battles for rematches. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "dex.h"
#include "engine.h"
#include "uikit.h"

#define OPPONENT_FILE "opponents.txt"
#define MAX_OPPONENTS 20

static const char *const LEVELS[] = {"easy", "normal", "hard"};
static const char *const LEVEL_NAMES[] = {"Easy", "Normal", "Hard"};
static const char *const LEVEL_INFO[] = {
	"Picks its moves at random.",
	"Picks its strongest move against your Pokemon.",
	"Also switches out of bad matchups and saves Tera and Dynamax for a strong hit.",
};

/* ---------------- connecting the engine to the client ---------------- */

static bool to_engine(void *data, const char *text) {
	(void)data;
	engine_send(text);
	return true;
}

static void from_engine(void *data, char *message) { ps_handle_message(data, message); }

static void poll_engine(void *data) {
	(void)data;
	engine_poll();
}

static void open_engine(UI *ui, PSClient *c) {
	engine_set_emit(from_engine, c);
	engine_open(ui->engine_dir, ui->engine_limit, ui->engine_reset);
}

void offline_shutdown(void) { engine_close(); }

/* ---------------- teams ---------------- */

static int gen_of(const char *format) {
	return !strncmp(format, "gen", 3) && format[3] >= '1' && format[3] <= '9' ? format[3] - '0' : 0;
}

static bool is_opponent(const Team *t) { return !strncmp(t->name, "vs ", 3); }

/* keeps the picked teams pointing at the same teams after the list was reloaded or changed */
static void refind(UI *ui) {
	for (int s = 0; s < 2; s++) {
		int i = ui->off_team[s];
		if (i >= 0 && i < ui->nteams && !strcmp(ui->teams[i].name, ui->off_team_name[s])) continue;
		ui->off_team[s] = -1;
		for (int k = 0; k < ui->nteams && ui->off_team_name[s][0]; k++)
			if (!strcmp(ui->teams[k].name, ui->off_team_name[s])) ui->off_team[s] = k;
		if (ui->off_team[s] < 0) ui->off_team_name[s][0] = 0;
	}
}

static void pick(UI *ui, int side, int team) {
	ui->off_team[side] = team;
	const char *name = team >= 0 ? ui->teams[team].name : "";
	size_t n = strnlen(name, sizeof ui->off_team_name[side] - 1);
	memcpy(ui->off_team_name[side], name, n);
	ui->off_team_name[side][n] = 0;
}

void offline_team_picked(UI *ui, int team) {
	int side = ui->offline_pick - 1;
	ui->offline_pick = 0;
	ui->view = VIEW_OFFLINE;
	ui->cursor = 0;
	if (side < 0 || side > 1 || team < 0 || team >= ui->nteams) return;
	pick(ui, side, team);
	/* both teams play by one generation's rules */
	int g = gen_of(ui->teams[team].format);
	if (g && g != ui->off_gen) {
		ui->off_gen = g;
		int other = ui->off_team[!side];
		if (other >= 0 && gen_of(ui->teams[other].format) != g) pick(ui, !side, -1);
	}
}

/* the rules for this battle: random battle with two random teams; otherwise the format your team
   was built for (team preview, clauses), or that generation's custom game */
static void battle_format(const UI *ui, char *out, size_t n) {
	int mine = ui->off_team[0];
	if (mine < 0 && ui->off_team[1] < 0) { snprintf(out, n, "gen%drandombattle", ui->off_gen); return; }
	const char *f = mine >= 0 ? ui->teams[mine].format : "";
	if (gen_of(f) == ui->off_gen && !strstr(f, "random") && !is_opponent(&ui->teams[mine])) snprintf(out, n, "%s", f);
	else snprintf(out, n, "gen%dcustomgame", ui->off_gen);
}

static const char *format_label(const PSClient *c, const char *id, char *buf, size_t n) {
	const PSFormat *f = ps_format(c, id);
	if (f) return f->name;
	int g = gen_of(id);
	snprintf(buf, n, "[Gen %d] %s", g, strstr(id, "random") ? "Random Battle" : strstr(id, "customgame") ? "Custom Game" : id + 4);
	return buf;
}

/* ---------------- starting ---------------- */

static void json_string(char *out, size_t n, size_t *len, const char *s) {
	if (*len + 2 >= n) return;
	out[(*len)++] = '"';
	for (; *s && *len + 8 < n; s++) {
		unsigned char ch = (unsigned char)*s;
		if (ch == '"' || ch == '\\') { out[(*len)++] = '\\'; out[(*len)++] = (char)ch; }
		else if (ch < 32) *len += (size_t)snprintf(out + *len, n - *len, "\\u%04x", ch);
		else out[(*len)++] = (char)ch;
	}
	out[(*len)++] = '"';
	out[*len] = 0;
}

static void json_raw(char *out, size_t n, size_t *len, const char *s) {
	int w = snprintf(out + *len, n - *len, "%s", s);
	if (w > 0) *len += (size_t)w < n - *len ? (size_t)w : n - *len - 1;
}

static void json_team(char *out, size_t n, size_t *len, UI *ui, int team) {
	if (team < 0 || team >= ui->nteams) { json_raw(out, n, len, "null"); return; }
	const char *packed = team_update_packed(&ui->teams[team]);
	if (packed) json_string(out, n, len, packed);
	else json_raw(out, n, len, "null");
}

static void start_battle(UI *ui, PSClient *c) {
	if (engine_state() != ENGINE_READY) return;
	refind(ui);
	char format[64], room[96], p1[PS_NAME], p2[PS_NAME];
	battle_format(ui, format, sizeof format);
	snprintf(room, sizeof room, "battle-%s-offline%d", format, ++ui->off_battles);
	snprintf(p1, sizeof p1, "%s", c->named && c->username[0] ? c->username : "You");
	int cpu = ui->off_team[1];
	if (cpu >= 0 && is_opponent(&ui->teams[cpu])) snprintf(p2, sizeof p2, "%.40s", ui->teams[cpu].name + 3);
	else snprintf(p2, sizeof p2, "CPU (%s)", LEVEL_NAMES[ui->off_level]);
	if (!strcasecmp(p1, p2)) snprintf(p2, sizeof p2, "CPU");

	size_t n = 32768, len = 0;
	char *json = malloc(n);
	if (!json) return;
	json[0] = 0;
	json_raw(json, n, &len, "{\"room\":");
	json_string(json, n, &len, room);
	json_raw(json, n, &len, ",\"format\":");
	json_string(json, n, &len, format);
	json_raw(json, n, &len, ",\"level\":");
	json_string(json, n, &len, LEVELS[ui->off_level]);
	json_raw(json, n, &len, ",\"p1\":{\"name\":");
	json_string(json, n, &len, p1);
	json_raw(json, n, &len, ",\"team\":");
	json_team(json, n, &len, ui, ui->off_team[0]);
	json_raw(json, n, &len, "},\"p2\":{\"name\":");
	json_string(json, n, &len, p2);
	json_raw(json, n, &len, ",\"team\":");
	json_team(json, n, &len, ui, cpu);
	json_raw(json, n, &len, cpu >= 0 && is_opponent(&ui->teams[cpu]) ? ",\"complete\":true}}" : "}}");

	/* this room's commands go to the engine from now on */
	if (c->battle.room[0]) ps_leave_battle(c);
	snprintf(c->local_room, sizeof c->local_room, "%s", room);
	c->local_send = to_engine;
	c->local_poll = poll_engine;
	c->local_data = c;
	engine_start(json);
	free(json);
	ui->view = VIEW_MAIN;
	ui->show_log = false;
	ui->cursor = 0;
}

static void open_setup(UI *ui, PSClient *c) {
	open_engine(ui, c);
	refind(ui);
	ui->view = VIEW_OFFLINE;
	ui->offline_pick = 0;
	ui->cursor = 0;
	char format[64];
	battle_format(ui, format, sizeof format);
	engine_warm(format);
}

UINeed offline_activate(UI *ui, PSClient *c, UIButton b) {
	switch (b.act) {
	case ACT_OFFLINE: open_setup(ui, c); break;
	case ACT_OFF_GEN: {
		ui->off_gen = (ui->off_gen - 1 + b.arg + 9) % 9 + 1;
		/* teams from another generation don't fit its rules */
		for (int s = 0; s < 2; s++)
			if (ui->off_team[s] >= 0 && gen_of(ui->teams[ui->off_team[s]].format) != ui->off_gen) pick(ui, s, -1);
		char format[64];
		battle_format(ui, format, sizeof format);
		engine_warm(format);
		break;
	}
	case ACT_OFF_TEAM:
		ui->offline_pick = b.arg + 1;
		ui->teams_manage = false;
		ui->view = VIEW_TEAMS;
		ui->page = 0;
		ui->cursor = 0;
		break;
	case ACT_OFF_RANDOM: pick(ui, b.arg, -1); break;
	case ACT_OFF_LEVEL: ui->off_level = b.arg; break;
	case ACT_OFF_START: start_battle(ui, c); break;
	case ACT_OFF_AGAIN: start_battle(ui, c); break;
	case ACT_OFF_REMATCH: {
		int found = -1;
		for (int i = 0; i < ui->nteams; i++) if (!strcmp(ui->teams[i].name, ui->opp_saved_name)) found = i;
		ps_leave_battle(c);
		if (found >= 0) {
			int g = gen_of(ui->teams[found].format);
			if (g) ui->off_gen = g;
			pick(ui, 1, found);
			if (ui->off_team[0] >= 0 && gen_of(ui->teams[ui->off_team[0]].format) != ui->off_gen) pick(ui, 0, -1);
		}
		open_setup(ui, c);
		break;
	}
	default: break;
	}
	return UI_DONE;
}

/* ---------------- saving opponents' teams ---------------- */

static bool skip_move(const char *m) {
	return !m[0] || !strcmp(m, "Struggle") || !strncmp(m, "Max ", 4) || !strncmp(m, "G-Max ", 6);
}

/* after an online singles battle, the opponent's team as far as it was revealed */
static void save_opponent(UI *ui, PSClient *c) {
	PSBattle *b = &c->battle;
	if (!b->ended || b->spectating || ps_is_local(c) || b->side < 0 || !b->room[0]) return;
	if (!strcmp(ui->opp_saved_room, b->room)) return;
	snprintf(ui->opp_saved_room, sizeof ui->opp_saved_room, "%s", b->room);
	ui->opp_saved_name[0] = 0;
	if (strcmp(b->gametype, "singles")) return;
	int opp = b->side == 0 ? 1 : 0;
	const char *who = b->players[opp];
	while (*who == ' ') who++;
	if (!who[0]) return;

	Team *t = calloc(1, sizeof *t);
	if (!t) return;
	snprintf(t->name, sizeof t->name, "vs %.40s", who);
	/* "battle-gen9ou-1234" played gen9ou */
	const char *f = b->room + 7, *dash = strrchr(f, '-');
	snprintf(t->format, sizeof t->format, "%.*s", (int)(dash && dash > f ? dash - f : (long)strlen(f)), f);
	for (int i = 0; i < b->nknown[opp] && t->count < TEAM_SIZE; i++) {
		const PSKnown *k = &b->known[opp][i];
		if (!k->species[0]) continue;
		TBSet *s = &t->sets[t->count++];
		set_init(s);
		snprintf(s->species, sizeof s->species, "%s", k->species);
		if (k->name[0] && strcmp(k->name, k->species)) snprintf(s->name, sizeof s->name, "%s", k->name);
		snprintf(s->item, sizeof s->item, "%s", k->item);
		snprintf(s->ability, sizeof s->ability, "%s", k->ability);
		snprintf(s->tera, sizeof s->tera, "%s", k->tera);
		s->level = k->level && k->level != 100 ? k->level : 0;
		s->shiny = k->shiny;
		int m = 0;
		for (int j = 0; j < k->nmoves && m < 4; j++)
			if (!skip_move(k->moves[j])) snprintf(s->moves[m++], sizeof s->moves[0], "%s", k->moves[j]);
	}
	/* Pokemon seen only in team preview */
	for (int i = 0; i < b->npreview[opp] && t->count < TEAM_SIZE; i++) {
		char base_a[48], base_b[48];
		ps_toid(b->preview[opp][i], base_a, sizeof base_a);
		bool seen = false;
		for (int j = 0; j < t->count && !seen; j++) {
			ps_toid(t->sets[j].species, base_b, sizeof base_b);
			seen = !strncmp(base_a, base_b, strlen(base_a) - (strchr(b->preview[opp][i], '*') ? 1 : 0));
		}
		if (seen) continue;
		TBSet *s = &t->sets[t->count++];
		set_init(s);
		snprintf(s->species, sizeof s->species, "%.*s", (int)strcspn(b->preview[opp][i], "*"), b->preview[opp][i]);
		size_t l = strlen(s->species);
		if (l && s->species[l - 1] == '-') s->species[l - 1] = 0;
	}
	if (!t->count) { free(t); return; }

	char file[sizeof t->file];
	snprintf(file, sizeof file, "%.180s/%s", ui->team_dir, OPPONENT_FILE);
	/* the same opponent again: replace their team; otherwise make room among the last 20 */
	int same = -1, in_file = 0, oldest = -1, last_order = -1;
	for (int i = 0; i < ui->nteams; i++) {
		if (strcmp(ui->teams[i].file, file)) continue;
		in_file++;
		if (!strcmp(ui->teams[i].name, t->name)) same = i;
		if (oldest < 0 || ui->teams[i].order < ui->teams[oldest].order) oldest = i;
		if (ui->teams[i].order > last_order) last_order = ui->teams[i].order;
	}
	if (same < 0 && (in_file >= MAX_OPPONENTS || ui->nteams >= TEAM_MAX) && oldest >= 0) {
		ui->nteams = team_delete(ui->teams, ui->nteams, oldest);
		same = -1;
	}
	if (same < 0 && ui->nteams >= TEAM_MAX) { free(t); return; }
	snprintf(t->file, sizeof t->file, "%s", file);
	if (same >= 0) {
		t->order = ui->teams[same].order;
		free(ui->teams[same].packed);
		ui->teams[same] = *t;
	} else {
		t->order = last_order + 1;
		ui->teams[ui->nteams++] = *t;
	}
	free(t);
	teams_save_file(ui->teams, ui->nteams, file);
	/* deleting may have moved the selected team */
	ui->team = -1;
	for (int i = 0; i < ui->nteams; i++) if (!strcmp(ui->teams[i].name, ui->team_name)) ui->team = i;
	refind(ui);
	snprintf(ui->opp_saved_name, sizeof ui->opp_saved_name, "vs %.40s", who);
	ps_log(c, "Saved %s's team: rematch them offline any time (team \"%s\").", who, ui->opp_saved_name);
}

void offline_sync(UI *ui, PSClient *c) { save_opponent(ui, c); }

/* ---------------- drawing ---------------- */

static void team_row(UI *ui, int side, float y, const char *label) {
	g_text(8, y + 7, 12, TEXT, ALIGN_LEFT, label);
	int t = ui->off_team[side];
	labeled(ui, ACT_OFF_RANDOM, side, true, 92, y, 70, 28, t < 0 ? GOLD : BUTTON, BLACK, 12, "Random");
	char name[64];
	uformat(name, sizeof name, "%s", t >= 0 ? ui->teams[t].name : "Choose team...");
	labeled(ui, ACT_OFF_TEAM, side, ui->nteams > 0, 166, y, 150, 28, t >= 0 ? GOLD : BUTTON, BLACK, 12, name);
}

static void team_icons(const UI *ui, int side, float x, float y) {
	int t = ui->off_team[side];
	if (t < 0) { g_text(x, y + 6, 12, MUTED, ALIGN_LEFT, "A random team"); return; }
	const Team *team = &ui->teams[t];
	for (int i = 0; i < team->count && i < 6; i++) draw_sprite(team->sets[i].species, false, team->sets[i].shiny, x + (float)i * 34, y - 4, 32, 0);
}

void offline_draw(UI *ui, PSClient *c) {
	refind(ui);
	EngineState st = engine_state();
	fit(160, 4, 15, 300, WHITE, ALIGN_CENTER, "Battle the CPU");
	g_text(8, 32, 12, TEXT, ALIGN_LEFT, "Generation");
	labeled(ui, ACT_OFF_GEN, -1, true, 92, 26, 40, 26, BLUE, WHITE, 14, "<");
	char t[160];
	uformat(t, sizeof t, "Gen %d", ui->off_gen);
	g_text(204, 31, 15, WHITE, ALIGN_CENTER, t);
	labeled(ui, ACT_OFF_GEN, 1, true, 276, 26, 40, 26, BLUE, WHITE, 14, ">");
	team_row(ui, 0, 60, "Your team");
	team_row(ui, 1, 94, "CPU team");
	g_text(8, 135, 12, TEXT, ALIGN_LEFT, "Difficulty");
	for (int l = 0; l < 3; l++)
		labeled(ui, ACT_OFF_LEVEL, l, true, 92 + (float)l * 76, 128, 72, 28, l == ui->off_level ? GOLD : BUTTON, BLACK, 13, LEVEL_NAMES[l]);
	const char *go = st == ENGINE_READY ? "Start battle" : st == ENGINE_FAILED ? "Engine failed to load" : "Loading the engine...";
	labeled(ui, ACT_OFF_START, 0, st == ENGINE_READY && !ps_battle_live(c), 20, 166, 280, 34, 0x4E9A3CFF, WHITE, 17, go);
	labeled(ui, ACT_BACK, 0, true, 4, 210, 80, 26, BUTTON, BLACK, 13, "Back");

	/* top screen: what this battle will be */
	g_screen(0);
	backdrop(TOP_W, 20);
	g_text(10, 28, 16, WHITE, ALIGN_LEFT, "Offline battle");
	wrap(10, 50, 12, 380, TEXT, "Showdown's own battle engine runs on your 3DS, so moves, abilities and items work exactly "
		"like online. No Wi-Fi needed.", 3);
	char format[64], buf[96];
	battle_format(ui, format, sizeof format);
	uformat(t, sizeof t, "Rules: %s", format_label(c, format, buf, sizeof buf));
	g_text(10, 92, 13, GOLD, ALIGN_LEFT, t);
	uformat(t, sizeof t, "%s: %s", LEVEL_NAMES[ui->off_level], LEVEL_INFO[ui->off_level]);
	if (st == ENGINE_FAILED) {
		/* the teams make way for the whole report (both attempts) */
		wrap(10, 108, 9.5f, 384, 0xF08080FF, engine_error(), 12);
	} else {
		g_text(10, 114, 12, MUTED, ALIGN_LEFT, "You");
		team_icons(ui, 0, 70, 112);
		g_text(10, 150, 12, MUTED, ALIGN_LEFT, "CPU");
		team_icons(ui, 1, 70, 148);
		wrap(10, 184, 12, 380, TEXT, t, 2);
		if (st == ENGINE_LOADING || engine_busy()) g_text(10, 220, 11, MUTED, ALIGN_LEFT, "Loading the battle engine...");
	}
	g_screen(1);
}
