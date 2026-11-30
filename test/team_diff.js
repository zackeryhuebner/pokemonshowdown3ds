// Usage: node team_diff.js <built server dir> <team_cli binary>
// Checks that teams survive import -> export and import -> pack, compared with Showdown's own code.
const {Teams, Dex} = require(require('path').resolve(process.argv[2], 'dist/sim'));
const cp = require('child_process');
const sets = [];
for (const gen of [1, 2, 3, 4, 5, 6, 7, 8, 9]) {
	for (const kind of ['randombattle', 'hackmonscup', 'randomdoublesbattle']) {
		const format = Dex.formats.get(`gen${gen}${kind}`);
		if (!format.exists) continue;
		for (let i = 0; i < 120; i++) {
			const team = Teams.generate(format.id);
			if (i % 3 === 0) { team[0].name = 'Nick'; team[0].gender = 'F'; team[0].shiny = true; }
			if (i % 4 === 0) { team[1].happiness = 0; team[1].pokeball = 'Poke Ball'; }
			if (i % 5 === 0) { team[2].moves[0] = 'Hidden Power Ice'; delete team[2].ivs; }
			if (i % 7 === 0 && gen === 8) { team[3].gigantamax = true; team[3].dynamaxLevel = 5; }
			sets.push(team);
		}
	}
}
const handmade = Teams.import(`Zy (Zygarde-Complete) (M) @ Zygardite\nAbility: Power Construct\nEVs: 252 Atk / 4 SpD / 252 Spe\nJolly Nature\n- Thousand Arrows\n- Hidden Power [Fire]\n- Dragon Dance\n- Extreme Speed\n\nFarfetch’d @ Leek\nAbility: Defiant\nTera Type: Flying\nIVs: 0 Atk\nLevel: 50\n- Brave Bird\n- U-turn\n\nType: Null @ Eviolite\nAbility: Battle Armor\n- Return\n- Frustration`);
sets.push(handmade);
// names are stored as plain ASCII on the 3DS ("Farfetch'd", "Flabebe"); export can't carry gender N
const ascii = x => x.normalize('NFD').replace(/\u2019/g, "'").replace(/[^\x20-\x7e]/g, '');
const norm = (team, isExport) => ascii(JSON.stringify((Teams.unpack(Teams.pack(team)) || []).map(s => {
	s.moves = s.moves.slice(0, 4);
	if (isExport && s.gender === 'N') delete s.gender;
	if (isExport && s.dynamaxLevel !== undefined) s.dynamaxLevel = 10; // Showdown's importer ignores that line
	return s;
})));
// half of the input in export form, half packed, to test both readers
const input = sets.map((t, i) => `=== [gen9ou] team ${i} ===\n\n${i % 2 ? Teams.pack(t) : Teams.export(t)}\n`).join('\n');
const out = cp.execFileSync(process.argv[3], {input, maxBuffer: 1 << 28}).toString().split('\nEND\n');
let bad = 0;
sets.forEach((team, i) => {
	const want = norm(team), wantExport = norm(team, true);
	const [first, ...rest] = (out[i] || '').split('\n');
	const packed = first.replace(/^PACKED /, ''), exported = rest.join('\n');
	for (const [what, got, w] of [['packed', norm(Teams.unpack(packed) || [], i % 2 === 0), i % 2 ? want : wantExport], ['export', norm(Teams.import(exported) || [], true), wantExport]]) {
		if (got === w) continue;
		const want = w;
		if (bad++ < 4) { let k = 0; while (want[k] === got[k]) k++; console.log('DIFF', what, i, '\n want', want.slice(k - 120, k + 120), '\n got ', got.slice(k - 120, k + 120)); }
	}
});
console.log(`${sets.length * 2 - bad}/${sets.length * 2} round trips identical`);
process.exit(bad ? 1 : 0);
