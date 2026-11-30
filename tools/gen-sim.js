// Packs Pokemon Showdown's battle engine for the offline mode: the simulator, the data for
// generations 1-9 and the random-battle sets, each module minified into its own file.
// Usage: node tools/gen-sim.js <built Pokemon-Showdown dir> <out dir, e.g. romfs/sim>
const fs = require('fs');
const path = require('path');
const root = path.resolve(process.argv[2]);
const out = path.resolve(process.argv[3]);
const {transformSync} = require(path.join(root, 'node_modules/esbuild'));

const files = [];
const add = rel => { if (fs.existsSync(path.join(root, rel))) files.push(rel); };
for (const f of ['battle', 'battle-actions', 'battle-queue', 'dex', 'dex-abilities', 'dex-conditions', 'dex-data',
	'dex-formats', 'dex-items', 'dex-moves', 'dex-species', 'dex-text', 'field', 'pokemon', 'prng', 'side', 'state', 'teams']) {
	add(`dist/sim/${f}.js`);
}
add('dist/lib/utils.js');
add('dist/config/formats.js');
add('node_modules/ts-chacha20/build/src/chacha20.js');
for (const f of ['abilities', 'aliases', 'conditions', 'formats-data', 'items', 'moves', 'natures', 'pokedex', 'rulesets',
	'scripts', 'tags', 'typechart']) add(`dist/data/${f}.js`);
const GENS = [1, 2, 3, 4, 5, 6, 7, 8];
for (const g of GENS) {
	for (const f of fs.readdirSync(path.join(root, `dist/data/mods/gen${g}`))) {
		if (f.endsWith('.js') && f !== 'learnsets.js') add(`dist/data/mods/gen${g}/${f}`);
	}
}
/* random battles, singles only: the factory, 1v1, doubles and draft sets are left out */
for (const g of [1, 2, 3, 4, 5, 6, 7, 8, 9]) {
	add(`dist/data/random-battles/gen${g}/teams.js`);
	add(`dist/data/random-battles/gen${g}/sets.json`);
	add(`dist/data/random-battles/gen${g}/data.json`);
}

let total = 0;
fs.rmSync(out, {recursive: true, force: true});
for (const rel of files) {
	let text = fs.readFileSync(path.join(root, rel), 'utf8');
	if (rel.endsWith('.json')) text = JSON.stringify(JSON.parse(text));
	else text = transformSync(text, {minify: true, target: 'es2020', loader: 'js'}).code;
	const dest = path.join(out, rel.replace(/^dist\//, ''));
	fs.mkdirSync(path.dirname(dest), {recursive: true});
	fs.writeFileSync(dest, text);
	total += text.length;
}
/* which generation folders exist, for the engine's directory listing */
fs.writeFileSync(path.join(out, 'mods.json'), JSON.stringify(GENS.map(g => `gen${g}`)));
fs.copyFileSync(path.join(__dirname, 'offline.js'), path.join(out, 'offline.js'));
console.error(`${files.length} modules, ${(total / 1048576).toFixed(1)} MB`);
