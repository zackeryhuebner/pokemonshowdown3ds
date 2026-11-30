/* Plays real battles on a local server by pressing the same buttons a player would,
   builds a team in the teambuilder, and checks saved logins against a mock login server.
   Usage: hosttest <rounds> [shots] [seed] [anim%] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "dex.h"
#include "anims.h"
#include "engine.h"
#include "sprites.h"
#include "uikit.h"

#define URL "http://127.0.0.1:8000/showdown/websocket"
#define MAXP 4
extern FILE *gfxrec_out;
static PSClient c[MAXP];
static UI ui[MAXP];
static const char *names[MAXP] = {"Tester Alpha", "Tester Beta", "Tester Gamma", "Tester Delta"};
static int invalid, unavailable, presses, shots, failures;
static int gimmicks[PS_GIMMICKS], targets_picked, undos, previews, switches, moves;
static int events[9];
static int seen_boosts, seen_conditions, seen_weather, seen_known, inspected;
static bool screenshots;

static void count_event(void *data, PSEvent ev, const char *arg) { (void)data; (void)arg; events[ev]++; }
static void draw(int i) { ui_draw(&ui[i], &c[i]); }
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL line %d: %s: ", __LINE__, #cond); printf(__VA_ARGS__); printf("\n"); failures++; } } while (0)

static void pump(int n) {
	for (int i = n; i < MAXP; i++) ps_poll(&c[i]); /* idle players stay connected */
	for (int i = 0; i < n; i++) {
		int before = c[i].log_count;
		ps_poll(&c[i]);
		for (int k = before; k < c[i].log_count; k++) {
			const char *l = c[i].log[k % PS_LOG_LINES];
			if (strstr(l, "[Invalid choice]")) { printf("!! %s: %s\n", names[i], l); invalid++; }
			if (strstr(l, "[Unavailable choice]")) unavailable++;
			if (strstr(l, "Disconnected") || strstr(l, "Could not read")) { printf("!! %s: %s\n", names[i], l); invalid++; }
		}
		draw(i);
	}
	sprites_poll();
	usleep(2000);
}
#define WAIT(n, cond) do { int t_ = 0; while (!(cond) && t_++ < 8000) { pump(n); } if (!(cond)) { printf("timeout line %d: %s\n", __LINE__, #cond); \
	for (int k_ = c[0].log_count - 6; k_ < c[0].log_count; k_++) if (k_ >= 0) printf("  | %s\n", c[0].log[k_ % PS_LOG_LINES]); exit(1); } } while (0)

static void shot(int i, const char *label) {
	if (!screenshots) return;
	draw(i); /* asks for the sprites this screen needs */
	for (int t = 0; t < 4000 && sprites_pending(); t++) { sprites_poll(); usleep(3000); draw(i); }
	char path[128];
	snprintf(path, sizeof path, "test/shots4/%02d-%s.txt", shots++, label);
	gfxrec_out = fopen(path, "w");
	draw(i);
	fclose(gfxrec_out);
	gfxrec_out = NULL;
	draw(i);
}

static int find(int i, UIAction act, int arg) {
	draw(i);
	for (int k = 0; k < ui[i].count; k++)
		if (ui[i].buttons[k].act == act && (arg < 0 || ui[i].buttons[k].arg == arg) && ui[i].buttons[k].enabled) return k;
	return -1;
}

static UINeed press(int i, UIAction act, int arg) {
	int k = find(i, act, arg);
	if (k < 0) {
		printf("button %d/%d missing for %s (view %d, connected %d, named %d, searching %d, room '%s')\n", act, arg, names[i],
			ui[i].view, c[i].connected, c[i].named, c[i].searching, c[i].battle.room);
		for (int k_ = c[i].log_count - 5; k_ < c[i].log_count; k_++) if (k_ >= 0) printf("  | %s\n", c[i].log[k_ % PS_LOG_LINES]);
		exit(1);
	}
	ui[i].cursor = k;
	UINeed need = ui_activate(&ui[i], &c[i], k);
	draw(i);
	return need;
}

static void type_text(int i, UIAction act, int arg, const char *text) {
	UINeed need = press(i, act, arg);
	if (need != UI_NEED_TEXT) { printf("expected a keyboard for %d/%d\n", act, arg); exit(1); }
	ui_text_done(&ui[i], &c[i], text);
	draw(i);
}

/* searches the open picker and picks the entry with exactly this name */
static void pick_named(int i, const char *name) {
	if (ui[i].view != VIEW_PICK) { printf("picking '%s' but the view is %d\n", name, ui[i].view); exit(1); }
	if (ui[i].pick != PICK_NATURE && ui[i].pick != PICK_TERA) type_text(i, ACT_PICK_SEARCH, -1, name);
	for (int page = 0; page < 40; page++) {
		draw(i);
		for (int k = 0; k < ui[i].count; k++) {
			UIButton *b = &ui[i].buttons[k];
			if (b->act != ACT_PICK_ENTRY) continue;
			char label[64], tag[32];
			uint32_t col;
			(void)col;
			int entry = ui[i].pick_list[b->arg];
			/* compare by the dex's display name */
			switch (ui[i].pick) {
			case PICK_SPECIES: { TBSpeciesInfo x; dex_species_at(entry, &x); snprintf(label, sizeof label, "%s", x.name); break; }
			case PICK_ITEM: { TBItemInfo x; dex_item_at(entry, &x); snprintf(label, sizeof label, "%s", x.name); break; }
			case PICK_ABILITY: { TBAbilityInfo x; dex_ability_at(entry, &x); snprintf(label, sizeof label, "%s", x.name); break; }
			case PICK_MOVE: { TBMoveInfo x; dex_move_at(entry, &x); snprintf(label, sizeof label, "%s", x.name); break; }
			case PICK_NATURE: snprintf(label, sizeof label, "%s", DEX_NATURES[entry].name); break;
			case PICK_TERA: snprintf(label, sizeof label, "%s", DEX_TYPES[entry]); break;
			}
			(void)tag;
			if (!strcmp(label, name)) { ui[i].cursor = k; ui_activate(&ui[i], &c[i], k); draw(i); return; }
		}
		press(i, ACT_PAGE, 1);
	}
	printf("could not find '%s' in picker %d (%d entries)\n", name, ui[i].pick, ui[i].pick_count);
	exit(1);
}

/* ---------------- teambuilder, driven through its buttons ---------------- */

typedef struct { const char *species, *item, *ability, *moves[4], *nature, *tera; int atk_or_spa; } BuildSet;
static const BuildSet BUILD[] = {
	{"Great Tusk", "Leftovers", "Protosynthesis", {"Headlong Rush", "Ice Spinner", "Rapid Spin", "Knock Off"}, "Jolly", "Ground", 1},
	{"Gholdengo", "Choice Scarf", "Good as Gold", {"Make It Rain", "Shadow Ball", "Trick", "Focus Blast"}, "Timid", "Steel", 3},
	{"Kingambit", "Black Glasses", "Supreme Overlord", {"Kowtow Cleave", "Sucker Punch", "Iron Head", "Swords Dance"}, "Adamant", "Dark", 1},
	{"Dragapult", "Choice Specs", "Infiltrator", {"Draco Meteor", "Shadow Ball", "U-turn", "Flamethrower"}, "Timid", "Ghost", 3},
	{"Corviknight", "Rocky Helmet", "Pressure", {"Brave Bird", "Roost", "Defog", "U-turn"}, "Impish", "Dragon", 1},
	{"Garchomp", "Life Orb", "Rough Skin", {"Earthquake", "Scale Shot", "Swords Dance", "Stone Edge"}, "Jolly", "Steel", 1},
};

static void teambuilder_test(void) {
	int i = 0;
	shot(i, "lobby");
	press(i, ACT_TEAMBUILDER, -1);
	int before = ui[i].nteams;
	press(i, ACT_NEW_TEAM, -1);
	type_text(i, ACT_TEAM_NAME, -1, "Built On 3DS");
	/* the team's format, through the server's list */
	press(i, ACT_TEAM_FORMAT, -1);
	CHECK(ui[i].view == VIEW_FORMATS, "view %d", ui[i].view);
	snprintf(ui[i].filter, sizeof ui[i].filter, "gen9ou");
	int idx = -1;
	for (int k = 0; k < c[i].nformats; k++) if (!strcmp(c[i].formats[k].id, "gen9ou")) idx = k;
	press(i, ACT_PICK_FORMAT, idx);
	CHECK(!strcmp(ui[i].edit.format, "gen9ou"), "format %s", ui[i].edit.format);
	for (int m = 0; m < 6; m++) {
		const BuildSet *b = &BUILD[m];
		press(i, ACT_SLOT, ui[i].edit.count);
		if (m == 0) shot(i, "species-pick");
		pick_named(i, b->species);
		CHECK(ui[i].view == VIEW_SET_EDIT, "after species view %d", ui[i].view);
		press(i, ACT_FIELD, F_ITEM);
		pick_named(i, b->item);
		press(i, ACT_FIELD, F_ABILITY);
		pick_named(i, b->ability);
		press(i, ACT_FIELD, F_MOVE1);
		if (m == 0) shot(i, "move-pick");
		for (int k = 0; k < 4; k++) pick_named(i, b->moves[k]); /* each pick opens the next empty move */
		CHECK(ui[i].view == VIEW_SET_EDIT, "after moves view %d", ui[i].view);
		press(i, ACT_FIELD, F_TERA);
		pick_named(i, b->tera);
		press(i, ACT_FIELD, F_STATS);
		press(i, ACT_FIELD, F_NATURE);
		pick_named(i, b->nature);
		CHECK(ui[i].view == VIEW_STATS, "nature should return to stats, view %d", ui[i].view);
		press(i, ACT_STAT_PRESET, 0);
		press(i, ACT_STAT, b->atk_or_spa * 8 + 4);
		press(i, ACT_STAT, 5 * 8 + 4);
		type_text(i, ACT_STAT, 0 * 8 + 2, "4");
		if (m == 0) shot(i, "stats");
		press(i, ACT_BACK, -1);
		if (m == 3) shot(i, "set-edit");
		press(i, ACT_BACK, -1);
	}
	shot(i, "team-edit");
	press(i, ACT_SAVE_TEAM, -1);
	CHECK(!ui[i].edit_dirty && strstr(ui[i].message, "Saved"), "message %s", ui[i].message);
	CHECK(ui[i].nteams == before + 1, "teams %d -> %d", before, ui[i].nteams);

	/* the server's own validator, through the Check button */
	press(i, ACT_CHECK, -1);
	WAIT(1, !ui[i].checking);
	printf("legality check: %s\n", ui[i].message);
	CHECK(strstr(ui[i].message, "valid for") != NULL, "%s", ui[i].message);
	shot(i, "checked");

	/* the file on the SD card reads back the same */
	char path[200];
	snprintf(path, sizeof path, "%s", ui[i].edit.file);
	Team saved[TEAM_MAX];
	FILE *f = fopen(path, "rb");
	CHECK(f != NULL, "%s", path);
	static char text[65536];
	size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
	if (f) fclose(f);
	text[n] = 0;
	int count = teams_parse(text, path, saved, 0, TEAM_MAX);
	CHECK(count == 1 && !strcmp(saved[0].name, "Built On 3DS") && !strcmp(saved[0].format, "gen9ou") && saved[0].count == 6,
		"count %d name %s", count, count ? saved[0].name : "");
	FILE *out = fopen("/tmp/built_team.txt", "w");
	if (out) { fputs(text, out); fclose(out); }
	teams_free(saved, count);

	/* rename moves it to a new file; copy and delete */
	type_text(i, ACT_TEAM_NAME, -1, "Renamed Team");
	press(i, ACT_SAVE_TEAM, -1);
	CHECK(access(path, F_OK) != 0, "old file %s should be gone", path);
	CHECK(strstr(ui[i].edit.file, "Renamed_Team.txt") != NULL, "file %s", ui[i].edit.file);
	press(i, ACT_COPY_TEAM, -1);
	CHECK(ui[i].nteams == before + 2 && strstr(ui[i].edit.name, "copy"), "copy %s", ui[i].edit.name);
	press(i, ACT_DELETE_TEAM, -1);
	press(i, ACT_YES, -1);
	CHECK(ui[i].nteams == before + 1 && ui[i].view == VIEW_TEAMS, "after delete %d", ui[i].nteams);
	/* editing a Pokemon then leaving asks to save */
	int t = -1;
	for (int k = 0; k < ui[i].nteams; k++) if (!strcmp(ui[i].teams[k].name, "Renamed Team")) t = k;
	for (int p = 0; p < 20 && find(i, ACT_PICK_TEAM, t) < 0; p++) press(i, ACT_PAGE, 1);
	shot(i, "team-list");
	press(i, ACT_PICK_TEAM, t);
	press(i, ACT_SLOT, 0);
	press(i, ACT_FIELD, F_SHINY);
	press(i, ACT_BACK, -1);
	press(i, ACT_BACK, -1);
	CHECK(ui[i].view == VIEW_CONFIRM, "should ask to save, view %d", ui[i].view);
	shot(i, "confirm");
	press(i, ACT_NO, -1);
	CHECK(ui[i].view == VIEW_TEAMS, "view %d", ui[i].view);
	press(i, ACT_BACK, -1);
	ui_reload_teams(&ui[i]);
	for (int k = 0; k < MAXP; k++) ui_reload_teams(&ui[k]);
	CHECK(ui[i].nteams == before + 1, "after reload %d", ui[i].nteams);
	printf("teambuilder: built, saved, checked, renamed, copied, deleted (%d checks failed)\n", failures);
}

/* ---------------- messages, challenges from a conversation, watching ---------------- */

static void play(int i);

static int same_name(const char *a, const char *b) {
	char x[64], y[64];
	ps_toid(a, x, sizeof x); ps_toid(b, y, sizeof y);
	return !strcmp(x, y);
}

static void social_test(void) {
	/* Alpha messages Beta through the Messages tab */
	press(0, ACT_SOCIAL, -1);
	press(0, ACT_SOCIAL_TAB, 1);
	CHECK(ui[0].view == VIEW_SOCIAL && ui[0].social_tab == 1, "view %d tab %d", ui[0].view, ui[0].social_tab);
	type_text(0, ACT_NEW_PM, -1, names[1]);
	CHECK(ui[0].view == VIEW_CONVO, "view %d", ui[0].view);
	press(0, ACT_QUICK, 1);                       /* glhf */
	type_text(0, ACT_REPLY, -1, "hello from the 3DS | with a bar");
	WAIT(2, ps_unread(&c[1]) >= 2);
	PSConvo *cv = ps_convo(&c[1], names[0], false);
	CHECK(cv && cv->count >= 2 && !strcmp(cv->lines[0], "glhf") && !strcmp(cv->lines[1], "hello from the 3DS | with a bar"),
		"beta got %d lines: '%s'", cv ? cv->count : -1, cv && cv->count > 1 ? cv->lines[1] : "");
	draw(1);
	CHECK(ui[1].banner[0] != 0, "no banner for Beta");
	shot(1, "pm-banner");
	press(1, ACT_SOCIAL, -1);
	CHECK(ui[1].social_tab == 1, "unread should open Messages, tab %d", ui[1].social_tab);
	shot(1, "messages");
	press(1, ACT_CONVO, 0);
	CHECK(ps_unread(&c[1]) == 0, "unread %d", ps_unread(&c[1]));
	type_text(1, ACT_REPLY, -1, "/me waves");      /* a leading slash is sent as text */
	WAIT(2, ps_convo(&c[0], names[1], false)->count >= 3);
	cv = ps_convo(&c[0], names[1], false);
	printf("conversation: %s / %s / %s\n", cv->lines[0], cv->lines[1], cv->lines[cv->count - 1]);
	/* friends: the local server has no friends database, so the app explains instead */
	press(0, ACT_BACK, -1);
	press(0, ACT_SOCIAL_TAB, 0);
	WAIT(1, c[0].friends_seq > 0 || c[0].friends_unavailable);
	printf("friends list: %s (%d friends)\n", c[0].friends_unavailable ? "unavailable" : "available", c[0].nfriends);
	shot(0, "friends");
	/* add Beta as a friend; Beta accepts the request */
	type_text(0, ACT_ADD_FRIEND, -1, names[1]);
	WAIT(2, c[1].nrequests > 0);
	while (ui[1].view != VIEW_MAIN) press(1, ACT_BACK, -1);
	press(1, ACT_SOCIAL, -1);
	press(1, ACT_SOCIAL_TAB, 0);
	shot(1, "friend-request");
	press(1, ACT_REQUEST_ACCEPT, 0);
	WAIT(2, c[0].nfriends > 0);
	printf("after accepting: Alpha has %d friend(s), first %s online %d\n", c[0].nfriends, c[0].nfriends ? c[0].friends[0].name : "-", c[0].nfriends ? c[0].friends[0].online : 0);
	CHECK(c[0].nfriends == 1, "friends %d", c[0].nfriends);
	while (ui[1].view != VIEW_MAIN) press(1, ACT_BACK, -1);
	/* challenge from the conversation */
	while (ui[0].view != VIEW_MAIN) press(0, ACT_BACK, -1);
	press(0, ACT_SOCIAL, -1);
	press(0, ACT_SOCIAL_TAB, 1);
	press(0, ACT_CONVO, 0);
	press(0, ACT_PM_CHALLENGE, -1);
	WAIT(2, c[1].challenger[0]);
	draw(1);
	press(1, ACT_SOCIAL, -1);
	press(1, ACT_SOCIAL_TAB, 1);
	for (int k = 0; k < c[1].nconvos; k++) if (same_name(c[1].convos[k].user, names[0])) { press(1, ACT_CONVO, k); break; }
	draw(1);
	shot(1, "convo-challenged");
	press(1, ACT_PM_ACCEPT, 0);
	WAIT(2, c[0].battle.room[0] && c[1].battle.room[0]);
	printf("challenge from a conversation started %s\n", c[0].battle.room);
	/* the server lists a battle once its first turn has resolved */
	WAIT(3, (play(0), play(1), c[0].battle.turn >= 2));
	/* Gamma finds it in the Watch tab and spectates */
	press(2, ACT_SOCIAL, 2);
	if (ui[2].social_tab != 2) press(2, ACT_SOCIAL_TAB, 2);
	WAIT(3, c[2].rooms_seq > 0);
	int r = -1;
	for (int k = 0; k < c[2].nrooms; k++) if (!strcmp(c[2].rooms[k].room, c[0].battle.room)) r = k;
	CHECK(r >= 0, "battle not listed (%d rooms, format '%s', all %d)", c[2].nrooms, ui[2].format, ui[2].watch_all);
	shot(2, "watch-list");
	if (r >= 0) press(2, ACT_WATCH_ROOM, r);
	WAIT(3, c[2].battle.room[0] && c[2].battle.spectating);
}

/* ---------------- battles ---------------- */

static void setup(int i, const char *format, const char *team_name) {
	press(i, ACT_FORMATS, -1);
	snprintf(ui[i].filter, sizeof ui[i].filter, "%s", format);
	int idx = -1;
	for (int k = 0; k < c[i].nformats; k++) if (!strcmp(c[i].formats[k].id, format)) idx = k;
	if (idx < 0) { printf("format %s not offered\n", format); exit(1); }
	press(i, ACT_PICK_FORMAT, idx);
	if (!ps_format(&c[i], format)->need_team) return;
	press(i, ACT_TEAMS, -1);
	int pick = -1, seen = 0;
	for (int t = 0; t < ui[i].nteams; t++) {
		if (team_name ? !strcmp(ui[i].teams[t].name, team_name) : !strcmp(ui[i].teams[t].format, format) && seen++ == i % 3) pick = t;
	}
	if (pick < 0) for (int t = 0; t < ui[i].nteams; t++) if (!strcmp(ui[i].teams[t].format, format)) pick = t;
	if (pick < 0) { printf("no team for %s\n", format); exit(1); }
	/* page through until the team's button shows */
	for (int p = 0; p < 20 && find(i, ACT_PICK_TEAM, pick) < 0; p++) press(i, ACT_PAGE, 1);
	press(i, ACT_PICK_TEAM, pick);
}

static void play(int i) {
	PSBattle *b = &c[i].battle;
	if (!b->pending || b->ended) return;
	draw(i);
	UI *u = &ui[i];
	int opts[UI_BUTTONS], n = 0, gimmick = -1, undo = -1;
	for (int k = 0; k < u->count; k++) {
		UIButton *bt = &u->buttons[k];
		if (!bt->enabled) continue;
		if (bt->act == ACT_GIMMICK && u->gimmick == PS_NONE) gimmick = k;
		if (bt->act == ACT_UNDO) undo = k;
		if (bt->act == ACT_MOVE || bt->act == ACT_SWITCH || bt->act == ACT_TARGET ||
			bt->act == ACT_PREVIEW || bt->act == ACT_CONFIRM_PREVIEW) opts[n++] = k;
	}
	int k;
	if (gimmick >= 0 && rand() % 3 == 0) k = gimmick;
	else if (undo >= 0 && rand() % 12 == 0) { k = undo; undos++; }
	else if (!n) {
		if (u->view == VIEW_TARGET || u->gimmick) { ui_back(u, &c[i]); return; }
		printf("nothing to press for %s (request %d view %d cur %d)\n", names[i], b->request, u->view, b->cur);
		exit(1);
	} else {
		int moves_only[UI_BUTTONS], m = 0;
		for (int j = 0; j < n; j++) if (u->buttons[opts[j]].act != ACT_SWITCH) moves_only[m++] = opts[j];
		k = m && rand() % 5 ? moves_only[rand() % m] : opts[rand() % n];
	}
	UIButton bt = u->buttons[k];
	if (bt.act == ACT_GIMMICK) gimmicks[bt.arg]++;
	if (bt.act == ACT_TARGET) targets_picked++;
	if (bt.act == ACT_CONFIRM_PREVIEW) previews++;
	if (bt.act == ACT_MOVE) moves++;
	if (bt.act == ACT_SWITCH) switches++;
	u->cursor = k;
	ui_activate(u, &c[i], k);
	presses++;
}

typedef struct { const char *format; int players; bool search; const char *shot; const char *team; } Case;

static int rematches_offered;

/* the battle's result, from the end of the log */
static const char *result_line(int i) {
	for (int k = c[i].log_count - 1; k >= 0 && k >= c[i].log_count - PS_LOG_LINES; k--) {
		const char *l = c[i].log[k % PS_LOG_LINES];
		if (strstr(l, "won the battle") || strstr(l, "was a tie")) return l;
	}
	return c[i].log[(c[i].log_count - 1) % PS_LOG_LINES];
}

static int run(Case cs) {
	int n = cs.players;
	for (int i = 0; i < n; i++) setup(i, cs.format, i == 0 ? cs.team : NULL);
	if (cs.search) {
		for (int i = 0; i < n; i++) press(i, ACT_SEARCH, -1);
	} else {
		const PSFormat *f = ps_format(&c[0], cs.format);
		ps_challenge(&c[0], names[1], cs.format, f->need_team ? ui[0].teams[ui[0].team].packed : NULL);
		WAIT(n, c[1].challenger[0]);
		press(1, ACT_ACCEPT, -1);
		if (f->need_team) {
			ui[1].page = 0;
			for (int p = 0; p < 20 && find(1, ACT_PICK_TEAM, ui[1].team) < 0; p++) press(1, ACT_PAGE, 1);
			press(1, ACT_PICK_TEAM, ui[1].team);
		}
	}
	WAIT(n, ({ bool all = true; for (int i = 0; i < n; i++) all &= c[i].battle.room[0] && c[i].battle.side >= 0; all; }));
	int idle = 0, shot_turn = 0, anim_shots = 0;
	for (;;) {
		bool all_over = true, any = false;
		for (int i = 0; i < n; i++) { all_over &= c[i].battle.ended && !ps_animating(&c[i]); any |= c[i].battle.pending || ps_animating(&c[i]); }
		if (all_over) break;
		if (screenshots && cs.shot) {
			PSBattle *b = &c[0].battle;
			if (b->pending && b->request == PS_REQ_MOVE && b->turn >= 2 && !shot_turn && b->cur == 0) {
				shot_turn = 1;
				shot(0, cs.shot);
				/* hold Y: the move under the cursor, then the first foe via L/R */
				ui[0].inspect = true;
				ui[0].inspect_target = -1;
				shot(0, "inspect-move");
				ui[0].inspect_target = 0;
				shot(0, "inspect-foe");
				ui[0].inspect = false;
				ui[0].inspect_target = -1;
			}
			/* catch a few frames mid-animation */
			if (c[0].anim_speed && c[0].anim.kind != ANIM_NONE && anim_shots < 3 &&
					ps_now_ms() - c[0].anim.start > c[0].anim.length / 3 && ps_now_ms() - c[0].anim.start < c[0].anim.length / 2) {
				static const char *const kinds[] = {"none", "anim-switch", "anim-move", "anim-damage", "anim-heal", "anim-faint", "anim-rec"};
				static bool done[7];
				if (!done[c[0].anim.kind]) {
					done[c[0].anim.kind] = true;
					anim_shots++;
					shot(0, kinds[c[0].anim.kind]);
				}
			}
		}
		for (int i = 0; i < n; i++) play(i);
		pump(n);
		{
			PSBattle *b = &c[0].battle;
			for (int h = 0; h < 2; h++) for (int k = 0; k < PS_SLOTS; k++) for (int s = 0; s < 7; s++) seen_boosts += b->field[h][k].boosts[s] != 0;
			for (int s = 0; s < 4; s++) seen_conditions += b->nconditions[s];
			seen_weather += b->weather[0] != 0;
			seen_known += b->nknown[0] + b->nknown[1];
			/* hold Y now and then */
			if (rand() % 40 == 0) { ui[0].inspect = true; ui[0].inspect_target = rand() % 3 - 1; draw(0); ui[0].inspect = false; inspected++; }
		}
		idle = any ? 0 : idle + 1;
		if (idle > 6000 || c[0].battle.turn > 400) {
			printf("stuck: %s turn %d\n", cs.format, c[0].battle.turn);
			for (int i = 0; i < n; i++) printf("  %s pending %d req %d cur %d/%d view %d\n", names[i], c[i].battle.pending,
				c[i].battle.request, c[i].battle.cur, c[i].battle.nactive, ui[i].view);
			return 0;
		}
	}
	printf("%-28s %d players: %3d turns | %s\n", cs.format, n, c[0].battle.turn, result_line(0));
	/* after an online singles battle, the opponent's team is saved and a rematch is offered */
	if (n == 2 && !strcmp(c[0].battle.gametype, "singles")) {
		draw(0);
		CHECK(find(0, ACT_OFF_REMATCH, -1) >= 0, "no rematch button after %s (saved '%s')", cs.format, ui[0].opp_saved_name);
		rematches_offered++;
	}
	for (int i = 0; i < n; i++) press(i, ACT_LEAVE, -1);
	for (int k = 0; k < 50; k++) pump(n);
	return 1;
}

/* ---------------- offline battles against the CPU ---------------- */

static int offline_done;

static void play_offline(int i, const char *label, bool drop_wifi) {
	WAIT(1, ps_is_local(&c[i]) && c[i].battle.room[0]);
	bool shot_done = false, dropped = false;
	for (int idle = 0; !c[i].battle.ended && idle < 60000; idle++) {
		play(i);
		pump(1);
		if (label && !shot_done && c[i].battle.turn >= 2 && c[i].battle.pending && !ps_animating(&c[i])) { shot(i, label); shot_done = true; }
		/* losing Wi-Fi doesn't end an offline battle */
		if (drop_wifi && !dropped && c[i].battle.turn >= 3) { ps_disconnect(&c[i]); dropped = true; }
	}
	CHECK(c[i].battle.ended, "offline battle %s didn't finish (turn %d, %s)", c[i].battle.room, c[i].battle.turn, engine_error());
	CHECK(!drop_wifi || dropped, "never dropped Wi-Fi");
	printf("offline %-34s %3d turns | %s\n", c[i].battle.room, c[i].battle.turn, result_line(i));
	offline_done += c[i].battle.ended;
}

static void pick_team_named(int i, const char *name) {
	int idx = -1;
	for (int t = 0; t < ui[i].nteams; t++) if (!strcmp(ui[i].teams[t].name, name)) idx = t;
	CHECK(idx >= 0, "no team named %s", name);
	if (idx < 0) { press(i, ACT_BACK, -1); return; }
	for (int p = 0; p < 20 && find(i, ACT_PICK_TEAM, idx) < 0; p++) press(i, ACT_PAGE, 1);
	press(i, ACT_PICK_TEAM, idx);
}

static void offline_test(void) {
	while (ui[0].view != VIEW_MAIN) press(0, ACT_BACK, -1);
	if (c[0].battle.room[0]) press(0, ACT_LEAVE, -1);
	press(0, ACT_OFFLINE, -1);
	CHECK(ui[0].view == VIEW_OFFLINE, "view %d", ui[0].view);
	WAIT(1, engine_state() != ENGINE_LOADING && !engine_busy());
	CHECK(engine_state() == ENGINE_READY, "engine: %s", engine_error());
	shot(0, "offline-setup");

	/* Gen 9 random battle against Hard, then again */
	press(0, ACT_OFF_LEVEL, 2);
	press(0, ACT_OFF_START, 0);
	play_offline(0, "offline-battle", false);
	press(0, ACT_OFF_AGAIN, 0);
	play_offline(0, NULL, false);
	press(0, ACT_LEAVE, -1);

	/* a rematch: your teambuilder team against an opponent saved from an online battle */
	char opponent[48] = "";
	for (int t = 0; t < ui[0].nteams; t++) if (!strncmp(ui[0].teams[t].name, "vs ", 3)) snprintf(opponent, sizeof opponent, "%s", ui[0].teams[t].name);
	CHECK(opponent[0], "no opponent team was saved");
	if (opponent[0]) {
		press(0, ACT_OFFLINE, -1);
		press(0, ACT_OFF_TEAM, 1);
		CHECK(ui[0].view == VIEW_TEAMS && ui[0].offline_pick == 2, "team list for the CPU");
		pick_team_named(0, opponent);
		CHECK(ui[0].view == VIEW_OFFLINE && ui[0].off_team[1] >= 0, "CPU team picked");
		const Team *t = &ui[0].teams[ui[0].off_team[1]];
		printf("saved opponent: %s (%s), %d Pokemon, first %s with %s/%s/%s/%s\n", t->name, t->format, t->count, t->sets[0].species,
			t->sets[0].moves[0], t->sets[0].moves[1], t->sets[0].moves[2], t->sets[0].moves[3]);
		press(0, ACT_OFF_LEVEL, 1);
		shot(0, "offline-rematch-setup");
		press(0, ACT_OFF_START, 0);
		play_offline(0, NULL, false);
		press(0, ACT_LEAVE, -1);
	}
	/* a team you built, in its own format's rules */
	bool built = false;
	for (int t = 0; t < ui[0].nteams; t++) built |= !strcmp(ui[0].teams[t].name, "Renamed Team");
	if (built) {
		press(0, ACT_OFFLINE, -1);
		press(0, ACT_OFF_RANDOM, 1);
		press(0, ACT_OFF_TEAM, 0);
		pick_team_named(0, "Renamed Team");
		press(0, ACT_OFF_START, 0);
		play_offline(0, NULL, false);
		press(0, ACT_LEAVE, -1);
	}
	/* Gen 1 against Easy, with Wi-Fi lost partway */
	press(0, ACT_OFFLINE, -1);
	press(0, ACT_OFF_RANDOM, 0);
	press(0, ACT_OFF_RANDOM, 1);
	for (int k = 0; k < 8; k++) press(0, ACT_OFF_GEN, -1);
	CHECK(ui[0].off_gen == 1, "gen %d", ui[0].off_gen);
	press(0, ACT_OFF_LEVEL, 0);
	press(0, ACT_OFF_START, 0);
	play_offline(0, NULL, true);
	press(0, ACT_LEAVE, -1);
	CHECK(ui[0].view == VIEW_MAIN && !c[0].battle.room[0], "back at the menu");
	draw(0);
	CHECK(find(0, ACT_OFFLINE, -1) >= 0, "offline button while disconnected");
	printf("offline battles %d, engine memory %.1f MB\n", offline_done, engine_memory_used() / 1048576.0);
}

int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IOLBF, 0);
	int rounds = argc > 1 ? atoi(argv[1]) : 1;
	screenshots = argc > 2 && !strcmp(argv[2], "shots");
	srand(argc > 3 ? (unsigned)atoi(argv[3]) : 7);
	int anim = argc > 4 ? atoi(argv[4]) : 0;
	curl_global_init(CURL_GLOBAL_DEFAULT);
	if (!anims_open("romfs/anims.bin")) { printf("no romfs/anims.bin\n"); return 1; }
	if (screenshots) sprites_init("https://play.pokemonshowdown.com/", "/tmp/spritecache", "");
	for (int i = 0; i < MAXP; i++) {
		ps_init(&c[i], "");
		c[i].anim_speed = anim;
		if (i == 0) { c[i].on_event = count_event; }
		ui_init(&ui[i], "/tmp/testteams");
		if (!ps_connect(&c[i], URL)) return 1;
		WAIT(i + 1, c[i].challstr[0] && c[i].nformats);
		char cmd[64];
		snprintf(cmd, sizeof cmd, "/trn %s,0,", names[i]);
		ps_send(&c[i], "", cmd);
		WAIT(i + 1, c[i].named);
	}
	printf("%d formats offered, %d teams loaded, animation speed %d%%\n", c[0].nformats, ui[0].nteams, anim);
	if (!getenv("NOTB")) teambuilder_test();
	if (!getenv("NOSOCIAL")) {
		social_test();
		/* finish the spectated battle: both players play it out, Gamma watches */
		int idle = 0;
		while (!(c[0].battle.ended && c[1].battle.ended) && idle < 20000) {
			play(0);
			play(1);
			pump(3);
			idle++;
			if (c[2].battle.turn == 3 && screenshots) { static bool once; if (!once) { once = true; shot(2, "spectating"); } }
		}
		WAIT(3, c[2].battle.ended);
		printf("spectator saw the end: %s\n", c[2].log[(c[2].log_count - 1) % PS_LOG_LINES]);
		for (int i = 0; i < 3; i++) press(i, ACT_LEAVE, -1);
		for (int k = 0; k < 50; k++) pump(4);
	}
	press(0, ACT_SETTINGS, -1);
	shot(0, "settings");
	press(0, ACT_BACKGROUND, 0);
	shot(0, "backgrounds");
	while (ui[0].view != VIEW_MAIN) press(0, ACT_BACK, -1);
	Case cases[] = {
		{"gen9ou", 2, false, "ou-built-team", "Renamed Team"},
		{"gen9randombattle", 2, false, "singles", NULL},
		{"gen9nationaldex", 2, false, NULL, NULL},
		{"gen9randomdoublesbattle", 2, false, "doubles", NULL},
		{"gen9doublesou", 2, false, NULL, NULL},
		{"gen7randombattle", 2, false, NULL, NULL},
		{"gen8randombattle", 2, false, NULL, NULL},
		{"gen7ou", 2, false, NULL, NULL},
		{"gen9triples", 2, false, "triples", NULL},
		{"gen9freeforallrandombattle", 4, true, NULL, NULL},
		{"gen1randombattle", 2, false, NULL, NULL},
		{"gen9monotyperandombattle", 2, false, NULL, NULL},
	};
	int done = 0, total = 0;
	for (int r = 0; r < rounds; r++) {
		for (size_t k = 0; k < sizeof cases / sizeof *cases; k++) {
			Case cs = cases[k];
			if (getenv("ONLY") && !strstr(getenv("ONLY"), cs.format)) continue;
			if (r) cs.shot = NULL;
			total++;
			done += run(cs);
		}
	}
	printf("battles %d/%d, presses %d (moves %d, switches %d, targets %d, previews %d, undos %d)\n",
		done, total, presses, moves, switches, targets_picked, previews, undos);
	printf("gimmicks toggled: mega %d z %d dynamax %d tera %d\n", gimmicks[PS_MEGA], gimmicks[PS_ZMOVE], gimmicks[PS_DYNAMAX], gimmicks[PS_TERA]);
	printf("sound events: switch %d faint %d hit %d start %d end %d your-turn %d\n", events[PS_EV_SWITCH], events[PS_EV_FAINT],
		events[PS_EV_HIT], events[PS_EV_BATTLE_START], events[PS_EV_BATTLE_END], events[PS_EV_YOUR_TURN]);
	printf("field state seen: boosts %d, side conditions %d, weather %d, revealed Pokemon %d; hold-Y draws %d\n",
		seen_boosts, seen_conditions, seen_weather, seen_known, inspected);
	if (!getenv("NOOFFLINE")) offline_test();
	printf("rematches offered %d\n", rematches_offered);
	printf("invalid choices %d, unavailable (hidden info) %d, failed checks %d\n", invalid, unavailable, failures);
	offline_shutdown();
	for (int i = 0; i < MAXP; i++) { ps_free(&c[i]); ui_free(&ui[i]); }
	sprites_free();
	curl_global_cleanup();
	return invalid || done != total || failures;
}
