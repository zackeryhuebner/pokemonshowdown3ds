#include "ui.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "dex.h"
#include "gfx.h"
#include "sprites.h"

#include "uikit.h"
#define FPAGE   7

static const struct { const char *name; uint32_t color; } TYPES[] = {
	{"Normal", 0xA8A878FF}, {"Fire", 0xF08030FF}, {"Water", 0x6890F0FF}, {"Electric", 0xE8C020FF},
	{"Grass", 0x70B848FF}, {"Ice", 0x78C0C0FF}, {"Fighting", 0xC03028FF}, {"Poison", 0xA040A0FF},
	{"Ground", 0xC8A850FF}, {"Flying", 0x9880E0FF}, {"Psychic", 0xF85888FF}, {"Bug", 0x98A820FF},
	{"Rock", 0xA89038FF}, {"Ghost", 0x705898FF}, {"Dragon", 0x7038F8FF}, {"Dark", 0x705848FF},
	{"Steel", 0x9898B8FF}, {"Fairy", 0xE888A0FF}, {"Stellar", 0x40A0A0FF},
};

uint32_t type_color(const char *type) {
	for (size_t i = 0; i < sizeof TYPES / sizeof *TYPES; i++)
		if (!strncasecmp(type, TYPES[i].name, strlen(TYPES[i].name))) return TYPES[i].color;
	return 0x808080FF;
}

/* blend a colour toward white, for button faces */
uint32_t pale(uint32_t c, int percent) {
	uint32_t out = 0xFF;
	for (int shift = 8; shift < 32; shift += 8) {
		uint32_t v = (c >> shift) & 0xFF;
		out |= (v + (255 - v) * (uint32_t)percent / 100) << shift;
	}
	return out;
}

void uformat(char *out, size_t n, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(out, n, fmt, ap);
	va_end(ap);
}

/* text cut to fit a width */
void fit(float x, float y, float px, float w, uint32_t color, Align align, const char *s) {
	char buf[208];
	snprintf(buf, sizeof buf, "%.199s", s);
	if (g_text_width(px, buf) > w) {
		/* longest prefix that fits with ".." after it */
		size_t lo = 0, hi = strlen(buf);
		char test[212];
		while (lo < hi) {
			size_t mid = (lo + hi + 1) / 2;
			snprintf(test, sizeof test, "%.*s..", (int)mid, buf);
			if (g_text_width(px, test) <= w) lo = mid;
			else hi = mid - 1;
		}
		snprintf(test, sizeof test, "%.*s..", (int)lo, buf);
		snprintf(buf, sizeof buf, "%.207s", test);
	}
	g_text(x, y, px, color, align, buf);
}

static void frame_rect(float x, float y, float w, float h, uint32_t c) {
	g_rect(x, y, w, 2, c);
	g_rect(x, y + h - 2, w, 2, c);
	g_rect(x, y, 2, h, c);
	g_rect(x + w - 2, y, 2, h, c);
}

/* registers a touch/D-pad target and draws its face; returns its index */
int button(UI *ui, UIAction act, int arg, bool enabled, float x, float y, float w, float h, uint32_t face) {
	if (ui->count >= UI_BUTTONS) return UI_BUTTONS - 1;
	ui->buttons[ui->count] = (UIButton){act, arg, enabled, x, y, w, h};
	/* glossy, like the website's buttons: lighter at the top */
	uint32_t f = enabled ? face : 0x6A6A6AFF;
	g_grad(x, y, w, h, pale(f, 35), f);
	g_rect(x, y, w, 1, 0xFFFFFF50);
	g_rect(x, y + h - 2, w, 2, 0x00000048);
	return ui->count++;
}

/* the website's night-sky background */
void backdrop(float w, float top) {
	g_grad(0, top, w, SCREEN_H - top, 0x1A1E4AFF, 0x3B2A62FF);
	for (int i = 0; i < 46; i++) {
		unsigned h = (unsigned)i * 2654435761u;
		float x = (float)(h % (unsigned)w), y = top + (float)((h >> 12) % (unsigned)(SCREEN_H - top));
		float s = (h >> 24) % 3 == 0 ? 2 : 1;
		g_rect(x, y, s, s, (h >> 20) % 2 ? 0xFFFFFFB0 : 0xC8D0FF80);
	}
}

/* drawn after the button's contents so it stays visible */
void cursor_mark(const UI *ui, int i) {
	if (i != ui->cursor) return;
	const UIButton *b = &ui->buttons[i];
	frame_rect(b->x - 2, b->y - 2, b->w + 4, b->h + 4, GOLD);
}

int labeled(UI *ui, UIAction act, int arg, bool enabled, float x, float y, float w, float h,
		uint32_t face, uint32_t ink, float px, const char *label) {
	int i = button(ui, act, arg, enabled, x, y, w, h, face);
	fit(x + w / 2, y + (h - px) / 2 - 1, px, w - 6, enabled ? ink : 0xC0C0C0FF, ALIGN_CENTER, label);
	cursor_mark(ui, i);
	return i;
}

float wrap(float x, float y, float px, float w, uint32_t color, const char *s, int max_lines) {
	char line[200];
	for (int n = 0; *s && n < max_lines; n++) {
		while (*s == ' ' || *s == '\n') s++;
		size_t len = strcspn(s, "\n"), take = len;
		snprintf(line, sizeof line, "%.*s", (int)(len < 199 ? len : 199), s);
		if (g_text_width(px, line) > w) { /* longest run of words that fits */
			size_t lo = 1, hi = len < 199 ? len : 199;
			while (lo < hi) {
				size_t mid = (lo + hi + 1) / 2;
				snprintf(line, sizeof line, "%.*s", (int)mid, s);
				if (g_text_width(px, line) <= w) lo = mid;
				else hi = mid - 1;
			}
			take = lo;
			size_t k = take;
			while (k > take / 2 && s[k] != ' ') k--;
			if (s[k] == ' ') take = k;
			if (n == max_lines - 1 && take < len) {
				snprintf(line, sizeof line, "%.*s..", (int)(take > 2 ? take - 2 : take), s);
				g_text(x, y, px, color, ALIGN_LEFT, line);
				return y + px * 1.15f;
			}
		}
		snprintf(line, sizeof line, "%.*s", (int)take, s);
		g_text(x, y, px, color, ALIGN_LEFT, line);
		y += px * 1.15f;
		s += take;
	}
	return y;
}

void stat_bar(float x, float y, float w, float h, int value, int max) {
	float f = max > 0 ? (float)value / (float)max : 0;
	if (f > 1) f = 1;
	uint32_t col = value < 60 ? 0xE05030FF : value < 90 ? 0xE0A030FF : value < 120 ? 0xC8D030FF : value < 150 ? 0x50C040FF : 0x30B0A0FF;
	g_rect(x, y, w, h, 0x00000040);
	g_rect(x, y, w * f, h, col);
}

int cursor_arg(const UI *ui, UIAction act) {
	if (ui->cursor < 0 || ui->cursor >= ui->count || ui->buttons[ui->cursor].act != act) return -1;
	return ui->buttons[ui->cursor].arg;
}

static void menu(UI *ui, UIAction act, int arg, bool enabled, float y, const char *label) {
	labeled(ui, act, arg, enabled, 20, y, 280, 32, BUTTON, BLACK, 16, label);
}

void draw_sprite(const char *species, bool back, bool shiny, float x, float y, float size, int dim) {
	const Sprite *s = sprite_get(species, back, shiny);
	if (!s) return;
	float scale = size / (float)(s->w > s->h ? s->w : s->h);
	float w = (float)s->w * scale, h = (float)s->h * scale;
	g_image(s->tex, x + (size - w) / 2, y + (size - h), w, h, dim);
}

void hp_of(const char *condition, int *pct, char *status, size_t n) {
	int cur = atoi(condition), max = 0;
	const char *slash = strchr(condition, '/');
	if (slash) max = atoi(slash + 1);
	*pct = max > 0 ? (cur * 100 + max - 1) / max : 0;
	if (*pct > 100) *pct = 100;
	const char *space = strchr(condition, ' ');
	snprintf(status, n, "%s", space ? space + 1 : "");
}

void hp_bar(float x, float y, float w, float h, int pct) {
	g_rect(x - 1, y - 1, w + 2, h + 2, 0x303030FF);
	g_rect(x, y, w, h, 0xB0B0B0FF);
	g_rect(x, y, w * (float)pct / 100.0f, h, pct > 50 ? 0x20C040FF : pct > 20 ? 0xE0B020FF : 0xD03030FF);
}

uint32_t status_color(const char *s) {
	if (!strcmp(s, "brn")) return 0xE06030FF;
	if (!strcmp(s, "par")) return 0xC0A010FF;
	if (!strcmp(s, "psn") || !strcmp(s, "tox")) return 0x9040A0FF;
	if (!strcmp(s, "frz")) return 0x50A0C0FF;
	return 0x707070FF;
}

void upper(char *s) { for (; *s; s++) *s = (char)toupper((unsigned char)*s); }

/* ---------------- top screen ---------------- */


static void title_bar(const PSClient *c) {
	g_grad(0, 0, TOP_W, 20, 0x2B3A7AFF, 0x161C40FF);
	g_rect(0, 19, TOP_W, 1, 0x7A8CE0FF);
	g_text(7, 3, 15, 0x00000080, ALIGN_LEFT, "PMSD");
	g_text(6, 2, 15, WHITE, ALIGN_LEFT, "PMSD");
	g_text(6 + g_text_width(15, "PMSD") + 2, 4, 12, GOLD, ALIGN_LEFT, "3ds");
	g_text(TOP_W - 6, 2, 15, TEXT, ALIGN_RIGHT, !c->connected ? "offline" : c->named ? c->username : "not logged in");
}

/* position of one field slot: half 0 is drawn from my point of view */





static void draw_preview_top(const PSClient *c) {
	const PSBattle *b = &c->battle;
	g_grad(0, 20, TOP_W, 178, 0x8FB4D8FF, 0xB98550FF);
	int me = b->side >= 0 ? b->side : 0, foe = me % 2 ? 0 : 1;
	for (int row = 0; row < 2; row++) {
		int side = row ? me : foe, n = row ? b->nteam : b->npreview[side];
		float y = row ? 112 : 24;
		fit(6, y, 12, 380, BLACK, ALIGN_LEFT, row ? "Your team" : b->players[side][0] ? b->players[side] : "Opponent");
		int cols = n > 6 ? (n + 1) / 2 : 6;
		float size = n > 6 ? 388.0f / (float)cols : 64;
		if (size > 64) size = 64;
		for (int i = 0; i < n; i++) {
			const char *species = row ? b->team[i].species : b->preview[side][i];
			float x = 6 + (float)(i % cols) * (388.0f / (float)cols), sy = y + 12 + (float)(i / cols) * (n > 6 ? 36 : 0);
			float s = n > 6 ? (size > 38 ? 38 : size) : size;
			if (sprite_get(species, false, false)) draw_sprite(species, false, false, x, sy, s, 0);
			else fit(x, sy + s / 2, 10, s, BLACK, ALIGN_LEFT, species);
		}
	}
}

static void draw_formats_top(const UI *ui, const PSClient *c, const char sections[][40], int nsec) {
	g_screen(0);
	backdrop(TOP_W, 20);
	g_text(8, 24, 13, MUTED, ALIGN_LEFT, "Sections  (L / R)");
	int first = ui->section > 11 ? ui->section - 11 : 0;
	for (int i = first; i < nsec && i < first + 13; i++) {
		float y = 42 + (float)(i - first) * 15;
		if (i == ui->section) g_rect(4, y, 150, 14, 0x33405AFF);
		fit(8, y, 12, 144, i == ui->section ? WHITE : BLUE, ALIGN_LEFT, sections[i]);
	}
	/* two columns of the chosen section, like the web picker */
	int row = 0, total = 0;
	for (int i = 0; i < c->nformats && nsec; i++) total += !strcmp(c->formats[i].section, sections[ui->section]);
	for (int i = 0; i < c->nformats && nsec; i++) {
		if (strcmp(c->formats[i].section, sections[ui->section])) continue;
		if (row == 13 && total > 14) {
			char more[32];
			uformat(more, sizeof more, "+ %d more", total - 13);
			g_text(166, 24 + 13.0f * 15, 11, MUTED, ALIGN_LEFT, more);
			break;
		}
		const char *name = c->formats[i].name;
		if (!strcmp(c->formats[i].id, ui->format)) g_rect(162, 24 + (float)row * 15, 234, 14, 0x33405AFF);
		fit(166, 24 + (float)row * 15, 12, 228, TEXT, ALIGN_LEFT, name);
		row++;
	}
}

static bool format_matches(const UI *ui, const PSFormat *f) {
	char id[32];
	ps_toid(ui->filter, id, sizeof id);
	return strstr(f->id, id) != NULL;
}

static int list_sections(const PSClient *c, char sections[][40], int max) {
	int n = 0;
	for (int i = 0; i < c->nformats && n < max; i++)
		if (!n || strcmp(sections[n - 1], c->formats[i].section)) snprintf(sections[n++], 40, "%s", c->formats[i].section);
	return n;
}

static const char *format_name(const PSClient *c, const char *id) {
	const PSFormat *f = ps_format(c, id);
	return f ? f->name : id;
}

static const char *selected_team(const UI *ui) {
	return ui->team >= 0 && ui->team < ui->nteams ? ui->teams[ui->team].packed : NULL;
}

static void draw_formats(UI *ui, PSClient *c) {
	static char sections[48][40];
	int nsec = list_sections(c, sections, 48);
	if (ui->section >= nsec) ui->section = 0;
	draw_formats_top(ui, c, (const char (*)[40])sections, nsec);
	g_screen(1);

	static int match[PS_MAX_FORMATS];
	int n = 0;
	for (int i = 0; i < c->nformats && nsec; i++) {
		const PSFormat *f = &c->formats[i];
		if (ui->filter[0] ? format_matches(ui, f) : !strcmp(f->section, sections[ui->section])) match[n++] = i;
	}
	int pages = n ? (n + FPAGE - 1) / FPAGE : 1;
	ui->page = (ui->page % pages + pages) % pages;

	if (ui->filter[0]) {
		char t[64];
		uformat(t, sizeof t, "Search: %s", ui->filter);
		fit(160, 6, 14, 300, WHITE, ALIGN_CENTER, t);
	} else {
		labeled(ui, ACT_SECTION, -1, true, 4, 2, 36, 24, BLUE, WHITE, 16, "<");
		labeled(ui, ACT_SECTION, 1, true, 280, 2, 36, 24, BLUE, WHITE, 16, ">");
		fit(160, 6, 14, 232, WHITE, ALIGN_CENTER, nsec ? sections[ui->section] : "No formats yet");
	}
	for (int k = 0; k < FPAGE && ui->page * FPAGE + k < n; k++) {
		const PSFormat *f = &c->formats[match[ui->page * FPAGE + k]];
		float y = 31 + (float)k * 25;
		bool chosen = !strcmp(f->id, ui->formats_for_team ? ui->edit.format : ui->format);
		int i = button(ui, ACT_PICK_FORMAT, match[ui->page * FPAGE + k], true, 6, y, 308, 22, chosen ? 0x33405AFF : 0x222833FF);
		fit(12, y + 4, 13, 244, WHITE, ALIGN_LEFT, f->name);
		g_text(308, y + 5, 10, f->need_team ? GOLD : MUTED, ALIGN_RIGHT, f->need_team ? "team" : "random");
		cursor_mark(ui, i);
	}
	char p[24];
	uformat(p, sizeof p, "Page %d/%d", ui->page + 1, pages);
	labeled(ui, ACT_BACK, 0, true, 4, 210, 70, 26, BUTTON, BLACK, 13, "Back");
	labeled(ui, ACT_FILTER, 0, true, 80, 210, 80, 26, BUTTON, BLACK, 13, ui->filter[0] ? "Clear" : "Search");
	labeled(ui, ACT_PAGE, -1, pages > 1, 166, 210, 30, 26, BLUE, WHITE, 13, "<");
	g_text(235, 217, 11, TEXT, ALIGN_CENTER, p);
	labeled(ui, ACT_PAGE, 1, pages > 1, 276, 210, 40, 26, BLUE, WHITE, 13, ">");
}

static void draw_lobby(UI *ui, PSClient *c) {
	const PSFormat *f = ps_format(c, ui->format);
	bool need = f && f->need_team;
	float y = 4;
	if (c->challenger[0]) {
		const PSFormat *cf = ps_format(c, c->challenge_format);
		char t[160];
		uformat(t, sizeof t, "%s: %s", c->challenger, cf ? cf->name : c->challenge_format);
		fit(160, y, 13, 308, GOLD, ALIGN_CENTER, t);
		labeled(ui, ACT_ACCEPT, 0, true, 20, y + 17, 136, 26, 0x9AD08AFF, BLACK, 14, "Accept");
		labeled(ui, ACT_REJECT, 0, true, 164, y + 17, 136, 26, 0xE0A0A0FF, BLACK, 14, "Reject");
		y += 48;
	}
	g_text(20, y, 11, MUTED, ALIGN_LEFT, "Format");
	labeled(ui, ACT_FORMATS, 0, !c->searching, 20, y + 13, 280, 30, BUTTON, BLACK, 15, format_name(c, ui->format));
	y += 48;
	if (need) {
		char t[96];
		uformat(t, sizeof t, "Team: %s", selected_team(ui) ? ui->teams[ui->team].name : "choose...");
		labeled(ui, ACT_TEAMS, 0, !c->searching, 20, y, 280, 30, BUTTON, BLACK, 15, t);
		y += 36;
	}
	bool ready = f && (!need || selected_team(ui));
	if (c->searching) labeled(ui, ACT_CANCEL, 0, true, 20, y, 280, 34, 0xE0A0A0FF, BLACK, 17, "Cancel search");
	else labeled(ui, ACT_SEARCH, 0, ready && f->search, 20, y, 280, 34, 0x4E9A3CFF, WHITE, 18,
		f && !f->search ? "Challenge only" : "Battle!");
	y = 168;
	int unread = ps_unread(c);
	char t[32];
	labeled(ui, ACT_CHALLENGE, 0, ready && f->challenge, 8, y, 73, 30, BUTTON, BLACK, 11, "Challenge");
	labeled(ui, ACT_TEAMBUILDER, 0, !c->searching, 85, y, 73, 30, 0xCFE0F4FF, BLACK, 11, "Teambuilder");
	uformat(t, sizeof t, unread || c->nrequests ? "Friends %d" : "Friends", unread + c->nrequests);
	labeled(ui, ACT_SOCIAL, -1, true, 162, y, 73, 30, unread || c->nrequests ? 0xF0B0D0FF : 0xE4D8F4FF, BLACK, 11, t);
	labeled(ui, ACT_OFFLINE, 0, !c->searching, 239, y, 73, 30, 0xE8D8B0FF, BLACK, 11, "vs CPU");
	labeled(ui, ACT_SOCIAL, 2, true, 8, 204, 98, 30, BUTTON, BLACK, 12, "Watch");
	labeled(ui, ACT_SETTINGS, 0, true, 111, 204, 98, 30, BUTTON, BLACK, 12, "Settings");
	labeled(ui, ACT_QUIT_ASK, 0, true, 214, 204, 98, 30, BUTTON, BLACK, 12, "Quit");
}

/* ---------------- bottom screen: battle ---------------- */

static void footer(UI *ui, const PSClient *c, bool forfeit) {
	labeled(ui, ACT_LOG, 0, true, 4, 216, 76, 22, BUTTON, BLACK, 11, ui->show_log ? "Battlefield" : "Battle log");
	labeled(ui, ACT_CHAT, 0, true, 83, 216, 76, 22, BUTTON, BLACK, 11, "Chat");
	int unread = ps_unread(c);
	char t[24];
	uformat(t, sizeof t, unread ? "Messages %d" : "Messages", unread);
	labeled(ui, ACT_SOCIAL, 1, c->named, 162, 216, 76, 22, unread ? 0xF0B0D0FF : BUTTON, BLACK, 11, t);
	if (forfeit) labeled(ui, ACT_FORFEIT, 0, !c->battle.ended, 241, 216, 75, 22, BUTTON, BLACK, 11, "Forfeit");
	else if (c->battle.spectating || c->battle.ended) labeled(ui, ACT_LEAVE, 0, true, 241, 216, 75, 22, BUTTON, BLACK, 11, "Leave");
}

static void move_label(const PSBattle *b, const PSSlot *s, const PSMove *m, PSGimmick g,
		char *name, size_t nn, char *type, size_t tn, char *info, size_t in) {
	MoveInfo d = {0}, z;
	int gen = b->gen;
	char id[48];
	snprintf(name, nn, "%s", m->name);
	if (dex_move(m->id, gen, &d)) snprintf(type, tn, "%s", d.type);
	else type[0] = 0;
	/* "Hidden Power Ice 70" carries its real type in the name */
	if (!strncmp(m->name, "Hidden Power ", 13)) snprintf(type, tn, "%.*s", (int)strcspn(m->name + 13, " "), m->name + 13);
	if (d.name) {
		char pow[12] = "--", acc[12] = "--";
		if (d.power) snprintf(pow, sizeof pow, "%d", d.power);
		if (d.acc) snprintf(acc, sizeof acc, "%d", d.acc);
		snprintf(info, in, "%s  Pow %s  Acc %s", d.cat == 'P' ? "Phys" : d.cat == 'S' ? "Spec" : "Stat", pow, acc);
	} else info[0] = 0;
	bool max = g == PS_DYNAMAX || (s->has_max && !s->can_dynamax);
	if (g == PS_ZMOVE && m->zname[0]) {
		snprintf(name, nn, "%s", m->zname);
		snprintf(info, in, "Z-Move");
	} else if (max && m->maxid[0]) {
		ps_toid(m->maxid, id, sizeof id);
		if (dex_move(id, gen == 8 ? 8 : 9, &z)) {
			snprintf(name, nn, "%s", z.name);
			if (z.cat != '-') snprintf(type, tn, "%s", z.type);
		} else snprintf(name, nn, "%s", m->maxid);
		snprintf(info, in, "Max Move");
	}
}

static const char *const GIMMICK_NAME[] = {"", "Mega", "Mega X", "Mega Y", "Ultra Burst", "Z-Move", "Dynamax", "Terastallize"};

static void switch_grid(UI *ui, PSClient *c, float y, int rows, float h, UIAction act) {
	const PSBattle *b = &c->battle;
	bool preview = act == ACT_PREVIEW;
	int per = rows * 3, pages = b->nteam ? (b->nteam + per - 1) / per : 1;
	int *page = preview ? &ui->preview_page : &ui->switch_page;
	*page = (*page % pages + pages) % pages;
	for (int k = 0; k < per; k++) {
		int m = *page * per + k;
		if (m >= b->nteam) break;
		const PSMember *t = &b->team[m];
		float x = 4 + (float)(k % 3) * 105, by = y + (float)(k / 3) * (h + 4);
		bool ok = preview || ps_can_switch(c, m);
		int order = 0;
		for (int j = 0; j < b->norder; j++) if (b->order[j] == m) order = j + 1;
		int i = button(ui, act, m, ok, x, by, 102, h, order ? 0xF0D080FF : t->active && !preview ? 0xB8C8E0FF : BUTTON);
		float icon = h > 34 ? 38 : h;
		draw_sprite(t->species, false, t->shiny, x, by + h - icon - 1, icon, ps_fainted(t->condition));
		fit(x + icon, by + (h > 34 ? 4 : 2), 11, 100 - icon, BLACK, ALIGN_LEFT, t->species);
		int pct;
		char status[16];
		hp_of(t->condition, &pct, status, sizeof status);
		hp_bar(x + icon + 2, by + h - 11, 96 - icon, 4, pct);
		if (status[0] && strcmp(status, "fnt")) { upper(status); g_text(x + 99, by + h - 23, 9, BLACK, ALIGN_RIGHT, status); }
		if (order) {
			char num[8];
			uformat(num, sizeof num, "%d", order);
			g_rect(x + 1, by + 1, 14, 14, 0x202020FF);
			g_text(x + 8, by + 1, 12, WHITE, ALIGN_CENTER, num);
		}
		cursor_mark(ui, i);
	}
	if (pages > 1) {
		char t[16];
		uformat(t, sizeof t, "%d/%d >", *page + 1, pages);
		labeled(ui, ACT_PAGE, 1, true, 262, y - 17, 54, 15, BLUE, WHITE, 10, t);
	}
}

static void draw_moves(UI *ui, PSClient *c) {
	PSBattle *b = &c->battle;
	const PSSlot *s = &b->slot[b->cur];
	if (ui->gimmick != PS_NONE && !ps_gimmick_ok(c, ui->gimmick)) ui->gimmick = PS_NONE;
	int shown = s->nmoves > 4 ? 6 : 4;
	float h = shown > 4 ? 26 : 38;
	for (int i = 0; i < s->nmoves && i < shown; i++) {
		char name[56], type[16], info[48], pp[24] = "";
		const PSMove *m = &s->moves[i];
		move_label(b, s, m, ui->gimmick, name, sizeof name, type, sizeof type, info, sizeof info);
		if (m->pp >= 0) uformat(pp, sizeof pp, "%d/%d", m->pp, m->maxpp);
		float x = 4 + (float)(i % 2) * 158, y = 22 + (float)(i / 2) * (h + 3);
		bool ok = ps_move_ok(c, i, ui->gimmick);
		uint32_t col = type_color(type);
		int n = button(ui, ACT_MOVE, i, ok, x, y, 154, h, pale(col, 65));
		if (ok) g_rect(x, y, 5, h, col);
		fit(x + 80, y + 1, 14, 144, BLACK, ALIGN_CENTER, name);
		if (shown == 4) {
			fit(x + 80, y + 15, 10, 144, 0x303030FF, ALIGN_CENTER, info);
		}
		fit(x + 9, y + h - 13, 11, 80, 0x303030FF, ALIGN_LEFT, type);
		g_text(x + 150, y + h - 13, 11, 0x303030FF, ALIGN_RIGHT, pp);
		cursor_mark(ui, n);
	}
	/* one toggle per gimmick on offer */
	PSGimmick offer[PS_GIMMICKS];
	int n = 0;
	for (int g = PS_MEGA; g < PS_GIMMICKS; g++) if (ps_gimmick_ok(c, (PSGimmick)g)) offer[n++] = (PSGimmick)g;
	bool back = ps_can_go_back(c);
	int items = n + back;
	float y = 106, w = items ? 312.0f / (float)items : 0, x = 4;
	if (back) { labeled(ui, ACT_UNDO, 0, true, x, y, w - 4, 20, BUTTON, BLACK, 12, "Undo pick"); x += w; }
	for (int i = 0; i < n; i++, x += w) {
		char t[48];
		bool on = ui->gimmick == offer[i];
		if (offer[i] == PS_TERA) uformat(t, sizeof t, "%s: %s", w > 140 ? "Terastallize" : "Tera", s->tera);
		else uformat(t, sizeof t, "%s", GIMMICK_NAME[offer[i]]);
		labeled(ui, ACT_GIMMICK, offer[i], true, x, y, w - 4, 20,
			on ? GOLD : offer[i] == PS_TERA ? pale(type_color(s->tera), 55) : 0xCFCFE8FF, BLACK, 12, t);
	}
	g_text(6, 128, 11, BLUE, ALIGN_LEFT, s->trapped ? "Switch (trapped)" : "Switch");
	switch_grid(ui, c, 142, 2, 32, ACT_SWITCH);
}

static void draw_targets(UI *ui, PSClient *c) {
	const PSBattle *b = &c->battle;
	int per = ps_per_half(b), me = b->side >= 0 ? b->side % 2 : 0;
	g_text(160, 6, 14, WHITE, ALIGN_CENTER, "Choose a target");
	for (int row = 0; row < 2; row++) {
		float w = 312.0f / (float)per;
		for (int letter = 0; letter < per; letter++) {
			int loc = row ? -(letter + 1) : letter + 1;
			const PSMon *m = &b->field[row ? me : !me][letter];
			bool ok = ps_target_ok(c, ui->target_move, ui->gimmick, loc);
			/* opposing slots are mirrored, matching the top screen */
			float x = 4 + (float)(row ? letter : per - 1 - letter) * w, y = 30 + (float)row * 88;
			int i = button(ui, ACT_TARGET, loc, ok, x, y, w - 4, 82, row ? 0xB8D0F0FF : 0xF0C0B0FF);
			if (m->species[0] && !ps_fainted(m->condition)) {
				draw_sprite(m->species, false, m->shiny, x + (w - 4) / 2 - 29, y + 4, 58, !ok);
				fit(x + (w - 4) / 2, y + 64, 12, w - 10, BLACK, ALIGN_CENTER, m->species);
			} else g_text(x + (w - 4) / 2, y + 32, 12, BLACK, ALIGN_CENTER, "(empty)");
			cursor_mark(ui, i);
		}
	}
	labeled(ui, ACT_BACK, 0, true, 60, 208, 200, 28, BUTTON, BLACK, 14, "Back to moves");
}

static void draw_battle(UI *ui, PSClient *c) {
	PSBattle *b = &c->battle;
	if (b->spectating && !b->ended) {
		char t[160];
		uformat(t, sizeof t, "%s vs. %s", b->players[0], b->players[1]);
		g_text(160, 30, 14, GOLD, ALIGN_CENTER, "Watching");
		fit(160, 54, 14, 300, WHITE, ALIGN_CENTER, t);
		g_text(160, 80, 11, MUTED, ALIGN_CENTER, "Hold Y to look at the Pokemon. L / R: battle log.");
		footer(ui, c, false);
		return;
	}
	if (b->ended) {
		g_text(160, 30, 18, WHITE, ALIGN_CENTER, "Battle over");
		float y = 70;
		if (ps_is_local(c)) { menu(ui, ACT_OFF_AGAIN, 0, true, y, "Battle again"); y += 42; }
		else if (ui->opp_saved_name[0] && !strcmp(ui->opp_saved_room, b->room)) {
			char t[80];
			uformat(t, sizeof t, "Rematch %s offline", ui->opp_saved_name);
			labeled(ui, ACT_OFF_REMATCH, 0, true, 20, y, 280, 32, 0xE8D8B0FF, BLACK, 15, t);
			y += 42;
		}
		menu(ui, ACT_LEAVE, 0, true, y, "Back to lobby");
		footer(ui, c, false);
		return;
	}
	if (!b->pending || b->unsupported) {
		g_text(160, 40, 16, TEXT, ALIGN_CENTER, b->unsupported ? "Battle type not supported" :
			ps_is_local(c) ? "The CPU is thinking..." : "Waiting for opponent...");
		if (!ps_is_local(c)) menu(ui, ACT_TIMER, 0, true, 90, "Start battle timer");
		footer(ui, c, true);
		return;
	}
	if (b->request == PS_REQ_PREVIEW) {
		int need = ps_preview_need(b);
		char t[64];
		uformat(t, sizeof t, need == 1 ? "Choose your lead" : "Choose %d in order (%d/%d)", need, b->norder, need);
		g_text(6, 4, 14, WHITE, ALIGN_LEFT, t);
		if (b->nteam > 6) switch_grid(ui, c, 30, 4, 34, ACT_PREVIEW);
		else switch_grid(ui, c, 34, 2, 46, ACT_PREVIEW);
		labeled(ui, ACT_CONFIRM_PREVIEW, 0, b->norder >= need, 60, 186, 200, 26, 0xF0B860FF, BLACK, 14,
			need == 1 ? "Start battle" : b->norder < need ? "Pick more" : "Start battle");
		footer(ui, c, true);
		return;
	}
	if (ui->view == VIEW_TARGET) { draw_targets(ui, c); return; }

	const PSMember *self = b->cur < b->nteam ? &b->team[b->cur] : NULL;
	char t[96];
	if (b->request == PS_REQ_SWITCH) {
		bool revive = self && self->reviving;
		uformat(t, sizeof t, revive ? "Revive which Pokemon?" : "Send in a replacement%s%.40s",
			ps_per_half(b) > 1 && self ? " for " : "", ps_per_half(b) > 1 && self ? self->species : "");
		fit(6, 4, 14, 300, WHITE, ALIGN_LEFT, t);
		if (b->nteam > 6) switch_grid(ui, c, 30, 4, 34, ACT_SWITCH);
		else switch_grid(ui, c, 40, 2, 46, ACT_SWITCH);
		if (ps_can_go_back(c)) labeled(ui, ACT_UNDO, 0, true, 90, 186, 140, 24, BUTTON, BLACK, 13, "Undo pick");
		footer(ui, c, true);
		return;
	}
	uformat(t, sizeof t, "What will %s do?", self ? self->species : "your Pokemon");
	fit(5, 4, 13, 186, TEXT, ALIGN_LEFT, t);
	if (self) g_text(236, 6, 10, MUTED, ALIGN_RIGHT, self->condition);
	draw_moves(ui, c); /* first, so the cursor starts on a move */
	if (!ps_is_local(c)) labeled(ui, ACT_TIMER, 0, true, 242, 2, 74, 18, BUTTON, BLACK, 11, "Timer");
	footer(ui, c, true);
}

/* ---------------- frame ---------------- */

static void state_key(const UI *ui, const PSClient *c, char *out, size_t n) {
	const PSBattle *b = &c->battle;
	uformat(out, n, "%d%d%d|%s|%d %d %d %d %d %d|%d %d|%.30s|%d|%d %d %d %d %d %d %d %d", c->connected, c->named, c->searching,
		b->room, b->rqid, b->pending, b->ended, b->cur, b->norder, (int)b->request, ui->view, c->nformats, c->challenger,
		c->challstr[0], ui->page, ui->pick_page, ui->pick_count, ui->set_index, ui->set_page, ui->edit.count, ui->nteams,
		ui->section);
	size_t len = strlen(out);
	snprintf(out + len, n - len, "|%d %d %d %d %d %d", ui->social_tab, c->nfriends, c->nconvos, c->nrooms, c->nrequests, c->rooms_seq);
}

bool ui_current(const UI *ui, const PSClient *c) {
	char key[sizeof ui->key];
	state_key(ui, c, key, sizeof key);
	return !strcmp(key, ui->key);
}

/* keep the menu in step with what the server has done */
static void sync_state(UI *ui, PSClient *c) {
	const PSBattle *b = &c->battle;
	static const char *fallback = "gen9randombattle";
	if (!ui->format[0]) snprintf(ui->format, sizeof ui->format, "%s", fallback);
	if (c->nformats && !ps_format(c, ui->format))
		snprintf(ui->format, sizeof ui->format, "%s", ps_format(c, fallback) ? fallback : c->formats[0].id);
	tb_sync(ui, c); /* first: a legality check's popup belongs to the teambuilder, not the log */
	social_sync(ui, c);
	if (c->popups != ui->popups_seen) { ui->popups_seen = c->popups; ui->show_log = true; }
	/* a new battle opens on the battlefield */
	if (strcmp(ui->last_room, c->battle.room)) {
		snprintf(ui->last_room, sizeof ui->last_room, "%s", c->battle.room);
		if (c->battle.room[0]) {
			ui->show_log = false;
			/* a battle that starts while you're in Friends/Messages/Watch takes you to it */
			if ((ui->view >= VIEW_SOCIAL && ui->view != VIEW_BACKGROUNDS && ui->view != VIEW_PACK) || ui->view == VIEW_OFFLINE) ui->view = VIEW_MAIN;
		}
	}
	bool in_battle = ps_battle_live(c);
	offline_sync(ui, c);
	/* the format list needs the server; the teambuilder works offline */
	if ((!c->connected || in_battle) && ui->view == VIEW_FORMATS) ui->view = ui->formats_for_team ? VIEW_TEAM_EDIT : VIEW_MAIN;
	if (in_battle && ui->view == VIEW_TEAMS && !ui->teams_manage) ui->view = VIEW_MAIN;
	if (!in_battle && (ui->view == VIEW_TARGET || ui->view == VIEW_FORFEIT)) ui->view = VIEW_MAIN;
	if (in_battle && ui->view == VIEW_TARGET && !(b->pending && b->request == PS_REQ_MOVE &&
			ps_needs_target(c, ui->target_move, ui->gimmick))) ui->view = VIEW_MAIN;
	if (ui->accepting && !c->challenger[0]) { ui->accepting = false; if (ui->view == VIEW_TEAMS) ui->view = VIEW_MAIN; }

	/* moving on to a new decision resets the cursor */
	char now[160];
	uformat(now, sizeof now, "%d%d%s%d%d%d%d%d", c->connected, c->named, b->room, b->rqid, b->cur, b->ended, ui->view, b->pending);
	if (strcmp(now, ui->last_state)) {
		snprintf(ui->last_state, sizeof ui->last_state, "%s", now);
		ui->cursor = 0;
		if (ui->view != VIEW_TARGET) ui->gimmick = PS_NONE;
		ui->switch_page = 0;
	}
}

void ui_draw(UI *ui, PSClient *c) {
	sync_state(ui, c);
	const PSBattle *b = &c->battle;
	bool in_battle = ps_battle_live(c);
	bool social = ui->view >= VIEW_SOCIAL;
	bool tb = social || ui->view == VIEW_TEAMS || ui->view == VIEW_SETTINGS || ui->view == VIEW_TEAM_EDIT ||
		ui->view == VIEW_SET_EDIT || ui->view == VIEW_PICK || ui->view == VIEW_STATS || ui->view == VIEW_CONFIRM;
	bool picker = (c->connected && !in_battle && ui->view == VIEW_FORMATS) || tb || ui->view == VIEW_OFFLINE;

	g_screen(0);
	backdrop(TOP_W, 0);
	if (in_battle && !ui->show_log && !tb) {
		/* team preview until the first Pokemon come out */
		bool out = false;
		for (int h = 0; h < 2; h++) for (int k = 0; k < PS_SLOTS; k++) out |= b->field[h][k].species[0] != 0;
		if (b->request == PS_REQ_PREVIEW && !out) draw_preview_top(c);
		else field_draw(ui, c);
		g_rect(0, 198, TOP_W, 42, 0x101318FF);
		log_draw(c, 198, 239, 13, 6, TOP_W - 12);
	} else if (!picker) {
		log_draw(c, 24, 238, 13, 8, TOP_W - 16);
		if (c->searching) g_text(TOP_W / 2, 24, 15, GOLD, ALIGN_CENTER, "Searching for an opponent...");
	}

	g_screen(1);
	if (in_battle && !tb) g_grad(0, 0, BOT_W, SCREEN_H, 0x505A6EFF, 0x3E4656FF);
	else backdrop(BOT_W, 0);
	ui->count = 0;
	if (ui->view == VIEW_OFFLINE) offline_draw(ui, c);
	else if (social) social_draw(ui, c);
	else if (tb) tb_draw(ui, c);
	else if (ui->view == VIEW_QUIT || ui->view == VIEW_FORFEIT) {
		bool quit = ui->view == VIEW_QUIT;
		g_text(160, 40, 18, WHITE, ALIGN_CENTER, quit ? "Quit PMSD3ds?" : "Forfeit this battle?");
		menu(ui, ACT_BACK, 0, true, 90, "No");
		menu(ui, quit ? ACT_QUIT : ACT_FORFEIT_YES, 0, true, 134, "Yes");
	} else if (!c->connected && !in_battle) {
		menu(ui, ACT_CONNECT, 0, true, 26, "Connect to Showdown");
		menu(ui, ACT_OFFLINE, 0, true, 68, "Battle the CPU (offline)");
		menu(ui, ACT_TEAMBUILDER, 0, true, 110, "Teambuilder");
		menu(ui, ACT_SETTINGS, 0, true, 152, "Settings");
		menu(ui, ACT_QUIT, 0, true, 194, "Quit");
	} else if (in_battle) draw_battle(ui, c);
	else if (!c->named) {
		menu(ui, ACT_GUEST, 0, c->challstr[0], 30, c->challstr[0] ? "Pick an unregistered name" : "Logging in...");
		menu(ui, ACT_LOGIN, 0, c->challstr[0], 74, "Log in with password");
		menu(ui, ACT_TEAMBUILDER, 0, true, 118, "Teambuilder");
		menu(ui, ACT_SETTINGS, 0, true, 162, "Settings");
		labeled(ui, ACT_OFFLINE, 0, true, 20, 204, 136, 30, 0xE8D8B0FF, BLACK, 14, "vs CPU");
		labeled(ui, ACT_QUIT_ASK, 0, true, 164, 204, 136, 30, BUTTON, BLACK, 14, "Quit");
	} else if (ui->view == VIEW_FORMATS) draw_formats(ui, c);
	else draw_lobby(ui, c);

	if (ui->inspect && in_battle && !social) inspect_draw(ui, c);
	banner_draw(ui);
	g_screen(0);
	title_bar(c);
	if (ui->count && ui->cursor >= ui->count) ui->cursor = ui->count - 1;
	if (ui->cursor < 0) ui->cursor = 0;
	state_key(ui, c, ui->key, sizeof ui->key);
}

/* ---------------- input ---------------- */

void ui_init(UI *ui, const char *team_dir) {
	memset(ui, 0, sizeof *ui);
	ui->team = -1;
	ui->edit_index = -1;
	ui->off_gen = 9;
	ui->off_level = 1;
	ui->off_team[0] = ui->off_team[1] = -1;
	snprintf(ui->engine_dir, sizeof ui->engine_dir, "romfs/sim");
	settings_default(&ui->settings);
	snprintf(ui->team_dir, sizeof ui->team_dir, "%s", team_dir);
	ui_reload_teams(ui);
}

void ui_free(UI *ui) { teams_free(ui->teams, ui->nteams); ui->nteams = 0; }

void ui_reload_teams(UI *ui) {
	teams_free(ui->teams, ui->nteams);
	ui->nteams = teams_load(ui->team_dir, ui->teams, TEAM_MAX);
	ui->team = -1;
	for (int i = 0; i < ui->nteams; i++)
		if (!strcmp(ui->teams[i].name, ui->team_name)) ui->team = i;
}

/* moves the cursor to the nearest button in a direction */
void ui_navigate(UI *ui, int dx, int dy) {
	if (!ui->count) return;
	const UIButton *from = &ui->buttons[ui->cursor];
	float fx = from->x + from->w / 2, fy = from->y + from->h / 2, best = 1e9f;
	int found = -1;
	for (int i = 0; i < ui->count; i++) {
		const UIButton *b = &ui->buttons[i];
		float x = b->x + b->w / 2 - fx, y = b->y + b->h / 2 - fy;
		float along = x * (float)dx + y * (float)dy, side = x * (float)dy + y * (float)dx;
		if (side < 0) side = -side;
		if (i == ui->cursor || along <= 4) continue;
		float score = along + side * 2.5f;
		if (score < best) { best = score; found = i; }
	}
	/* nothing that way: step through the list so every button is reachable */
	if (found < 0) found = (ui->cursor + (dx + dy > 0 ? 1 : ui->count - 1)) % ui->count;
	ui->cursor = found;
}

int ui_button_at(const UI *ui, int x, int y) {
	for (int i = 0; i < ui->count; i++) {
		const UIButton *b = &ui->buttons[i];
		if ((float)x >= b->x && (float)x < b->x + b->w && (float)y >= b->y && (float)y < b->y + b->h) return i;
	}
	return -1;
}

void ui_back(UI *ui, PSClient *c) {
	if (ui->view == VIEW_OFFLINE) { ui->view = VIEW_MAIN; ui->cursor = 0; return; }
	if (ui->view >= VIEW_SOCIAL) { social_back(ui); return; }
	if (ui->challenge_pending && ui->view == VIEW_TEAMS) { ui->challenge_pending = false; ui->view = VIEW_CONVO; return; }
	if (ui->view >= VIEW_SETTINGS || ui->view == VIEW_TEAMS || (ui->view == VIEW_FORMATS && ui->formats_for_team)) {
		tb_back(ui);
		return;
	}
	if (ui->view == VIEW_MAIN) {
		if (ps_can_go_back(c)) ps_go_back(c);
		else if (ui->gimmick) ui->gimmick = PS_NONE;
		else ui->show_log = false;
		return;
	}
	ui->view = VIEW_MAIN;
	ui->accepting = false;
	ui->page = 0;
}

void ui_shoulder(UI *ui, PSClient *c, int d) {
	if (ui->view == VIEW_FORMATS) {
		static char sections[48][40];
		int n = list_sections(c, sections, 48);
		if (n) ui->section = (ui->section + d + n) % n;
		ui->page = 0;
		ui->filter[0] = 0;
		ui->cursor = 2;
	} else if (ui->view == VIEW_TEAMS || ui->view == VIEW_PICK || ui->view == VIEW_SET_EDIT) {
		UIButton b = {ui->view == VIEW_SET_EDIT ? ACT_SET_PAGE : ACT_PAGE, d, true, 0, 0, 0, 0};
		tb_activate(ui, c, b);
	}
	else if (c->battle.room[0]) ui->show_log = !ui->show_log;
}

static void start_battle_request(UI *ui, PSClient *c, bool accept) {
	const char *id = accept ? c->challenge_format : ui->format;
	const PSFormat *f = ps_format(c, id);
	const char *team = f && f->need_team ? selected_team(ui) : NULL;
	if (accept) ps_accept(c, team);
	else ps_search(c, id, team);
	ui->show_log = false;
}

UINeed ui_activate(UI *ui, PSClient *c, int index) {
	if (index < 0 || index >= ui->count || !ui->buttons[index].enabled) return UI_DONE;
	UIButton b = ui->buttons[index];
	ui->cursor = index;
	switch (b.act) {
	case ACT_CONNECT: return UI_NEED_CONNECT;
	case ACT_GUEST: return UI_NEED_GUEST;
	case ACT_LOGIN: return UI_NEED_LOGIN;
	case ACT_CHALLENGE: return UI_NEED_OPPONENT;
	case ACT_QUIT: return UI_QUIT;
	case ACT_QUIT_ASK: ui->view = VIEW_QUIT; break;
	case ACT_SEARCH: start_battle_request(ui, c, false); break;
	case ACT_CANCEL: ps_cancel_search(c); break;
	case ACT_ACCEPT: {
		const PSFormat *f = ps_format(c, c->challenge_format);
		if (f && f->need_team) { ui->view = VIEW_TEAMS; ui->teams_manage = false; ui->accepting = true; ui->page = 0; }
		else start_battle_request(ui, c, true);
		break;
	}
	case ACT_REJECT: ps_reject(c); break;
	case ACT_FORMATS: {
		ui->view = VIEW_FORMATS;
		ui->page = 0;
		ui->filter[0] = 0;
		static char sections[48][40];
		int n = list_sections(c, sections, 48);
		const PSFormat *f = ps_format(c, ui->format);
		for (int i = 0; f && i < n; i++) if (!strcmp(sections[i], f->section)) ui->section = i;
		break;
	}
	case ACT_SECTION: ui_shoulder(ui, c, b.arg); ui->cursor = index; break;
	case ACT_PICK_FORMAT:
		if (b.arg >= c->nformats) break;
		if (ui->formats_for_team) {
			snprintf(ui->edit.format, sizeof ui->edit.format, "%.47s", c->formats[b.arg].id);
			ui->edit_dirty = true;
			ui->formats_for_team = false;
			ui->view = VIEW_TEAM_EDIT;
			break;
		}
		snprintf(ui->format, sizeof ui->format, "%s", c->formats[b.arg].id);
		snprintf(ui->settings.format, sizeof ui->settings.format, "%s", ui->format);
		ui->settings_changed = true;
		ui->view = VIEW_MAIN;
		/* the team you last used for this format, or else the first one made for it */
		if (c->formats[b.arg].need_team) {
			const char *last = settings_team_for(&ui->settings, ui->format);
			int pick = -1;
			for (int i = 0; i < ui->nteams && last && pick < 0; i++) if (!strcmp(ui->teams[i].name, last)) pick = i;
			for (int i = 0; i < ui->nteams && pick < 0; i++) if (!strcmp(ui->teams[i].format, ui->format)) pick = i;
			if (pick >= 0) {
				ui->team = pick;
				snprintf(ui->team_name, sizeof ui->team_name, "%s", ui->teams[pick].name);
			}
		}
		break;
	case ACT_FILTER:
		if (ui->filter[0]) { ui->filter[0] = 0; ui->page = 0; break; }
		ui->ask.kind = ASK_FORMAT_FILTER;
		snprintf(ui->ask.hint, sizeof ui->ask.hint, "Search formats");
		ui->ask.max = 31;
		ui->ask.numeric = false;
		ui->ask.initial[0] = 0;
		return UI_NEED_TEXT;
	case ACT_PAGE:
		if (ui->view >= VIEW_SOCIAL) return social_activate(ui, c, b);
		if (ui->view >= VIEW_SETTINGS) return tb_activate(ui, c, b);
		if (ui->view == VIEW_MAIN) { ui->switch_page += b.arg; ui->preview_page += b.arg; }
		else ui->page += b.arg;
		break;
	case ACT_TEAMS: ui->view = VIEW_TEAMS; ui->teams_manage = false; ui->page = 0; break;
	case ACT_PICK_TEAM:
		if (ui->offline_pick) { offline_team_picked(ui, b.arg); break; }
		if (ui->teams_manage) { tb_open_team(ui, b.arg); break; }
		ui->team = b.arg;
		snprintf(ui->team_name, sizeof ui->team_name, "%s", ui->teams[b.arg].name);
		snprintf(ui->settings.team, sizeof ui->settings.team, "%s", ui->team_name);
		settings_set_team_for(&ui->settings, ui->accepting ? c->challenge_format : ui->format, ui->team_name);
		ui->settings_changed = true;
		if (ui->accepting) start_battle_request(ui, c, true);
		ui->accepting = false;
		ui->view = VIEW_MAIN;
		if (ui->challenge_pending) { /* a challenge from a conversation was waiting for a team */
			ui->challenge_pending = false;
			ps_challenge(c, ui->convo_user, ui->format, ui->teams[b.arg].packed);
			ui->view = VIEW_CONVO;
		}
		break;
	case ACT_IMPORT: return UI_NEED_IMPORT;
	case ACT_RELOAD: ui_reload_teams(ui); break;
	case ACT_MOVE:
		if (ps_needs_target(c, b.arg, ui->gimmick)) { ui->target_move = b.arg; ui->view = VIEW_TARGET; }
		else if (ps_choose_move(c, b.arg, ui->gimmick, 0)) ui->gimmick = PS_NONE;
		break;
	case ACT_TARGET:
		if (ps_choose_move(c, ui->target_move, ui->gimmick, b.arg)) { ui->view = VIEW_MAIN; ui->gimmick = PS_NONE; }
		break;
	case ACT_GIMMICK: ui->gimmick = ui->gimmick == (PSGimmick)b.arg ? PS_NONE : (PSGimmick)b.arg; break;
	case ACT_SWITCH: if (ps_choose_switch(c, b.arg)) ui->gimmick = PS_NONE; break;
	case ACT_PREVIEW: ps_preview_toggle(c, b.arg); break;
	case ACT_CONFIRM_PREVIEW: ps_preview_confirm(c); break;
	case ACT_UNDO: ps_go_back(c); break;
	case ACT_BACK: ui_back(ui, c); break;
	case ACT_LOG: ui->show_log = !ui->show_log; break;
	case ACT_CHAT: return UI_NEED_CHAT;
	case ACT_TIMER: ps_send(c, c->battle.room, "/timer on"); break;
	case ACT_FORFEIT: ui->view = VIEW_FORFEIT; break;
	case ACT_FORFEIT_YES: ps_send(c, c->battle.room, "/forfeit"); ui->view = VIEW_MAIN; break;
	case ACT_LEAVE: ps_leave_battle(c); ui->show_log = false; break;
	default:
		if (b.act >= ACT_OFFLINE) return offline_activate(ui, c, b);
		return b.act >= ACT_SOCIAL ? social_activate(ui, c, b) : tb_activate(ui, c, b);
	}
	return UI_DONE;
}

void ui_text_done(UI *ui, PSClient *c, const char *text) {
	if (ui->ask.kind == ASK_FORMAT_FILTER) {
		snprintf(ui->filter, sizeof ui->filter, "%.31s", text);
		ui->page = 0;
	} else if (ui->ask.kind >= ASK_PM) social_text_done(ui, c, text);
	else tb_text_done(ui, c, text);
	ui->ask.kind = ASK_NONE;
}
