/* Building a decision: one pick per active Pokemon, sent when all are made. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ps.h"

bool ps_fainted(const char *condition) { return strstr(condition, "fnt") != NULL; }

int ps_per_half(const PSBattle *b) {
	if (!strcmp(b->gametype, "triples")) return 3;
	if (!strcmp(b->gametype, "doubles") || !strcmp(b->gametype, "multi") || !strcmp(b->gametype, "freeforall")) return 2;
	return b->nactive > 1 ? b->nactive : 1;
}

int ps_my_position(const PSBattle *b, int slot) {
	bool four = !strcmp(b->gametype, "multi") || !strcmp(b->gametype, "freeforall");
	return four && b->side >= 2 ? slot + 1 : slot;
}

static bool bench_ok(const PSBattle *b, int member, bool revive) {
	if (member < 0 || member >= b->nteam || b->team[member].active) return false;
	if (ps_fainted(b->team[member].condition) != revive) return false;
	for (int i = 0; i < b->cur; i++)
		if (b->pick[i].type == PS_PICK_SWITCH && b->pick[i].index == member) return false;
	return true;
}

/* true if the current slot has nothing to decide */
static bool auto_pass(const PSBattle *b) {
	int s = b->cur;
	if (b->request == PS_REQ_MOVE)
		return s < b->nteam && (ps_fainted(b->team[s].condition) || b->team[s].commanding);
	if (!b->force[s]) return true;
	/* a forced switch with nobody left to send in */
	bool revive = s < b->nteam && b->team[s].reviving;
	for (int i = 0; i < b->nteam; i++)
		if (bench_ok(b, i, revive)) return false;
	return true;
}

static bool submit(PSClient *c, const char *choice) {
	char cmd[256];
	snprintf(cmd, sizeof cmd, "/choose %s|%d", choice, c->battle.rqid);
	c->battle.pending = false;
	return ps_send(c, c->battle.room, cmd);
}

static void send_picks(PSClient *c) {
	PSBattle *b = &c->battle;
	static const char *const word[] = {"", " mega", " megax", " megay", " ultra", " zmove", " dynamax", " terastallize"};
	char out[200] = "";
	for (int i = 0; i < b->nactive; i++) {
		const PSPick *p = &b->pick[i];
		char one[48] = "pass";
		if (p->type == PS_PICK_SWITCH) snprintf(one, sizeof one, "switch %d", p->index + 1);
		else if (p->type == PS_PICK_MOVE) {
			char target[8] = "";
			if (p->target) snprintf(target, sizeof target, " %+d", p->target);
			snprintf(one, sizeof one, "move %d%s%s", p->index + 1, target, word[p->gimmick]);
		}
		size_t len = strlen(out);
		snprintf(out + len, sizeof out - len, "%s%s", i ? ", " : "", one);
	}
	submit(c, out);
}

/* skip slots that need no input; send once every slot is filled */
static void advance(PSClient *c) {
	PSBattle *b = &c->battle;
	while (b->cur < b->nactive && auto_pass(b)) b->pick[b->cur++] = (PSPick){PS_PICK_PASS, 0, 0, PS_NONE};
	if (b->pending && b->nactive && b->cur >= b->nactive) send_picks(c);
}

void ps_decision_reset(PSClient *c) {
	PSBattle *b = &c->battle;
	memset(b->pick, 0, sizeof b->pick);
	b->cur = b->norder = 0;
	if (b->pending && b->request != PS_REQ_PREVIEW) advance(c);
}

static void take(PSClient *c, PSPick pick) {
	c->battle.pick[c->battle.cur++] = pick;
	advance(c);
}

static bool deciding(const PSClient *c) {
	const PSBattle *b = &c->battle;
	return b->pending && b->request != PS_REQ_PREVIEW && b->cur < b->nactive;
}

bool ps_gimmick_ok(const PSClient *c, PSGimmick g) {
	const PSBattle *b = &c->battle;
	if (!deciding(c) || b->request != PS_REQ_MOVE) return false;
	if (g == PS_NONE) return true;
	/* each gimmick works once per team, so only one Pokemon can pick it */
	for (int i = 0; i < b->cur; i++) {
		PSGimmick u = b->pick[i].gimmick;
		bool mega = g >= PS_MEGA && g <= PS_MEGAY;
		if (u == g || (mega && u >= PS_MEGA && u <= PS_MEGAY)) return false;
	}
	const PSSlot *s = &b->slot[b->cur];
	switch (g) {
	case PS_MEGA: return s->can_mega;
	case PS_MEGAX: return s->can_megax;
	case PS_MEGAY: return s->can_megay;
	case PS_ULTRA: return s->can_ultra;
	case PS_ZMOVE: return s->can_zmove;
	case PS_DYNAMAX: return s->can_dynamax;
	case PS_TERA: return s->tera[0] != 0;
	default: return false;
	}
}

/* an already Dynamaxed Pokemon uses Max Moves without choosing the gimmick */
static bool maxed(const PSSlot *s, PSGimmick g) { return g == PS_DYNAMAX || (s->has_max && !s->can_dynamax); }

bool ps_move_ok(const PSClient *c, int move, PSGimmick g) {
	if (!ps_gimmick_ok(c, g)) return false;
	const PSSlot *s = &c->battle.slot[c->battle.cur];
	if (move < 0 || move >= s->nmoves) return false;
	const PSMove *m = &s->moves[move];
	if (g == PS_ZMOVE) return m->zname[0] != 0;
	if (maxed(s, g)) return m->maxid[0] && !m->maxdisabled;
	return !m->disabled;
}

static const char *target_type(const PSClient *c, int move, PSGimmick g) {
	const PSSlot *s = &c->battle.slot[c->battle.cur];
	const PSMove *m = &s->moves[move];
	if (g == PS_ZMOVE) return m->ztarget;
	if (maxed(s, g)) return m->maxtarget;
	return m->target;
}

bool ps_needs_target(const PSClient *c, int move, PSGimmick g) {
	if (ps_per_half(&c->battle) < 2 || !ps_move_ok(c, move, g)) return false;
	const char *t = target_type(c, move, g);
	return !strcmp(t, "normal") || !strcmp(t, "any") || !strcmp(t, "adjacentAlly") ||
		!strcmp(t, "adjacentAllyOrSelf") || !strcmp(t, "adjacentFoe");
}

bool ps_target_ok(const PSClient *c, int move, PSGimmick g, int loc) {
	const PSBattle *b = &c->battle;
	int n = ps_per_half(b);
	if (!ps_needs_target(c, move, g) || !loc || abs(loc) > n) return false;
	int self = -(ps_my_position(b, b->cur) + 1);
	bool is_self = loc == self, ffa = !strcmp(b->gametype, "freeforall");
	bool foe = ffa ? !is_self : loc > 0;
	bool adjacent = loc > 0 ? abs(-(n + 1 - loc) - self) <= 1 : abs(loc - self) == 1;
	const char *t = target_type(c, move, g);
	if (ffa && !strcmp(t, "adjacentAlly")) return adjacent;
	if (!strcmp(t, "normal")) return adjacent;
	if (!strcmp(t, "adjacentAlly")) return adjacent && !foe;
	if (!strcmp(t, "adjacentAllyOrSelf")) return (adjacent && !foe) || is_self;
	if (!strcmp(t, "adjacentFoe")) return adjacent && foe;
	return !is_self; /* any */
}

bool ps_choose_move(PSClient *c, int move, PSGimmick g, int target) {
	if (!ps_move_ok(c, move, g)) return false;
	if (ps_needs_target(c, move, g) ? !ps_target_ok(c, move, g, target) : target != 0) return false;
	take(c, (PSPick){PS_PICK_MOVE, move, target, g});
	return true;
}

bool ps_can_switch(const PSClient *c, int member) {
	const PSBattle *b = &c->battle;
	if (!deciding(c)) return false;
	if (b->request == PS_REQ_MOVE) return !b->slot[b->cur].trapped && bench_ok(b, member, false);
	/* Revival Blessing asks for a fainted team member */
	return bench_ok(b, member, b->cur < b->nteam && b->team[b->cur].reviving);
}

bool ps_choose_switch(PSClient *c, int member) {
	if (!ps_can_switch(c, member)) return false;
	take(c, (PSPick){PS_PICK_SWITCH, member, 0, PS_NONE});
	return true;
}

bool ps_can_go_back(const PSClient *c) {
	const PSBattle *b = &c->battle;
	if (!deciding(c)) return false;
	for (int i = 0; i < b->cur; i++)
		if (b->pick[i].type != PS_PICK_PASS) return true;
	return false;
}

void ps_go_back(PSClient *c) {
	PSBattle *b = &c->battle;
	if (!ps_can_go_back(c)) return;
	do b->cur--; while (b->cur > 0 && b->pick[b->cur].type == PS_PICK_PASS);
}

int ps_preview_need(const PSBattle *b) {
	int per = !strcmp(b->gametype, "doubles") ? 2 : !strcmp(b->gametype, "triples") ? 3 : 1;
	int need = b->max_chosen ? b->max_chosen : per;
	return need < b->nteam ? need : b->nteam;
}

void ps_preview_toggle(PSClient *c, int member) {
	PSBattle *b = &c->battle;
	if (!b->pending || b->request != PS_REQ_PREVIEW || member < 0 || member >= b->nteam) return;
	for (int i = 0; i < b->norder; i++) {
		if (b->order[i] != member) continue;
		memmove(&b->order[i], &b->order[i + 1], (size_t)(--b->norder - i) * sizeof *b->order);
		return;
	}
	if (b->norder < ps_preview_need(b)) b->order[b->norder++] = member;
}

bool ps_preview_confirm(PSClient *c) {
	PSBattle *b = &c->battle;
	if (!b->pending || b->request != PS_REQ_PREVIEW || b->norder < ps_preview_need(b)) return false;
	char s[160] = "team ";
	for (int i = 0; i < b->norder; i++) {
		size_t len = strlen(s);
		snprintf(s + len, sizeof s - len, "%s%d", i ? "," : "", b->order[i] + 1);
	}
	return submit(c, s);
}
