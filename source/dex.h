/* Lookups into the generated Pokemon Showdown data. */
#ifndef DEX_H
#define DEX_H
#include <stdbool.h>

typedef struct { const char *name, *type; char cat; int power, acc; } MoveInfo;
typedef struct { const char *sprite, *types; } SpeciesInfo;
/* gen 1-9; unknown ids return false */
int dex_move(const char *id, int gen, MoveInfo *out);
int dex_species(const char *name, int gen, SpeciesInfo *out);

/* ---- teambuilder data, indexed 0..count-1 ---- */
typedef struct {
	const char *id, *name, *types, *tier, *item;   /* item: one it must hold, or "" */
	const char *cry;                                /* file name of its cry */
	int base[6], abilities[4], num, gen;            /* abilities: index or -1 */
	char nonstd, gender;                             /* gender: 'M', 'F', 'N' or ' ' */
} TBSpeciesInfo;
typedef struct { const char *id, *name, *type, *desc; char cat; int power, acc, pp, gen; char nonstd; } TBMoveInfo;
typedef struct { const char *id, *name, *desc; int gen; char nonstd; } TBItemInfo;
typedef struct { const char *id, *name, *desc; } TBAbilityInfo;

int dex_species_count(void);
/* every sprite name the app can ask for, sorted, each once; returns how many */
int dex_sprite_ids(const char **out, int max);
int dex_move_count(void);
int dex_item_count(void);
int dex_ability_count(void);
void dex_species_at(int i, TBSpeciesInfo *out);
void dex_move_at(int i, TBMoveInfo *out);
void dex_item_at(int i, TBItemInfo *out);
void dex_ability_at(int i, TBAbilityInfo *out);
/* by name or id, -1 if unknown */
int dex_find_species(const char *name);
int dex_find_move(const char *name);
int dex_find_item(const char *name);
int dex_find_ability(const char *name);
/* moves a species can learn; natdex includes ones from older games */
int dex_move_pool(int species, bool natdex, const unsigned short **moves);

extern const char *const DEX_TYPES[19];
typedef struct { const char *name; int plus, minus; } NatureInfo;   /* stat index 1-5, 0 = neutral */
extern const NatureInfo DEX_NATURES[25];
extern const char *const STAT_SHORT[6];
int dex_find_nature(const char *name);
/* damage multiplier x2 for an attacking type against a defender's types ("Water/Ground"): 0, 1, 2, 4, 8 or 16 */
int dex_effectiveness(const char *attack, const char *defender_types, int gen);
#endif
