// Usage: node gen-dex.js <built Pokemon-Showdown dir> > source/dexdata.h
const {Dex, toID} = require(require('path').resolve(process.argv[2], 'dist/sim'));
const q = s => JSON.stringify(String(s).normalize('NFD').replace(/[^\x20-\x7e]/g, ''));
const byId = (a, b) => a < b ? -1 : a > b ? 1 : 0;
const move = m => [q(m.name), q(m.type), `'${m.category[1] === 't' ? '-' : m.category[0]}'`, m.basePower, m.accuracy === true ? 0 : m.accuracy];
/* keyed by the data's own key: the Hidden Power variants all share the id "hiddenpower" */
const moveKeys = dex => Object.keys(dex.data.Moves).filter(k => dex.moves.get(k).exists);
const moveMap = dex => new Map(moveKeys(dex).map(k => [k, move(dex.moves.get(k)).join(',')]));
const speciesMap = dex => {
	const out = new Map();
	for (const s of dex.species.all().filter(s => s.exists)) {
		for (const name of [s.name, ...(s.cosmeticFormes || [])]) {
			const f = dex.species.get(name);
			out.set(toID(name), [q(f.spriteid), q(f.types.join('/'))].join(','));
		}
	}
	return out;
};
console.log('/* Generated from Pokemon Showdown data (MIT). Do not edit. */');
console.log('typedef struct { const char *id, *name, *type; char cat; short power, acc; } DexMove;');
console.log('typedef struct { const char *id, *sprite, *types; } DexSpecies;');
const tables = [['MOVES', 'DexMove', moveMap], ['SPECIES', 'DexSpecies', speciesMap]];
for (const [label, type, make] of tables) {
	const base = make(Dex);
	console.log(`static const ${type} DEX_${label}[] = {`);
	for (const id of [...base.keys()].sort(byId)) console.log(`{${q(id)},${base.get(id)}},`);
	console.log('};');
	/* entries that differ in an older generation */
	for (let gen = 1; gen <= 8; gen++) {
		const old = make(Dex.mod(`gen${gen}`));
		console.log(`static const ${type} DEX_${label}_${gen}[] = {`);
		let n = 0;
		for (const id of [...old.keys()].sort(byId)) {
			if (old.get(id) !== base.get(id)) { console.log(`{${q(id)},${old.get(id)}},`); n++; }
		}
		if (!n) console.log('{"","","",0},'.replace('0', label === 'MOVES' ? "'-',0,0" : ''));
		console.log('};');
	}
	console.log(`static const ${type} *const DEX_${label}_GEN[] = {${[1, 2, 3, 4, 5, 6, 7, 8].map(g => `DEX_${label}_${g}`)}};`);
	console.log(`static const int DEX_${label}_GEN_N[] = {${[1, 2, 3, 4, 5, 6, 7, 8].map(g => `sizeof DEX_${label}_${g} / sizeof *DEX_${label}_${g}`)}};`);
}

/* ---- teambuilder tables ---- */
const TEXT = Dex.loadTextData(); /* descriptions live in separate text data */
const describe = (table, key, fallback) => (TEXT[table][key] || TEXT[table][fallback] || {}).shortDesc || (TEXT[table][key] || TEXT[table][fallback] || {}).desc || '';
const clean = s => String(s || '').normalize('NFD').replace(/[‘’]/g, "'").replace(/[“”]/g, '"').replace(/—|–/g, '-').replace(/[^\x20-\x7e]/g, '');
const Q = s => JSON.stringify(clean(s));
const nonstd = x => x.isNonstandard ? `'${x.isNonstandard[0]}'` : 0; // P(ast) U(nobtainable) C(AP) L(GMax/LGPE) F(uture)...
const moveIds = moveKeys(Dex).sort(byId);
const moves = moveIds.map(k => Dex.moves.get(k));
const moveIndex = new Map(moveIds.map((k, i) => [k, i]));
console.log('typedef struct { const char *desc; unsigned char pp, gen; char nonstd; } TBMove;');
console.log('static const TBMove TB_MOVES[] = {');
moves.forEach((m, i) => console.log(`{${Q(describe('Moves', moveIds[i], m.id))},${m.pp},${m.gen},${nonstd(m)}},`));
console.log('};');
const abilities = [...Dex.abilities.all()].filter(a => a.exists && a.id !== 'noability').sort((a, b) => byId(a.id, b.id));
abilities.unshift(Dex.abilities.get('noability'));
const abilityIndex = new Map(abilities.map((a, i) => [a.id, i]));
console.log('typedef struct { const char *id, *name, *desc; } TBAbility;');
console.log('static const TBAbility TB_ABILITIES[] = {');
for (const a of abilities) console.log(`{${Q(a.id)},${Q(a.name)},${Q(describe('Abilities', a.id))}},`);
console.log('};');
const items = [...Dex.items.all()].filter(i => i.exists).sort((a, b) => byId(a.id, b.id));
console.log('typedef struct { const char *id, *name, *desc; unsigned char gen; char nonstd; } TBItem;');
console.log('static const TBItem TB_ITEMS[] = {');
for (const i of items) console.log(`{${Q(i.id)},${Q(i.name)},${Q(describe('Items', i.id))},${i.gen},${nonstd(i)}},`);
console.log('};');
/* move pools, deduplicated */
const pools = [], poolKey = new Map();
const poolOf = ids => {
	const list = [...ids].map(id => moveIndex.get(id)).filter(i => i !== undefined).sort((a, b) => a - b);
	const key = list.join(',');
	if (!poolKey.has(key)) { poolKey.set(key, pools.length); pools.push(list); }
	return poolKey.get(key);
};
poolOf(new Set()); /* pool 0 is empty */
const species = [...Dex.species.all()].filter(s => s.exists).sort((a, b) => byId(a.id, b.id));
console.log('typedef struct { const char *id, *name, *types, *tier; short base[6], abilities[4]; unsigned short pool_sv, pool_all; short num; unsigned char gen; char nonstd, gender; const char *item, *cry; } TBSpecies;');
console.log('static const TBSpecies TB_SPECIES[] = {');
for (const s of species) {
	let sv = 0, all = 0;
	try { sv = poolOf(Dex.species.getMovePool(s.id, false)); all = poolOf(Dex.species.getMovePool(s.id, true)); } catch (e) {}
	const ab = ['0', '1', 'H', 'S'].map(k => s.abilities[k] ? abilityIndex.get(toID(s.abilities[k])) ?? -1 : -1);
	const b = s.baseStats;
	const tier = s.isNonstandard ? (s.natDexTier && s.natDexTier !== 'Illegal' ? `ND ${s.natDexTier}` : s.isNonstandard) : s.tier;
	const req = s.requiredItem || (s.requiredItems ? s.requiredItems[0] : '');
	/* the same rule the web client uses for audio/cries/<name>.mp3 */
	const baseId = toID(s.baseSpecies), formeid = s.forme ? '-' + toID(s.forme) : '';
	const specialForme = ['-bloodmoon', '-crowned', '-eternal', '-eternamax', '-four', '-hangry', '-hero', '-lowkey', '-noice', '-primal', '-rapidstrike', '-roaming', '-school', '-sky', '-starter', '-super', '-therian', '-unbound'];
	const specialBase = ['calyrex', 'kyurem', 'cramorant', 'indeedee', 'lycanroc', 'necrozma', 'oinkologne', 'oricorio', 'slowpoke', 'tatsugiri', 'zygarde'];
	let cry = baseId;
	if (s.isMega || formeid && (specialForme.includes(formeid) || specialBase.includes(baseId)))
		cry += s.isMega && (baseId === 'meowstic' || baseId === 'tatsugiri') ? '-mega' : formeid;
	console.log(`{${Q(s.id)},${Q(s.name)},${Q(s.types.join('/'))},${Q(tier)},{${b.hp},${b.atk},${b.def},${b.spa},${b.spd},${b.spe}},{${ab}},${sv},${all},${s.num},${s.gen},${nonstd(s)},'${s.gender || ' '}',${Q(req)},${Q(cry)}},`);
}
console.log('};');
let total = 0;
console.log('static const unsigned short TB_POOL_DATA[] = {');
const offsets = [];
for (const p of pools) { offsets.push(total); total += p.length; if (p.length) console.log(p.join(',') + ','); }
console.log('0};');
console.log(`static const unsigned int TB_POOL_START[] = {${offsets.join(',')},${total}};`);
console.error(`moves ${moves.length} abilities ${abilities.length} items ${items.length} species ${species.length} pools ${pools.length} entries ${total}`);

/* type charts: [era][attacking][defending] = 0 immune, 1 resisted, 2 neutral, 4 super; eras gen1, gen2-5, gen6+ */
const TYPES = ['Normal', 'Fire', 'Water', 'Electric', 'Grass', 'Ice', 'Fighting', 'Poison', 'Ground', 'Flying', 'Psychic', 'Bug', 'Rock', 'Ghost', 'Dragon', 'Dark', 'Steel', 'Fairy'];
console.log('static const unsigned char TB_TYPECHART[3][18][18] = {');
for (const mod of ['gen1', 'gen5', 'gen9']) {
	const d = Dex.mod(mod);
	console.log('{');
	for (const atk of TYPES) {
		const row = TYPES.map(def => {
			const t = d.types.get(def);
			if (!t.exists) return 2;
			const v = t.damageTaken[atk];
			return v === 3 ? 0 : v === 2 ? 1 : v === 1 ? 4 : 2;
		});
		console.log(`{${row}},`);
	}
	console.log('},');
}
console.log('};');
