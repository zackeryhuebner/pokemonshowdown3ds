#include "dex.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "dexdata.h"
#include "ps.h"

#define COUNT(a) (int)(sizeof(a) / sizeof *(a))
static int cmp_move(const void *k, const void *e) { return strcmp(k, ((const DexMove *)e)->id); }
static int cmp_species(const void *k, const void *e) { return strcmp(k, ((const DexSpecies *)e)->id); }

int dex_move(const char *id, int gen, MoveInfo *out) {
	const DexMove *m = NULL;
	if (gen >= 1 && gen <= 8)
		m = bsearch(id, DEX_MOVES_GEN[gen - 1], DEX_MOVES_GEN_N[gen - 1], sizeof *m, cmp_move);
	if (!m) m = bsearch(id, DEX_MOVES, COUNT(DEX_MOVES), sizeof *m, cmp_move);
	if (!m) return 0;
	*out = (MoveInfo){m->name, m->type, m->cat, m->power, m->acc};
	return 1;
}

int dex_species(const char *name, int gen, SpeciesInfo *out) {
	char id[64];
	ps_toid(name, id, sizeof id);
	const DexSpecies *s = NULL;
	if (gen >= 1 && gen <= 8)
		s = bsearch(id, DEX_SPECIES_GEN[gen - 1], DEX_SPECIES_GEN_N[gen - 1], sizeof *s, cmp_species);
	if (!s) s = bsearch(id, DEX_SPECIES, COUNT(DEX_SPECIES), sizeof *s, cmp_species);
	if (!s) return 0;
	*out = (SpeciesInfo){s->sprite, s->types};
	return 1;
}

/* ---- teambuilder ---- */

int dex_species_count(void) { return COUNT(TB_SPECIES); }

static int cmp_str(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }
int dex_sprite_ids(const char **out, int max) {
	int n = 0;
	for (int i = 0; i < COUNT(DEX_SPECIES) && n < max; i++)
		if (DEX_SPECIES[i].sprite[0]) out[n++] = DEX_SPECIES[i].sprite;
	qsort(out, (size_t)n, sizeof *out, cmp_str);
	int k = 0;
	for (int i = 0; i < n; i++) if (!k || strcmp(out[k - 1], out[i])) out[k++] = out[i];
	return k;
}
int dex_move_count(void) { return COUNT(DEX_MOVES); }
int dex_item_count(void) { return COUNT(TB_ITEMS); }
int dex_ability_count(void) { return COUNT(TB_ABILITIES); }

void dex_species_at(int i, TBSpeciesInfo *o) {
	const TBSpecies *s = &TB_SPECIES[i];
	*o = (TBSpeciesInfo){s->id, s->name, s->types, s->tier, s->item, s->cry, {0}, {0}, s->num, s->gen, s->nonstd, s->gender};
	for (int k = 0; k < 6; k++) o->base[k] = s->base[k];
	for (int k = 0; k < 4; k++) o->abilities[k] = s->abilities[k];
}
void dex_move_at(int i, TBMoveInfo *o) {
	const DexMove *m = &DEX_MOVES[i];
	const TBMove *t = &TB_MOVES[i];
	*o = (TBMoveInfo){m->id, m->name, m->type, t->desc, m->cat, m->power, m->acc, t->pp, t->gen, t->nonstd};
}
void dex_item_at(int i, TBItemInfo *o) {
	const TBItem *t = &TB_ITEMS[i];
	*o = (TBItemInfo){t->id, t->name, t->desc, t->gen, t->nonstd};
}
void dex_ability_at(int i, TBAbilityInfo *o) {
	const TBAbility *t = &TB_ABILITIES[i];
	*o = (TBAbilityInfo){t->id, t->name, t->desc};
}

/* all tables are sorted by id */
#define FIND(table, field)                                         \
	char id[64];                                                   \
	ps_toid(name, id, sizeof id);                                  \
	int lo = 0, hi = COUNT(table) - 1;                             \
	while (lo <= hi) {                                             \
		int mid = (lo + hi) / 2, c = strcmp(id, table[mid].field); \
		if (!c) return mid;                                        \
		if (c < 0) hi = mid - 1;                                   \
		else lo = mid + 1;                                         \
	}                                                              \
	return -1;

int dex_find_species(const char *name) { FIND(TB_SPECIES, id) }
int dex_find_move(const char *name) { FIND(DEX_MOVES, id) }
int dex_find_item(const char *name) { FIND(TB_ITEMS, id) }
int dex_find_ability(const char *name) {
	char id[64];
	ps_toid(name, id, sizeof id);
	for (int i = 0; i < COUNT(TB_ABILITIES); i++)   /* index 0 ("No Ability") is out of order */
		if (!strcmp(id, TB_ABILITIES[i].id)) return i;
	return -1;
}

int dex_move_pool(int species, bool natdex, const unsigned short **moves) {
	if (species < 0 || species >= COUNT(TB_SPECIES)) { *moves = TB_POOL_DATA; return 0; }
	int p = natdex ? TB_SPECIES[species].pool_all : TB_SPECIES[species].pool_sv;
	*moves = TB_POOL_DATA + TB_POOL_START[p];
	return (int)(TB_POOL_START[p + 1] - TB_POOL_START[p]);
}

const char *const DEX_TYPES[19] = {"Normal", "Fire", "Water", "Electric", "Grass", "Ice", "Fighting", "Poison",
	"Ground", "Flying", "Psychic", "Bug", "Rock", "Ghost", "Dragon", "Dark", "Steel", "Fairy", "Stellar"};
const char *const STAT_SHORT[6] = {"HP", "Atk", "Def", "SpA", "SpD", "Spe"};
const NatureInfo DEX_NATURES[25] = {
	{"Adamant", 1, 3}, {"Bashful", 0, 0}, {"Bold", 2, 1}, {"Brave", 1, 5}, {"Calm", 4, 1},
	{"Careful", 4, 3}, {"Docile", 0, 0}, {"Gentle", 4, 2}, {"Hardy", 0, 0}, {"Hasty", 5, 2},
	{"Impish", 2, 3}, {"Jolly", 5, 3}, {"Lax", 2, 4}, {"Lonely", 1, 2}, {"Mild", 3, 2},
	{"Modest", 3, 1}, {"Naive", 5, 4}, {"Naughty", 1, 4}, {"Quiet", 3, 5}, {"Quirky", 0, 0},
	{"Rash", 3, 4}, {"Relaxed", 2, 5}, {"Sassy", 4, 5}, {"Serious", 0, 0}, {"Timid", 5, 1},
};
int dex_find_nature(const char *name) {
	for (int i = 0; i < 25; i++) if (!strcasecmp(name, DEX_NATURES[i].name)) return i;
	return -1;
}

static int type_index(const char *t, size_t len) {
	for (int i = 0; i < 18; i++)
		if (strlen(DEX_TYPES[i]) == len && !strncasecmp(DEX_TYPES[i], t, len)) return i;
	return -1;
}

int dex_effectiveness(const char *attack, const char *defender, int gen) {
	int a = type_index(attack, strlen(attack));
	if (a < 0) return 4;
	int era = gen <= 1 ? 0 : gen <= 5 ? 1 : 2, m = 4;
	for (const char *p = defender; *p;) {
		size_t len = strcspn(p, "/");
		int d = type_index(p, len);
		if (d >= 0) m = m * TB_TYPECHART[era][a][d] / 2;
		p += len;
		if (*p == '/') p++;
	}
	return m;
}
