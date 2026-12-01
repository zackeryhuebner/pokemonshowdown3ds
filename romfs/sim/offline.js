/* PMSD3ds offline battles: runs Pokemon Showdown's own battle engine and plays the computer side.
   Loaded by source/engine.c, on the engine thread. The C host provides:
     __read(path)    a packed file's text, or null (used for JSON)
     __exists(path)  whether a module is packed
     __load(path)    a module's function(exports, require, module, __filename, __dirname), from its
                     precompiled bytecode or its source; null if it isn't packed
     __emit(text)    a message for the client, in the same form the server sends
   and calls offline_start(json), offline_send(text) and offline_team(format). */
'use strict';
globalThis.global = globalThis;   /* Node's name for it */

/* ---------------- a self-check of the iteration the engine leans on ----------------
   On one console, Uint8Array.from never saw the end of a 12-item array. These checks are capped,
   so a broken iterator shows up here instead of eating all memory; the results go into the error
   report (__probe), and JavaScript stand-ins replace whatever is broken. */
(function () {
	var out = [], fixes = [];
	function t(name, f) {
		try { out.push(name + ':' + f()); }
		catch (e) { out.push(name + '!' + (e == null ? 'null' : e.message || e)); }
	}
	function steps(it) {   /* the first few results, one letter each; D = done */
		var s = '', n = 0, r;
		do {
			r = it.next();
			s += r.done ? 'D' : r.value === undefined ? 'u' : String(r.value).charAt(0);
		} while (!r.done && ++n < 6);
		return s;
	}
	function hidden(obj, key, fn) {
		Object.defineProperty(obj, key, {value: fn, writable: true, configurable: true, enumerable: false});
	}
	var ai = '', si = '';
	t('ai', function () { return ai = steps([7, 8, 9][Symbol.iterator]()); });      /* 789D */
	t('si', function () { return si = steps('abc'[Symbol.iterator]()); });          /* abcD */
	t('mi', function () { return steps([1, 2].map(function (x) { return x; })[Symbol.iterator]()); });   /* 12D */
	t('ln', function () { return [1, 2].map(function (x) { return x; }).length; });                    /* 2 */
	t('fo', function () { var n = 0; for (var x of [1, 2, 3]) if (++n > 9) break; return n; });         /* 3 */
	t('u8', function () { return new Uint8Array(3).length; });                                          /* 3 */
	t('of', function () { return Uint8Array.of(1, 2, 3).length; });                                     /* 3 */
	t('al', function () { return Uint8Array.from({length: 2, 0: 1, 1: 2}).length; });                   /* 2 */
	if (ai !== '789D') {
		var values = function () {
			var a = this, i = 0;
			var it = {next: function () { return i < a.length ? {value: a[i++], done: false} : {value: undefined, done: true}; }};
			it[Symbol.iterator] = function () { return this; };
			return it;
		};
		hidden(Array.prototype, 'values', values);
		hidden(Array.prototype, Symbol.iterator, values);
		fixes.push('array');
	}
	if (si !== 'abcD') {
		hidden(String.prototype, Symbol.iterator, function () {
			var s = String(this), i = 0;
			var it = {next: function () {
				if (i >= s.length) return {value: undefined, done: true};
				var c = String.fromCodePoint(s.codePointAt(i));
				i += c.length;
				return {value: c, done: false};
			}};
			it[Symbol.iterator] = function () { return this; };
			return it;
		});
		fixes.push('string');
	}
	/* typed arrays' from, in plain JavaScript: cheap, and only used for a few constants */
	var TypedArray = Object.getPrototypeOf(Uint8Array);
	hidden(TypedArray, 'from', function (items, mapfn, thisArg) {
		var list = [], i;
		var method = items == null ? undefined : items[Symbol.iterator];
		if (typeof method === 'function') {
			var it = method.call(items), r;
			while (!(r = it.next()).done) list.push(r.value);
		} else {
			var o = Object(items), n = o.length >>> 0;
			for (i = 0; i < n; i++) list.push(o[i]);
		}
		var ta = new this(list.length);
		for (i = 0; i < list.length; i++) ta[i] = mapfn ? mapfn.call(thisArg, list[i], i) : list[i];
		return ta;
	});
	fixes.push('from');
	t('uf', function () { return Uint8Array.from([..."ab"].map(function (c) { return c.charCodeAt(0); })).join('.'); });   /* 97.98 */
	globalThis.__probe = out.join(' ') + ' fix:' + fixes.join(',');
})();

/* ---------------- a small CommonJS loader ---------------- */

var MODS = JSON.parse(__read('mods.json'));
var cache = {};

function normalize(p) {
	var out = [];
	p.split('/').forEach(function (part) {
		if (!part || part === '.') return;
		if (part === '..') out.pop();
		else out.push(part);
	});
	return '/' + out.join('/');
}
var pathShim = {
	sep: '/',
	resolve: function () {
		var p = '';
		for (var i = 0; i < arguments.length; i++) {
			var a = String(arguments[i]);
			p = a[0] === '/' ? a : p + '/' + a;
		}
		return normalize(p);
	},
	join: function () { return normalize(Array.prototype.join.call(arguments, '/')); },
	dirname: function (p) { return normalize(p + '/..'); },
	basename: function (p, ext) { var b = p.split('/').pop(); return ext && b.endsWith(ext) ? b.slice(0, -ext.length) : b; },
	extname: function (p) { var m = /\.[^./]*$/.exec(p); return m ? m[0] : ''; },
};
var BUILTIN = {
	path: pathShim,
	fs: {
		/* the only directory the engine lists is data/mods */
		readdirSync: function (dir) { return /\/data\/mods$/.test(dir) ? MODS.slice() : []; },
		existsSync: function (p) { return __exists(p.replace(/^\//, '')); },
	},
	'node:crypto': {
		getRandomValues: function (a) { for (var i = 0; i < a.length; i++) a[i] = Math.floor(Math.random() * 4294967296) >>> 0; return a; },
	},
	'sql-template-strings': {},
	'node:util': {isDeepStrictEqual: deepEqual},
};

/* enough of Node's util.isDeepStrictEqual for the engine's data objects */
function deepEqual(a, b) {
	if (a === b) return true;
	if (typeof a !== 'object' || typeof b !== 'object' || !a || !b) return a !== a && b !== b;
	if (Object.getPrototypeOf(a) !== Object.getPrototypeOf(b) || Array.isArray(a) !== Array.isArray(b)) return false;
	var ka = Object.keys(a), kb = Object.keys(b);
	if (ka.length !== kb.length) return false;
	for (var i = 0; i < ka.length; i++) {
		if (!Object.prototype.hasOwnProperty.call(b, ka[i]) || !deepEqual(a[ka[i]], b[ka[i]])) return false;
	}
	return true;
}
BUILTIN.crypto = BUILTIN['node:crypto'];
BUILTIN.util = BUILTIN['node:util'];
/* modules the battle engine names but doesn't need */
var STUBS = {
	'/lib': function () { return {Utils: load('/lib/utils.js').Utils}; },
	'/lib/index': function () { return STUBS['/lib'](); },
};
var PACKAGES = {'ts-chacha20': '/node_modules/ts-chacha20/build/src/chacha20.js'};

function notFound(name) {
	var e = new Error("Cannot find module '" + name + "'");
	e.code = 'MODULE_NOT_FOUND';
	return e;
}

function load(file) {
	if (cache[file]) return cache[file].exports;
	var module = {exports: {}};
	if (file.endsWith('.json')) {
		var text = __read(file.slice(1));
		if (text === null) throw notFound(file);
		module.exports = JSON.parse(text);
		cache[file] = module;
	} else {
		var fn;
		try {
			fn = __load(file.slice(1));
		} catch (e) {
			throw e == null ? new Error('Engine threw ' + e + ' compiling ' + file) : e;
		}
		if (!fn) throw notFound(file);
		cache[file] = module;
		var dir = pathShim.dirname(file);
		try {
			fn(module.exports, function (req) { return requireFrom(dir, req); }, module, file, dir);
		} catch (e) {
			/* QuickJS throws null when it can't build the error: name the innermost module it happened in */
			throw e == null ? new Error('Engine threw ' + e + ' running ' + file) : e;
		}
	}
	/* only the formats whose rules are packed (gens 1-9; not Let's Go, BDSP, other mods) */
	if (file === '/config/formats.js') {
		var list = module.exports.Formats;   /* a read-only export: filtered in place */
		for (var i = list.length - 1; i >= 0; i--) {
			var mod = list[i].mod;
			if (mod && mod !== 'gen9' && MODS.indexOf(mod) < 0) list.splice(i, 1);
		}
	}
	return module.exports;
}

function requireFrom(dir, req) {
	if (BUILTIN[req]) return BUILTIN[req];
	if (PACKAGES[req]) return load(PACKAGES[req]);
	var base = req[0] === '/' ? normalize(req) : pathShim.resolve(dir, req);
	if (STUBS[base]) {
		if (!cache[base]) cache[base] = {exports: STUBS[base]()};
		return cache[base].exports;
	}
	var tries = [base, base + '.js', base + '.json', base + '/index.js'];
	for (var i = 0; i < tries.length; i++) {
		if (cache[tries[i]]) return cache[tries[i]].exports;
		if (/\.(js|json)$/.test(tries[i]) && __exists(tries[i].slice(1))) return load(tries[i]);
	}
	/* doubles, factory and 1v1 sets aren't packed (offline is singles); the generators load them anyway */
	if (/\/data\/random-battles\/.*\.json$/.test(base)) return {};
	throw notFound(req);
}

var Sim = {
	Battle: load('/sim/battle.js').Battle,
	Teams: load('/sim/teams.js').Teams,
	Dex: load('/sim/dex.js').Dex,
};

/* ---------------- the battle and the client ---------------- */

var battle = null, room = '', rqid = 0, cpu = {level: 'normal', request: null}, counter = 0;
var p1name = 'You', p2name = 'CPU';

function emit(lines) { __emit('>' + room + '\n' + lines); }

/* the server shows each player the private half of a |split| pair, everyone else the public half */
function forPlayer(lines) {
	var out = [];
	for (var i = 0; i < lines.length; i++) {
		var m = /^\|split\|(p\d)$/.exec(lines[i]);
		if (m) {
			out.push(m[1] === 'p1' ? lines[i + 1] : lines[i + 2]);
			i += 2;
		} else out.push(lines[i]);
	}
	return out;
}

function onSend(type, data) {
	if (type === 'update') {
		emit(forPlayer(Array.isArray(data) ? data : String(data).split('\n')).join('\n'));
	} else if (type === 'sideupdate') {
		var nl = data.indexOf('\n'), side = data.slice(0, nl), body = data.slice(nl + 1);
		if (body.startsWith('|request|')) {
			var req = JSON.parse(body.slice(9));
			if (side === 'p1') {
				req.rqid = ++rqid;
				emit('|request|' + JSON.stringify(req));
			} else cpu.request = req;
		} else if (side === 'p1') emit(body);
	}
}

/* runs the computer's turn whenever it has a decision waiting */
function cpuTurns() {
	for (var guard = 0; guard < 8 && battle && !battle.ended; guard++) {
		var side = battle.p2, req = cpu.request;
		if (!req || req.wait || !side.requestState || side.isChoiceDone()) return;
		cpu.request = null;
		var choice = decide(req);
		if (!battle.choose('p2', choice)) battle.choose('p2', 'default');
		battle.sendUpdates();
	}
}

function packedTeam(team, format) {
	if (team) return team;
	/* a random team for this generation */
	var gen = /^gen(\d)/.exec(format);
	return Sim.Teams.pack(Sim.Teams.generate('gen' + (gen ? gen[1] : 9) + 'randombattle'));
}

/* An opponent's team saved after an online battle has only what they revealed. Fill the rest from
   that generation's random-battle sets: the set whose moves best match what was seen, then its
   ability; Pokemon seen only in team preview get a whole set. */
function completeTeam(packed, format) {
	var gen = /^gen(\d)/.exec(format), g = gen ? +gen[1] : 9;
	var generator;
	try { generator = Sim.Teams.getGenerator('gen' + g + 'randombattle'); } catch (e) { return packed; }
	var data = generator.randomSets || generator.randomData || {};
	var dex = Sim.Dex.mod('gen' + g);
	var team = Sim.Teams.unpack(packed);
	if (!team) return packed;
	team.forEach(function (set) {
		var species = dex.species.get(set.species);
		var entry = data[species.id] || data[toId(species.baseSpecies)];
		var have = (set.moves || []).filter(function (m) { return m; }).map(toId);
		var sets = entry ? (entry.sets || [{movepool: (entry.moves || []).concat(entry.comboMoves || [])}]) : [];
		var best = null, bestScore = -1;
		sets.forEach(function (st) {
			var pool = (st.movepool || []).map(toId), score = 0;
			have.forEach(function (m) { if (pool.indexOf(m) >= 0) score++; });
			if (score > bestScore) { bestScore = score; best = st; }
		});
		var moves = have.slice();
		if (best) {
			var pool = (best.movepool || []).map(toId).filter(function (m) { return moves.indexOf(m) < 0; });
			while (moves.length < 4 && pool.length) moves.push(pool.splice(Math.floor(Math.random() * pool.length), 1)[0]);
		}
		set.moves = moves;
		if (!set.ability) set.ability = best && best.abilities ? best.abilities[0] : (species.abilities && species.abilities[0]) || '';
		if (!set.level && entry && entry.level) set.level = entry.level;
		/* nothing known about its training: even spreads, like random battles */
		var evs = set.evs || {};
		if (g >= 3 && !Object.keys(evs).some(function (k) { return evs[k]; })) set.evs = {hp: 84, atk: 84, def: 84, spa: 84, spd: 84, spe: 84};
	});
	return Sim.Teams.pack(team);
}

/* loads a generation's data ahead of time, while the player picks teams */
function offline_warm(format) {
	var gen = /^gen(\d)/.exec(format);
	Sim.Dex.mod('gen' + (gen ? gen[1] : 9)).includeData();
	Sim.Dex.formats.get(format);
	if (/random/.test(format)) Sim.Teams.getGenerator(format);
}

/* options: {room, format, p1: {name, team}, p2: {name, team, complete}, level, seed}
   (teams packed, or null for random; complete: fill in an opponent's unrevealed moves) */
function offline_start(json) {
	var o = JSON.parse(json);
	p1name = o.p1.name || 'You';
	p2name = o.p2.name || 'CPU';
	cpu = {level: o.level || 'normal', request: null};
	rqid = 0;
	room = o.room || 'battle-' + o.format + '-offline' + (++counter);
	var seed = o.seed || [Math.floor(Math.random() * 65536), Math.floor(Math.random() * 65536), Math.floor(Math.random() * 65536), Math.floor(Math.random() * 65536)];
	emit('|init|battle\n|title|' + p1name + ' vs. ' + p2name);
	battle = new Sim.Battle({formatid: o.format, seed: seed, send: onSend});
	var random = /random/.test(o.format);
	var t2 = o.p2.team && o.p2.complete ? completeTeam(o.p2.team, o.format) : o.p2.team;
	battle.setPlayer('p1', {name: p1name, avatar: 'red', team: random ? undefined : packedTeam(o.p1.team, o.format)});
	battle.setPlayer('p2', {name: p2name, avatar: 'blue', team: random ? undefined : packedTeam(t2, o.format)});
	battle.sendUpdates();   /* the engine buffers its output until asked */
	cpuTurns();
	return room;
}

/* what the client sends with ps_send(room, text) */
function offline_send(text) {
	if (!battle) return;
	var m;
	if ((m = /^\/choose (.*?)(?:\|(\d+))?$/.exec(text))) {
		if (!battle.ended) battle.choose('p1', m[1]);
	} else if (text === '/undo') battle.undoChoice('p1');
	else if (text === '/forfeit') {
		if (!battle.ended) battle.lose('p1');
	} else if (/^\/(timer|savereplay|leave)/.test(text)) {
		/* nothing to do offline */
	} else if (text[0] !== '/' || text.startsWith('//')) {
		emit('|c| ' + p1name + '|' + (text.startsWith('//') ? text.slice(1) : text));
	}
	battle.sendUpdates();
	cpuTurns();
}

function offline_team(format) { return packedTeam(null, format); }

/* ---------------- the computer opponent ---------------- */

function dexFor() { return battle.dex; }

function effectiveness(moveType, target) {
	var dex = dexFor();
	if (!dex.getImmunity(moveType, target.getTypes ? target : {types: target.types})) return 0;
	return Math.pow(2, dex.getEffectiveness(moveType, target));
}

/* a rough expected damage for one of our moves against the foe on the field */
function moveScore(mon, moveSlot, foe) {
	var dex = dexFor(), move = dex.moves.get(moveSlot.id);
	if (!move.exists) return 0;
	if (move.category === 'Status') {
		/* useful once: hazards, setup, recovery when hurt; never when it does nothing */
		var hp = mon.hp / mon.maxhp;
		if (move.heal && hp < 0.5) return 70;
		if (move.sideCondition && !battle.p1.sideConditions[toId(move.sideCondition)]) return 45;
		if (move.boosts && move.target === 'self' && hp > 0.6) {
			var stage = 0;
			for (var s in move.boosts) stage += mon.boosts[s] || 0;
			return stage >= 2 ? 5 : 40;
		}
		if (move.status && !foe.status && effectiveness(move.type, foe) > 0) return 35;
		return 10;
	}
	var power = move.basePower || 60;
	if (move.multihit) power *= Array.isArray(move.multihit) ? 3 : move.multihit;
	var type = move.type, eff = effectiveness(type, foe);
	if (eff === 0) return 0;
	var stab = mon.hasType(type) ? 1.5 : 1;
	var atk = move.category === 'Physical' ? stat(mon, 'atk') : stat(mon, 'spa');
	var def = move.category === 'Physical' ? stat(foe, 'def') : stat(foe, 'spd');
	var acc = move.accuracy === true ? 1 : move.accuracy / 100;
	var score = power * stab * eff * acc * atk / Math.max(1, def);
	if (move.priority > 0 && foe.hp / foe.maxhp < 0.25) score *= 2;
	if (move.flags && move.flags.charge) score *= 0.5;
	if (move.selfdestruct) score *= 0.3;
	return score;
}

/* a stat with its boosts, without running abilities and items (they expect a move in progress) */
function stat(mon, name) {
	var v = mon.storedStats ? mon.storedStats[name] : 100, b = (mon.boosts && mon.boosts[name]) || 0;
	return b >= 0 ? v * (2 + b) / 2 : v * 2 / (2 - b);
}

/* how well a team member would stand against the foe: its best attack, minus the foe's best type hit */
function matchup(mon, foe) {
	var best = 0;
	mon.moveSlots.forEach(function (slot) {
		var m = dexFor().moves.get(slot.id);
		if (m.category !== 'Status') best = Math.max(best, effectiveness(m.type, foe) * (mon.hasType(m.type) ? 1.5 : 1));
	});
	var threat = 0;
	foe.getTypes().forEach(function (t) { threat = Math.max(threat, effectiveness(t, mon)); });
	return best - threat + mon.hp / mon.maxhp;
}

function toId(s) { return String(s).toLowerCase().replace(/[^a-z0-9]/g, ''); }

function pick(list) { return list[Math.floor(Math.random() * list.length)]; }

function bestSwitch(req, foe, avoid) {
	var options = [];
	req.side.pokemon.forEach(function (p, i) {
		if (p.active || /fnt/.test(p.condition) || i === avoid) return;
		options.push(i);
	});
	if (!options.length) return null;
	if (cpu.level === 'easy' || !foe) return pick(options) + 1;
	var side = battle.p2, best = options[0], bestScore = -99;
	options.forEach(function (i) {
		var s = matchup(side.pokemon[i], foe);   /* the request lists the team in the side's order */
		if (s > bestScore) { bestScore = s; best = i; }
	});
	return best + 1;
}

function decide(req) {
	if (req.teamPreview) return 'default';
	var side = battle.p2, foe = battle.p1.active[0];
	if (foe && foe.fainted) foe = null;
	if (req.forceSwitch) {
		var to = bestSwitch(req, foe);
		return to ? 'switch ' + to : 'pass';
	}
	var active = req.active[0], mon = side.active[0];
	var usable = [];
	active.moves.forEach(function (m, i) { if (!m.disabled && (m.pp === undefined || m.pp > 0)) usable.push(i); });
	if (!usable.length) return 'default';
	if (cpu.level === 'easy') return 'move ' + (pick(usable) + 1);

	/* score every usable move, a little randomness so it isn't predictable */
	var scores = usable.map(function (i) { return {i: i, s: foe ? moveScore(mon, active.moves[i], foe) * (0.85 + Math.random() * 0.3) : 1}; });
	scores.sort(function (a, b) { return b.s - a.s; });
	var best = scores[0];

	if (cpu.level === 'hard' && foe && !active.trapped && !active.maybeTrapped) {
		/* switch out of a bad matchup: nothing hits well and the foe hits us hard */
		var threat = 0;
		foe.getTypes().forEach(function (t) { threat = Math.max(threat, effectiveness(t, mon)); });
		var myBest = 0;
		usable.forEach(function (i) {
			var m = dexFor().moves.get(active.moves[i].id);
			if (m.category !== 'Status') myBest = Math.max(myBest, effectiveness(m.type, foe));
		});
		if (threat >= 2 && myBest <= 1 && mon.hp / mon.maxhp > 0.3 && Math.random() < 0.75) {
			var to = bestSwitch(req, foe);
			if (to && matchup(side.pokemon[to - 1], foe) > matchup(mon, foe) + 0.5) return 'switch ' + to;
		}
	}

	var choice = 'move ' + (best.i + 1);
	/* gimmicks: Normal uses them right away, Hard saves Tera and Dynamax for a strong hit */
	if (active.canMegaEvo) choice += ' mega';
	else if (active.canMegaEvoX) choice += ' megax';
	else if (active.canUltraBurst) choice += ' ultra';
	else if (active.canTerastallize) {
		var teraType = active.canTerastallize, m = dexFor().moves.get(active.moves[best.i].id);
		if (cpu.level === 'normal' || m.type === teraType || (foe && effectiveness(teraType, foe) > 1)) choice += ' terastallize';
	} else if (active.canDynamax && (cpu.level === 'normal' || mon.hp === mon.maxhp)) choice += ' dynamax';
	else if (active.canZMove && cpu.level === 'hard') {
		var z = active.canZMove[best.i];
		if (z) choice += ' zmove';
	}
	return choice;
}
