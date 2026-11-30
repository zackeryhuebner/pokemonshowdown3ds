/* Teams: parsing Showdown's text formats, editing, saving, and the server's packed form. */
#ifndef TEAM_H
#define TEAM_H
#include <stdbool.h>
#include <stddef.h>

#define TEAM_MAX 64       /* teams loaded at once */
#define TEAM_SIZE 24      /* Pokemon in one team */
#define TEAM_SHOWN 6

typedef struct {
	char name[24], species[48], item[48], ability[48], nature[16];
	char moves[4][40];
	char gender;                  /* 'M', 'F' or 0 */
	int ev[6], iv[6];
	int level;                    /* 0 means the default (100) */
	int happiness, dmax;          /* -1 means default */
	bool shiny, gmax;
	char ball[32], hptype[16], tera[16];
} TBSet;

typedef struct {
	char name[48], format[48];
	char file[200];               /* where it is saved */
	int order;                    /* position within that file */
	TBSet sets[TEAM_SIZE];
	int count;
	char *packed;                 /* filled by team_update_packed */
} Team;

void set_init(TBSet *s);
/* Parses one team in export or packed form into t->sets. Returns the Pokemon count. */
int team_parse(Team *t, const char *text);
/* Showdown's export text for the team. Returns false if it didn't fit. */
bool team_export(const Team *t, char *out, size_t n);
/* Packed form the server wants; NULL if the team is empty. */
const char *team_update_packed(Team *t);
/* Appends the teams found in a file's text. Returns the new total. */
int teams_parse(const char *text, const char *path, Team *teams, int count, int max);
int teams_load(const char *dir, Team *teams, int max);
void teams_free(Team *teams, int count);

/* Writes every team that belongs to `file`, in order; removes the file if none do. */
bool teams_save_file(const Team *teams, int count, const char *file);
/* A file name for a new team that isn't taken yet. */
void team_new_path(const char *dir, const char *name, const Team *teams, int count, char *out, size_t n);
/* Saves one team after edits or a rename. */
bool team_save(Team *teams, int count, int index, const char *dir);
/* Removes team `index` from the array and from its file. Returns the new count. */
int team_delete(Team *teams, int count, int index);
#endif
