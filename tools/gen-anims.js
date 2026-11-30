// Records the website's battle animations (battle-animations-moves.ts and the tables at the end of
// battle-animations.ts in the Pokemon Showdown client) into romfs/anims.bin, so the 3DS can play
// the same animations without a browser.
//
// Each animation is a JavaScript function that moves images around a 3D-ish scene. This runs every
// one of them against a recording scene, for each arrangement of user and target (near/far side,
// ally, self, spread), and stores what it did: which effect images appear, where they move and how,
// how the Pokemon sprites move, and background flashes. Positions in the scene are affine in the
// Pokemon's positions, so each one is stored as a constant plus multiples of a participant's x or y:
// that lets one recording work for any slot in doubles or triples. source/anims.c plays them back.
//
// Usage: node tools/gen-anims.js <pokemon-showdown-client dir> <Pokemon-Showdown dir with esbuild> <out file>
const fs = require('fs');
const path = require('path');
const client = path.resolve(process.argv[2]);
const server = path.resolve(process.argv[3]);
const outFile = path.resolve(process.argv[4] || 'romfs/anims.bin');
const {transformSync} = require(path.join(server, 'node_modules/esbuild'));

/* ---------------- load the animation tables ---------------- */

const src = path.join(client, 'play.pokemonshowdown.com/src');
const scene = fs.readFileSync(path.join(src, 'battle-animations.ts'), 'utf8');
const moves = fs.readFileSync(path.join(src, 'battle-animations-moves.ts'), 'utf8');
const tail = scene.slice(scene.indexOf('const BattleEffects'));
const strip = s => s.replace(/^import .*$/gm, '').replace(/^export /gm, '');
const code = transformSync(
	strip(tail) + '\n' + strip(moves) + '\nmodule.exports = {BattleEffects, BattleOtherAnims, BattleStatusAnims, BattleMoveAnims};',
	{loader: 'ts', format: 'cjs'}
).code;
const HOST = 'play.pokemonshowdown.com';
const stubs = {
	window: {Dex: {resourcePrefix: `https://${HOST}/`, fxPrefix: `https://${HOST}/fx/`}},
	Dex: {resourcePrefix: `https://${HOST}/`, fxPrefix: `https://${HOST}/fx/`},
	Config: {routes: {client: HOST}},
};
const mod = {exports: {}};
new Function('module', 'exports', ...Object.keys(stubs), code)(mod, mod.exports, ...Object.values(stubs));
const {BattleEffects, BattleOtherAnims, BattleStatusAnims, BattleMoveAnims} = mod.exports;

/* ---------------- the recording scene ---------------- */

const localPath = url => url.replace(/^https?:\/\/[^/]+\//, '');

/* jQuery easing as the client sets it up: per property, see BattleScene.posT */
const TR = {linear: 0, swing: 1, accel: 2, decel: 3, ballistic: 4, ballisticUnder: 5,
	ballistic2: 6, ballistic2Back: 7, ballistic2Under: 8, all_swing: 9};

class Element {
	constructor(fx) { this.fx = fx; this.hidden = false; this.steps = []; this.started = false; }
}

class Rec {
	constructor() {
		this.elements = [];
		this.bgs = [];
		this.timeOffset = 0;
		/* the backdrop (top -90 at rest); only Earthquake-like moves shake it */
		const shake = this.shake = [];
		this.$bg = {
			animate(props, dur) { shake.push({k: 1, dur, value: (props.top ?? -90) + 90}); return this; },
			delay(dur) { shake.push({k: 0, dur, value: 0}); return this; },
		};
		this.battle = {
			gameType: 'singles',
			mySide: {x: 0, y: 0, z: 0, isFar: false},
			dex: {moves: {get: () => ({category: 'Physical'})}},
		};
	}
	wait(time) { this.timeOffset += time; }
	showEffect(effect, start, end, transition, after) {
		const el = new Element(effectId(effect));
		this.elements.push(el);
		return this.animateEffect(el, effect, start, end, transition, after);
	}
	/* BattleScene.animateEffect, as a queue of steps */
	animateEffect(el, effect, start, end, transition, after) {
		start = {...start};
		end = typeof end === 'object' && end ? {...end} : {};
		if (!start.time) start.time = 0;
		if (!end.time) end.time = start.time + 500;
		start.time += this.timeOffset;
		end.time += this.timeOffset;
		if (!end.scale && end.scale !== 0 && start.scale) end.scale = start.scale;
		if (!end.xscale && end.xscale !== 0 && start.xscale) end.xscale = start.xscale;
		if (!end.yscale && end.yscale !== 0 && start.yscale) end.yscale = start.yscale;
		end = {...start, ...end};
		const s = loc(start), e = loc(end);
		if (start.time) {
			if (!el.steps.length) el.hidden = true;
			el.steps.push({k: 'set', loc: s, opacity0: true});
			el.steps.push({k: 'delay', dur: start.time});
			el.steps.push({k: 'opacity', dur: 1, value: s.opacity});
		} else {
			el.steps.push({k: 'set', loc: s});
		}
		el.steps.push({k: 'anim', dur: end.time - start.time, tr: TR[transition] ?? 0, loc: e});
		if (after === 'fade') el.steps.push({k: 'opacity', dur: 100, value: 0});
		if (after === 'explode') {
			const x = {...end};
			if (x.scale) x.scale *= 3;
			if (x.xscale) x.xscale *= 3;
			if (x.yscale) x.yscale *= 3;
			x.opacity = 0;
			el.steps.push({k: 'anim', dur: 200, tr: TR.all_swing, loc: loc(x)});
		}
		return el;
	}
	backgroundEffect(bg, duration, opacity = 1, delay = 0) {
		this.bgs.push({bg: bgId(bg), duration, opacity, delay});
	}
}

/* BattleScene.pos's defaults, resolved: what a location means */
function loc(l) {
	const o = {x: 0, y: 0, z: 0, scale: 1, opacity: 1, ...l};
	if (!o.xscale && o.xscale !== 0) o.xscale = o.scale;
	if (!o.yscale && o.yscale !== 0) o.yscale = o.scale;
	return {x: o.x, y: o.y, z: o.z, scale: o.scale, xscale: o.xscale, yscale: o.yscale, opacity: o.opacity};
}

class Mon {
	constructor(rec, n, x, y, isFar) {
		this.rec = rec;
		this.n = n;
		this.x = x;
		this.y = y;
		this.z = isFar ? 200 : 0;
		this.isFrontSprite = isFar;
		this.isMissedPokemon = false;
		this.sp = {url: '@' + n, w: 96, h: 96, gen: 5};
		this.steps = [];
	}
	delay(time) { this.steps.push({k: 'delay', dur: time}); return this; }
	css(l) { this.steps.push({k: 'set', loc: loc({x: this.x, y: this.y, z: this.z, ...l})}); return this; }
	anim(end, transition) {
		end = {x: this.x, y: this.y, z: this.z, scale: 1, opacity: 1, time: 500, ...end};
		this.steps.push({k: 'anim', dur: end.time, tr: TR[transition] ?? 0, loc: loc(end)});
		return this;
	}
	behindx(o) { return this.x + (this.isFrontSprite ? 1 : -1) * o; }
	behindy(o) { return this.y + (this.isFrontSprite ? -1 : 1) * o; }
	leftof(o) { return this.x + (this.isFrontSprite ? 1 : -1) * o; }
	behind(o) { return this.z + (this.isFrontSprite ? 1 : -1) * o; }
}

/* ---------------- effect images and backgrounds ---------------- */

const fxList = [], fxIndex = new Map();
function effectId(effect) {
	if (typeof effect === 'string') effect = BattleEffects[effect];
	if (!effect) throw new Error('unknown effect');
	let key, entry;
	if (effect.url && effect.url.startsWith('@')) {
		key = effect.url;
		entry = {path: key, w: effect.w, h: effect.h, gen5: 1};
	} else if (effect.rawHTML) {
		/* the coloured boxes of Protect, Reflect...: colour and border from battle.css */
		const cls = /class="([^"]+)"/.exec(effect.rawHTML)[1];
		key = '#' + cls;
		entry = {path: key, w: effect.w, h: effect.h, gen5: 0};
	} else {
		key = localPath(effect.url);
		entry = {path: key, w: effect.w, h: effect.h, gen5: effect.gen === 5 ? 1 : 0};
	}
	key += `|${entry.w}|${entry.h}`;
	if (!fxIndex.has(key)) { fxIndex.set(key, fxList.length); fxList.push(entry); }
	return fxIndex.get(key);
}

const bgList = [], bgIndex = new Map();
function bgId(bg) {
	if (!bgIndex.has(bg)) {
		let e;
		const url = /url\(['"]?([^'")]+)/.exec(bg);
		const grad = /linear-gradient\(\s*(#[0-9a-fA-F]{6})\s*(\d+)?%?\s*,\s*(#[0-9a-fA-F]{6})/.exec(bg);
		if (url) e = {kind: 2, c1: 0, stop: 0, c2: 0, path: localPath(url[1])};
		else if (grad) e = {kind: 1, c1: rgb(grad[1]), stop: +(grad[2] || 0), c2: rgb(grad[3]), path: ''};
		else if (/^#[0-9a-fA-F]{6}$/.test(bg.trim())) e = {kind: 0, c1: rgb(bg.trim()), stop: 0, c2: 0, path: ''};
		else throw new Error('background ' + bg);
		bgIndex.set(bg, bgList.length);
		bgList.push(e);
	}
	return bgIndex.get(bg);
}
const rgb = h => ((parseInt(h.slice(1), 16) << 8) | 0xFF) >>> 0;

/* ---------------- running one animation ---------------- */

/* participant layouts: [x, y, isFar] per participant; index 1 may be the user itself */
const VARIANTS = [
	{name: 'near-far', mons: [[0, 0, false], [0, 0, true]]},
	{name: 'far-near', mons: [[0, 0, true], [0, 0, false]]},
	{name: 'near-ally', mons: [[-18, 0, false], [82, 7, false]]},
	{name: 'far-ally', mons: [[18, 0, true], [-82, -10, true]]},
	{name: 'self-near', mons: [[0, 0, false]], self: true},
	{name: 'self-far', mons: [[0, 0, true]], self: true},
	{name: 'spread-near', mons: [[-18, 0, false], [18, 0, true], [-82, -10, true]]},
	{name: 'spread-far', mons: [[18, 0, true], [-18, 0, false], [82, 7, false]]},
];

let seed = 1;
const random = () => { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return seed / 0x80000000; };
Math.random = random;

function run(fn, variant, nudge) {
	seed = 1;
	const rec = new Rec();
	const mons = variant.mons.map(([x, y, far], i) =>
		new Mon(rec, i, x + (nudge && nudge.n === i && nudge.axis === 'x' ? nudge.d : 0),
			y + (nudge && nudge.n === i && nudge.axis === 'y' ? nudge.d : 0), far));
	const args = variant.self ? [mons[0], mons[0]] : mons;
	fn(rec, args);
	return {rec, mons};
}

/* every number in a recording, in a fixed order, tagged with what it is */
function flatten({rec, mons}) {
	const out = [];
	const pushLoc = l => {
		out.push(['x', l.x], ['y', l.y], ['n', l.z], ['n', l.scale], ['n', l.xscale], ['n', l.yscale], ['n', l.opacity]);
	};
	const pushSteps = steps => {
		out.push(['n', steps.length]);
		for (const s of steps) {
			out.push(['k', s.k], ['n', s.dur || 0], ['n', s.tr ?? -1], ['n', s.value ?? -1], ['n', s.opacity0 ? 1 : 0]);
			if (s.loc) pushLoc(s.loc);
		}
	};
	out.push(['n', rec.elements.length]);
	for (const el of rec.elements) { out.push(['n', el.fx], ['n', el.hidden ? 1 : 0]); pushSteps(el.steps); }
	for (const m of mons) pushSteps(m.steps);
	out.push(['n', rec.bgs.length]);
	for (const b of rec.bgs) out.push(['n', b.bg], ['n', b.duration], ['n', b.opacity], ['n', b.delay]);
	out.push(['n', rec.shake.length]);
	for (const st of rec.shake) out.push(['n', st.k], ['n', st.dur], ['n', st.value]);
	return out;
}

const D = 16;
/* for each x and y value: base + coefficients on the participants' x (or y) */
function fit(fn, variant) {
	const base = run(fn, variant);
	const flat = flatten(base);
	const n = variant.mons.length;
	const coef = flat.map(() => new Array(n).fill(0));
	let affine = true;
	for (let i = 0; i < n; i++) {
		for (const axis of ['x', 'y']) {
			const f2 = flatten(run(fn, variant, {n: i, axis, d: D}));
			if (f2.length !== flat.length) { affine = false; continue; }
			for (let j = 0; j < flat.length; j++) {
				const [tag, v] = flat[j], v2 = f2[j][1];
				if (tag === axis) {
					coef[j][i] = (v2 - v) / D;
				} else if (tag !== 'k' && tag !== 'x' && tag !== 'y' && Math.abs(v2 - v) > 1e-6) {
					affine = false;
				}
			}
		}
	}
	if (!affine) for (const c of coef) c.fill(0);
	/* turn the participants' contributions into constant + references */
	const pos = variant.mons;
	let j = 0;
	const coord = (axis, value) => {
		const c = coef[j++];
		const refs = [];
		let constant = value;
		c.forEach((k, i) => {
			if (Math.abs(k) < 1e-9) return;
			refs.push([i, k]);
			constant -= k * (axis === 'x' ? pos[i][0] : pos[i][1]);
		});
		return {base: constant, refs};
	};
	return {base, coord, next: () => j++, affine};
}

/* ---------------- binary output ---------------- */

class Out {
	constructor() { this.b = Buffer.alloc(1 << 16); this.n = 0; }
	need(k) { while (this.n + k > this.b.length) { const nb = Buffer.alloc(this.b.length * 2); this.b.copy(nb); this.b = nb; } }
	u8(v) { this.need(1); this.b.writeUInt8(v & 0xFF, this.n); this.n += 1; }
	i8(v) { this.need(1); this.b.writeInt8(clamp(Math.round(v), -128, 127), this.n); this.n += 1; }
	u16(v) { this.need(2); this.b.writeUInt16LE(clamp(Math.round(v), 0, 65535), this.n); this.n += 2; }
	i16(v) { this.need(2); this.b.writeInt16LE(clamp(Math.round(v), -32768, 32767), this.n); this.n += 2; }
	u32(v) { this.need(4); this.b.writeUInt32LE(v >>> 0, this.n); this.n += 4; }
	str(s) { const t = Buffer.from(s, 'latin1'); this.u8(t.length); this.need(t.length); t.copy(this.b, this.n); this.n += t.length; }
	bytes() { return this.b.subarray(0, this.n); }
}
const clamp = (v, a, b) => (v < a ? a : v > b ? b : v);

const STEP = {delay: 0, set: 1, anim: 2, opacity: 3};
let nonaffine = 0;

function encode(fn, variant) {
	const f = fit(fn, variant);
	const {rec, mons} = f.base;
	const o = new Out();
	/* walk in flatten()'s order so the coefficients line up */
	f.next(); /* element count */
	const writeCoord = (axis, value) => {
		const c = f.coord(axis, value);
		o.i16(c.base * 4);
		const refs = c.refs.slice(0, 2);
		for (let r = 0; r < 2; r++) {
			if (refs[r]) { o.u8(refs[r][0]); o.i8(refs[r][1] * 16); } else { o.u8(0xFF); o.i8(0); }
		}
	};
	const writeLoc = l => {
		writeCoord('x', l.x);
		writeCoord('y', l.y);
		for (let k = 0; k < 5; k++) f.next();
		o.i16(l.z);
		o.i16(l.scale * 1000);
		o.i16(l.xscale * 1000);
		o.i16(l.yscale * 1000);
		o.u16(clamp(l.opacity, 0, 1) * 1000);
	};
	const writeSteps = steps => {
		f.next();
		o.u8(steps.length);
		for (const s of steps) {
			for (let k = 0; k < 5; k++) f.next();
			o.u8(STEP[s.k] | (s.opacity0 ? 0x80 : 0));
			o.u16(s.dur || 0);
			if (s.k === 'anim') o.u8(s.tr);
			if (s.k === 'opacity') o.u16(clamp(s.value, 0, 1) * 1000);
			if (s.loc) writeLoc(s.loc);
		}
	};
	let duration = 0;
	const span = steps => steps.reduce((t, s) => t + (s.dur || 0), 0);
	o.u8(rec.elements.length);
	for (const el of rec.elements) {
		f.next(); f.next();
		o.u16(el.fx);
		o.u8(el.hidden ? 1 : 0);
		writeSteps(el.steps);
		duration = Math.max(duration, span(el.steps));
	}
	o.u8(mons.length);
	for (const m of mons) { writeSteps(m.steps); duration = Math.max(duration, span(m.steps)); }
	f.next();
	o.u8(rec.bgs.length);
	for (const b of rec.bgs) {
		for (let k = 0; k < 4; k++) f.next();
		o.u16(b.bg); o.u16(b.delay); o.u16(b.duration); o.u16(b.opacity * 1000);
		duration = Math.max(duration, b.delay + b.duration + 250);
	}
	f.next();
	o.u8(rec.shake.length);
	for (const st of rec.shake) {
		f.next(); f.next(); f.next();
		o.u8(st.k); o.u16(st.dur); o.i16(st.value);
	}
	duration = Math.max(duration, span(rec.shake));
	if (!f.affine) nonaffine++;
	const body = o.bytes();
	const head = new Out();
	head.u16(Math.min(duration, 65535));
	return Buffer.concat([head.bytes(), body]);
}

/* ---------------- record everything ---------------- */

const anims = [];  /* [name, fn] */
for (const [id, a] of Object.entries(BattleMoveAnims)) {
	if (a.anim) anims.push([id, a.anim]);
	if (a.prepareAnim) anims.push([id + ':prepare', a.prepareAnim]);
	if (a.residualAnim) anims.push([id + ':residual', a.residualAnim]);
}
for (const [id, a] of Object.entries(BattleOtherAnims)) if (a.anim) anims.push(['other:' + id, a.anim]);
for (const [id, a] of Object.entries(BattleStatusAnims)) if (a.anim) anims.push(['status:' + id, a.anim]);
/* the client's switch-in and faint (PokemonSprite.animSummon, animFaint), recorded the same way */
anims.push(['fx:summon', (scene, [p]) => {
	p.css({x: p.x, y: p.y - 10, z: p.z, scale: 0, opacity: 0});
	scene.showEffect('pokeball', {opacity: 0, x: p.x, y: p.y + 30, z: p.behind(50), scale: 0.7},
		{opacity: 1, x: p.x, y: p.y - 10, z: p.z, time: 300}, 'ballistic2', 'fade');
	p.delay(300).anim({x: p.x, y: p.y + 30, z: p.z, time: 400}).anim({x: p.x, y: p.y, z: p.z, time: 300}, 'accel');
}]);
anims.push(['fx:faint', (scene, [p]) => { p.anim({y: p.y - 80, opacity: 0}, 'accel'); }]);
anims.sort((a, b) => (a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0));

const blobs = [], blobIndex = new Map();
const table = [];
let failed = 0;
for (const [name, fn] of anims) {
	const offs = [];
	for (const v of VARIANTS) {
		let blob;
		try { blob = encode(fn, v); } catch (e) { offs.push(-1); failed++; if (process.env.WHY) console.log(name, v.name, e.message); continue; }
		const key = blob.toString('latin1');
		if (!blobIndex.has(key)) { blobIndex.set(key, blobs.length); blobs.push(blob); }
		offs.push(blobIndex.get(key));
	}
	table.push([name, offs]);
}

const o = new Out();
o.str('PSAN');
o.u32(1);
o.u32(fxList.length);
for (const f of fxList) { o.str(f.path); o.u16(f.w); o.u16(f.h); o.u8(f.gen5); }
o.u32(bgList.length);
for (const b of bgList) { o.u8(b.kind); o.u32(b.c1); o.u8(b.stop); o.u32(b.c2); o.str(b.path); }
o.u32(table.length);
const offPos = [];
for (const [name, offs] of table) {
	o.str(name);
	for (const k of offs) { offPos.push(o.n); o.u32(k); }
}
o.u32(blobs.length);
const starts = [];
for (const b of blobs) { starts.push(o.n); o.u16(b.length); o.need(b.length); b.copy(o.b, o.n); o.n += b.length; }
/* the table points at blob numbers so far; make them file offsets (0 = none) */
let p = 0;
for (const [, offs] of table) for (const k of offs) { o.b.writeUInt32LE(k < 0 ? 0 : starts[k], offPos[p++]); }

fs.writeFileSync(outFile, o.bytes());
console.log(`${table.length} animations, ${blobs.length} distinct recordings, ${fxList.length} images, ` +
	`${bgList.length} backgrounds, ${failed} failed, ${nonaffine} not position-independent, ${o.n} bytes`);
