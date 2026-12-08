/* Friends, private messages, and finding battles to watch. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "pack.h"
#include "sprites.h"
#include "uikit.h"

#define ROWS 6

static const char *const QUICK[] = {"gg", "glhf", "gl", "wp", "ty", "lol", "rematch?", "brb"};

static void ask(UI *ui, AskKind kind, const char *hint, int max) {
	ui->ask.kind = kind;
	ui->ask.arg = 0;
	snprintf(ui->ask.hint, sizeof ui->ask.hint, "%s", hint);
	ui->ask.max = max;
	ui->ask.numeric = false;
	ui->ask.initial[0] = 0;
}

static void open_convo(UI *ui, PSClient *c, const char *user) {
	snprintf(ui->convo_user, sizeof ui->convo_user, "%s", user);
	PSConvo *cv = ps_convo(c, user, true);
	if (cv) cv->unread = 0;
	ui->view = VIEW_CONVO;
	ui->cursor = 0;
}

static bool is_friend(const PSClient *c, const char *user) {
	char a[PS_NAME], b[PS_NAME];
	ps_toid(user, a, sizeof a);
	for (int i = 0; i < c->nfriends; i++) {
		ps_toid(c->friends[i].name, b, sizeof b);
		if (!strcmp(a, b)) return true;
	}
	return false;
}

/* ---------------- drawing ---------------- */

static void tabs(UI *ui, PSClient *c) {
	char t[40];
	int online = 0, unread = ps_unread(c);
	for (int i = 0; i < c->nfriends; i++) online += c->friends[i].online;
	uformat(t, sizeof t, "Friends (%d)", online);
	labeled(ui, ACT_SOCIAL_TAB, 0, true, 4, 2, 102, 24, ui->social_tab == 0 ? GOLD : BUTTON, BLACK, 12, t);
	uformat(t, sizeof t, unread ? "Messages (%d)" : "Messages", unread);
	labeled(ui, ACT_SOCIAL_TAB, 1, true, 109, 2, 102, 24, ui->social_tab == 1 ? GOLD : unread ? 0xF0B0D0FF : BUTTON, BLACK, 12, t);
	labeled(ui, ACT_SOCIAL_TAB, 2, true, 214, 2, 102, 24, ui->social_tab == 2 ? GOLD : BUTTON, BLACK, 12, "Watch");
}

static void top_text(const char *title, const char *body) {
	g_screen(0);
	backdrop(TOP_W, 20);
	g_text(10, 28, 15, WHITE, ALIGN_LEFT, title);
	wrap(10, 50, 13, 380, TEXT, body, 12);
	g_screen(1);
}

static void draw_friends(UI *ui, PSClient *c) {
	float y = 30;
	int shown = 0;
	for (int i = 0; i < c->nrequests && shown < ROWS; i++, shown++) {
		g_rect(4, y, 312, 26, 0x3A2F55FF);
		fit(10, y + 6, 12, 150, WHITE, ALIGN_LEFT, c->friend_requests[i]);
		labeled(ui, ACT_REQUEST_ACCEPT, i, true, 170, y + 2, 70, 22, 0x9AD08AFF, BLACK, 11, "Accept");
		labeled(ui, ACT_REQUEST_REJECT, i, true, 244, y + 2, 70, 22, 0xE0A0A0FF, BLACK, 11, "Decline");
		y += 29;
	}
	/* online first */
	int order[64], n = 0;
	for (int pass = 0; pass < 2; pass++)
		for (int i = 0; i < c->nfriends; i++) if (c->friends[i].online != pass) order[n++] = i;
	int pages = n ? (n + ROWS - 1) / ROWS : 1;
	ui->page = (ui->page % pages + pages) % pages;
	for (int k = 0; k < ROWS - shown && ui->page * ROWS + k < n; k++) {
		const PSFriend *f = &c->friends[order[ui->page * ROWS + k]];
		int b = button(ui, ACT_FRIEND_ROW, order[ui->page * ROWS + k], true, 4, y, 312, 26, ROW);
		g_ellipse(12, y + 9, 8, 8, f->online ? 0x40D060FF : 0x606060FF);
		fit(26, y + 6, 13, 180, WHITE, ALIGN_LEFT, f->name);
		fit(310, y + 7, 11, 100, MUTED, ALIGN_RIGHT, f->online ? (f->status[0] && strcmp(f->status, "online") ? f->status : "online") : "offline");
		cursor_mark(ui, b);
		y += 29;
	}
	if (c->friends_unavailable && !c->nfriends)
		top_text("Friends", "Showdown's friends list needs a registered account that has been used for a while "
			"(autoconfirmed). Messages and challenges still work with anyone: use the Messages tab.");
	else if (!c->nfriends && !c->nrequests)
		top_text("Friends", "No friends yet. Press Add to send a friend request by username. "
			"Requests you get show up here with Accept and Decline.");
	labeled(ui, ACT_BACK, 0, true, 4, 208, 70, 28, BUTTON, BLACK, 13, "Back");
	labeled(ui, ACT_ADD_FRIEND, 0, c->named, 78, 208, 80, 28, 0xF0B860FF, BLACK, 13, "Add");
	labeled(ui, ACT_REFRESH, 0, true, 162, 208, 70, 28, BUTTON, BLACK, 13, "Refresh");
	labeled(ui, ACT_PAGE, -1, pages > 1, 236, 208, 38, 28, BLUE, WHITE, 13, "<");
	labeled(ui, ACT_PAGE, 1, pages > 1, 278, 208, 38, 28, BLUE, WHITE, 13, ">");
}

static void draw_messages(UI *ui, PSClient *c) {
	int order[PS_CONVOS], n = 0;
	for (int i = 0; i < c->nconvos; i++) order[n++] = i;
	for (int i = 1; i < n; i++)
		for (int j = i; j > 0 && c->convos[order[j]].last > c->convos[order[j - 1]].last; j--) {
			int t = order[j];
			order[j] = order[j - 1];
			order[j - 1] = t;
		}
	int pages = n ? (n + ROWS - 1) / ROWS : 1;
	ui->page = (ui->page % pages + pages) % pages;
	for (int k = 0; k < ROWS && ui->page * ROWS + k < n; k++) {
		const PSConvo *cv = &c->convos[order[ui->page * ROWS + k]];
		float y = 30 + (float)k * 29;
		int b = button(ui, ACT_CONVO, order[ui->page * ROWS + k], true, 4, y, 312, 26, cv->unread ? 0x4A3A66FF : ROW);
		fit(10, y + 2, 12, 120, WHITE, ALIGN_LEFT, cv->user);
		if (cv->count) fit(10, y + 14, 9, 290, MUTED, ALIGN_LEFT, cv->lines[cv->count - 1]);
		if (cv->unread) {
			char t[8];
			uformat(t, sizeof t, "%d", cv->unread);
			g_ellipse(290, y + 4, 18, 18, 0xE04060FF);
			g_text(299, y + 6, 11, WHITE, ALIGN_CENTER, t);
		}
		cursor_mark(ui, b);
	}
	if (!n) top_text("Messages", "No messages yet. Press New to message someone by username, or open a friend from the Friends tab.");
	labeled(ui, ACT_BACK, 0, true, 4, 208, 70, 28, BUTTON, BLACK, 13, "Back");
	labeled(ui, ACT_NEW_PM, 0, c->named, 78, 208, 100, 28, 0xF0B860FF, BLACK, 13, "New");
	labeled(ui, ACT_PAGE, -1, pages > 1, 236, 208, 38, 28, BLUE, WHITE, 13, "<");
	labeled(ui, ACT_PAGE, 1, pages > 1, 278, 208, 38, 28, BLUE, WHITE, 13, ">");
}

static void draw_watch(UI *ui, PSClient *c) {
	const PSFormat *f = ps_format(c, ui->format);
	char t[96];
	uformat(t, sizeof t, ui->watch_all ? "All formats" : "%s", f ? f->name : ui->format);
	labeled(ui, ACT_WATCH_ALL, 0, true, 4, 30, 312, 22, BUTTON, BLACK, 12, t);
	int pages = c->nrooms ? (c->nrooms + 5) / 6 : 1;
	ui->page = (ui->page % pages + pages) % pages;
	/* highest rated first, like the website */
	int order[100], n = 0;
	for (int i = 0; i < c->nrooms; i++) order[n++] = i;
	for (int i = 1; i < n; i++)
		for (int j = i; j > 0 && c->rooms[order[j]].elo > c->rooms[order[j - 1]].elo; j--) {
			int tmp = order[j];
			order[j] = order[j - 1];
			order[j - 1] = tmp;
		}
	for (int k = 0; k < 6 && ui->page * 6 + k < n; k++) {
		const PSRoomInfo *r = &c->rooms[order[ui->page * 6 + k]];
		float y = 56 + (float)k * 25;
		int b = button(ui, ACT_WATCH_ROOM, order[ui->page * 6 + k], true, 4, y, 312, 22, ROW);
		uformat(t, sizeof t, "%s vs. %s", r->p1, r->p2);
		fit(10, y + 4, 12, 250, WHITE, ALIGN_LEFT, t);
		if (r->elo) { uformat(t, sizeof t, "%d", r->elo); g_text(310, y + 5, 11, GOLD, ALIGN_RIGHT, t); }
		cursor_mark(ui, b);
	}
	if (!n) g_text(160, 100, 12, TEXT, ALIGN_CENTER, ui->rooms_asked ? "No battles found." : "Loading...");
	labeled(ui, ACT_BACK, 0, true, 4, 208, 62, 28, BUTTON, BLACK, 13, "Back");
	labeled(ui, ACT_WATCH_SEARCH, 0, true, 70, 208, 90, 28, BUTTON, BLACK, 12, "Find a user");
	labeled(ui, ACT_REFRESH, 0, true, 164, 208, 66, 28, BUTTON, BLACK, 12, "Refresh");
	labeled(ui, ACT_PAGE, -1, pages > 1, 234, 208, 40, 28, BLUE, WHITE, 13, "<");
	labeled(ui, ACT_PAGE, 1, pages > 1, 278, 208, 38, 28, BLUE, WHITE, 13, ">");
	top_text("Watch a battle", "Live battles in the format above, highest rated first. Tap the format to switch between "
		"it and all formats. Find a user shows the battles someone is playing right now.");
}

static void draw_convo(UI *ui, PSClient *c) {
	PSConvo *cv = ps_convo(c, ui->convo_user, true);
	if (cv) cv->unread = 0;
	bool challenged = c->challenger[0] && !strcasecmp(c->challenger, ui->convo_user);
	fit(8, 6, 14, 150, WHITE, ALIGN_LEFT, ui->convo_user);
	labeled(ui, ACT_PM_CHALLENGE, 0, c->named && !c->battle.room[0], 160, 2, 76, 24, 0xF0B860FF, BLACK, 12, "Challenge");
	labeled(ui, ACT_PM_WATCH, 0, true, 240, 2, 76, 24, BUTTON, BLACK, 12, "Their battles");
	for (int i = 0; i < 8; i++)
		labeled(ui, ACT_QUICK, i, c->connected, 4 + (float)(i % 4) * 79, 32 + (float)(i / 4) * 30, 75, 26, 0xD8E4F0FF, BLACK, 12, QUICK[i]);
	labeled(ui, ACT_REPLY, 0, c->connected, 4, 96, 312, 32, 0xF0B860FF, BLACK, 14, "Write a message");
	if (challenged) {
		const PSFormat *f = ps_format(c, c->challenge_format);
		char t[96];
		uformat(t, sizeof t, "Challenge: %s", f ? f->name : c->challenge_format);
		fit(160, 136, 12, 308, GOLD, ALIGN_CENTER, t);
		labeled(ui, ACT_PM_ACCEPT, 0, true, 20, 152, 136, 28, 0x9AD08AFF, BLACK, 13, "Accept");
		labeled(ui, ACT_PM_REJECT, 0, true, 164, 152, 136, 28, 0xE0A0A0FF, BLACK, 13, "Decline");
	}
	labeled(ui, ACT_BACK, 0, true, 4, 208, 100, 28, BUTTON, BLACK, 13, "Back");
	bool fr = is_friend(c, ui->convo_user);
	labeled(ui, ACT_PM_FRIEND, 0, c->named && !c->friends_unavailable, 196, 208, 120, 28, fr ? 0xE0A0A0FF : BUTTON, BLACK, 12,
		fr ? "Remove friend" : "Add friend");

	/* the conversation on the top screen, newest at the bottom */
	g_screen(0);
	backdrop(TOP_W, 20);
	float y = 236;
	for (int i = cv ? cv->count - 1 : -1; i >= 0 && y > 40; i--) {
		char line[240];
		uformat(line, sizeof line, "%s: %s", cv->mine[i] ? "You" : cv->user, cv->lines[i]);
		/* measure by drawing off-screen first is costly; estimate rows from width */
		float w = g_text_width(13, line);
		int rows = (int)(w / 380) + 1;
		if (rows > 4) rows = 4;
		y -= (float)rows * 15 + 2;
		if (y < 24) break;
		wrap(10, y, 13, 380, cv->mine[i] ? 0x8AB4F8FF : TEXT, line, rows);
	}
	g_rect(0, 20, TOP_W, 18, 0x0B0E13FF);
	char t[80];
	uformat(t, sizeof t, "Messages with %s", ui->convo_user);
	g_text(8, 22, 13, GOLD, ALIGN_LEFT, t);
	g_screen(1);
}

static void draw_backgrounds(UI *ui) {
	int n = NBACKGROUNDS + 1, pages = (n + 6) / 7;
	ui->page = (ui->page % pages + pages) % pages;
	g_text(6, 6, 14, WHITE, ALIGN_LEFT, "Battle background");
	int highlighted = -2;
	for (int k = 0; k < 7 && ui->page * 7 + k < n; k++) {
		int i = ui->page * 7 + k - 1;
		const char *path = i < 0 ? "" : BACKGROUNDS[i];
		char name[64];
		if (i < 0) snprintf(name, sizeof name, "Random (like the website)");
		else background_label(path, name, sizeof name);
		float y = 28 + (float)k * 25;
		bool chosen = !strcmp(ui->settings.background, path);
		int b = button(ui, ACT_PICK_BG, i, true, 4, y, 312, 22, chosen ? ROW_ON : ROW);
		fit(12, y + 4, 13, 296, WHITE, ALIGN_LEFT, name);
		if (b == ui->cursor) highlighted = i;
		cursor_mark(ui, b);
	}
	labeled(ui, ACT_BACK, 0, true, 4, 208, 90, 28, BUTTON, BLACK, 13, "Back");
	labeled(ui, ACT_PAGE, -1, true, 190, 208, 60, 28, BLUE, WHITE, 13, "<");
	labeled(ui, ACT_PAGE, 1, true, 256, 208, 60, 28, BLUE, WHITE, 13, ">");
	g_screen(0);
	backdrop(TOP_W, 20);
	if (highlighted >= 0) {
		const Sprite *s = image_get(BACKGROUNDS[highlighted]);
		if (s) {
			float scale = TOP_W / (float)s->w;
			g_image(s->tex, 0, 20, TOP_W, (float)s->h * scale, 0);
		} else g_text(TOP_W / 2, 110, 13, MUTED, ALIGN_CENTER, "Loading preview...");
	} else wrap(10, 30, 13, 380, TEXT, "Random picks a background for each battle from the set the website uses for "
		"that generation: pixel arenas for older games, modern scenes for newer ones.", 6);
	g_screen(1);
}

/* ---------------- the offline download ---------------- */

static void megabytes(char *out, size_t n, double bytes) {
	double mb = bytes / (1024.0 * 1024.0);
	if (mb < 10) uformat(out, n, "%.1f MB", mb);
	else uformat(out, n, "%d MB", (int)(mb + 0.5));
}

static void draw_pack(UI *ui) {
	PackStatus p = pack_status();
	bool busy = p.state == PACK_RUNNING || p.state == PACK_STOPPING;
	bool shiny = busy ? p.shinies : ui->settings.pack_shiny;
	/* the estimate, worked out once for each choice */
	static int files[2];
	static double mb[2];
	if (!files[shiny]) pack_estimate(shiny, &files[shiny], &mb[shiny]);
	char t[160], a[24];

	g_text(160, 1, 13, WHITE, ALIGN_CENTER, "Download everything");
	g_text(16, 30, 14, TEXT, ALIGN_LEFT, "Include shinies");
	labeled(ui, ACT_PACK_SHINY, 0, !busy, 222, 25, 90, 22, ui->settings.pack_shiny ? 0x9AD08AFF : 0x8A8A8AFF, BLACK, 13,
		ui->settings.pack_shiny ? "On" : "Off");
	uformat(t, sizeof t, "About %d MB, %d files", (int)(mb[shiny] + 0.5), files[shiny]);
	g_text(16, 54, 12, MUTED, ALIGN_LEFT, t);

	/* progress */
	float frac = p.total ? (float)p.done / (float)p.total : 0;
	if (p.state == PACK_DONE) frac = 1;
	g_rect(16, 78, 288, 14, 0x00000060);
	g_rect(16, 78, 288 * frac, 14, p.state == PACK_NO_NETWORK ? RED : 0x4E9A3CFF);
	uformat(t, sizeof t, "%d%%", (int)(frac * 100));
	g_text(160, 78, 11, WHITE, ALIGN_CENTER, t);
	const char *line = "Not started";
	switch (p.state) {
	case PACK_IDLE: line = "Ready. Needs Wi-Fi; runs while you play."; break;
	case PACK_RUNNING: line = "Downloading..."; break;
	case PACK_STOPPING: line = "Stopping..."; break;
	case PACK_STOPPED: line = "Stopped. Start again to carry on."; break;
	case PACK_DONE: line = p.failed ? "Finished, but some files didn't download." : "Done: everything is on the SD card."; break;
	case PACK_NO_NETWORK: line = "Lost the connection. Check Wi-Fi and start again."; break;
	}
	fit(16, 98, 12, 288, p.state == PACK_DONE && !p.failed ? GOLD : TEXT, ALIGN_LEFT, line);
	if (p.state != PACK_IDLE) {
		megabytes(a, sizeof a, p.bytes);
		uformat(t, sizeof t, "%d of %d checked, %s downloaded", p.done, p.total, a);
		fit(16, 116, 12, 288, MUTED, ALIGN_LEFT, t);
		uformat(t, sizeof t, "New %d, already saved %d", p.fetched, p.saved);
		if (p.failed) uformat(t + strlen(t), sizeof t - strlen(t), ", failed %d", p.failed);
		fit(16, 132, 12, 288, MUTED, ALIGN_LEFT, t);
	}

	const char *go = busy ? (p.state == PACK_STOPPING ? "Stopping..." : "Stop") :
		p.state == PACK_STOPPED || p.state == PACK_NO_NETWORK || (p.state == PACK_DONE && p.failed) ? "Start again" :
		p.state == PACK_DONE ? "Check again" : "Start download";
	labeled(ui, ACT_PACK_GO, 0, p.state != PACK_STOPPING, 40, 156, 240, 36, busy ? 0xC97A4FFF : 0x4E9A3CFF, WHITE, 16, go);
	labeled(ui, ACT_BACK, 0, true, 4, 208, 90, 28, BUTTON, BLACK, 13, "Back");

	g_screen(0);
	backdrop(TOP_W, 20);
	float y = 28;
	g_text(10, y, 16, WHITE, ALIGN_LEFT, "Offline download");
	y += 24;
	y = wrap(10, y, 13, 380, TEXT, "Saves every Pokemon sprite and animation, cry, battle track and background "
		"from play.pokemonshowdown.com to the SD card, so offline battles show and play everything. "
		"Normally each one downloads the first time it's needed.", 5) + 8;
	y = wrap(10, y, 13, 380, TEXT, "Files already saved are skipped, so stopping and starting again loses nothing. "
		"Keep the 3DS open: closing it pauses Wi-Fi.", 3) + 8;
	if (shiny) y = wrap(10, y, 13, 380, MUTED, "Shinies roughly double the download. Without them, a shiny "
		"still appears: it downloads when first seen.", 3) + 8;
	else y = wrap(10, y, 13, 380, MUTED, "Shiny sprites are left out: they download when first seen.", 2) + 8;
	if (p.state == PACK_DONE && p.missing) {
		uformat(t, sizeof t, "%d files aren't on the site (some Pokemon have no animation or back sprite); "
			"the app uses another sprite for those.", p.missing);
		wrap(10, y, 12, 380, MUTED, t, 3);
	}
	g_screen(1);
}

void social_draw(UI *ui, PSClient *c) {
	backdrop(BOT_W, 0);
	if (ui->view == VIEW_CONVO) { draw_convo(ui, c); return; }
	if (ui->view == VIEW_BACKGROUNDS) { draw_backgrounds(ui); return; }
	if (ui->view == VIEW_PACK) { draw_pack(ui); return; }
	tabs(ui, c);
	if (ui->social_tab == 0) draw_friends(ui, c);
	else if (ui->social_tab == 1) draw_messages(ui, c);
	else draw_watch(ui, c);
}

/* a short notice on the top screen when a message or challenge arrives */
void banner_draw(UI *ui) {
	uint32_t now = ps_now_ms();
	if (!ui->banner[0] || (int32_t)(now - ui->banner_until) >= 0) return;
	g_screen(0);
	g_rect(30, 22, TOP_W - 60, 24, 0x2A1F45F0);
	g_rect(30, 44, TOP_W - 60, 2, GOLD);
	fit(TOP_W / 2, 27, 12, TOP_W - 72, WHITE, ALIGN_CENTER, ui->banner);
	g_screen(1);
}

/* ---------------- input ---------------- */

static void refresh(UI *ui, PSClient *c) {
	if (!c->connected) return;
	if (ui->social_tab == 0) { ps_friends_refresh(c); ui->friends_asked = ps_now_ms(); }
	if (ui->social_tab == 2) {
		const PSFormat *f = ps_format(c, ui->format);
		ps_list_battles(c, ui->watch_all || !f ? "" : f->id, 0);
		ui->rooms_asked = ps_now_ms();
	}
}

void social_sync(UI *ui, PSClient *c) {
	/* banners for new messages and challenges */
	int unread = ps_unread(c);
	if (unread > ui->last_unread) {
		for (int i = 0; i < c->nconvos; i++) {
			PSConvo *cv = &c->convos[i];
			if (!cv->unread || !cv->count) continue;
			if (ui->view == VIEW_CONVO && !strcasecmp(cv->user, ui->convo_user)) { cv->unread = 0; continue; }
			uformat(ui->banner, sizeof ui->banner, "%s: %s", cv->user, cv->lines[cv->count - 1]);
			ui->banner_until = ps_now_ms() + 4000;
		}
	}
	ui->last_unread = ps_unread(c);
	if (c->challenger[0] && strcmp(c->challenger, ui->last_challenger)) {
		const PSFormat *f = ps_format(c, c->challenge_format);
		uformat(ui->banner, sizeof ui->banner, "%s challenges you: %s", c->challenger, f ? f->name : c->challenge_format);
		ui->banner_until = ps_now_ms() + 5000;
	}
	snprintf(ui->last_challenger, sizeof ui->last_challenger, "%s", c->challenger);
	/* keep the friends list's online dots fresh while it's open */
	if (ui->view == VIEW_SOCIAL && ui->social_tab == 0 && c->connected && ps_now_ms() - ui->friends_asked > 30000) refresh(ui, c);
	if (!c->connected && (ui->view == VIEW_SOCIAL || ui->view == VIEW_CONVO)) ui->view = VIEW_MAIN;
}

void social_back(UI *ui) {
	ui->view = ui->view == VIEW_CONVO ? VIEW_SOCIAL : ui->view == VIEW_BACKGROUNDS || ui->view == VIEW_PACK ? VIEW_SETTINGS : VIEW_MAIN;
	ui->page = 0;
	ui->cursor = 0;
}

UINeed social_activate(UI *ui, PSClient *c, UIButton b) {
	switch (b.act) {
	case ACT_SOCIAL:
		ui->view = VIEW_SOCIAL;
		ui->page = 0;
		if (b.arg >= 0 && b.arg <= 2) ui->social_tab = b.arg;
		else if (ps_unread(c)) ui->social_tab = 1;
		refresh(ui, c);
		break;
	case ACT_SOCIAL_TAB: ui->social_tab = b.arg; ui->page = 0; refresh(ui, c); break;
	case ACT_REFRESH: refresh(ui, c); break;
	case ACT_FRIEND_ROW: if (b.arg < c->nfriends) open_convo(ui, c, c->friends[b.arg].name); break;
	case ACT_CONVO: if (b.arg < c->nconvos) open_convo(ui, c, c->convos[b.arg].user); break;
	case ACT_REQUEST_ACCEPT: if (b.arg < c->nrequests) ps_friend(c, "accept", c->friend_requests[b.arg]); break;
	case ACT_REQUEST_REJECT: if (b.arg < c->nrequests) ps_friend(c, "reject", c->friend_requests[b.arg]); break;
	case ACT_ADD_FRIEND: ask(ui, ASK_ADD_FRIEND, "Friend's username", 18); return UI_NEED_TEXT;
	case ACT_NEW_PM: ask(ui, ASK_PM_USER, "Message who?", 18); return UI_NEED_TEXT;
	case ACT_REPLY: ask(ui, ASK_PM, "Message", 200); return UI_NEED_TEXT;
	case ACT_QUICK: ps_pm(c, ui->convo_user, QUICK[b.arg]); break;
	case ACT_PM_FRIEND: ps_friend(c, is_friend(c, ui->convo_user) ? "remove" : "add", ui->convo_user); break;
	case ACT_PM_WATCH:
		ps_user_battles(c, ui->convo_user);
		ui->rooms_asked = ps_now_ms();
		ui->view = VIEW_SOCIAL;
		ui->social_tab = 2;
		ui->page = 0;
		break;
	case ACT_PM_CHALLENGE: {
		/* the lobby's format and team; a team format without a team goes to the team list first */
		const PSFormat *f = ps_format(c, ui->format);
		if (f && f->need_team && ui->team < 0) {
			ui->challenge_pending = true;
			ui->view = VIEW_TEAMS;
			ui->teams_manage = false;
			ui->page = 0;
			break;
		}
		ps_challenge(c, ui->convo_user, ui->format, f && f->need_team ? ui->teams[ui->team].packed : NULL);
		break;
	}
	case ACT_PM_ACCEPT: {
		const PSFormat *f = ps_format(c, c->challenge_format);
		if (f && f->need_team) { ui->view = VIEW_TEAMS; ui->teams_manage = false; ui->accepting = true; ui->page = 0; }
		else { ps_accept(c, NULL); ui->view = VIEW_MAIN; }
		break;
	}
	case ACT_PM_REJECT: ps_reject(c); break;
	case ACT_WATCH_ALL: ui->watch_all = !ui->watch_all; ui->page = 0; refresh(ui, c); break;
	case ACT_WATCH_SEARCH: ask(ui, ASK_WATCH_USER, "Whose battles?", 18); return UI_NEED_TEXT;
	case ACT_WATCH_ROOM:
		if (b.arg < c->nrooms) { ps_watch(c, c->rooms[b.arg].room); ui->view = VIEW_MAIN; ui->show_log = false; }
		break;
	case ACT_BACKGROUND: ui->view = VIEW_BACKGROUNDS; ui->page = 0; ui->cursor = 0; break;
	case ACT_PACK: ui->view = VIEW_PACK; ui->cursor = 0; break;
	case ACT_PACK_SHINY: ui->settings.pack_shiny = !ui->settings.pack_shiny; ui->settings_changed = true; break;
	case ACT_PACK_GO: {
		PackState s = pack_status().state;
		if (s == PACK_RUNNING) pack_stop();
		else if (s != PACK_STOPPING && !pack_start(ui->settings.pack_shiny))
		{
			snprintf(ui->banner, sizeof ui->banner, "Couldn't start the download.");
			ui->banner_until = ps_now_ms() + 3000;
		}
		break;
	}
	case ACT_PICK_BG:
		snprintf(ui->settings.background, sizeof ui->settings.background, "%s", b.arg < 0 ? "" : BACKGROUNDS[b.arg]);
		ui->settings_changed = true;
		break;
	case ACT_PAGE: ui->page += b.arg; break;
	default: break;
	}
	return UI_DONE;
}

void social_text_done(UI *ui, PSClient *c, const char *text) {
	switch (ui->ask.kind) {
	case ASK_PM: ps_pm(c, ui->convo_user, text); break;
	case ASK_PM_USER: if (text[0]) open_convo(ui, c, text); break;
	case ASK_ADD_FRIEND: if (text[0]) ps_friend(c, "add", text); break;
	case ASK_WATCH_USER:
		if (text[0]) { ps_user_battles(c, text); ui->rooms_asked = ps_now_ms(); ui->page = 0; }
		break;
	default: break;
	}
}
