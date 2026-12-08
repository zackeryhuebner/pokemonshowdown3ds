/* Teambuilder, settings and confirmation screens. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "dex.h"
#include "sprites.h"
#include "uikit.h"

#define PICK_ROWS 7

/* ---------------- format rules ---------------- */

const char *ui_format_of_edit(const UI *ui) { return ui->edit.format[0] ? ui->edit.format : ui->format; }

static int format_gen(const char *id) {
	return !strncmp(id, "gen", 3) && id[3] >= '1' && id[3] <= '9' ? id[3] - '0' : 9;
}
static bool natdex(const char *id) { return strstr(id, "nationaldex") || strstr(id, "natdex"); }
/* Pokemon Champions formats use Stat Points: 0-32 per stat, 66 in total, IVs fixed at 31 */
static bool champions(const char *id) { return strstr(id, "champions") != NULL; }

static int ev_cap(const char *f) { return champions(f) ? 32 : 252; }
static int ev_total_cap(const char *f) { return champions(f) ? 66 : format_gen(f) <= 2 ? 252 * 6 : 510; }
static bool has_tera(const char *f) { return format_gen(f) == 9 && !champions(f); }

static int ev_sum(const TBSet *s) {
	int t = 0;
	for (int i = 0; i < 6; i++) t += s->ev[i];
	return t;
}

static int calc_stat(const TBSet *s, const TBSpeciesInfo *sp, int i, const char *f) {
	int base = sp->base[i], level = s->level ? s->level : 100, ev = s->ev[i], iv = s->iv[i], value;
	if (champions(f)) {
		if (i == 0) return base + ev + 75;
		value = base + ev + 20;
	} else {
		if (i == 0) return !strcmp(sp->id, "shedinja") ? 1 : (2 * base + iv + ev / 4) * level / 100 + level + 10;
		value = (2 * base + iv + ev / 4) * level / 100 + 5;
	}
	int n = dex_find_nature(s->nature);
	if (n >= 0 && DEX_NATURES[n].plus == i) value = value * 110 / 100;
	if (n >= 0 && DEX_NATURES[n].minus == i) value = value * 90 / 100;
	return value;
}

static TBSet *cur_set(UI *ui) {
	return ui->set_index >= 0 && ui->set_index < ui->edit.count ? &ui->edit.sets[ui->set_index] : NULL;
}

static bool species_info(const char *name, TBSpeciesInfo *out) {
	int i = dex_find_species(name);
	if (i < 0) return false;
	dex_species_at(i, out);
	return true;
}

static void first_type(const char *types, char *out, size_t n) {
	snprintf(out, n, "%.*s", (int)strcspn(types, "/"), types);
}

/* ---------------- opening screens ---------------- */

void tb_open_team(UI *ui, int index) {
	free(ui->edit.packed);
	memset(&ui->edit, 0, sizeof ui->edit);
	if (index >= 0 && index < ui->nteams) {
		ui->edit = ui->teams[index];
		ui->edit.packed = NULL;
		ui->edit_index = index;
		ui->edit_dirty = false;
	} else {
		ui->edit_index = -1;
		ui->edit_dirty = true;
		/* start in the lobby's format if it takes teams */
		snprintf(ui->edit.format, sizeof ui->edit.format, "%.47s", strstr(ui->format, "random") ? "gen9ou" : ui->format);
	}
	ui->set_page = 0;
	ui->message[0] = 0;
	ui->checking = false;
	ui->view = VIEW_TEAM_EDIT;
	ui->cursor = 0;
}

static void ask(UI *ui, AskKind kind, int arg, const char *hint, int max, bool numeric, const char *initial) {
	ui->ask.kind = kind;
	ui->ask.arg = arg;
	snprintf(ui->ask.hint, sizeof ui->ask.hint, "%s", hint);
	ui->ask.max = max;
	ui->ask.numeric = numeric;
	snprintf(ui->ask.initial, sizeof ui->ask.initial, "%s", initial ? initial : "");
}

static void confirm(UI *ui, ConfirmKind kind) {
	ui->confirm = kind;
	ui->confirm_from = ui->view;
	ui->view = VIEW_CONFIRM;
	ui->cursor = 0;
}

/* ---------------- pick lists ---------------- */

static bool matches(const char *filter, const char *id, const char *name) {
	if (!filter[0]) return true;
	char f[32], n[64];
	ps_toid(filter, f, sizeof f);
	ps_toid(name, n, sizeof n);
	return strstr(id, f) || strstr(n, f);
}

static void build_pick(UI *ui) {
	const char *f = ui_format_of_edit(ui);
	int gen = format_gen(f);
	ui->pick_count = 0;
	TBSet *s = cur_set(ui);
	TBSpeciesInfo sp;
	bool have_species = s && species_info(s->species, &sp);
#define ADD(i) do { if (ui->pick_count < PICK_MAX) ui->pick_list[ui->pick_count++] = (i); } while (0)
	switch (ui->pick) {
	case PICK_SPECIES:
		for (int i = 0; i < dex_species_count(); i++) {
			TBSpeciesInfo x;
			dex_species_at(i, &x);
			if (x.gen > gen || x.num <= 0) continue;
			if (matches(ui->pick_filter, x.id, x.name)) ADD(i);
		}
		break;
	case PICK_ITEM:
		for (int i = 0; i < dex_item_count(); i++) {
			TBItemInfo x;
			dex_item_at(i, &x);
			if (x.gen > gen) continue;
			if (matches(ui->pick_filter, x.id, x.name)) ADD(i);
		}
		break;
	case PICK_ABILITY:
		if (!ui->pick_all && have_species) {
			for (int k = 0; k < 4; k++) {
				if (sp.abilities[k] < 0) continue;
				bool seen = false;
				for (int j = 0; j < ui->pick_count; j++) seen |= ui->pick_list[j] == sp.abilities[k];
				if (!seen) ADD(sp.abilities[k]);
			}
		} else {
			for (int i = 1; i < dex_ability_count(); i++) {
				TBAbilityInfo x;
				dex_ability_at(i, &x);
				if (matches(ui->pick_filter, x.id, x.name)) ADD(i);
			}
		}
		break;
	case PICK_MOVE: {
		const unsigned short *pool = NULL;
		int n = 0;
		if (!ui->pick_all && have_species) n = dex_move_pool(dex_find_species(s->species), natdex(f) || gen < 9, &pool);
		bool all = ui->pick_all || !have_species || !n;
		for (int k = 0; k < (all ? dex_move_count() : n); k++) {
			int i = all ? k : pool[k];
			TBMoveInfo x;
			dex_move_at(i, &x);
			if (x.gen > gen || (x.nonstd && x.nonstd != 'P' && !ui->pick_all)) continue;
			if (!strncmp(x.id, "hiddenpower", 11) && x.id[11] && gen > 7) continue;
			if (matches(ui->pick_filter, x.id, x.name)) ADD(i);
		}
		break;
	}
	case PICK_NATURE:
		for (int i = 0; i < 25; i++) if (matches(ui->pick_filter, "", DEX_NATURES[i].name)) ADD(i);
		break;
	case PICK_TERA:
		for (int i = 0; i < 19; i++) if (matches(ui->pick_filter, "", DEX_TYPES[i])) ADD(i);
		break;
	}
#undef ADD
	int pages = ui->pick_count ? (ui->pick_count + PICK_ROWS - 1) / PICK_ROWS : 1;
	if (ui->pick_page >= pages) ui->pick_page = pages - 1;
	if (ui->pick_page < 0) ui->pick_page = 0;
}

static void open_pick(UI *ui, PickKind kind, int field) {
	ui->pick = kind;
	ui->pick_field = field;
	ui->pick_filter[0] = 0;
	ui->pick_all = false;
	ui->pick_page = 0;
	build_pick(ui);
	/* start on the page with the current choice */
	TBSet *s = cur_set(ui);
	const char *now = !s ? "" : kind == PICK_ITEM ? s->item : kind == PICK_ABILITY ? s->ability :
		kind == PICK_MOVE ? s->moves[field - F_MOVE1] : kind == PICK_NATURE ? s->nature : kind == PICK_TERA ? s->tera : s->species;
	int want = !now[0] ? -1 : kind == PICK_ITEM ? dex_find_item(now) : kind == PICK_ABILITY ? dex_find_ability(now) :
		kind == PICK_MOVE ? dex_find_move(now) : kind == PICK_NATURE ? dex_find_nature(now) : kind == PICK_SPECIES ? dex_find_species(now) : -1;
	if (kind == PICK_TERA) for (int i = 0; i < 19; i++) if (!strcasecmp(DEX_TYPES[i], now)) want = i;
	for (int k = 0; k < ui->pick_count && want >= 0; k++)
		if (ui->pick_list[k] == want) ui->pick_page = k / PICK_ROWS;
	ui->view = VIEW_PICK;
	ui->cursor = 0;
}

static void new_set(UI *ui, int species) {
	if (ui->edit.count >= TEAM_SIZE) return;
	const char *f = ui_format_of_edit(ui);
	TBSet *s = &ui->edit.sets[ui->edit.count++];
	set_init(s);
	TBSpeciesInfo sp;
	dex_species_at(species, &sp);
	snprintf(s->species, sizeof s->species, "%s", sp.name);
	for (int i = 0; i < 6; i++) s->ev[i] = champions(f) ? 11 : format_gen(f) <= 2 ? 252 : 84;
	ui->set_index = ui->edit.count - 1;
}

static void set_species(UI *ui, TBSet *s, int species) {
	const char *f = ui_format_of_edit(ui);
	TBSpeciesInfo sp;
	dex_species_at(species, &sp);
	snprintf(s->species, sizeof s->species, "%s", sp.name);
	/* keep the ability if the new species can have it */
	int a = dex_find_ability(s->ability);
	bool ok = false;
	for (int k = 0; k < 4; k++) ok |= a >= 0 && sp.abilities[k] == a;
	if (!ok && sp.abilities[0] >= 0) {
		TBAbilityInfo ab;
		dex_ability_at(sp.abilities[0], &ab);
		snprintf(s->ability, sizeof s->ability, "%s", ab.name);
	}
	if (sp.item[0]) snprintf(s->item, sizeof s->item, "%s", sp.item);
	if (sp.gender == 'M' || sp.gender == 'F' || sp.gender == 'N') s->gender = 0;
	if (has_tera(f) && !s->tera[0]) first_type(sp.types, s->tera, sizeof s->tera);
	if (format_gen(f) < 9 || champions(f)) s->tera[0] = 0;
}

static void apply_pick(UI *ui, int entry) {
	int i = ui->pick_list[entry];
	ui->edit_dirty = true;
	if (ui->pick == PICK_SPECIES) {
		if (ui->set_index >= ui->edit.count) new_set(ui, i);
		TBSet *s = cur_set(ui);
		if (s) set_species(ui, s, i);
		ui->view = VIEW_SET_EDIT;
		ui->cursor = 0;
		return;
	}
	TBSet *s = cur_set(ui);
	if (!s) return;
	if (ui->pick == PICK_ITEM) { TBItemInfo x; dex_item_at(i, &x); snprintf(s->item, sizeof s->item, "%s", x.name); }
	if (ui->pick == PICK_ABILITY) { TBAbilityInfo x; dex_ability_at(i, &x); snprintf(s->ability, sizeof s->ability, "%s", x.name); }
	if (ui->pick == PICK_NATURE) snprintf(s->nature, sizeof s->nature, "%s", DEX_NATURES[i].name);
	if (ui->pick == PICK_TERA) snprintf(s->tera, sizeof s->tera, "%s", DEX_TYPES[i]);
	if (ui->pick == PICK_MOVE) {
		TBMoveInfo x;
		dex_move_at(i, &x);
		int slot = ui->pick_field - F_MOVE1;
		/* picking a move it already knows swaps the two slots */
		for (int k = 0; k < 4; k++)
			if (k != slot && !strcmp(s->moves[k], x.name)) memcpy(s->moves[k], s->moves[slot], sizeof s->moves[k]);
		snprintf(s->moves[slot], sizeof s->moves[slot], "%s", x.name);
		/* go straight on to the next empty move */
		if (slot < 3 && !s->moves[slot + 1][0]) { open_pick(ui, PICK_MOVE, ui->pick_field + 1); return; }
	}
	ui->view = ui->confirm_from == VIEW_STATS && ui->pick == PICK_NATURE ? VIEW_STATS : VIEW_SET_EDIT;
	ui->cursor = 0;
}

/* ---------------- saving ---------------- */

static void select_after_change(UI *ui) {
	ui->team = -1;
	for (int i = 0; i < ui->nteams; i++) if (!strcmp(ui->teams[i].name, ui->team_name)) ui->team = i;
}

static bool save_edit(UI *ui) {
	if (!ui->edit.name[0]) snprintf(ui->edit.name, sizeof ui->edit.name, "Untitled");
	int idx = ui->edit_index;
	if (idx < 0) {
		if (ui->nteams >= TEAM_MAX) { snprintf(ui->message, sizeof ui->message, "Too many teams to save another."); return false; }
		idx = ui->nteams++;
		ui->teams[idx] = ui->edit;
		ui->teams[idx].file[0] = 0;
		ui->teams[idx].order = 0;
	} else {
		Team *old = &ui->teams[idx];
		int sharing = 0;
		for (int i = 0; i < ui->nteams; i++) sharing += !strcmp(ui->teams[i].file, old->file);
		bool renamed = strcmp(old->name, ui->edit.name) != 0;
		bool was_selected = ui->team == idx;
		char old_file[200];
		snprintf(old_file, sizeof old_file, "%s", old->file);
		free(old->packed);
		*old = ui->edit;
		/* a team alone in its file moves to a file named after it */
		if (renamed && sharing == 1) { old->file[0] = 0; remove(old_file); }
		if (was_selected) snprintf(ui->team_name, sizeof ui->team_name, "%s", old->name);
	}
	ui->teams[idx].packed = NULL;
	bool ok = team_save(ui->teams, ui->nteams, idx, ui->team_dir);
	snprintf(ui->edit.file, sizeof ui->edit.file, "%s", ui->teams[idx].file);
	ui->edit_index = idx;
	if (ok) {
		ui->edit_dirty = false;
		const char *slash = strrchr(ui->teams[idx].file, '/');
		snprintf(ui->message, sizeof ui->message, "Saved to teams/%s", slash ? slash + 1 : ui->teams[idx].file);
	} else snprintf(ui->message, sizeof ui->message, "Could not save. Is the SD card full or locked?");
	select_after_change(ui);
	return ok;
}

/* ---------------- drawing: team list ---------------- */

static void team_top(const Team *t, float y0) {
	if (!t) return;
	char line[96];
	fit(8, y0, 15, 384, WHITE, ALIGN_LEFT, t->name[0] ? t->name : "(unnamed team)");
	uformat(line, sizeof line, "%s   %d Pokemon", t->format[0] ? t->format : "no format", t->count);
	g_text(392, y0 + 2, 11, MUTED, ALIGN_RIGHT, line);
	for (int i = 0; i < t->count && i < 6; i++) {
		const TBSet *s = &t->sets[i];
		float x = 6 + (float)(i % 2) * 197, y = y0 + 20 + (float)(i / 2) * 64;
		g_rect(x, y, 191, 60, 0x1C222CFF);
		draw_sprite(s->species, false, s->shiny, x, y + 2, 56, 0);
		fit(x + 58, y + 2, 12, 130, WHITE, ALIGN_LEFT, s->name[0] ? s->name : s->species);
		fit(x + 58, y + 16, 10, 130, GOLD, ALIGN_LEFT, s->item[0] ? s->item : "no item");
		uformat(line, sizeof line, "%s / %s", s->moves[0], s->moves[1]);
		fit(x + 58, y + 29, 10, 130, TEXT, ALIGN_LEFT, line);
		uformat(line, sizeof line, "%s / %s", s->moves[2], s->moves[3]);
		fit(x + 58, y + 41, 10, 130, TEXT, ALIGN_LEFT, line);
	}
	if (t->count > 6) {
		uformat(line, sizeof line, "+ %d more", t->count - 6);
		g_text(392, 226, 11, MUTED, ALIGN_RIGHT, line);
	}
}

static void draw_teams(UI *ui, PSClient *c) {
	char gen_prefix[8];
	snprintf(gen_prefix, sizeof gen_prefix, "gen%d", ui->off_gen);
	const char *want = ui->offline_pick ? gen_prefix : ui->accepting ? c->challenge_format : ui->format;
	size_t want_len = ui->offline_pick ? strlen(gen_prefix) : strlen(want) + 1;   /* offline: any format of that generation */
	int pages = ui->nteams ? (ui->nteams + 5) / 6 : 1;
	ui->page = (ui->page % pages + pages) % pages;
	fit(160, 4, 14, 310, WHITE, ALIGN_CENTER,
		ui->offline_pick == 1 ? "Pick your team" : ui->offline_pick == 2 ? "Pick the CPU's team" :
		ui->teams_manage ? "Teambuilder" : ui->accepting ? "Pick a team to accept with" : "Pick a team");
	/* when picking, teams for this format come first */
	int order[TEAM_MAX], n = 0, highlighted = -1;
	for (int pass = 0; pass < 2; pass++)
		for (int t = 0; t < ui->nteams; t++)
			if (ui->teams_manage ? !pass : (strncmp(ui->teams[t].format, want, want_len) != 0) == pass) order[n++] = t;
	for (int k = 0; k < 6 && ui->page * 6 + k < n; k++) {
		int t = order[ui->page * 6 + k];
		const Team *team = &ui->teams[t];
		float y = 26 + (float)k * 29;
		int i = button(ui, ACT_PICK_TEAM, t, true, 6, y, 308, 26, t == ui->team ? ROW_ON : ROW);
		fit(12, y + 6, 13, 196, WHITE, ALIGN_LEFT, team->name);
		char info[64];
		uformat(info, sizeof info, "%s  %d", team->format, team->count);
		fit(308, y + 7, 11, 96, !ui->teams_manage && !strncmp(team->format, want, want_len) ? GOLD : MUTED, ALIGN_RIGHT, info);
		if (i == ui->cursor) highlighted = t;
		cursor_mark(ui, i);
	}
	if (!ui->nteams) {
		g_text(160, 44, 13, TEXT, ALIGN_CENTER, "No teams yet.");
		g_text(160, 68, 12, TEXT, ALIGN_CENTER, "Press New to build one here,");
		g_text(160, 86, 12, TEXT, ALIGN_CENTER, "Import a pokepast.es link, or save .txt");
		g_text(160, 104, 12, TEXT, ALIGN_CENTER, "exports in /3ds/showdown3ds/teams/");
	}
	labeled(ui, ACT_BACK, 0, true, 4, 208, 56, 28, BUTTON, BLACK, 13, "Back");
	labeled(ui, ACT_NEW_TEAM, 0, ui->nteams < TEAM_MAX, 64, 208, 70, 28, 0xF0B860FF, BLACK, 13, "New");
	labeled(ui, ACT_IMPORT, 0, c->connected, 138, 208, 70, 28, BUTTON, BLACK, 13, "Import");
	labeled(ui, ACT_PAGE, -1, pages > 1, 216, 208, 46, 28, BLUE, WHITE, 13, "<");
	labeled(ui, ACT_PAGE, 1, pages > 1, 268, 208, 46, 28, BLUE, WHITE, 13, ">");
	g_screen(0);
	backdrop(TOP_W, 20);
	int show = highlighted >= 0 ? highlighted : ui->team;
	team_top(show >= 0 && show < ui->nteams ? &ui->teams[show] : NULL, 24);
	g_screen(1);
}

/* ---------------- drawing: team editor ---------------- */

static const char *format_label(const PSClient *c, const char *id) {
	const PSFormat *f = ps_format(c, id);
	return f ? f->name : id[0] ? id : "choose...";
}

static void draw_team_edit(UI *ui, PSClient *c) {
	Team *t = &ui->edit;
	char line[160];
	uformat(line, sizeof line, "Name: %s", t->name[0] ? t->name : "(tap to name)");
	labeled(ui, ACT_TEAM_NAME, 0, true, 4, 2, 312, 24, BUTTON, BLACK, 14, line);
	uformat(line, sizeof line, "Format: %s", format_label(c, t->format));
	labeled(ui, ACT_TEAM_FORMAT, 0, c->connected && c->nformats, 4, 30, 312, 24, BUTTON, BLACK, 13,
		c->connected ? line : "Format (connect to change)");
	int slots = t->count < TEAM_SIZE ? t->count + 1 : t->count;
	int pages = (slots + 5) / 6;
	ui->set_page = (ui->set_page % pages + pages) % pages;
	for (int k = 0; k < 6; k++) {
		int i = ui->set_page * 6 + k;
		if (i >= slots) break;
		float x = 4 + (float)(k % 3) * 105, y = 58 + (float)(k / 3) * 48;
		if (i == t->count) {
			labeled(ui, ACT_SLOT, i, true, x, y, 102, 44, 0x2C4A33FF, WHITE, 14, "+ Add");
			continue;
		}
		const TBSet *s = &t->sets[i];
		int b = button(ui, ACT_SLOT, i, true, x, y, 102, 44, BUTTON);
		draw_sprite(s->species, false, s->shiny, x, y + 4, 38, 0);
		fit(x + 38, y + 5, 11, 62, BLACK, ALIGN_LEFT, s->name[0] ? s->name : s->species);
		fit(x + 38, y + 20, 9, 62, 0x505050FF, ALIGN_LEFT, s->item);
		int moves = 0;
		for (int m = 0; m < 4; m++) moves += s->moves[m][0] != 0;
		uformat(line, sizeof line, "%d move%s", moves, moves == 1 ? "" : "s");
		g_text(x + 38, y + 31, 9, moves ? 0x505050FF : RED, ALIGN_LEFT, line);
		cursor_mark(ui, b);
	}
	labeled(ui, ACT_CHECK, 0, c->connected && t->count && !ui->checking, 4, 160, 76, 24, 0xCFE0F4FF, BLACK, 12, "Check");
	labeled(ui, ACT_SHARE, 0, c->connected && t->count, 84, 160, 76, 24, BUTTON, BLACK, 12, "Share");
	labeled(ui, ACT_COPY_TEAM, 0, ui->nteams < TEAM_MAX && t->count, 164, 160, 76, 24, BUTTON, BLACK, 12, "Copy");
	labeled(ui, ACT_DELETE_TEAM, 0, true, 244, 160, 72, 24, 0xE0A0A0FF, BLACK, 12, "Delete");
	labeled(ui, ACT_BACK, 0, true, 4, 208, 80, 28, BUTTON, BLACK, 13, "Back");
	if (pages > 1) {
		labeled(ui, ACT_SET_PAGE, -1, true, 92, 208, 40, 28, BLUE, WHITE, 13, "<");
		uformat(line, sizeof line, "%d/%d", ui->set_page + 1, pages);
		g_text(154, 215, 12, TEXT, ALIGN_CENTER, line);
		labeled(ui, ACT_SET_PAGE, 1, true, 176, 208, 40, 28, BLUE, WHITE, 13, ">");
	}
	labeled(ui, ACT_SAVE_TEAM, 0, true, 224, 208, 92, 28, ui->edit_dirty ? 0xF0B860FF : BUTTON, BLACK, 14,
		ui->edit_dirty ? "Save" : "Saved");
	if (ui->edit_dirty) g_text(160, 190, 11, GOLD, ALIGN_CENTER, "Unsaved changes");

	g_screen(0);
	backdrop(TOP_W, 20);
	if (ui->message[0] || ui->checking) {
		g_rect(4, 24, 392, 212, 0x1C222CFF);
		g_text(10, 28, 13, GOLD, ALIGN_LEFT, ui->checking ? "Checking..." : "Result");
		wrap(10, 46, 12, 380, TEXT, ui->message, 15);
	} else team_top(t, 24);
	g_screen(1);
}

/* ---------------- drawing: set editor ---------------- */

static void set_top(UI *ui, const TBSet *s, int field) {
	const char *f = ui_format_of_edit(ui);
	g_screen(0);
	backdrop(TOP_W, 20);
	TBSpeciesInfo sp;
	bool known = species_info(s->species, &sp);
	draw_sprite(s->species, false, s->shiny, 6, 24, 96, 0);
	fit(108, 24, 16, 160, WHITE, ALIGN_LEFT, s->name[0] ? s->name : s->species);
	if (known) {
		char t[64];
		uformat(t, sizeof t, "%s   %s", sp.types, sp.tier);
		fit(108, 44, 11, 160, MUTED, ALIGN_LEFT, t);
	}
	/* stats */
	char t[64];
	for (int i = 0; i < 6 && known; i++) {
		float y = 26 + (float)i * 15;
		int value = calc_stat(s, &sp, i, f);
		int n = dex_find_nature(s->nature);
		uint32_t col = n >= 0 && DEX_NATURES[n].plus == i ? 0xF08080FF : n >= 0 && DEX_NATURES[n].minus == i ? 0x80A0F0FF : TEXT;
		g_text(272, y, 11, col, ALIGN_LEFT, STAT_SHORT[i]);
		stat_bar(300, y + 3, 54, 7, sp.base[i], 200);
		uformat(t, sizeof t, "%d", value);
		g_text(392, y, 11, TEXT, ALIGN_RIGHT, t);
	}
	/* what the highlighted field means */
	float y = 128;
	const char *desc = NULL, *title = NULL;
	char head[96] = "";
	if (field == F_ITEM && s->item[0]) {
		int i = dex_find_item(s->item);
		if (i >= 0) { TBItemInfo x; dex_item_at(i, &x); desc = x.desc; title = x.name; }
	} else if (field >= F_MOVE1 && field <= F_MOVE4 && s->moves[field - F_MOVE1][0]) {
		int i = dex_find_move(s->moves[field - F_MOVE1]);
		if (i >= 0) {
			TBMoveInfo x;
			dex_move_at(i, &x);
			desc = x.desc;
			title = x.name;
			uformat(head, sizeof head, "%s  %s  Pow %d  Acc %d  PP %d", x.type, x.cat == 'P' ? "Physical" : x.cat == 'S' ? "Special" : "Status",
				x.power, x.acc ? x.acc : 100, x.pp);
		}
	} else if (s->ability[0]) {
		int i = dex_find_ability(s->ability);
		if (i >= 0) { TBAbilityInfo x; dex_ability_at(i, &x); desc = x.desc; title = x.name; }
	}
	if (title) {
		g_rect(4, y, 392, 108, 0x1C222CFF);
		fit(10, y + 4, 14, 380, GOLD, ALIGN_LEFT, title);
		if (head[0]) fit(10, y + 22, 11, 380, MUTED, ALIGN_LEFT, head);
		wrap(10, y + (head[0] ? 38 : 24), 12, 380, TEXT, desc, 5);
	}
	g_screen(1);
}

static void draw_set_edit(UI *ui) {
	TBSet *s = cur_set(ui);
	if (!s) { ui->view = VIEW_TEAM_EDIT; return; }
	const char *f = ui_format_of_edit(ui);
	char t[96];
	uformat(t, sizeof t, "%s", s->species);
	labeled(ui, ACT_FIELD, F_SPECIES, true, 4, 2, 200, 24, BUTTON, BLACK, 14, t);
	labeled(ui, ACT_FIELD, F_NICK, true, 208, 2, 108, 24, BUTTON, BLACK, 12, s->name[0] ? s->name : "Nickname");
	uformat(t, sizeof t, "Item: %s", s->item[0] ? s->item : "(none)");
	labeled(ui, ACT_FIELD, F_ITEM, true, 4, 29, 312, 23, BUTTON, BLACK, 13, t);
	uformat(t, sizeof t, "Ability: %s", s->ability[0] ? s->ability : "(choose)");
	labeled(ui, ACT_FIELD, F_ABILITY, true, 4, 55, 312, 23, BUTTON, BLACK, 13, t);
	for (int m = 0; m < 4; m++) {
		float x = 4 + (float)(m % 2) * 158, y = 82 + (float)(m / 2) * 29;
		const char *name = s->moves[m];
		MoveInfo mi;
		char id[48];
		ps_toid(name, id, sizeof id);
		bool known = name[0] && dex_move(id, format_gen(f), &mi);
		uint32_t col = known ? type_color(mi.type) : 0xB0B0B0FF;
		int b = button(ui, ACT_FIELD, F_MOVE1 + m, true, x, y, 154, 26, name[0] ? pale(col, 60) : 0xD8D8D0FF);
		if (known) g_rect(x, y, 5, 26, col);
		fit(x + 80, y + 5, 13, 140, BLACK, ALIGN_CENTER, name[0] ? name : "- move -");
		cursor_mark(ui, b);
	}
	uformat(t, sizeof t, "Nature: %s", s->nature[0] ? s->nature : "Serious");
	labeled(ui, ACT_FIELD, F_NATURE, true, 4, 142, has_tera(f) ? 154 : 312, 23, BUTTON, BLACK, 12, t);
	if (has_tera(f)) {
		uformat(t, sizeof t, "Tera: %s", s->tera[0] ? s->tera : "(default)");
		labeled(ui, ACT_FIELD, F_TERA, true, 162, 142, 154, 23, s->tera[0] ? pale(type_color(s->tera), 55) : BUTTON, BLACK, 12, t);
	}
	/* stat spread summary */
	char spread[96] = "";
	for (int i = 0; i < 6; i++) {
		if (!s->ev[i]) continue;
		size_t len = strlen(spread);
		snprintf(spread + len, sizeof spread - len, "%s%d %s", len ? " / " : "", s->ev[i], STAT_SHORT[i]);
	}
	uformat(t, sizeof t, "%s: %s", champions(f) ? "Stat Points" : "EVs", spread[0] ? spread : "none");
	labeled(ui, ACT_FIELD, F_STATS, true, 4, 168, 312, 23, 0xCFE0F4FF, BLACK, 12, t);

	labeled(ui, ACT_BACK, 0, true, 4, 196, 58, 40, 0xF0B860FF, BLACK, 13, "Done");
	uformat(t, sizeof t, "Lv %d", s->level ? s->level : 100);
	labeled(ui, ACT_FIELD, F_LEVEL, true, 66, 196, 48, 40, BUTTON, BLACK, 12, t);
	TBSpeciesInfo sp;
	bool fixed = species_info(s->species, &sp) && sp.gender != ' ';
	labeled(ui, ACT_FIELD, F_GENDER, !fixed && format_gen(f) > 1, 118, 196, 48, 40, BUTTON, BLACK, 12,
		fixed ? (sp.gender == 'N' ? "--" : sp.gender == 'M' ? "M" : "F") : s->gender == 'M' ? "M" : s->gender == 'F' ? "F" : "Rand");
	labeled(ui, ACT_FIELD, F_SHINY, format_gen(f) > 1, 170, 196, 48, 40, s->shiny ? GOLD : BUTTON, BLACK, 12, s->shiny ? "Shiny" : "Normal");
	labeled(ui, ACT_MOVE_UP, 0, ui->set_index > 0, 222, 196, 44, 40, BUTTON, BLACK, 12, "Up");
	labeled(ui, ACT_REMOVE_MON, 0, true, 270, 196, 46, 40, 0xE0A0A0FF, BLACK, 12, "Remove");
	int field = cursor_arg(ui, ACT_FIELD);
	set_top(ui, s, field);
}

/* ---------------- drawing: picker ---------------- */

static void pick_label(const UI *ui, int i, char *name, size_t nn, char *tag, size_t tn, uint32_t *color) {
	*color = MUTED;
	tag[0] = 0;
	switch (ui->pick) {
	case PICK_SPECIES: {
		TBSpeciesInfo x;
		dex_species_at(i, &x);
		snprintf(name, nn, "%s", x.name);
		snprintf(tag, tn, "%s", x.tier);
		break;
	}
	case PICK_ITEM: { TBItemInfo x; dex_item_at(i, &x); snprintf(name, nn, "%s", x.name); if (x.nonstd) snprintf(tag, tn, "Past"); break; }
	case PICK_ABILITY: { TBAbilityInfo x; dex_ability_at(i, &x); snprintf(name, nn, "%s", x.name); break; }
	case PICK_MOVE: {
		TBMoveInfo x;
		dex_move_at(i, &x);
		snprintf(name, nn, "%s", x.name);
		if (x.power) snprintf(tag, tn, "%s %d", x.cat == 'P' ? "Phys" : "Spec", x.power);
		else snprintf(tag, tn, "Status");
		*color = type_color(x.type);
		break;
	}
	case PICK_NATURE: {
		const NatureInfo *n = &DEX_NATURES[i];
		snprintf(name, nn, "%s", n->name);
		if (n->plus) snprintf(tag, tn, "+%s -%s", STAT_SHORT[n->plus], STAT_SHORT[n->minus]);
		else snprintf(tag, tn, "neutral");
		break;
	}
	case PICK_TERA: snprintf(name, nn, "%s", DEX_TYPES[i]); *color = type_color(DEX_TYPES[i]); break;
	}
}

static void pick_top(UI *ui, int i) {
	g_screen(0);
	backdrop(TOP_W, 20);
	if (i < 0) { g_screen(1); return; }
	switch (ui->pick) {
	case PICK_SPECIES: {
		TBSpeciesInfo x;
		dex_species_at(i, &x);
		draw_sprite(x.name, false, false, 8, 26, 120, 0);
		fit(136, 28, 18, 256, WHITE, ALIGN_LEFT, x.name);
		char t[96];
		uformat(t, sizeof t, "%s   %s", x.types, x.tier);
		fit(136, 50, 12, 256, MUTED, ALIGN_LEFT, t);
		int total = 0;
		for (int k = 0; k < 6; k++) {
			float y = 70 + (float)k * 16;
			total += x.base[k];
			g_text(136, y, 12, TEXT, ALIGN_LEFT, STAT_SHORT[k]);
			uformat(t, sizeof t, "%d", x.base[k]);
			g_text(198, y, 12, TEXT, ALIGN_RIGHT, t);
			stat_bar(204, y + 3, 180, 8, x.base[k], 200);
		}
		uformat(t, sizeof t, "Total %d", total);
		g_text(136, 168, 12, MUTED, ALIGN_LEFT, t);
		char abilities[160] = "";
		for (int k = 0; k < 4; k++) {
			if (x.abilities[k] < 0) continue;
			TBAbilityInfo a;
			dex_ability_at(x.abilities[k], &a);
			size_t len = strlen(abilities);
			snprintf(abilities + len, sizeof abilities - len, "%s%s%s", len ? ", " : "", a.name, k == 2 ? " (H)" : "");
		}
		wrap(8, 190, 12, 384, TEXT, abilities, 3);
		break;
	}
	case PICK_MOVE: {
		TBMoveInfo x;
		dex_move_at(i, &x);
		fit(10, 28, 18, 380, WHITE, ALIGN_LEFT, x.name);
		g_rect(10, 52, 64, 16, type_color(x.type));
		g_text(42, 53, 12, WHITE, ALIGN_CENTER, x.type);
		char t[96];
		uformat(t, sizeof t, "%s   Power %s   Accuracy %s   PP %d", x.cat == 'P' ? "Physical" : x.cat == 'S' ? "Special" : "Status",
			x.power ? "" : "--", x.acc ? "" : "--", x.pp);
		if (x.power || x.acc) {
			char pw[8] = "--", ac[8] = "--";
			if (x.power) uformat(pw, sizeof pw, "%d", x.power);
			if (x.acc) uformat(ac, sizeof ac, "%d", x.acc);
			uformat(t, sizeof t, "%s   Power %s   Accuracy %s   PP %d", x.cat == 'P' ? "Physical" : x.cat == 'S' ? "Special" : "Status", pw, ac, x.pp);
		}
		fit(82, 53, 12, 310, TEXT, ALIGN_LEFT, t);
		wrap(10, 78, 13, 380, TEXT, x.desc, 10);
		break;
	}
	case PICK_ITEM: {
		TBItemInfo x;
		dex_item_at(i, &x);
		fit(10, 28, 18, 380, WHITE, ALIGN_LEFT, x.name);
		wrap(10, 54, 13, 380, TEXT, x.desc, 12);
		break;
	}
	case PICK_ABILITY: {
		TBAbilityInfo x;
		dex_ability_at(i, &x);
		fit(10, 28, 18, 380, WHITE, ALIGN_LEFT, x.name);
		wrap(10, 54, 13, 380, TEXT, x.desc, 12);
		break;
	}
	case PICK_NATURE: {
		const NatureInfo *n = &DEX_NATURES[i];
		fit(10, 28, 18, 380, WHITE, ALIGN_LEFT, n->name);
		char t[96];
		if (n->plus) uformat(t, sizeof t, "Raises %s by 10%%, lowers %s by 10%%.", STAT_SHORT[n->plus], STAT_SHORT[n->minus]);
		else uformat(t, sizeof t, "No effect on stats.");
		g_text(10, 54, 13, TEXT, ALIGN_LEFT, t);
		break;
	}
	case PICK_TERA:
		fit(10, 28, 18, 380, WHITE, ALIGN_LEFT, DEX_TYPES[i]);
		wrap(10, 54, 13, 380, TEXT, "When it Terastallizes in battle, it becomes this type.", 3);
		break;
	}
	g_screen(1);
}

static void draw_pick(UI *ui) {
	static const char *const TITLES[] = {"Choose a Pokemon", "Choose an item", "Choose an ability", "Choose a move", "Choose a nature", "Tera type"};
	g_text(6, 6, 14, WHITE, ALIGN_LEFT, TITLES[ui->pick]);
	bool searchable = ui->pick != PICK_NATURE && ui->pick != PICK_TERA;
	if (searchable) labeled(ui, ACT_PICK_SEARCH, 0, true, 168, 2, 72, 22, ui->pick_filter[0] ? GOLD : BUTTON, BLACK, 12,
		ui->pick_filter[0] ? ui->pick_filter : "Search");
	if (ui->pick == PICK_MOVE || ui->pick == PICK_ABILITY)
		labeled(ui, ACT_PICK_ALL, 0, true, 244, 2, 72, 22, ui->pick_all ? GOLD : BUTTON, BLACK, 12, ui->pick_all ? "Showing all" : "Show all");
	int pages = ui->pick_count ? (ui->pick_count + PICK_ROWS - 1) / PICK_ROWS : 1;
	for (int k = 0; k < PICK_ROWS; k++) {
		int e = ui->pick_page * PICK_ROWS + k;
		if (e >= ui->pick_count) break;
		char name[64], tag[32];
		uint32_t col;
		pick_label(ui, ui->pick_list[e], name, sizeof name, tag, sizeof tag, &col);
		float y = 28 + (float)k * 25;
		int b = button(ui, ACT_PICK_ENTRY, e, true, 4, y, 312, 22, ROW);
		if (col != MUTED) g_rect(4, y, 5, 22, col);
		fit(14, y + 4, 13, 200, WHITE, ALIGN_LEFT, name);
		fit(310, y + 5, 11, 96, MUTED, ALIGN_RIGHT, tag);
		cursor_mark(ui, b);
	}
	if (!ui->pick_count) g_text(160, 80, 13, TEXT, ALIGN_CENTER, "Nothing matches.");
	labeled(ui, ACT_BACK, 0, true, 4, 208, 64, 28, BUTTON, BLACK, 13, "Back");
	bool clearable = ui->pick == PICK_ITEM || ui->pick == PICK_MOVE || ui->pick == PICK_TERA;
	labeled(ui, ACT_PICK_CLEAR, 0, clearable, 72, 208, 64, 28, BUTTON, BLACK, 13, "None");
	labeled(ui, ACT_PAGE, -1, pages > 1, 140, 208, 40, 28, BLUE, WHITE, 13, "<");
	char t[24];
	uformat(t, sizeof t, "%d/%d", ui->pick_page + 1, pages);
	g_text(228, 215, 12, TEXT, ALIGN_CENTER, t);
	labeled(ui, ACT_PAGE, 1, pages > 1, 276, 208, 40, 28, BLUE, WHITE, 13, ">");
	int sel = cursor_arg(ui, ACT_PICK_ENTRY);
	if (sel < 0 && ui->pick_count) sel = ui->pick_page * PICK_ROWS < ui->pick_count ? ui->pick_page * PICK_ROWS : 0;
	pick_top(ui, sel >= 0 && sel < ui->pick_count ? ui->pick_list[sel] : -1);
}

/* ---------------- drawing: stats ---------------- */

static void draw_stats(UI *ui) {
	TBSet *s = cur_set(ui);
	if (!s) { ui->view = VIEW_TEAM_EDIT; return; }
	const char *f = ui_format_of_edit(ui);
	bool champ = champions(f);
	TBSpeciesInfo sp;
	bool known = species_info(s->species, &sp);
	char t[96];
	int left = ev_total_cap(f) - ev_sum(s);
	uformat(t, sizeof t, "%s: %d left of %d", champ ? "Stat Points" : "EVs", left, ev_total_cap(f));
	g_text(6, 4, 13, left < 0 ? RED : WHITE, ALIGN_LEFT, t);
	int n = dex_find_nature(s->nature);
	for (int i = 0; i < 6; i++) {
		float y = 24 + (float)i * 28;
		uint32_t col = n >= 0 && DEX_NATURES[n].plus == i ? 0xF08080FF : n >= 0 && DEX_NATURES[n].minus == i ? 0x80A0F0FF : TEXT;
		g_text(4, y + 5, 12, col, ALIGN_LEFT, STAT_SHORT[i]);
		if (known) { uformat(t, sizeof t, "%d", sp.base[i]); g_text(56, y + 6, 10, MUTED, ALIGN_RIGHT, t); }
		labeled(ui, ACT_STAT, i * 8 + 0, s->ev[i] > 0, 60, y, 26, 24, BUTTON, BLACK, 11, "0");
		labeled(ui, ACT_STAT, i * 8 + 1, s->ev[i] > 0, 89, y, 24, 24, BUTTON, BLACK, 14, "-");
		uformat(t, sizeof t, "%d", s->ev[i]);
		labeled(ui, ACT_STAT, i * 8 + 2, true, 116, y, 42, 24, 0xFFFFFFFF, BLACK, 13, t);
		labeled(ui, ACT_STAT, i * 8 + 3, s->ev[i] < ev_cap(f) && left > 0, 161, y, 24, 24, BUTTON, BLACK, 14, "+");
		labeled(ui, ACT_STAT, i * 8 + 4, s->ev[i] < ev_cap(f) && left > 0, 188, y, 36, 24, BUTTON, BLACK, 11, "Max");
		if (!champ) {
			uformat(t, sizeof t, "IV %d", s->iv[i]);
			labeled(ui, ACT_STAT, i * 8 + 5, true, 228, y, 44, 24, 0xD8E4F0FF, BLACK, 11, t);
		}
		if (known) { uformat(t, sizeof t, "%d", calc_stat(s, &sp, i, f)); g_text(316, y + 5, 13, WHITE, ALIGN_RIGHT, t); }
	}
	labeled(ui, ACT_BACK, 0, true, 4, 198, 66, 38, 0xF0B860FF, BLACK, 13, "Done");
	uformat(t, sizeof t, "Nature: %s", s->nature[0] ? s->nature : "Serious");
	labeled(ui, ACT_FIELD, F_NATURE, true, 74, 198, 112, 38, BUTTON, BLACK, 12, t);
	labeled(ui, ACT_STAT_PRESET, 0, true, 190, 198, 60, 38, BUTTON, BLACK, 12, "Clear");
	labeled(ui, ACT_STAT_PRESET, 1, !champ, 254, 198, 62, 38, BUTTON, BLACK, 12, "IVs 31");

	g_screen(0);
	backdrop(TOP_W, 20);
	draw_sprite(s->species, false, s->shiny, 6, 26, 90, 0);
	fit(104, 28, 16, 290, WHITE, ALIGN_LEFT, s->name[0] ? s->name : s->species);
	g_text(104, 48, 11, MUTED, ALIGN_LEFT, champ ? "Champions: Stat Points, up to 32 per stat" : "Final stats");
	for (int i = 0; i < 6 && known; i++) {
		float y = 70 + (float)i * 22;
		int v = calc_stat(s, &sp, i, f);
		g_text(104, y, 13, TEXT, ALIGN_LEFT, STAT_SHORT[i]);
		uformat(t, sizeof t, "%d", v);
		g_text(184, y, 13, WHITE, ALIGN_RIGHT, t);
		stat_bar(192, y + 3, 196, 10, v * 3 / 5, 200);
	}
	if (n >= 0 && DEX_NATURES[n].plus) {
		uformat(t, sizeof t, "%s nature: +%s, -%s", DEX_NATURES[n].name, STAT_SHORT[DEX_NATURES[n].plus], STAT_SHORT[DEX_NATURES[n].minus]);
		g_text(104, 208, 12, MUTED, ALIGN_LEFT, t);
	}
	g_screen(1);
}

/* ---------------- drawing: settings, confirm ---------------- */

static void toggle_row(UI *ui, float y, const char *label, int opt, bool on) {
	g_text(16, y + 5, 14, TEXT, ALIGN_LEFT, label);
	labeled(ui, ACT_TOGGLE, opt, true, 222, y, 90, 22, on ? 0x9AD08AFF : 0x8A8A8AFF, BLACK, 13, on ? "On" : "Off");
}

static void volume_row(UI *ui, float y, const char *label, int which, int value) {
	char t[16];
	g_text(16, y + 5, 14, TEXT, ALIGN_LEFT, label);
	labeled(ui, ACT_VOLUME, -which, value > 0, 222, y, 28, 22, BUTTON, BLACK, 14, "-");
	uformat(t, sizeof t, "%d", value);
	g_text(268, y + 5, 13, WHITE, ALIGN_CENTER, t);
	labeled(ui, ACT_VOLUME, which, value < 100, 284, y, 28, 22, BUTTON, BLACK, 14, "+");
}

static void draw_settings(UI *ui, PSClient *c) {
	Settings *s = &ui->settings;
	g_text(160, 1, 13, WHITE, ALIGN_CENTER, "Settings");
	toggle_row(ui, 17, "Battle music", OPT_BATTLE_MUSIC, s->battle_music);
	toggle_row(ui, 41, "Lobby music", OPT_LOBBY_MUSIC, s->lobby_music);
	volume_row(ui, 65, "Music volume", 1, s->volume);
	toggle_row(ui, 89, "Pokemon cries", OPT_CRIES, s->cries);
	toggle_row(ui, 113, "Button sounds", OPT_SFX, s->sfx);
	volume_row(ui, 137, "Sound volume", 2, s->sfx_volume);
	toggle_row(ui, 161, "Battle animations", OPT_ANIMATIONS, s->animations);
	labeled(ui, ACT_PACK, 0, true, 8, 185, 148, 22, 0x9AC0E8FF, BLACK, 12, "Download all...");
	{
		char name[72] = "Random", t[90];
		if (s->background[0]) background_label(s->background, name, sizeof name);
		uformat(t, sizeof t, "Background: %s", name);
		labeled(ui, ACT_BACKGROUND, 0, true, 160, 185, 152, 22, BUTTON, BLACK, 12, t);
	}
	labeled(ui, ACT_BACK, 0, true, 4, 212, 92, 26, 0xF0B860FF, BLACK, 13, "Back");
	labeled(ui, ACT_TOGGLE, OPT_AUTO_LOGIN, true, 100, 212, 108, 26, s->auto_login ? 0x9AD08AFF : 0x8A8A8AFF, BLACK, 11,
		s->auto_login ? "Auto login: On" : "Auto login: Off");
	labeled(ui, ACT_LOGOUT, 0, s->session[0] || s->name[0] || c->named, 212, 212, 104, 26, 0xE0A0A0FF, BLACK, 12, "Log out");

	g_screen(0);
	backdrop(TOP_W, 20);
	float y = 28;
	y = wrap(10, y, 13, 380, TEXT, "Sprites, battle music and cries download from play.pokemonshowdown.com the first "
		"time they're needed, then load from the SD card. Download all gets every one now, for offline battles.", 4) + 8;
	y = wrap(10, y, 13, 380, TEXT, "The 3DS volume slider controls the overall level. Sound needs the DSP "
		"firmware (dump it once with the DSP1 homebrew).", 4) + 8;
	char t[160];
	if (s->session[0]) {
		uformat(t, sizeof t, "Saved login: %.*s. Showdown keeps it for about two weeks; the password is never stored.",
			(int)strcspn(s->session, ","), s->session);
		wrap(10, y, 13, 380, GOLD, t, 3);
	} else if (s->name[0]) {
		uformat(t, sizeof t, "Saved name: %s (unregistered).", s->name);
		wrap(10, y, 13, 380, GOLD, t, 2);
	} else wrap(10, y, 13, 380, MUTED, "No saved login. Log in with a password and it's remembered here.", 2);
	g_screen(1);
}

static void draw_confirm(UI *ui) {
	const char *q = "", *yes = "Yes", *no = "No";
	char t[120];
	switch (ui->confirm) {
	case CONFIRM_SAVE: uformat(t, sizeof t, "Save changes to %s?", ui->edit.name[0] ? ui->edit.name : "this team"); q = t; yes = "Save"; no = "Don't save"; break;
	case CONFIRM_DELETE_TEAM: uformat(t, sizeof t, "Delete %s?", ui->edit.name[0] ? ui->edit.name : "this team"); q = t; yes = "Delete"; no = "Keep"; break;
	case CONFIRM_REMOVE_MON: {
		TBSet *s = cur_set(ui);
		uformat(t, sizeof t, "Remove %s from the team?", s ? s->species : "it");
		q = t;
		yes = "Remove";
		no = "Keep";
		break;
	}
	case CONFIRM_LOGOUT: q = "Log out and forget the saved login?"; yes = "Log out"; break;
	}
	fit(160, 40, 15, 308, WHITE, ALIGN_CENTER, q);
	labeled(ui, ACT_NO, 0, true, 20, 84, 280, 32, BUTTON, BLACK, 15, no);
	labeled(ui, ACT_YES, 0, true, 20, 124, 280, 32, ui->confirm == CONFIRM_SAVE ? 0xF0B860FF : 0xE0A0A0FF, BLACK, 15, yes);
	if (ui->confirm == CONFIRM_SAVE) labeled(ui, ACT_CANCEL_CONFIRM, 0, true, 20, 164, 280, 32, BUTTON, BLACK, 15, "Keep editing");
}

void tb_draw(UI *ui, PSClient *c) {
	backdrop(BOT_W, 0);
	g_screen(0);
	backdrop(TOP_W, 20);
	g_screen(1);
	switch (ui->view) {
	case VIEW_TEAMS: draw_teams(ui, c); break;
	case VIEW_TEAM_EDIT: draw_team_edit(ui, c); break;
	case VIEW_SET_EDIT: draw_set_edit(ui); break;
	case VIEW_PICK: draw_pick(ui); break;
	case VIEW_STATS: draw_stats(ui); break;
	case VIEW_SETTINGS: draw_settings(ui, c); break;
	case VIEW_CONFIRM: draw_confirm(ui); break;
	default: break;
	}
}

/* ---------------- input ---------------- */

void tb_sync(UI *ui, PSClient *c) {
	if (ui->checking && c->popups != ui->check_popups) {
		snprintf(ui->message, sizeof ui->message, "%s", c->popup);
		ui->checking = false;
		ui->popups_seen = c->popups; /* shown here, not in the log */
	} else if (ui->checking && !c->connected) {
		snprintf(ui->message, sizeof ui->message, "Disconnected before the check finished.");
		ui->checking = false;
	}
}

void tb_back(UI *ui) {
	switch (ui->view) {
	case VIEW_TEAMS:
		ui->view = ui->offline_pick ? VIEW_OFFLINE : VIEW_MAIN;
		ui->offline_pick = 0;
		ui->accepting = false;
		ui->page = 0;
		break;
	case VIEW_SETTINGS: ui->view = VIEW_MAIN; break;
	case VIEW_TEAM_EDIT:
		if (ui->edit_dirty && ui->edit.count) confirm(ui, CONFIRM_SAVE);
		else { ui->view = VIEW_TEAMS; ui->teams_manage = true; ui->message[0] = 0; }
		break;
	case VIEW_SET_EDIT: ui->view = VIEW_TEAM_EDIT; break;
	case VIEW_PICK:
		ui->view = ui->set_index >= ui->edit.count ? VIEW_TEAM_EDIT :
			ui->pick == PICK_NATURE && ui->confirm_from == VIEW_STATS ? VIEW_STATS : VIEW_SET_EDIT;
		break;
	case VIEW_STATS: ui->view = VIEW_SET_EDIT; break;
	case VIEW_CONFIRM: ui->view = ui->confirm_from; break;
	case VIEW_FORMATS: ui->view = VIEW_TEAM_EDIT; ui->formats_for_team = false; break;
	default: ui->view = VIEW_MAIN; break;
	}
	ui->cursor = 0;
}

static void change_stat(UI *ui, int arg) {
	TBSet *s = cur_set(ui);
	if (!s) return;
	const char *f = ui_format_of_edit(ui);
	int i = arg / 8, op = arg % 8, cap = ev_cap(f);
	int room = ev_total_cap(f) - ev_sum(s) + s->ev[i];
	int step = champions(f) ? 1 : 4, v = s->ev[i];
	if (op == 0) v = 0;
	if (op == 1) v -= step;
	if (op == 3) v = v + step - (champions(f) ? 0 : v % 4);
	if (op == 4) v = cap;
	if (op == 2) { char t[8]; uformat(t, sizeof t, "%d", s->ev[i]); ask(ui, ASK_EV, i, champions(f) ? "Stat Points (0-32)" : "EVs (0-252)", 3, true, t); return; }
	if (op == 5) { char t[8]; uformat(t, sizeof t, "%d", s->iv[i]); ask(ui, ASK_IV, i, "IV (0-31)", 2, true, t); return; }
	if (v > cap) v = cap;
	if (v > room) v = room;
	if (v < 0) v = 0;
	s->ev[i] = v;
	ui->edit_dirty = true;
}

static void share_or_check_prep(UI *ui) { team_update_packed(&ui->edit); }

UINeed tb_activate(UI *ui, PSClient *c, UIButton b) {
	TBSet *s = cur_set(ui);
	switch (b.act) {
	case ACT_TEAMBUILDER: ui->view = VIEW_TEAMS; ui->teams_manage = true; ui->page = 0; break;
	case ACT_SETTINGS: ui->view = VIEW_SETTINGS; break;
	case ACT_TOGGLE: {
		Settings *st = &ui->settings;
		bool *flags[] = {&st->battle_music, &st->lobby_music, &st->cries, &st->sfx, &st->animations, &st->auto_login};
		if (b.arg >= 0 && b.arg < 6) *flags[b.arg] = !*flags[b.arg];
		ui->settings_changed = true;
		break;
	}
	case ACT_VOLUME: {
		int *v = abs(b.arg) == 1 ? &ui->settings.volume : &ui->settings.sfx_volume;
		*v += b.arg > 0 ? 10 : -10;
		if (*v < 0) *v = 0;
		if (*v > 100) *v = 100;
		ui->settings_changed = true;
		break;
	}
	case ACT_LOGOUT: confirm(ui, CONFIRM_LOGOUT); break;
	case ACT_PAGE:
		if (ui->view == VIEW_PICK) ui->pick_page += b.arg;
		else if (ui->view == VIEW_TEAM_EDIT) ui->set_page += b.arg;
		else ui->page += b.arg;
		if (ui->view == VIEW_PICK) {
			int pages = ui->pick_count ? (ui->pick_count + PICK_ROWS - 1) / PICK_ROWS : 1;
			ui->pick_page = (ui->pick_page % pages + pages) % pages;
		}
		break;
	case ACT_NEW_TEAM: tb_open_team(ui, -1); break;
	case ACT_TEAM_NAME: ask(ui, ASK_TEAM_NAME, 0, "Team name", 40, false, ui->edit.name); return UI_NEED_TEXT;
	case ACT_TEAM_FORMAT: {
		ui->formats_for_team = true;
		ui->view = VIEW_FORMATS;
		ui->page = 0;
		ui->filter[0] = 0;
		const PSFormat *f = ps_format(c, ui->edit.format);
		/* open on the section holding the team's format */
		char last[40] = "";
		int section = -1;
		for (int i = 0; f && i < c->nformats; i++) {
			if (strcmp(last, c->formats[i].section)) { section++; snprintf(last, sizeof last, "%s", c->formats[i].section); }
			if (&c->formats[i] == f) ui->section = section;
		}
		break;
	}
	case ACT_SLOT:
		ui->set_index = b.arg;
		ui->message[0] = 0;
		if (b.arg >= ui->edit.count) open_pick(ui, PICK_SPECIES, F_SPECIES);
		else { ui->view = VIEW_SET_EDIT; ui->cursor = 0; }
		break;
	case ACT_SET_PAGE:
		if (ui->view == VIEW_SET_EDIT && ui->edit.count) {
			ui->set_index = (ui->set_index + b.arg + ui->edit.count) % ui->edit.count;
		} else ui->set_page += b.arg;
		break;
	case ACT_CHECK: {
		share_or_check_prep(ui);
		if (!ui->edit.packed || !c->connected) break;
		size_t n = strlen(ui->edit.packed) + 8;
		char *cmd = malloc(n);
		if (!cmd) break;
		snprintf(cmd, n, "/utm %s", ui->edit.packed);
		ps_send(c, "", cmd);
		free(cmd);
		char v[96];
		uformat(v, sizeof v, "/vtm %s", ui_format_of_edit(ui));
		ps_send(c, "", v);
		ui->checking = true;
		ui->check_popups = c->popups;
		ui->message[0] = 0;
		break;
	}
	case ACT_SHARE: share_or_check_prep(ui); return UI_NEED_SHARE;
	case ACT_SAVE_TEAM: save_edit(ui); break;
	case ACT_COPY_TEAM: {
		if (ui->nteams >= TEAM_MAX) break;
		Team copy = ui->edit;
		copy.packed = NULL;
		copy.file[0] = 0;
		char name[48];
		uformat(name, sizeof name, "%.40s copy", ui->edit.name[0] ? ui->edit.name : "Team");
		snprintf(copy.name, sizeof copy.name, "%s", name);
		int idx = ui->nteams++;
		ui->teams[idx] = copy;
		bool ok = team_save(ui->teams, ui->nteams, idx, ui->team_dir);
		tb_open_team(ui, idx);
		snprintf(ui->message, sizeof ui->message, ok ? "Copied. You're now editing the copy." : "Could not save the copy.");
		break;
	}
	case ACT_DELETE_TEAM: confirm(ui, CONFIRM_DELETE_TEAM); break;
	case ACT_FIELD:
		if (!s) break;
		switch (b.arg) {
		case F_SPECIES: open_pick(ui, PICK_SPECIES, F_SPECIES); break;
		case F_NICK: ask(ui, ASK_NICKNAME, 0, "Nickname (blank for none)", 18, false, s->name); return UI_NEED_TEXT;
		case F_ITEM: open_pick(ui, PICK_ITEM, F_ITEM); break;
		case F_ABILITY: open_pick(ui, PICK_ABILITY, F_ABILITY); break;
		case F_MOVE1: case F_MOVE2: case F_MOVE3: case F_MOVE4: open_pick(ui, PICK_MOVE, b.arg); break;
		case F_NATURE: ui->confirm_from = ui->view; open_pick(ui, PICK_NATURE, F_NATURE); break;
		case F_TERA: open_pick(ui, PICK_TERA, F_TERA); break;
		case F_STATS: ui->view = VIEW_STATS; ui->cursor = 0; break;
		case F_LEVEL: {
			char t[8];
			uformat(t, sizeof t, "%d", s->level ? s->level : 100);
			ask(ui, ASK_LEVEL, 0, "Level (1-100)", 3, true, t);
			return UI_NEED_TEXT;
		}
		case F_GENDER: s->gender = s->gender == 0 ? 'M' : s->gender == 'M' ? 'F' : 0; ui->edit_dirty = true; break;
		case F_SHINY: s->shiny = !s->shiny; ui->edit_dirty = true; break;
		}
		break;
	case ACT_MOVE_UP:
		if (ui->set_index > 0 && s) {
			TBSet tmp = ui->edit.sets[ui->set_index - 1];
			ui->edit.sets[ui->set_index - 1] = *s;
			ui->edit.sets[ui->set_index] = tmp;
			ui->set_index--;
			ui->edit_dirty = true;
		}
		break;
	case ACT_REMOVE_MON: confirm(ui, CONFIRM_REMOVE_MON); break;
	case ACT_PICK_ENTRY: if (b.arg >= 0 && b.arg < ui->pick_count) apply_pick(ui, b.arg); break;
	case ACT_PICK_SEARCH:
		if (ui->pick_filter[0]) { ui->pick_filter[0] = 0; ui->pick_page = 0; build_pick(ui); break; }
		ask(ui, ASK_PICK_FILTER, 0, "Search", 20, false, "");
		return UI_NEED_TEXT;
	case ACT_PICK_ALL: ui->pick_all = !ui->pick_all; ui->pick_page = 0; build_pick(ui); break;
	case ACT_PICK_CLEAR:
		if (s) {
			if (ui->pick == PICK_ITEM) s->item[0] = 0;
			if (ui->pick == PICK_MOVE) s->moves[ui->pick_field - F_MOVE1][0] = 0;
			if (ui->pick == PICK_TERA) s->tera[0] = 0;
			ui->edit_dirty = true;
		}
		ui->view = VIEW_SET_EDIT;
		ui->cursor = 0;
		break;
	case ACT_STAT: change_stat(ui, b.arg); return ui->ask.kind == ASK_EV || ui->ask.kind == ASK_IV ? UI_NEED_TEXT : UI_DONE;
	case ACT_STAT_PRESET:
		if (!s) break;
		for (int i = 0; i < 6; i++) { if (b.arg == 0) s->ev[i] = 0; else s->iv[i] = 31; }
		ui->edit_dirty = true;
		break;
	case ACT_NO:
		if (ui->confirm == CONFIRM_SAVE) { /* don't save: leave the editor */
			ui->edit_dirty = false;
			ui->view = VIEW_TEAMS;
			ui->teams_manage = true;
			ui->message[0] = 0;
		} else ui->view = ui->confirm_from;
		ui->cursor = 0;
		break;
	case ACT_CANCEL_CONFIRM: ui->view = ui->confirm_from; ui->cursor = 0; break;
	case ACT_YES:
		ui->cursor = 0;
		switch (ui->confirm) {
		case CONFIRM_SAVE:
			if (save_edit(ui)) { ui->view = VIEW_TEAMS; ui->teams_manage = true; ui->message[0] = 0; }
			else ui->view = VIEW_TEAM_EDIT;
			break;
		case CONFIRM_DELETE_TEAM:
			if (ui->edit_index >= 0) {
				int idx = ui->edit_index;
				ui->nteams = team_delete(ui->teams, ui->nteams, idx);
				if (ui->team == idx) ui->team = -1;
				else if (ui->team > idx) ui->team--;
			}
			ui->edit_index = -1;
			ui->edit_dirty = false;
			ui->edit.count = 0;
			ui->view = VIEW_TEAMS;
			ui->teams_manage = true;
			break;
		case CONFIRM_REMOVE_MON:
			if (s) {
				memmove(s, s + 1, (size_t)(ui->edit.count - ui->set_index - 1) * sizeof *s);
				ui->edit.count--;
				ui->edit_dirty = true;
			}
			ui->view = VIEW_TEAM_EDIT;
			break;
		case CONFIRM_LOGOUT:
			ui->view = VIEW_SETTINGS;
			return UI_NEED_LOGOUT;
		}
		break;
	default: break;
	}
	return UI_DONE;
}

void tb_text_done(UI *ui, PSClient *c, const char *text) {
	(void)c;
	TBSet *s = cur_set(ui);
	const char *f = ui_format_of_edit(ui);
	int v = atoi(text);
	switch (ui->ask.kind) {
	case ASK_TEAM_NAME: {
		/* '|', '[' and ']' would confuse the team file */
		char clean[48];
		size_t j = 0;
		for (const char *p = text; *p && j + 1 < sizeof clean; p++)
			if (*p != '|' && *p != '[' && *p != ']' && *p != '=' && (unsigned char)*p >= 32) clean[j++] = *p;
		clean[j] = 0;
		if (clean[0]) { snprintf(ui->edit.name, sizeof ui->edit.name, "%s", clean); ui->edit_dirty = true; }
		break;
	}
	case ASK_NICKNAME:
		if (s) {
			size_t j = 0;
			char clean[24];
			for (const char *p = text; *p && j + 1 < sizeof clean; p++)
				if (*p != '|' && *p != '(' && *p != ')' && *p != '@' && *p != ']' && (unsigned char)*p >= 32) clean[j++] = *p;
			clean[j] = 0;
			snprintf(s->name, sizeof s->name, "%s", clean);
			ui->edit_dirty = true;
		}
		break;
	case ASK_LEVEL:
		if (s && v >= 1) { s->level = v > 100 ? 100 : v; if (s->level == 100) s->level = 0; ui->edit_dirty = true; }
		break;
	case ASK_EV:
		if (s && text[0]) {
			int i = ui->ask.arg, room = ev_total_cap(f) - ev_sum(s) + s->ev[i];
			if (v > ev_cap(f)) v = ev_cap(f);
			if (v > room) v = room;
			s->ev[i] = v < 0 ? 0 : v;
			ui->edit_dirty = true;
		}
		break;
	case ASK_IV:
		if (s && text[0]) { s->iv[ui->ask.arg] = v < 0 ? 0 : v > 31 ? 31 : v; ui->edit_dirty = true; }
		break;
	case ASK_PICK_FILTER:
		snprintf(ui->pick_filter, sizeof ui->pick_filter, "%.31s", text);
		ui->pick_page = 0;
		build_pick(ui);
		ui->cursor = 0;
		break;
	default: break;
	}
}
