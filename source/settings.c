#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void settings_default(Settings *s) {
	memset(s, 0, sizeof *s);
	s->battle_music = s->lobby_music = s->cries = s->sfx = s->animations = s->auto_login = true;
	s->volume = 60;
	s->sfx_volume = 80;
}

static int clamp(int v) { return v < 0 ? 0 : v > 100 ? 100 : v; }

void settings_load(Settings *s, const char *path) {
	settings_default(s);
	FILE *f = fopen(path, "r");
	if (!f) return;
	char line[800];
	while (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		char *eq = strchr(line, '=');
		if (!eq) continue;
		*eq = 0;
		const char *k = line, *v = eq + 1;
		int n = atoi(v);
#define FLAG(name) if (!strcmp(k, #name)) s->name = n != 0;
#define TEXT(name) if (!strcmp(k, #name)) snprintf(s->name, sizeof s->name, "%s", v);
		FLAG(battle_music) FLAG(lobby_music) FLAG(cries) FLAG(sfx) FLAG(animations) FLAG(auto_login) FLAG(pack_shiny)
		TEXT(format) TEXT(team) TEXT(name) TEXT(session) TEXT(background)
		if (!strncmp(k, "teamfor.", 8)) settings_set_team_for(s, k + 8, v);
		if (!strcmp(k, "volume")) s->volume = clamp(n);
		if (!strcmp(k, "sfx_volume")) s->sfx_volume = clamp(n);
	}
	fclose(f);
}

bool settings_save(const Settings *s, const char *path) {
	char temp[300];
	snprintf(temp, sizeof temp, "%s.tmp", path);
	FILE *f = fopen(temp, "w");
	if (!f) return false;
	fprintf(f, "battle_music=%d\nlobby_music=%d\ncries=%d\nsfx=%d\nanimations=%d\nauto_login=%d\n",
		s->battle_music, s->lobby_music, s->cries, s->sfx, s->animations, s->auto_login);
	fprintf(f, "pack_shiny=%d\n", s->pack_shiny);
	fprintf(f, "volume=%d\nsfx_volume=%d\nformat=%s\nteam=%s\nname=%s\nsession=%s\nbackground=%s\n",
		s->volume, s->sfx_volume, s->format, s->team, s->name, s->session, s->background);
	for (int i = 0; i < s->nformat_teams; i++) fprintf(f, "teamfor.%s=%s\n", s->format_team[i][0], s->format_team[i][1]);
	bool ok = !ferror(f);
	if (fclose(f)) ok = false;
	if (ok) { remove(path); ok = rename(temp, path) == 0; }
	if (!ok) remove(temp);
	return ok;
}

const char *settings_team_for(const Settings *s, const char *format) {
	for (int i = 0; i < s->nformat_teams; i++) if (!strcmp(s->format_team[i][0], format)) return s->format_team[i][1];
	return NULL;
}

void settings_set_team_for(Settings *s, const char *format, const char *team) {
	if (!format[0] || strchr(format, '=') || strchr(team, '\n')) return;
	int i = 0;
	while (i < s->nformat_teams && strcmp(s->format_team[i][0], format)) i++;
	if (i == s->nformat_teams) {
		if (i == 24) { memmove(s->format_team[0], s->format_team[1], sizeof s->format_team[0] * 23); i = 23; } /* forget the oldest */
		else s->nformat_teams++;
	}
	snprintf(s->format_team[i][0], 64, "%s", format);
	snprintf(s->format_team[i][1], 64, "%s", team);
}
