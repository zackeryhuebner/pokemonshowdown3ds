/* Options and the saved login, kept in a small text file on the SD card. */
#ifndef SETTINGS_H
#define SETTINGS_H
#include <stdbool.h>

typedef struct {
	bool battle_music, lobby_music, cries, sfx, animations, auto_login;
	bool pack_shiny;                 /* the offline download includes shiny sprites */
	int volume, sfx_volume;          /* 0..100 */
	char format[64], team[48];       /* last used */
	char background[64];             /* "" picks one like the website does */
	char format_team[24][2][64];     /* the team last used for each format */
	int nformat_teams;
	char name[24];                   /* unregistered name to reuse */
	char session[600];               /* login server session (not the password) */
} Settings;

void settings_default(Settings *s);
void settings_load(Settings *s, const char *path);
bool settings_save(const Settings *s, const char *path);
const char *settings_team_for(const Settings *s, const char *format);
void settings_set_team_for(Settings *s, const char *format, const char *team);
#endif
