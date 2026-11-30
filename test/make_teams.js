// Usage: node make_teams.js <built server dir> <format> <count>  -> exported teams in backup form
// Builds legal teams by validating random-battle sets one Pokemon at a time.
const {Dex, Teams, TeamValidator} = require(require('path').resolve(process.argv[2], 'dist/sim'));
const format = Dex.formats.get(process.argv[3]);
const count = +process.argv[4] || 3;
const validator = new TeamValidator(format);
const sources = ['gen9randombattle', 'gen9randomdoublesbattle', 'gen8randombattle', 'gen7randombattle'];
let out = '';
for (let t = 0; t < count; t++) {
	const team = [], seen = new Set(), items = new Set();
	for (let tries = 0; team.length < 6 && tries < 4000; tries++) {
		const src = format.mod === 'gen7' ? 'gen7randombattle' : format.mod === 'gen8' ? 'gen8randombattle' : sources[tries % sources.length];
		const set = Teams.generate(src)[tries % 6];
		set.level = format.id.includes('vgc') ? 50 : 100;
		set.evs = {hp: 84, atk: 84, def: 84, spa: 84, spd: 84, spe: 84};
		const base = Dex.species.get(set.species).baseSpecies;
		if (seen.has(base) || (set.item && items.has(set.item))) continue;
		if (validator.validateTeam([set])?.some(e => !/at least|minimum|must bring|fewer/i.test(e))) continue;
		if (validator.validateTeam([...team, set])?.some(e => !/at least|minimum|must bring|fewer/i.test(e))) continue;
		team.push(set);
		seen.add(base);
		if (set.item) items.add(set.item);
	}
	const problems = validator.validateTeam(team);
	if (problems?.length) { console.error(format.id, 'team', t, problems.slice(0, 3)); continue; }
	out += `=== [${format.id}] Test ${format.name} ${t + 1} ===\n\n${Teams.export(team)}\n`;
}
process.stdout.write(out);
