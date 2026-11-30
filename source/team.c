#include "team.h"
#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "dex.h"
#include "ps.h"

static const char *const STAT_IDS[6] = {"hp", "atk", "def", "spa", "spd", "spe"};

void set_init(TBSet *s) {
	memset(s, 0, sizeof *s);
	s->happiness = s->dmax = -1;
	for (int i = 0; i < 6; i++) s->iv[i] = 31;
}

static void trim(char *s) {
	char *a = s;
	while (isspace((unsigned char)*a)) a++;
	size_t n = strlen(a);
	while (n && isspace((unsigned char)a[n - 1])) n--;
	memmove(s, a, n);
	s[n] = 0;
}

/* keep a value from breaking the packed or export format */
static void field(char *dst, size_t n, const char *src) {
	size_t j = 0;
	for (; *src && j + 1 < n; src++)
		if (*src != '|' && *src != ']' && (unsigned char)*src >= 32) dst[j++] = *src;
	dst[j] = 0;
	trim(dst);
}

static void pack_name(char *dst, size_t n, const char *src) {
	size_t j = 0;
	for (; *src && j + 1 < n; src++)
		if (isalnum((unsigned char)*src) && !((unsigned char)*src & 0x80)) dst[j++] = *src;
	dst[j] = 0;
}

static bool ends(char *s, const char *suffix) {
	size_t a = strlen(s), b = strlen(suffix);
	if (a < b || strcmp(s + a - b, suffix)) return false;
	s[a - b] = 0;
	return true;
}

static const char *after(const char *s, const char *prefix) {
	size_t n = strlen(prefix);
	return strncmp(s, prefix, n) ? NULL : s + n;
}

/* ---------------- export text in ---------------- */

static void first_line(TBSet *s, char *line) {
	char *item = strstr(line, " @ ");
	if (item) {
		*item = 0;
		field(s->item, sizeof s->item, item + 3);
		char id[48];
		ps_toid(s->item, id, sizeof id);
		if (!strcmp(id, "noitem")) s->item[0] = 0;
	}
	trim(line);
	if (ends(line, " (M)")) s->gender = 'M';
	else if (ends(line, " (F)")) s->gender = 'F';
	char *open = strrchr(line, '(');
	if (open && ends(line, ")")) { /* "Nickname (Species)" */
		*open = 0;
		field(s->species, sizeof s->species, open + 1);
		field(s->name, sizeof s->name, line);
	} else field(s->species, sizeof s->species, line);
	int sp = dex_find_species(s->species);
	if (sp >= 0) {
		TBSpeciesInfo info;
		dex_species_at(sp, &info);
		snprintf(s->species, sizeof s->species, "%s", info.name);
	}
	if (!strcmp(s->name, s->species)) s->name[0] = 0;
}

static void stat_line(const char *text, int *stats) {
	while (text) {
		int value;
		char stat[8] = "";
		if (sscanf(text, " %d %7[A-Za-z]", &value, stat) == 2)
			for (int i = 0; i < 6; i++)
				if (!strcasecmp(stat, STAT_SHORT[i]) || !strcasecmp(stat, STAT_IDS[i])) stats[i] = value;
		text = strchr(text, '/');
		if (text) text++;
	}
}

static void add_move(TBSet *s, const char *name) {
	for (int i = 0; i < 4; i++) {
		if (s->moves[i][0]) continue;
		field(s->moves[i], sizeof s->moves[i], name);
		return;
	}
}

static void set_line(TBSet *s, char *line) {
	const char *v;
	if ((v = after(line, "Ability: ")) || (v = after(line, "Trait: "))) field(s->ability, sizeof s->ability, v);
	else if (!strcmp(line, "Shiny: Yes")) s->shiny = true;
	else if (!strcmp(line, "Gigantamax: Yes")) s->gmax = true;
	else if ((v = after(line, "Level: "))) s->level = atoi(v);
	else if ((v = after(line, "Happiness: "))) s->happiness = atoi(v);
	else if ((v = after(line, "Dynamax Level: "))) s->dmax = atoi(v);
	else if ((v = after(line, "Pokeball: "))) field(s->ball, sizeof s->ball, v);
	else if ((v = after(line, "Hidden Power: "))) field(s->hptype, sizeof s->hptype, v);
	else if ((v = after(line, "Tera Type: "))) field(s->tera, sizeof s->tera, v);
	else if ((v = after(line, "EVs: "))) stat_line(v, s->ev);
	else if ((v = after(line, "IVs: "))) stat_line(v, s->iv);
	else if (line[0] == '-' || line[0] == '~') {
		char move[48];
		field(move, sizeof move, line + 1);
		if ((v = after(move, "Hidden Power ["))) { /* the server picks IVs to match the type */
			char type[16];
			snprintf(type, sizeof type, "%.*s", (int)strcspn(v, "]"), v);
			snprintf(move, sizeof move, "Hidden Power %s", type);
		}
		if (!strcmp(move, "Frustration") && s->happiness < 0) s->happiness = 0;
		add_move(s, move);
	} else {
		char *nature = strstr(line, " Nature");
		if (!nature) nature = strstr(line, " nature");
		if (nature) { *nature = 0; field(s->nature, sizeof s->nature, line); }
	}
}

/* ---------------- packed text in ---------------- */

/* turns a packed id back into a display name */
static void unpack_name(char *dst, size_t n, const char *packed, int (*find)(const char *), int kind) {
	int i = packed[0] ? find(packed) : -1;
	if (i >= 0) {
		if (kind == 0) { TBSpeciesInfo x; dex_species_at(i, &x); snprintf(dst, n, "%s", x.name); }
		if (kind == 1) { TBItemInfo x; dex_item_at(i, &x); snprintf(dst, n, "%s", x.name); }
		if (kind == 2) { TBAbilityInfo x; dex_ability_at(i, &x); snprintf(dst, n, "%s", x.name); }
		if (kind == 3) { TBMoveInfo x; dex_move_at(i, &x); snprintf(dst, n, "%s", x.name); }
	} else snprintf(dst, n, "%s", packed);
}

/* copies up to the next separator; returns the rest, or NULL at the end of the string */
static const char *take(const char *p, char sep, char *out, size_t n) {
	if (!p) { if (n) out[0] = 0; return NULL; }
	const char *e = strchr(p, sep);
	size_t len = e ? (size_t)(e - p) : strlen(p);
	snprintf(out, n, "%.*s", (int)(len < n ? len : n - 1), p);
	return e ? e + 1 : NULL;
}

static void unpack_stats(const char *text, int *stats, int empty) {
	for (int i = 0; i < 6; i++) {
		char v[8];
		text = take(text, ',', v, sizeof v);
		stats[i] = v[0] ? atoi(v) : empty;
	}
}

static int unpack(Team *t, const char *buf) {
	t->count = 0;
	const char *p = buf;
	while (p && *p && t->count < TEAM_SIZE) {
		char one[1024], f[12][384] = {{0}};
		p = take(p, ']', one, sizeof one);
		const char *q = one;
		for (int i = 0; i < 12 && q; i++) q = take(q, i < 11 ? '|' : '\0', f[i], sizeof f[i]);
		TBSet *s = &t->sets[t->count];
		set_init(s);
		field(s->name, sizeof s->name, f[0]);
		unpack_name(s->species, sizeof s->species, f[1][0] ? f[1] : f[0], dex_find_species, 0);
		if (!strcmp(s->name, s->species)) s->name[0] = 0;
		unpack_name(s->item, sizeof s->item, f[2], dex_find_item, 1);
		unpack_name(s->ability, sizeof s->ability, f[3], dex_find_ability, 2);
		const char *m = f[4];
		for (int i = 0; i < 4 && m && *m; i++) {
			char id[48];
			m = take(m, ',', id, sizeof id);
			unpack_name(s->moves[i], sizeof s->moves[i], id, dex_find_move, 3);
		}
		field(s->nature, sizeof s->nature, f[5]);
		if (f[6][0]) unpack_stats(f[6], s->ev, 0);
		if (f[7][0] == 'M' || f[7][0] == 'F' || f[7][0] == 'N') s->gender = f[7][0];
		if (f[8][0]) unpack_stats(f[8], s->iv, 31);
		s->shiny = f[9][0] != 0;
		if (f[10][0]) s->level = atoi(f[10]);
		if (f[11][0]) {
			char v[6][32];
			const char *r = f[11];
			for (int i = 0; i < 6; i++) r = take(r, ',', v[i], sizeof v[i]);
			s->happiness = v[0][0] ? atoi(v[0]) : -1;
			field(s->hptype, sizeof s->hptype, v[1]);
			unpack_name(s->ball, sizeof s->ball, v[2], dex_find_item, 1);
			s->gmax = v[3][0] != 0;
			s->dmax = v[4][0] ? atoi(v[4]) : -1;
			field(s->tera, sizeof s->tera, v[5]);
		}
		if (s->species[0]) t->count++;
	}
	return t->count;
}

int team_parse(Team *t, const char *text) {
	t->count = 0;
	while (isspace((unsigned char)*text)) text++;
	size_t len = strlen(text);
	while (len && isspace((unsigned char)text[len - 1])) len--;
	if (!len) return 0;
	if (!memchr(text, '\n', len) && memchr(text, '|', len)) {
		char *copy = strndup(text, len);
		int n = copy ? unpack(t, copy) : 0;
		free(copy);
		return n;
	}
	TBSet *s = NULL;
	for (const char *p = text, *stop = text + len; p <= stop;) {
		const char *e = memchr(p, '\n', (size_t)(stop - p));
		if (!e) e = stop;
		char line[256];
		snprintf(line, sizeof line, "%.*s", (int)(e - p < 255 ? e - p : 255), p);
		trim(line);
		if (!line[0] || !strcmp(line, "---")) {
			if (s && s->species[0]) t->count++;
			s = NULL;
		} else if (strncmp(line, "===", 3)) {
			if (!s) {
				if (t->count >= TEAM_SIZE) break;
				s = &t->sets[t->count];
				set_init(s);
				first_line(s, line);
			} else set_line(s, line);
		}
		p = e + 1;
	}
	if (s && s->species[0]) t->count++;
	/* a Pokemon with no moves isn't a set; drop it */
	int kept = 0;
	for (int i = 0; i < t->count; i++)
		if (t->sets[i].moves[0][0] || t->sets[i].ability[0] || t->sets[i].item[0]) t->sets[kept++] = t->sets[i];
	t->count = kept;
	return kept;
}

/* ---------------- out ---------------- */

typedef struct { char *p; size_t n, len; bool full; } Out;

static void put(Out *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(Out *o, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	int w = vsnprintf(o->p + o->len, o->n - o->len, fmt, ap);
	va_end(ap);
	if (w < 0 || (size_t)w >= o->n - o->len) { o->full = true; o->len = o->n - 1; return; }
	o->len += (size_t)w;
}

static void stats_out(Out *o, const char *label, const int *v, int skip) {
	bool any = false;
	for (int i = 0; i < 6; i++) {
		if (v[i] == skip) continue;
		put(o, "%s%d %s", any ? " / " : label, v[i], STAT_SHORT[i]);
		any = true;
	}
	if (any) put(o, "  \n");
}

static void export_set(Out *o, const TBSet *s) {
	if (s->name[0] && strcmp(s->name, s->species)) put(o, "%s (%s)", s->name, s->species);
	else put(o, "%s", s->species);
	if (s->gender == 'M') put(o, " (M)");
	if (s->gender == 'F') put(o, " (F)");
	if (s->item[0]) put(o, " @ %s", s->item);
	put(o, "  \n");
	if (s->ability[0]) put(o, "Ability: %s  \n", s->ability);
	if (s->level && s->level != 100) put(o, "Level: %d  \n", s->level);
	if (s->shiny) put(o, "Shiny: Yes  \n");
	if (s->happiness >= 0 && s->happiness != 255) put(o, "Happiness: %d  \n", s->happiness);
	if (s->ball[0]) put(o, "Pokeball: %s  \n", s->ball);
	if (s->hptype[0]) put(o, "Hidden Power: %s  \n", s->hptype);
	if (s->dmax >= 0 && s->dmax != 10) put(o, "Dynamax Level: %d  \n", s->dmax);
	if (s->gmax) put(o, "Gigantamax: Yes  \n");
	if (s->tera[0]) put(o, "Tera Type: %s  \n", s->tera);
	stats_out(o, "EVs: ", s->ev, 0);
	if (s->nature[0]) put(o, "%s Nature  \n", s->nature);
	stats_out(o, "IVs: ", s->iv, 31);
	for (int i = 0; i < 4; i++) {
		if (!s->moves[i][0]) continue;
		const char *hp = after(s->moves[i], "Hidden Power ");
		if (hp && hp[0] != '[') put(o, "- Hidden Power [%s]  \n", hp);
		else put(o, "- %s  \n", s->moves[i]);
	}
}

bool team_export(const Team *t, char *out, size_t n) {
	Out o = {out, n, 0, false};
	out[0] = 0;
	for (int i = 0; i < t->count; i++) {
		if (i) put(&o, "\n");
		export_set(&o, &t->sets[i]);
	}
	return !o.full;
}

static void pack_stats(Out *o, const int *v, int skip) {
	bool any = false;
	for (int i = 0; i < 6; i++) any |= v[i] != skip;
	for (int i = 0; any && i < 6; i++) {
		if (i) put(o, ",");
		if (v[i] != skip) put(o, "%d", v[i]);
	}
}

static void pack_set(Out *o, const TBSet *s) {
	char a[64], b[64];
	const char *shown = s->name[0] ? s->name : s->species;
	pack_name(a, sizeof a, shown);
	pack_name(b, sizeof b, s->species);
	char name[64];
	field(name, sizeof name, shown);
	put(o, "%s|%s|", name, strcmp(a, b) ? b : "");
	pack_name(a, sizeof a, s->item);
	put(o, "%s|", a);
	pack_name(a, sizeof a, s->ability);
	put(o, "%s|", a);
	bool first = true;
	for (int i = 0; i < 4; i++) {
		if (!s->moves[i][0]) continue;
		pack_name(a, sizeof a, s->moves[i]);
		put(o, "%s%s", first ? "" : ",", a);
		first = false;
	}
	put(o, "|%s|", s->nature);
	pack_stats(o, s->ev, 0);
	put(o, "|");
	if (s->gender) put(o, "%c", s->gender);
	put(o, "|");
	pack_stats(o, s->iv, 31);
	put(o, s->shiny ? "|S|" : "||");
	if (s->level > 0 && s->level != 100) put(o, "%d", s->level);
	put(o, "|");
	if (s->happiness >= 0 && s->happiness != 255) put(o, "%d", s->happiness);
	if (s->ball[0] || s->hptype[0] || s->gmax || (s->dmax >= 0 && s->dmax != 10) || s->tera[0]) {
		pack_name(a, sizeof a, s->ball);
		put(o, ",%s,%s,%s,", s->hptype, a, s->gmax ? "G" : "");
		if (s->dmax >= 0 && s->dmax != 10) put(o, "%d", s->dmax);
		put(o, ",%s", s->tera);
	}
}

const char *team_update_packed(Team *t) {
	free(t->packed);
	t->packed = NULL;
	if (!t->count) return NULL;
	size_t n = (size_t)t->count * 640 + 16;
	char *buf = malloc(n);
	if (!buf) return NULL;
	Out o = {buf, n, 0, false};
	buf[0] = 0;
	for (int i = 0; i < t->count; i++) {
		if (i) put(&o, "]");
		pack_set(&o, &t->sets[i]);
	}
	if (o.full) { free(buf); return NULL; }
	t->packed = buf;
	return buf;
}

/* ---------------- files ---------------- */

static int add_team(const char *text, const char *name, const char *format, const char *path, int order,
		Team *teams, int count, int max) {
	if (count >= max) return count;
	Team *t = &teams[count];
	memset(t, 0, sizeof *t);
	if (!team_parse(t, text) && name[0] == 0) return count;
	snprintf(t->name, sizeof t->name, "%s", name);
	snprintf(t->format, sizeof t->format, "%s", format);
	snprintf(t->file, sizeof t->file, "%s", path);
	t->order = order;
	team_update_packed(t);
	return count + 1;
}

static void base_name(const char *path, char *out, size_t n) {
	const char *slash = strrchr(path, '/');
	snprintf(out, n, "%s", slash ? slash + 1 : path);
	char *dot = strrchr(out, '.');
	if (dot) *dot = 0;
}

int teams_parse(const char *text, const char *path, Team *teams, int count, int max) {
	if (!strncmp(text, "\xEF\xBB\xBF", 3)) text += 3;
	char fallback[48];
	base_name(path, fallback, sizeof fallback);
	const char *head = strstr(text, "===");
	if (!head || (head != text && head[-1] != '\n')) {
		int n = add_team(text, fallback, "", path, 0, teams, count, max);
		/* empty files aren't teams */
		if (n > count && !teams[count].count) { teams_free(&teams[count], 1); return count; }
		return n;
	}
	/* the teambuilder's backup form: "=== [format] Folder/Name ===" before each team */
	int order = 0;
	while (head) {
		const char *eol = head + strcspn(head, "\r\n");
		char title[160], format[48] = "";
		snprintf(title, sizeof title, "%.*s", (int)(eol - head - 3 < 159 ? eol - head - 3 : 159), head + 3);
		trim(title);
		ends(title, "===");
		trim(title);
		char *name = title;
		if (name[0] == '[') {
			char *close = strchr(name, ']');
			if (close) {
				*close = 0;
				ps_toid(name + 1, format, sizeof format);
				name = close + 1;
				trim(name);
			}
		}
		const char *next = strstr(eol, "\n===");
		size_t n = next ? (size_t)(next - eol) : strlen(eol);
		char *body = strndup(eol, n);
		if (!body) break;
		count = add_team(body, *name ? name : fallback, format, path, order++, teams, count, max);
		free(body);
		head = next ? next + 1 : NULL;
	}
	return count;
}

static int by_name(const void *a, const void *b) {
	const Team *x = a, *y = b;
	int c = strcasecmp(x->name, y->name);
	return c ? c : strcmp(x->file, y->file) ? strcmp(x->file, y->file) : x->order - y->order;
}

int teams_load(const char *dir, Team *teams, int max) {
	DIR *d = opendir(dir);
	if (!d) return 0;
	int count = 0;
	struct dirent *e;
	while ((e = readdir(d)) && count < max) {
		size_t len = strlen(e->d_name);
		if (e->d_name[0] == '.' || len < 4 || strcasecmp(e->d_name + len - 4, ".txt")) continue;
		char path[300];
		snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
		FILE *f = fopen(path, "rb");
		if (!f) continue;
		char *text = malloc(262144);
		if (text) {
			size_t n = fread(text, 1, 262143, f);
			text[n] = 0;
			count = teams_parse(text, path, teams, count, max);
			free(text);
		}
		fclose(f);
	}
	closedir(d);
	qsort(teams, (size_t)count, sizeof *teams, by_name);
	return count;
}

void teams_free(Team *teams, int count) {
	for (int i = 0; i < count; i++) { free(teams[i].packed); teams[i].packed = NULL; }
}

static int by_order(const void *a, const void *b) { return (*(const Team *const *)a)->order - (*(const Team *const *)b)->order; }

bool teams_save_file(const Team *teams, int count, const char *file) {
	const Team *mine[TEAM_MAX];
	int n = 0;
	for (int i = 0; i < count && n < TEAM_MAX; i++)
		if (!strcmp(teams[i].file, file)) mine[n++] = &teams[i];
	if (!n) return remove(file) == 0;
	qsort(mine, (size_t)n, sizeof *mine, by_order);
	size_t cap = 24 * 1024 * (size_t)n;
	char *text = malloc(cap), *body = malloc(24 * 1024);
	if (!text || !body) { free(text); free(body); return false; }
	Out o = {text, cap, 0, false};
	text[0] = 0;
	for (int i = 0; i < n; i++) {
		if (!team_export(mine[i], body, 24 * 1024)) o.full = true;
		put(&o, "=== [%s] %s ===\n\n%s\n", mine[i]->format[0] ? mine[i]->format : "gen9", mine[i]->name, body);
	}
	free(body);
	/* write a new file, then replace, so a failed write can't lose the old teams */
	char temp[220];
	snprintf(temp, sizeof temp, "%s.tmp", file);
	FILE *f = o.full ? NULL : fopen(temp, "wb");
	bool ok = f && fwrite(text, 1, o.len, f) == o.len;
	if (f && fclose(f)) ok = false;
	free(text);
	if (ok) {
		remove(file);
		ok = rename(temp, file) == 0;
	}
	if (!ok) remove(temp);
	return ok;
}

void team_new_path(const char *dir, const char *name, const Team *teams, int count, char *out, size_t n) {
	char base[48];
	size_t j = 0;
	for (const char *p = name; *p && j + 1 < sizeof base; p++) {
		char ch = isalnum((unsigned char)*p) || *p == '-' || *p == '_' ? *p : *p == ' ' && j ? '_' : '\0';
		base[j++] = ch;
	}
	base[j] = 0;
	/* drop the gaps left by characters that were removed */
	char clean[48];
	size_t k = 0;
	for (size_t i = 0; i < j; i++) if (base[i]) clean[k++] = base[i];
	clean[k] = 0;
	if (!k) snprintf(clean, sizeof clean, "team");
	/* built separately: `out` may be one of the teams' own file fields */
	char path[sizeof teams->file];
	for (int i = 1; i < 1000; i++) {
		if (i == 1) snprintf(path, sizeof path, "%.150s/%.40s.txt", dir, clean);
		else snprintf(path, sizeof path, "%.150s/%.40s_%d.txt", dir, clean, i);
		bool taken = false;
		for (int t = 0; t < count; t++) taken |= &teams[t].file[0] != out && !strcmp(teams[t].file, path);
		FILE *f = fopen(path, "rb");
		if (f) { taken = true; fclose(f); }
		if (!taken) break;
	}
	snprintf(out, n, "%s", path);
}

bool team_save(Team *teams, int count, int index, const char *dir) {
	Team *t = &teams[index];
	if (!t->file[0]) team_new_path(dir, t->name, teams, count, t->file, sizeof t->file);
	team_update_packed(t);
	return teams_save_file(teams, count, t->file);
}

int team_delete(Team *teams, int count, int index) {
	char file[200];
	snprintf(file, sizeof file, "%s", teams[index].file);
	free(teams[index].packed);
	memmove(&teams[index], &teams[index + 1], (size_t)(count - index - 1) * sizeof *teams);
	count--;
	memset(&teams[count], 0, sizeof *teams);
	if (file[0]) teams_save_file(teams, count, file);
	return count;
}
