#include "ps.h"
#include "anims.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <unistd.h>
#include <jansson.h>

#define LOGIN_URL "https://play.pokemonshowdown.com/api/"
#define MAX_MESSAGE (2u * 1024 * 1024)

static void copy(char *dst, size_t n, const char *src) { snprintf(dst, n, "%s", src ? src : ""); }
#define COPY(d, s) copy(d, sizeof(d), s)

void ps_toid(const char *in, char *out, size_t n) {
	size_t j = 0;
	for (; *in && j + 1 < n; in++)
		if (isascii((unsigned char)*in) && isalnum((unsigned char)*in)) out[j++] = (char)tolower((unsigned char)*in);
	out[j] = 0;
}

static bool same_user(const char *a, const char *b) {
	char x[PS_NAME], y[PS_NAME];
	ps_toid(a, x, sizeof x);
	ps_toid(b, y, sizeof y);
	return !strcmp(x, y);
}

void ps_log(PSClient *c, const char *fmt, ...) {
	char *line = c->log[c->log_count % PS_LOG_LINES];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, PS_LOG_WIDTH, fmt, ap);
	va_end(ap);
	/* the console is ASCII only, and server text must not inject escape codes */
	char *w = line;
	for (const unsigned char *r = (const unsigned char *)line; *r; r++) {
		if (r[0] == 0xC3 && r[1] == 0xA9) { *w++ = 'e'; r++; }
		else if (*r >= 0x80) { if ((*r & 0xC0) != 0x80) *w++ = '?'; }
		else if (*r >= 32 && *r != 127) *w++ = (char)*r;
	}
	*w = 0;
	c->log_count++;
}

void ps_init(PSClient *c, const char *cafile) {
	memset(c, 0, sizeof *c);
	COPY(c->cafile, cafile);
	srand((unsigned)time(NULL));
}

bool ps_is_local(const PSClient *c) { return c->local_room[0] && !strcmp(c->battle.room, c->local_room); }
bool ps_battle_live(const PSClient *c) { return c->battle.room[0] && (c->connected || ps_is_local(c)); }

void ps_disconnect(PSClient *c) {
	if (c->ws) curl_easy_cleanup(c->ws);
	c->ws = NULL;
	c->connected = c->named = c->searching = false;
	c->challstr[0] = c->challenger[0] = 0;
	c->rx_len = c->msg_len = 0;
	if (ps_is_local(c)) return;   /* losing Wi-Fi doesn't end an offline battle */
	memset(&c->battle, 0, sizeof c->battle);
	c->queue_len = 0;
	c->queue_lines = 0;
	free(c->deferred_request);
	c->deferred_request = NULL;
	c->anim.kind = ANIM_NONE;
}

void ps_free(PSClient *c) {
	ps_disconnect(c);
	free(c->rx);
	free(c->msg);
	free(c->formats);
	free(c->queue);
}

static void set_tls(const PSClient *c, CURL *h) {
	if (c->cafile[0]) curl_easy_setopt(h, CURLOPT_CAINFO, c->cafile);
	curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 20L);
}

/* ---------------- websocket ---------------- */

static bool raw_send(PSClient *c, const void *data, size_t len) {
	const char *p = data;
	time_t start = time(NULL);
	while (len) {
		size_t n = 0;
		CURLcode r = curl_easy_send(c->ws, p, len, &n);
		if (r == CURLE_AGAIN) {
			if (time(NULL) - start > 15) return false;
			usleep(5000);
			continue;
		}
		if (r != CURLE_OK) return false;
		p += n;
		len -= n;
	}
	return true;
}

static bool send_frame(PSClient *c, int opcode, const void *data, size_t len) {
	if (!c->ws || len > 0xFFFF) return false;
	unsigned char *f = malloc(len + 8);
	if (!f) return false;
	size_t h = 0;
	f[h++] = (unsigned char)(0x80 | opcode);
	if (len < 126) f[h++] = (unsigned char)(0x80 | len);
	else {
		f[h++] = 0x80 | 126;
		f[h++] = (unsigned char)(len >> 8);
		f[h++] = (unsigned char)len;
	}
	unsigned char *mask = f + h;
	for (int i = 0; i < 4; i++) mask[i] = (unsigned char)(rand() >> 7);
	h += 4;
	for (size_t i = 0; i < len; i++) f[h + i] = ((const unsigned char *)data)[i] ^ mask[i & 3];
	bool ok = raw_send(c, f, h + len);
	free(f);
	return ok;
}

static void lost(PSClient *c, const char *why) {
	ps_disconnect(c);
	ps_log(c, "Disconnected: %s", why);
}

bool ps_send(PSClient *c, const char *room, const char *text) {
	if (c->local_room[0] && room && !strcmp(room, c->local_room) && c->local_send) return c->local_send(c->local_data, text);
	if (!c->connected) return false;
	size_t cap = strlen(text) + (room ? strlen(room) : 0) + 2;
	char *buf = malloc(cap);
	if (!buf) return false;
	int n = snprintf(buf, cap, "%s|%s", room ? room : "", text);
	bool ok = n > 0 && n <= 0xFFFF && send_frame(c, 1, buf, (size_t)n);
	free(buf);
	if (!ok) lost(c, "send failed");
	return ok;
}

static bool grow(unsigned char **buf, size_t *cap, size_t need) {
	if (need <= *cap) return true;
	if (need > MAX_MESSAGE + 65536) return false;
	size_t n = *cap ? *cap : 8192;
	while (n < need) n *= 2;
	unsigned char *p = realloc(*buf, n);
	if (!p) return false;
	*buf = p;
	*cap = n;
	return true;
}

bool ps_connect(PSClient *c, const char *url) {
	ps_disconnect(c);
	const char *host = strstr(url, "://");
	if (!host) return false;
	host += 3;
	const char *path = strchr(host, '/');
	if (!path) return false;

	c->ws = curl_easy_init();
	if (!c->ws) return false;
	set_tls(c, c->ws);
	curl_easy_setopt(c->ws, CURLOPT_URL, url);
	curl_easy_setopt(c->ws, CURLOPT_CONNECT_ONLY, 1L);
	curl_easy_setopt(c->ws, CURLOPT_SSL_ENABLE_ALPN, 0L); /* WebSocket needs HTTP/1.1 */
	CURLcode r = curl_easy_perform(c->ws);
	if (r != CURLE_OK) { lost(c, curl_easy_strerror(r)); return false; }

	static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	char key[25];
	for (int i = 0; i < 21; i++) key[i] = b64[(rand() >> 5) & 63];
	key[21] = "AQgw"[(rand() >> 5) & 3];
	strcpy(key + 22, "==");

	char req[512];
	snprintf(req, sizeof req,
		"GET %s HTTP/1.1\r\nHost: %.*s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
		"Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\nUser-Agent: PMSD3ds/1.0\r\n\r\n",
		path, (int)(path - host), host, key);
	if (!raw_send(c, req, strlen(req))) { lost(c, "handshake send failed"); return false; }

	time_t start = time(NULL);
	while (time(NULL) - start <= 20) {
		if (!grow(&c->rx, &c->rx_cap, c->rx_len + 4097)) break;
		size_t n = 0;
		r = curl_easy_recv(c->ws, c->rx + c->rx_len, 4096, &n);
		if (r == CURLE_AGAIN) { usleep(10000); continue; }
		if (r != CURLE_OK || !n) break;
		c->rx_len += n;
		c->rx[c->rx_len] = 0;
		char *end = strstr((char *)c->rx, "\r\n\r\n");
		if (!end) continue;
		if (strncmp((char *)c->rx, "HTTP/1.1 101", 12)) break;
		size_t used = (size_t)(end + 4 - (char *)c->rx);
		memmove(c->rx, c->rx + used, c->rx_len - used);
		c->rx_len -= used;
		c->connected = true;
		c->last_rx = c->last_ping = time(NULL);
		ps_log(c, "Connected.");
		return true;
	}
	lost(c, "server refused the WebSocket handshake");
	return false;
}

static void process_frames(PSClient *c) {
	size_t off = 0;
	while (c->connected && c->rx_len - off >= 2) {
		unsigned char *f = c->rx + off;
		size_t avail = c->rx_len - off, h = 2;
		int fin = f[0] & 0x80, op = f[0] & 0x0F;
		unsigned long long len = f[1] & 0x7F;
		if (f[1] & 0x80) { lost(c, "protocol error"); return; }
		if (len == 126) {
			if (avail < 4) break;
			len = ((unsigned)f[2] << 8) | f[3];
			h = 4;
		} else if (len == 127) {
			if (avail < 10) break;
			len = 0;
			for (int i = 0; i < 8; i++) len = (len << 8) | f[2 + i];
			h = 10;
		}
		if (len > MAX_MESSAGE) { lost(c, "message too large"); return; }
		if (avail < h + len) break;
		unsigned char *p = f + h;
		off += h + (size_t)len;
		if (op == 8) {
			char why[96] = "server closed the connection";
			if (len >= 2) snprintf(why, sizeof why, "server closed the connection (%u %.*s)",
				(unsigned)(p[0] << 8 | p[1]), (int)(len > 60 ? 58 : len - 2), (const char *)p + 2);
			lost(c, why);
			return;
		}
		if (op == 9) { send_frame(c, 10, p, len < 126 ? (size_t)len : 0); continue; }
		if (op == 10) continue;
		if (op == 1) c->msg_len = 0;
		if (c->msg_len + len > MAX_MESSAGE || !grow(&c->msg, &c->msg_cap, c->msg_len + (size_t)len + 1)) {
			lost(c, "out of memory");
			return;
		}
		memcpy(c->msg + c->msg_len, p, (size_t)len);
		c->msg_len += (size_t)len;
		if (fin) {
			c->msg[c->msg_len] = 0;
			c->msg_len = 0;
			ps_handle_message(c, (char *)c->msg);
		}
	}
	/* a handler may have disconnected, which resets rx_len */
	if (c->connected && off) {
		memmove(c->rx, c->rx + off, c->rx_len - off);
		c->rx_len -= off;
	}
}

static uint32_t step_ms; /* how long the line being shown should stay on screen */
static void parse_request(PSClient *c, const char *text);
static void handle_line(PSClient *c, const char *room, char *line, bool queued);

bool ps_animating(const PSClient *c) {
	return c->queue_len || c->deferred_request || (int32_t)(ps_now_ms() - c->busy_until) < 0;
}

/* shows queued battle lines one at a time, each for as long as its animation takes */
static void run_queue(PSClient *c) {
	uint32_t now = ps_now_ms();
	/* a reconnect replays the whole battle: skip straight to the end */
	bool rush = c->queue_lines > 40 || !c->anim_speed;
	while (c->queue_len) {
		if (!rush && (int32_t)(now - c->busy_until) < 0) return;
		size_t n = strlen(c->queue) + 1;
		char line[16384], room[96];
		snprintf(line, sizeof line, "%s", c->queue);
		memmove(c->queue, c->queue + n, c->queue_len - n);
		c->queue_len -= n;
		c->queue_lines--;
		snprintf(room, sizeof room, "%s", c->battle.room);
		int logged = c->log_count;
		step_ms = 0;
		handle_line(c, room, line, true);
		if (!c->anim_speed) continue;
		if (!step_ms && c->log_count != logged) step_ms = 200u * 100u / (uint32_t)c->anim_speed;
		c->busy_until = now + (rush ? 0 : step_ms);
		if (rush) c->anim.kind = ANIM_NONE;
	}
	if (c->deferred_request && (rush || (int32_t)(now - c->busy_until) >= 0)) {
		char *r = c->deferred_request;
		c->deferred_request = NULL;
		if (c->battle.room[0]) parse_request(c, r);
		free(r);
	}
}

void ps_poll(PSClient *c) {
	if (c->local_room[0] && c->local_poll) c->local_poll(c->local_data);
	run_queue(c);
	if (!c->connected) return;
	process_frames(c);
	for (int i = 0; i < 32 && c->connected; i++) {
		if (!grow(&c->rx, &c->rx_cap, c->rx_len + 4096)) { lost(c, "out of memory"); return; }
		size_t n = 0;
		CURLcode r = curl_easy_recv(c->ws, c->rx + c->rx_len, 4096, &n);
		if (r == CURLE_AGAIN) break;
		if (r != CURLE_OK || !n) { lost(c, r ? curl_easy_strerror(r) : "connection closed"); return; }
		c->rx_len += n;
		c->last_rx = time(NULL);
		process_frames(c);
	}
	if (!c->connected) return;
	time_t now = time(NULL);
	if (now - c->last_rx > 120) lost(c, "connection timed out");
	else if (now - c->last_rx > 45 && now - c->last_ping > 20) {
		c->last_ping = now;
		if (!send_frame(c, 9, "", 0)) lost(c, "send failed");
	}
	run_queue(c);
}

/* ---------------- login ---------------- */

typedef struct { char *data; size_t len; } Buf;

static size_t on_http(char *p, size_t s, size_t n, void *u) {
	Buf *b = u;
	size_t add = s * n;
	if (b->len + add > 65536) return 0;
	char *d = realloc(b->data, b->len + add + 1);
	if (!d) return 0;
	memcpy(d + b->len, p, add);
	b->data = d;
	b->len += add;
	d[b->len] = 0;
	return add;
}

/* keeps the "sid" cookie the login server sets after a password login */
static size_t on_header(char *p, size_t s, size_t n, void *u) {
	PSClient *c = u;
	size_t len = s * n;
	if (len > 12 && !strncasecmp(p, "Set-Cookie:", 11)) {
		char line[1024];
		snprintf(line, sizeof line, "%.*s", (int)(len < 1023 ? len : 1023), p);
		char *v = strstr(line, "sid=");
		if (v && (v == line + 12 || v[-1] == ' ' || v[-1] == ';')) {
			v += 4;
			v[strcspn(v, ";\r\n")] = 0;
			int out = 0;
			char *raw = curl_easy_unescape(NULL, v, 0, &out);
			/* "name,session,secret"; an emptied cookie means logged out */
			if (raw && strchr(raw, ',') && raw[0] != ',') COPY(c->session, raw);
			curl_free(raw);
		}
	}
	return len;
}

static char *http_post(PSClient *c, const char *action, const char *body) {
	CURL *h = curl_easy_init();
	if (!h) return NULL;
	Buf b = {0};
	char url[256];
	snprintf(url, sizeof url, "%s%s", c->login_url[0] ? c->login_url : LOGIN_URL, action);
	set_tls(c, h);
	curl_easy_setopt(h, CURLOPT_URL, url);
	curl_easy_setopt(h, CURLOPT_POSTFIELDS, body);
	curl_easy_setopt(h, CURLOPT_TIMEOUT, 30L);
	curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, on_http);
	curl_easy_setopt(h, CURLOPT_WRITEDATA, &b);
	curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, on_header);
	curl_easy_setopt(h, CURLOPT_HEADERDATA, c);
	CURLcode r = curl_easy_perform(h);
	curl_easy_cleanup(h);
	if (r != CURLE_OK) {
		ps_log(c, "Login server error: %s", curl_easy_strerror(r));
		free(b.data);
		return NULL;
	}
	return b.data;
}

/* the reply starts with ']' before its JSON */
static json_t *reply_json(const char *res) {
	return json_loads(res[0] == ']' ? res + 1 : res, JSON_DECODE_ANY, NULL);
}

static bool finish_login(PSClient *c, const char *name, const char *assertion) {
	if (!assertion) return false;
	if (!strcmp(assertion, ";")) { ps_log(c, "That name is registered. Enter its password."); return false; }
	if (!strncmp(assertion, ";;", 2)) { ps_log(c, "%s", assertion + 2); return false; }
	if (assertion[0] == '<' || !assertion[0]) { ps_log(c, "Unexpected login reply."); return false; }
	char cmd[2000];
	int n = snprintf(cmd, sizeof cmd, "/trn %s,0,%s", name, assertion);
	return n > 0 && n < (int)sizeof cmd && ps_send(c, "", cmd);
}

static bool login_ready(PSClient *c) {
	if (!c->connected || !c->challstr[0]) { ps_log(c, "Not ready to log in yet."); return false; }
	return true;
}

bool ps_login(PSClient *c, const char *name, const char *password) {
	if (!login_ready(c)) return false;
	char id[PS_NAME];
	ps_toid(name, id, sizeof id);
	if (!id[0] || strlen(name) > 18 || strpbrk(name, "|,;")) { ps_log(c, "Invalid username."); return false; }
	bool has_pass = password && password[0];
	c->session[0] = 0;

	char *en = curl_easy_escape(NULL, has_pass ? name : id, 0);
	char *ec = curl_easy_escape(NULL, c->challstr, 0);
	char *ep = has_pass ? curl_easy_escape(NULL, password, 0) : NULL;
	char body[4096];
	if (has_pass) snprintf(body, sizeof body, "name=%s&pass=%s&challstr=%s", en, ep ? ep : "", ec);
	else snprintf(body, sizeof body, "userid=%s&challstr=%s", en, ec);
	curl_free(en);
	curl_free(ec);
	curl_free(ep);

	char *res = http_post(c, has_pass ? "login" : "getassertion", body);
	memset(body, 0, sizeof body);
	if (!res) return false;
	json_t *root = reply_json(res);
	const char *assertion = NULL;
	if (has_pass) {
		assertion = json_string_value(json_object_get(root, "assertion"));
		if (!assertion) {
			const char *err = json_string_value(json_object_get(root, "actionerror"));
			ps_log(c, "Login failed: %s", err ? err : "wrong username or password");
		}
	} else if (json_is_object(root)) {
		const char *err = json_string_value(json_object_get(root, "actionerror"));
		ps_log(c, "Login failed: %s", err ? err : "unexpected reply");
	} else assertion = json_is_string(root) ? json_string_value(root) : res[0] == ']' ? res + 1 : res;
	bool ok = finish_login(c, name, assertion);
	if (!ok) c->session[0] = 0;
	json_decref(root);
	free(res);
	return ok;
}

bool ps_login_session(PSClient *c, const char *session) {
	if (!session[0] || !login_ready(c)) return false;
	char *es = curl_easy_escape(NULL, session, 0);
	char *ec = curl_easy_escape(NULL, c->challstr, 0);
	char body[4096];
	snprintf(body, sizeof body, "sid=%s&challstr=%s", es ? es : "", ec ? ec : "");
	curl_free(es);
	curl_free(ec);
	char *res = http_post(c, "upkeep", body);
	memset(body, 0, sizeof body);
	if (!res) return false;
	json_t *root = reply_json(res);
	const char *name = json_string_value(json_object_get(root, "username"));
	const char *assertion = json_string_value(json_object_get(root, "assertion"));
	bool ok = false;
	if (json_is_true(json_object_get(root, "loggedin")) && name && assertion) ok = finish_login(c, name, assertion);
	else ps_log(c, "Saved login has expired. Log in again.");
	json_decref(root);
	free(res);
	return ok;
}

void ps_logout_session(PSClient *c, const char *session) {
	char user[PS_NAME], id[PS_NAME];
	snprintf(user, sizeof user, "%.*s", (int)strcspn(session, ","), session);
	ps_toid(user, id, sizeof id);
	if (!id[0]) return;
	char *es = curl_easy_escape(NULL, session, 0);
	char body[1024];
	snprintf(body, sizeof body, "sid=%s&userid=%s", es ? es : "", id);
	curl_free(es);
	free(http_post(c, "logout", body));
	if (c->connected) ps_send(c, "", "/logout");
}

/* ---------------- lobby actions ---------------- */

const PSFormat *ps_format(const PSClient *c, const char *id) {
	for (int i = 0; i < c->nformats; i++)
		if (!strcmp(c->formats[i].id, id)) return &c->formats[i];
	return NULL;
}

static void use_team(PSClient *c, const char *team) {
	if (!team || !team[0]) { ps_send(c, "", "/utm null"); return; }
	size_t n = strlen(team) + 8;
	char *cmd = malloc(n);
	if (!cmd) return;
	snprintf(cmd, n, "/utm %s", team);
	ps_send(c, "", cmd);
	free(cmd);
}

void ps_search(PSClient *c, const char *format, const char *team) {
	char cmd[96];
	snprintf(cmd, sizeof cmd, "/search %s", format);
	use_team(c, team);
	ps_send(c, "", cmd);
}
void ps_cancel_search(PSClient *c) { ps_send(c, "", "/cancelsearch"); }
void ps_challenge(PSClient *c, const char *user, const char *format, const char *team) {
	char cmd[160];
	if (strpbrk(user, "|,")) return;
	snprintf(cmd, sizeof cmd, "/challenge %s, %s", user, format);
	use_team(c, team);
	if (ps_send(c, "", cmd)) ps_log(c, "Challenging %s...", user);
}
void ps_accept(PSClient *c, const char *team) {
	if (!c->challenger[0]) return;
	char cmd[96];
	snprintf(cmd, sizeof cmd, "/accept %s", c->challenger);
	use_team(c, team);
	ps_send(c, "", cmd);
	c->challenger[0] = 0;
}
void ps_reject(PSClient *c) {
	if (!c->challenger[0]) return;
	char cmd[96];
	snprintf(cmd, sizeof cmd, "/reject %s", c->challenger);
	ps_send(c, "", cmd);
	c->challenger[0] = 0;
}

void ps_leave_battle(PSClient *c) {
	if (!c->battle.room[0]) return;
	if (ps_is_local(c)) {
		ps_send(c, c->local_room, "/leave");
		c->local_room[0] = 0;
	} else {
		char cmd[128];
		snprintf(cmd, sizeof cmd, "/leave %s", c->battle.room);
		ps_send(c, "", cmd);
	}
	memset(&c->battle, 0, sizeof c->battle);
	c->queue_len = 0;
	c->queue_lines = 0;
	free(c->deferred_request);
	c->deferred_request = NULL;
	c->anim.kind = ANIM_NONE;
}

/* ---------------- protocol ---------------- */

uint32_t ps_now_ms(void) {
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (uint32_t)tv.tv_sec * 1000u + (uint32_t)(tv.tv_usec / 1000);
}

static void event(PSClient *c, PSEvent ev, const char *arg) {
	if (c->on_event) c->on_event(c->event_data, ev, arg ? arg : "");
}


static void animate(PSClient *c, PSAnimKind kind, int half, int slot, int th, int ts, uint32_t ms) {
	if (!c->anim_speed) return;
	ms = ms * 100u / (uint32_t)c->anim_speed;
	c->anim = (PSAnim){.kind = kind, .half = half, .slot = slot, .target_half = th, .target_slot = ts, .start = ps_now_ms(), .length = ms, .rec = -1};
	if (ms > step_ms) step_ms = ms;
}

/* the website's own animation for something, if it has one (anims.c): who takes part as
   half/slot pairs, the user first; a single participant, or the user twice, plays on itself */
static bool play_rec(PSClient *c, const char *name, int n, const int *half, const int *slot) {
	if (!c->anim_speed || n < 1) return false;
	int id = anims_find(name);
	if (id < 0) return false;
	const PSBattle *b = &c->battle;
	int me = b->side >= 0 ? b->side % 2 : 0;
	bool near = half[0] == me;
	AnimVariant v;
	if (n == 1 || (n == 2 && half[1] == half[0] && slot[1] == slot[0])) { v = near ? AV_SELF_NEAR : AV_SELF_FAR; n = 1; }
	else if (n >= 3) { v = near ? AV_SPREAD_NEAR : AV_SPREAD_FAR; n = 3; }
	else if (half[1] != half[0]) v = near ? AV_NEAR_FAR : AV_FAR_NEAR;
	else v = near ? AV_NEAR_ALLY : AV_FAR_ALLY;
	int len = anims_duration(id, v);
	if (len < 0) return false;
	animate(c, ANIM_REC, half[0], slot[0], n > 1 ? half[1] : -1, n > 1 ? slot[1] : 0, (uint32_t)len);
	PSAnim *a = &c->anim;
	a->rec = id;
	a->variant = (int)v;
	a->nparts = n;
	a->rec_length = (uint16_t)len;
	for (int i = 0; i < n; i++) { a->part_half[i] = (int8_t)half[i]; a->part_slot[i] = (int8_t)slot[i]; }
	return true;
}

/* an identifier's half and slot ("p2a: Name" or just "p2a"); false if it isn't one */
static bool slot_of(const char *ident, int *half, int *slot) {
	if (ident[0] != 'p' || ident[1] < '1' || ident[1] > '4' || ident[2] < 'a' || ident[2] >= 'a' + PS_SLOTS) return false;
	*half = (ident[1] - '1') % 2;
	*slot = ident[2] - 'a';
	return true;
}

/* plays an animation on one Pokemon */
static bool play_on(PSClient *c, const char *name, const char *ident) {
	int h, k;
	return slot_of(ident, &h, &k) && play_rec(c, name, 1, &h, &k);
}

/* the effect after "[from] ", as an id ("move: Wrap" -> "wrap"), or "" */
static void from_id(const char *rest, char *out, size_t n) {
	const char *f = strstr(rest, "[from] ");
	out[0] = 0;
	if (!f) return;
	f += 7;
	const char *colon = strchr(f, ':'), *bar = strchr(f, '|');
	if (colon && (!bar || colon < bar)) f = colon + 1;
	char buf[48];
	snprintf(buf, sizeof buf, "%.*s", (int)strcspn(f, "|"), f);
	ps_toid(buf, out, n);
}

/* the user, its target and, for spread moves, everyone it hit */
static void play_move(PSClient *c, const char *user, const char *move, const char *target, const char *rest) {
	int half[4], slot[4], n = 0;
	if (!slot_of(user, &half[0], &slot[0])) return;
	n = 1;
	if (strstr(rest, "[notarget]")) return;
	if (!slot_of(target, &half[1], &slot[1])) { half[1] = !half[0]; slot[1] = 0; } /* no target: the website aims at the foe's first slot */
	int th = half[1], ts = slot[1];
	n = 2;
	const char *sp = strstr(rest, "[spread] ");
	if (sp && sp[9] != '.') {
		/* everyone it hit, the opposing side first: the recordings have two foes */
		int fh[4], fs[4], nf = 0;
		for (const char *t = sp + 9; *t && *t != '|' && nf < 4; t += strcspn(t, ",|"), t += *t == ',') {
			if (slot_of(t, &fh[nf], &fs[nf])) nf++;
			if (!strchr(",", *t) && *t != 'p') break;
		}
		n = 1;
		for (int pass = 0; pass < 2; pass++)
			for (int i = 0; i < nf && n < 3; i++)
				if ((fh[i] != half[0]) == !pass) { half[n] = fh[i]; slot[n] = fs[i]; n++; }
		if (n == 1) { half[1] = th; slot[1] = ts; n = 2; }
	}
	char id[40], name[48];
	const char *anim = strstr(rest, "[anim] ");
	if (anim) {
		char buf[40];
		snprintf(buf, sizeof buf, "%.*s", (int)strcspn(anim + 7, "|"), anim + 7);
		ps_toid(buf, id, sizeof id);
	} else ps_toid(move, id, sizeof id);
	snprintf(name, sizeof name, "%s", id);
	if (!play_rec(c, name, n, half, slot) && strcmp(id, "tackle")) play_rec(c, "tackle", n, half, slot);
}

static void parse_details(const char *details, char *species, size_t n, int *level, bool *shiny) {
	snprintf(species, n, "%.*s", (int)strcspn(details, ","), details);
	const char *l = strstr(details, ", L");
	if (level) *level = l ? atoi(l + 3) : 100;
	if (shiny) *shiny = strstr(details, ", shiny") != NULL;
}

static const char *str(json_t *obj, const char *key) { return json_string_value(json_object_get(obj, key)); }
static bool flag(json_t *obj, const char *key) { return json_is_true(json_object_get(obj, key)); }

static void parse_slot(PSSlot *s, json_t *a) {
	json_t *m;
	size_t i;
	json_t *z = json_object_get(a, "canZMove");
	json_t *max = json_object_get(json_object_get(a, "maxMoves"), "maxMoves");
	json_array_foreach(json_object_get(a, "moves"), i, m) {
		if (i >= PS_MAX_MOVES) break;
		PSMove *mv = &s->moves[s->nmoves++];
		COPY(mv->name, str(m, "move"));
		COPY(mv->id, str(m, "id"));
		COPY(mv->target, str(m, "target"));
		json_t *pp = json_object_get(m, "pp");
		mv->pp = pp ? (int)json_integer_value(pp) : -1;
		mv->maxpp = (int)json_integer_value(json_object_get(m, "maxpp"));
		json_t *dis = json_object_get(m, "disabled"); /* bool, or a string naming the cause */
		mv->disabled = json_is_true(dis) || json_is_string(dis);
		json_t *zm = json_array_get(z, i);
		if (json_is_object(zm)) {
			COPY(mv->zname, str(zm, "move"));
			COPY(mv->ztarget, str(zm, "target"));
			s->can_zmove = true;
		}
		json_t *xm = json_array_get(max, i);
		if (json_is_object(xm)) {
			COPY(mv->maxid, str(xm, "move"));
			COPY(mv->maxtarget, str(xm, "target"));
			mv->maxdisabled = flag(xm, "disabled");
			s->has_max = true;
		}
	}
	s->trapped = flag(a, "trapped");
	s->can_mega = flag(a, "canMegaEvo");
	s->can_megax = flag(a, "canMegaEvoX");
	s->can_megay = flag(a, "canMegaEvoY");
	s->can_ultra = flag(a, "canUltraBurst");
	s->can_dynamax = flag(a, "canDynamax");
	COPY(s->tera, str(a, "canTerastallize"));
}

static void parse_request(PSClient *c, const char *text) {
	PSBattle *b = &c->battle;
	b->spectating = false;
	json_t *root = json_loads(text, 0, NULL);
	if (!root) { ps_log(c, "Could not read the battle request."); return; }

	b->request = PS_REQ_NONE;
	b->pending = b->unsupported = false;
	b->nteam = b->nactive = b->max_chosen = 0;
	memset(b->slot, 0, sizeof b->slot);
	memset(b->force, 0, sizeof b->force);
	b->rqid = (int)json_integer_value(json_object_get(root, "rqid"));

	json_t *side = json_object_get(root, "side");
	const char *id = str(side, "id");
	if (id && id[0] == 'p' && id[1] >= '1' && id[1] <= '4') b->side = id[1] - '1';
	json_t *mons = json_object_get(side, "pokemon"), *m;
	size_t i;
	json_array_foreach(mons, i, m) {
		if (i >= PS_MAX_TEAM) break;
		PSMember *t = &b->team[b->nteam++];
		memset(t, 0, sizeof *t);
		const char *d = str(m, "details");
		parse_details(d ? d : "", t->species, sizeof t->species, NULL, &t->shiny);
		COPY(t->condition, str(m, "condition"));
		t->active = flag(m, "active");
		t->reviving = flag(m, "reviving");
		t->commanding = flag(m, "commanding");
		const char *l = d ? strstr(d, ", L") : NULL;
		t->level = l ? atoi(l + 3) : 100;
		json_t *st = json_object_get(m, "stats");
		static const char *const keys[] = {"atk", "def", "spa", "spd", "spe"};
		for (int k = 0; k < 5; k++) t->stats[k] = (int)json_integer_value(json_object_get(st, keys[k]));
		COPY(t->item, str(m, "item"));
		COPY(t->ability, str(m, "ability") ? str(m, "ability") : str(m, "baseAbility"));
		COPY(t->tera, str(m, "teraType"));
		json_t *mv;
		size_t j;
		json_array_foreach(json_object_get(m, "moves"), j, mv) if (j < 4) COPY(t->moves[j], json_string_value(mv));
	}

	json_t *active = json_object_get(root, "active");
	json_t *force = json_object_get(root, "forceSwitch");
	size_t na = json_array_size(active), nf = json_array_size(force);
	if (na > PS_SLOTS || nf > PS_SLOTS) b->unsupported = true;
	else if (flag(root, "wait")) b->request = PS_REQ_NONE;
	else if (flag(root, "teamPreview")) {
		b->request = PS_REQ_PREVIEW;
		b->max_chosen = (int)json_integer_value(json_object_get(root, "maxChosenTeamSize"));
		if (!b->max_chosen) b->max_chosen = (int)json_integer_value(json_object_get(root, "maxTeamSize"));
	} else if (nf) {
		b->request = PS_REQ_SWITCH;
		b->nactive = (int)nf;
		for (i = 0; i < nf; i++) b->force[i] = json_is_true(json_array_get(force, i));
	} else if (na) {
		b->request = PS_REQ_MOVE;
		b->nactive = (int)na;
		for (i = 0; i < na; i++) parse_slot(&b->slot[i], json_array_get(active, i));
	}
	json_decref(root);
	if (b->unsupported) ps_log(c, "This battle type isn't supported. Forfeit to leave.");
	b->pending = b->request != PS_REQ_NONE;
	ps_decision_reset(c);
	if (b->pending) event(c, PS_EV_YOUR_TURN, NULL);
}

/* "p1a: Nickname" -> side 0..3, or -1 */
static int side_of(const char *ident) {
	if (ident[0] != 'p' || ident[1] < '1' || ident[1] > '4') return -1;
	return ident[1] - '1';
}

/* the field slot an identifier such as "p3b: Name" refers to, or NULL */
static PSMon *mon_of(PSBattle *b, const char *ident) {
	int s = side_of(ident);
	if (s < 0 || ident[2] < 'a' || ident[2] >= 'a' + PS_SLOTS) return NULL;
	return &b->field[s % 2][ident[2] - 'a'];
}

static const char *who(const PSClient *c, const char *ident, char *buf, size_t n) {
	const char *colon = strchr(ident, ':');
	const char *name = colon ? colon + 1 : ident;
	while (*name == ' ') name++;
	int s = side_of(ident);
	bool foe = s >= 0 && c->battle.side >= 0 && s % 2 != c->battle.side % 2;
	if (!strcmp(c->battle.gametype, "freeforall")) foe = s >= 0 && s != c->battle.side;
	snprintf(buf, n, "%s%s", foe ? "Foe " : "", name);
	return buf;
}

/* "[from] item: Leftovers" -> "Leftovers" */
static const char *effect(const char *e) {
	const char *colon = strstr(e, ": ");
	return colon ? colon + 2 : e;
}

static const char *stat_name(const char *s) {
	static const char *k[][2] = {{"atk", "Attack"}, {"def", "Defense"}, {"spa", "Sp. Atk"},
		{"spd", "Sp. Def"}, {"spe", "Speed"}, {"accuracy", "accuracy"}, {"evasion", "evasion"}};
	for (int i = 0; i < 7; i++) if (!strcmp(s, k[i][0])) return k[i][1];
	return s;
}

static void set_status(PSMon *p, const char *status) {
	p->condition[strcspn(p->condition, " ")] = 0;
	if (status) {
		size_t len = strlen(p->condition);
		snprintf(p->condition + len, sizeof p->condition - len, " %s", status);
	}
}

/* ---- what's known about the battle: boosts, conditions, revealed sets ---- */

static bool strong_next; /* a super-effective or critical hit is about to land */

static const char *nickname(const char *ident) {
	const char *colon = strchr(ident, ':');
	const char *name = colon ? colon + 1 : ident;
	while (*name == ' ') name++;
	return name;
}

/* the record for "p2a: Nickname"; species is used to add one that hasn't been seen */
static PSKnown *known_of(PSBattle *b, const char *ident, const char *species) {
	int s = side_of(ident);
	if (s < 0) return NULL;
	const char *name = nickname(ident);
	for (int i = 0; i < b->nknown[s]; i++)
		if (!strcmp(b->known[s][i].name, name)) return &b->known[s][i];
	if (!species || b->nknown[s] >= PS_MAX_TEAM) return NULL;
	PSKnown *k = &b->known[s][b->nknown[s]++];
	memset(k, 0, sizeof *k);
	COPY(k->name, name);
	COPY(k->species, species);
	return k;
}

static int stat_index(const char *s) {
	static const char *const ids[] = {"atk", "def", "spa", "spd", "spe", "accuracy", "evasion"};
	for (int i = 0; i < 7; i++) if (!strcmp(s, ids[i])) return i;
	return -1;
}

static void list_add(char list[][24], int *n, int max, int *layers, const char *v) {
	for (int i = 0; i < *n; i++)
		if (!strcmp(list[i], v)) { if (layers) layers[i]++; return; }
	if (*n >= max) return;
	snprintf(list[*n], 24, "%s", v);
	if (layers) layers[*n] = 1;
	(*n)++;
}

static void list_remove(char list[][24], int *n, int *layers, const char *v) {
	for (int i = 0; i < *n; i++) {
		if (strcmp(list[i], v)) continue;
		memmove(list[i], list[i + 1], (size_t)(*n - i - 1) * 24);
		if (layers) memmove(&layers[i], &layers[i + 1], (size_t)(*n - i - 1) * sizeof *layers);
		(*n)--;
		return;
	}
}

static void track(PSClient *c, const char *type, const char *a1, const char *a2, const char *a3, const char *rest) {
	PSBattle *b = &c->battle;
	PSMon *p = mon_of(b, a1);
	int s = side_of(a1);
	char species[48];
	if (!strcmp(type, "switch") || !strcmp(type, "drag") || !strcmp(type, "replace")) {
		parse_details(a2, species, sizeof species, NULL, NULL);
		PSKnown *k = known_of(b, a1, species);
		if (k) {
			parse_details(a2, k->species, sizeof k->species, &k->level, &k->shiny);
			if (*a3) COPY(k->condition, a3);
		}
		if (p && strcmp(type, "replace")) {
			memset(p->boosts, 0, sizeof p->boosts);
			p->nvolatiles = 0;
			p->substitute = false;
			COPY(p->name, nickname(a1));
		}
	} else if (!strcmp(type, "detailschange")) {
		PSKnown *k = known_of(b, a1, NULL);
		if (k) parse_details(a2, k->species, sizeof k->species, NULL, NULL);
	} else if (!strcmp(type, "-damage") || !strcmp(type, "-heal") || !strcmp(type, "-sethp") ||
			!strcmp(type, "-status") || !strcmp(type, "-curestatus") || !strcmp(type, "faint")) {
		PSKnown *k = known_of(b, a1, NULL);
		/* copied from the field, which has already applied the change */
		if (k && p && !strcmp(p->name, k->name)) COPY(k->condition, p->condition);
		if (k && !strcmp(type, "faint")) { k->fainted = true; COPY(k->condition, "0 fnt"); }
		if (k && !strcmp(type, "-status") && !p) {
			k->condition[strcspn(k->condition, " ")] = 0;
			size_t len = strlen(k->condition);
			snprintf(k->condition + len, sizeof k->condition - len, " %s", a2);
		}
	} else if (!strcmp(type, "move")) {
		PSKnown *k = known_of(b, a1, NULL);
		/* moves called by other moves aren't part of the set */
		if (k && !strstr(rest, "[from]") && k->nmoves < 8) {
			bool seen = false;
			for (int i = 0; i < k->nmoves; i++) seen |= !strcmp(k->moves[i], a2);
			if (!seen) COPY(k->moves[k->nmoves++], a2);
		}
	} else if (!strcmp(type, "-item") || !strcmp(type, "-enditem")) {
		PSKnown *k = known_of(b, a1, NULL);
		if (k) { COPY(k->item, a2); k->item_gone = type[1] == 'e'; }
	} else if (!strcmp(type, "-ability")) {
		PSKnown *k = known_of(b, a1, NULL);
		if (k) COPY(k->ability, a2);
	} else if (!strcmp(type, "-terastallize")) {
		PSKnown *k = known_of(b, a1, NULL);
		if (k) COPY(k->tera, a2);
	} else if (p && (!strcmp(type, "-boost") || !strcmp(type, "-unboost") || !strcmp(type, "-setboost"))) {
		int i = stat_index(a2), v = atoi(a3);
		if (i >= 0) p->boosts[i] = type[1] == 's' ? v : p->boosts[i] + (type[1] == 'b' ? v : -v);
		if (i >= 0 && p->boosts[i] > 6) p->boosts[i] = 6;
		if (i >= 0 && p->boosts[i] < -6) p->boosts[i] = -6;
	} else if (!strcmp(type, "-clearallboost")) {
		for (int h = 0; h < 2; h++) for (int k = 0; k < PS_SLOTS; k++) memset(b->field[h][k].boosts, 0, sizeof b->field[h][k].boosts);
	} else if (p && !strcmp(type, "-clearboost")) memset(p->boosts, 0, sizeof p->boosts);
	else if (p && !strcmp(type, "-clearnegativeboost")) {
		for (int i = 0; i < 7; i++) if (p->boosts[i] < 0) p->boosts[i] = 0;
	} else if (p && (!strcmp(type, "-start") || !strcmp(type, "-end"))) {
		const char *e = effect(a2);
		if (!strcmp(e, "Substitute")) p->substitute = type[1] == 's';
		else if (strcmp(e, "Dynamax") && strncmp(e, "typechange", 10) && strncmp(e, "perish", 6)) {
			if (type[1] == 's') list_add(p->volatiles, &p->nvolatiles, PS_VOLATILES, NULL, e);
			else list_remove(p->volatiles, &p->nvolatiles, NULL, e);
		}
	} else if (s >= 0 && (!strcmp(type, "-sidestart") || !strcmp(type, "-sideend"))) {
		const char *e = effect(a2);
		if (type[6] == 't') list_add(b->conditions[s], &b->nconditions[s], PS_CONDITIONS, b->condition_layers[s], e);
		else list_remove(b->conditions[s], &b->nconditions[s], b->condition_layers[s], e);
		/* in doubles both players on a half share their side's conditions */
	} else if (!strcmp(type, "-weather")) {
		if (!strcmp(a1, "none")) b->weather[0] = 0;
		else COPY(b->weather, effect(a1));
	} else if (!strcmp(type, "-fieldstart") || !strcmp(type, "-fieldend")) {
		const char *e = effect(a1);
		if (type[6] == 's') {
			/* a new terrain replaces the old one */
			if (strstr(e, "Terrain"))
				for (int i = b->nfields - 1; i >= 0; i--) if (strstr(b->fields[i], "Terrain")) list_remove(b->fields, &b->nfields, NULL, b->fields[i]);
			list_add(b->fields, &b->nfields, 4, NULL, e);
		} else list_remove(b->fields, &b->nfields, NULL, e);
	} else if (!strcmp(type, "-supereffective") || !strcmp(type, "-crit")) strong_next = true;
}

static void battle_line(PSClient *c, const char *type, char **f, int n, const char *rest) {
	PSBattle *b = &c->battle;
	const char *a1 = n > 0 ? f[0] : "", *a2 = n > 1 ? f[1] : "", *a3 = n > 2 ? f[2] : "";
	char w[96];
	int s = side_of(a1);
	PSMon *p = mon_of(b, a1);
	who(c, a1, w, sizeof w);
	track(c, type, a1, a2, a3, rest);

	if (!strcmp(type, "request")) {
		if (!*rest) return;
		/* shown once the lines before it have played */
		if (c->anim_speed) { free(c->deferred_request); c->deferred_request = strdup(rest); }
		else parse_request(c, rest);
	}
	else if (!strcmp(type, "gametype")) COPY(b->gametype, a1);
	else if (!strcmp(type, "gen")) b->gen = atoi(a1);
	else if (!strcmp(type, "teamsize")) { if (s >= 0) b->teamsize[s] = atoi(a2); }
	else if (!strcmp(type, "clearpoke")) memset(b->npreview, 0, sizeof b->npreview);
	else if (!strcmp(type, "poke")) {
		if (s >= 0 && b->npreview[s] < PS_MAX_TEAM)
			parse_details(a2, b->preview[s][b->npreview[s]++], 48, NULL, NULL);
	} else if (!strcmp(type, "player")) {
		if (s >= 0 && *a2) snprintf(b->players[s], PS_NAME, "%s", a2);
	} else if (!strcmp(type, "switch") || !strcmp(type, "drag") || !strcmp(type, "replace") ||
			!strcmp(type, "detailschange") || !strcmp(type, "-formechange")) {
		if (!p) return;
		bool entering = !strcmp(type, "switch") || !strcmp(type, "drag");
		if (entering) { p->tera[0] = 0; p->dynamax = false; }
		p->side = s;
		if (!strcmp(type, "-formechange")) parse_details(a2, p->species, sizeof p->species, NULL, NULL);
		else parse_details(a2, p->species, sizeof p->species, &p->level, &p->shiny);
		const char *t = strstr(a2, "tera:");
		if (t) snprintf(p->tera, sizeof p->tera, "%.*s", (int)strcspn(t + 5, ","), t + 5);
		if (entering) {
			if (*a3) COPY(p->condition, a3);
			ps_log(c, "%s was sent out.", w);
			event(c, PS_EV_SWITCH, p->species);
			if (!play_on(c, "fx:summon", a1)) animate(c, ANIM_SWITCH, s % 2, a1[2] - 'a', 0, 0, 550);
		}
	} else if (!strcmp(type, "swap")) {
		int to = atoi(a2);
		if (p && to >= 0 && to < PS_SLOTS) {
			PSMon *q = &b->field[s % 2][to], tmp = *p;
			*p = *q;
			*q = tmp;
		}
	} else if (!strcmp(type, "-transform")) {
		PSMon *t = mon_of(b, a2);
		if (p && t) COPY(p->species, t->species);
		ps_log(c, "%s transformed!", w);
	} else if (!strcmp(type, "-damage") || !strcmp(type, "-heal") || !strcmp(type, "-sethp")) {
		if (p) {
			bool hurt = atoi(a2) < atoi(p->condition) || (ps_fainted(a2) && !ps_fainted(p->condition));
			COPY(p->condition, a2);
			char from[32];
			from_id(rest, from, sizeof from);
			if (type[1] == 'd' || hurt) {
				/* damage from a status or an effect has its own animation on the website */
				const char *of = strstr(rest, "[of] ");
				int ph[2], pk[2];
				bool played = false;
				if (!strcmp(from, "brn")) played = play_on(c, "status:brn", a1);
				else if (!strcmp(from, "psn") || !strcmp(from, "tox")) played = play_on(c, "status:psn", a1);
				else if (!strcmp(from, "curse") || !strcmp(from, "baddreams")) played = play_on(c, "status:cursed", a1);
				else if (!strcmp(from, "confusion")) played = play_on(c, "status:confusedselfhit", a1);
				else if (!strcmp(from, "bind") || !strcmp(from, "wrap")) played = play_on(c, "other:bound", a1);
				else if (!strcmp(from, "leechseed") && of && slot_of(of + 5, &ph[0], &pk[0]) && slot_of(a1, &ph[1], &pk[1]))
					played = play_rec(c, "other:leech", 2, ph, pk);
				if (!played) {
					animate(c, ANIM_DAMAGE, s % 2, a1[2] - 'a', 0, 0, strong_next ? 650 : 500);
					c->anim.strong = strong_next;
				}
				strong_next = false;
				if (!strstr(rest, "[from]")) event(c, PS_EV_HIT, NULL);
			} else if (!play_on(c, "other:heal", a1)) animate(c, ANIM_HEAL, s % 2, a1[2] - 'a', 0, 0, 400);
		}
		ps_log(c, "%s: %s HP %s", w, type[1] == 'd' ? "lost" : "now", a2);
	} else if (!strcmp(type, "-status") || !strcmp(type, "-curestatus")) {
		bool cure = type[1] == 'c';
		if (p) set_status(p, cure ? NULL : a2);
		if (p && !cure) {
			char st[24];
			snprintf(st, sizeof st, "status:%s", !strcmp(a2, "tox") ? "psn" : a2);
			if (strcmp(a2, "slp")) play_on(c, st, a1);
		}
		ps_log(c, "%s %s %s", w, cure ? "was cured of" : "now has", a2);
	} else if (!strcmp(type, "faint")) {
		if (p) {
			COPY(p->condition, "0 fnt");
			event(c, PS_EV_FAINT, p->species);
			if (!play_on(c, "fx:faint", a1)) animate(c, ANIM_FAINT, s % 2, a1[2] - 'a', 0, 0, 700);
		}
		if (s >= 0) b->fainted[s]++;
		ps_log(c, "%s fainted!", w);
	} else if (!strcmp(type, "move")) {
		ps_log(c, "%s used %s!", w, a2);
		int ts = side_of(a3);
		strong_next = false;
		if (p && !strstr(rest, "[still]")) {
			play_move(c, a1, a2, a3, rest);
			if (c->anim.kind != ANIM_REC || ps_now_ms() - c->anim.start > 50) { /* no recording: the simple version */
				animate(c, ANIM_MOVE, s % 2, a1[2] - 'a', ts >= 0 ? ts % 2 : -1, ts >= 0 ? a3[2] - 'a' : 0, 750);
				ps_toid(a2, c->anim.move, sizeof c->anim.move);
				c->anim.spread = strstr(rest, "[spread]") != NULL;
			}
		}
	}
	else if (!strcmp(type, "turn")) { b->turn = atoi(a1); ps_log(c, "--- Turn %d ---", b->turn); }
	else if (!strcmp(type, "-boost") || !strcmp(type, "-unboost"))
		ps_log(c, "%s: %s %s%s", w, stat_name(a2), type[1] == 'u' ? "-" : "+", a3);
	else if (!strcmp(type, "-supereffective")) ps_log(c, "It's super effective!");
	else if (!strcmp(type, "-resisted")) ps_log(c, "It's not very effective.");
	else if (!strcmp(type, "-immune")) ps_log(c, "%s is immune.", w);
	else if (!strcmp(type, "-crit")) ps_log(c, "A critical hit!");
	else if (!strcmp(type, "-miss")) ps_log(c, "%s's attack missed.", w);
	else if (!strcmp(type, "-fail")) ps_log(c, "But it failed.");
	else if (!strcmp(type, "cant")) {
		ps_log(c, "%s can't move (%s).", w, effect(a2));
		char id[24], name[32];
		ps_toid(effect(a2), id, sizeof id);
		snprintf(name, sizeof name, "status:%s", !strcmp(id, "attract") ? "attracted" : id);
		play_on(c, name, a1);
	}
	else if (!strcmp(type, "-prepare")) {
		char id[32], name[48];
		ps_toid(a2, id, sizeof id);
		snprintf(name, sizeof name, "%s:prepare", id);
		int h[2], k[2];
		if (slot_of(a1, &h[0], &k[0])) {
			int n = slot_of(a3, &h[1], &k[1]) ? 2 : 1;
			play_rec(c, name, n, h, k);
		}
	}
	else if (!strcmp(type, "-ability")) ps_log(c, "%s's ability: %s", w, a2);
	else if (!strcmp(type, "-item")) ps_log(c, "%s's item: %s", w, a2);
	else if (!strcmp(type, "-enditem")) ps_log(c, "%s lost its %s.", w, a2);
	else if (!strcmp(type, "-mega")) ps_log(c, "%s Mega Evolved!", w);
	else if (!strcmp(type, "-primal")) ps_log(c, "%s underwent Primal Reversion!", w);
	else if (!strcmp(type, "-burst")) ps_log(c, "%s used Ultra Burst!", w);
	else if (!strcmp(type, "-zpower")) ps_log(c, "%s unleashed Z-Power!", w);
	else if (!strcmp(type, "-terastallize")) {
		if (p) COPY(p->tera, a2);
		ps_log(c, "%s Terastallized into %s!", w, a2);
	} else if (!strcmp(type, "-weather")) {
		if (n < 2 || strcmp(a2, "[upkeep]")) ps_log(c, "Weather: %s", a1);
	} else if (!strcmp(type, "-fieldstart")) ps_log(c, "%s started.", effect(a1));
	else if (!strcmp(type, "-fieldend")) ps_log(c, "%s ended.", effect(a1));
	else if (!strcmp(type, "-sidestart") || !strcmp(type, "-sideend"))
		ps_log(c, "%s %s on %s's side.", effect(a2), type[6] == 't' ? "started" : "ended",
			s >= 0 && b->players[s][0] ? b->players[s] : a1);
	else if (!strcmp(type, "-start") || !strcmp(type, "-end")) {
		if (p && !strcmp(a2, "Dynamax")) p->dynamax = type[1] == 's';
		if (type[1] == 's' && !strcmp(effect(a2), "confusion") && !strstr(rest, "[silent]")) play_on(c, "status:confused", a1);
		if (type[1] == 's' && !strcmp(effect(a2), "Attract")) play_on(c, "status:attracted", a1);
		ps_log(c, "%s: %s %s.", w, effect(a2), type[1] == 's' ? "started" : "ended");
	} else if (!strcmp(type, "-activate") || !strcmp(type, "-singleturn")) {
		ps_log(c, "%s: %s", w, effect(a2));
		if (type[1] == 'a' && !strcmp(effect(a2), "confusion")) play_on(c, "status:confused", a1);
		if (type[1] == 'a' && !strcmp(effect(a2), "Attract")) play_on(c, "status:attracted", a1);
	}
	else if (!strcmp(type, "win") || !strcmp(type, "tie")) {
		b->ended = true;
		b->pending = false;
		if (type[0] == 'w') ps_log(c, "%s won the battle!", a1);
		else ps_log(c, "The battle was a tie.");
		event(c, PS_EV_BATTLE_END, type[0] == 't' ? "tie" : same_user(a1, c->username) ? "win" : "lose");
	} else if (!strcmp(type, "inactive") || !strcmp(type, "-message") || !strcmp(type, "-hint")) ps_log(c, "%s", rest);
}

static void parse_formats(PSClient *c, char *list) {
	free(c->formats);
	c->nformats = 0;
	c->formats = calloc(PS_MAX_FORMATS, sizeof *c->formats);
	if (!c->formats) return;
	char section[40] = "";
	bool want_section = false;
	for (char *e = list; e && c->nformats < PS_MAX_FORMATS;) {
		char *next = strchr(e, '|');
		if (next) *next++ = 0;
		/* ",1" announces that the following entry is a section title */
		if (!*e || (*e == ',' && isdigit((unsigned char)e[1]))) want_section = true;
		else if (*e == ',') ;
		else if (want_section) { COPY(section, e); want_section = false; }
		else {
			char *comma = strrchr(e, ',');
			int code = comma ? (int)strtol(comma + 1, NULL, 16) : 6;
			if (comma) *comma = 0;
			PSFormat *f = &c->formats[c->nformats];
			COPY(f->name, e);
			ps_toid(e, f->id, sizeof f->id);
			COPY(f->section, section);
			f->need_team = !(code & 1);
			f->search = code & 2;
			f->challenge = code & 4;
			if (code & (2 | 4)) c->nformats++;
		}
		e = next;
	}
}

static bool queue_line(PSClient *c, const char *line) {
	size_t n = strlen(line) + 1;
	if (c->queue_len + n + 1 > c->queue_cap) {
		size_t cap = c->queue_cap ? c->queue_cap * 2 : 16384;
		while (cap < c->queue_len + n + 1) cap *= 2;
		if (cap > 4u * 1024 * 1024) return false;
		char *q = realloc(c->queue, cap);
		if (!q) return false;
		c->queue = q;
		c->queue_cap = cap;
	}
	memcpy(c->queue + c->queue_len, line, n); /* stored with its terminating zero */
	c->queue_len += n;
	c->queue_lines++;
	return true;
}

static void handle_line(PSClient *c, const char *room, char *line, bool queued) {
	bool in_battle = c->battle.room[0] && !strcmp(room, c->battle.room);
	if (in_battle && !queued && c->anim_speed && strncmp(line, "|init|", 6) && strncmp(line, "|deinit", 7) &&
			strncmp(line, "|noinit", 7) && queue_line(c, line))
		return;
	if (line[0] != '|') {
		if (in_battle) ps_log(c, "%s", line);
		return;
	}
	char *type = line + 1;
	char *rest = strchr(type, '|');
	if (rest) *rest++ = 0;
	else rest = type + strlen(type);

	/* split a scratch copy into fields; `rest` stays intact for JSON and chat */
	char *dup = strdup(rest);
	if (!dup) return;
	char *f[8];
	int n = 0;
	for (char *p = dup; *rest && n < 8;) {
		f[n++] = p;
		p = strchr(p, '|');
		if (!p) break;
		*p++ = 0;
	}

	if (!strcmp(type, "challstr")) COPY(c->challstr, rest);
	else if (!strcmp(type, "formats")) parse_formats(c, rest);
	else if (!strcmp(type, "updateuser") && n >= 2) {
		const char *u = f[0];
		if (*u && !isalnum((unsigned char)*u)) u++; /* rank symbol */
		snprintf(c->username, sizeof c->username, "%.*s", (int)strcspn(u, "@"), u);
		bool named = f[1][0] == '1';
		if (named && !c->named) ps_log(c, "Logged in as %s.", c->username);
		c->named = named;
	} else if (!strcmp(type, "nametaken") && n >= 2) ps_log(c, "Name rejected: %s", f[1]);
	else if (!strcmp(type, "popup")) {
		c->popup[0] = 0;
		for (char *p = rest; p;) {
			char *next = strchr(p, '|');
			if (next) *next++ = 0;
			if (*p && strncmp(p, "html", 4) && strcmp(p, "wide")) {
				ps_log(c, "%s", p);
				size_t len = strlen(c->popup);
				snprintf(c->popup + len, sizeof c->popup - len, "%s%s", len ? "\n" : "", p);
			}
			p = next;
		}
		c->popups++;
	} else if (!strcmp(type, "updatesearch")) {
		json_t *root = json_loads(rest, 0, NULL);
		c->searching = json_array_size(json_object_get(root, "searching")) > 0;
		json_decref(root);
	} else if (!strcmp(type, "pm") && n >= 3) {
		const char *msg = f[2];
		bool mine = same_user(f[0], c->username);
		const char *other = mine ? f[1] : f[0];
		if (*other && !isalnum((unsigned char)*other)) other++; /* rank symbol */
		const char *full = rest + (msg - dup);                 /* the message with any '|' in it */
		const char *accept = strstr(full, "/friends accept ");
		if (accept) { /* a friend request, sent as a button */
			char who_req[PS_NAME];
			snprintf(who_req, sizeof who_req, "%.*s", (int)strcspn(accept + 16, "\"<&"), accept + 16);
			bool seen = false;
			for (int i = 0; i < c->nrequests; i++) seen |= same_user(c->friend_requests[i], who_req);
			if (!seen && c->nrequests < 8) { COPY(c->friend_requests[c->nrequests++], who_req); ps_log(c, "Friend request from %s.", who_req); }
		} else if (*other && strcmp(other, "~") && (msg[0] != '/' || !strncmp(msg, "//", 2) || !strncmp(msg, "/me ", 4) || !strncmp(msg, "/challenge", 10))) {
			PSConvo *cv = ps_convo(c, other, true);
			if (cv) {
				char line[200];
				if (!strncmp(msg, "/challenge", 10)) {
					const char *fmt = msg[10] == ' ' ? msg + 11 : "";
					char fid[64];
					snprintf(fid, sizeof fid, "%.*s", (int)strcspn(fmt, "|"), fmt);
					if (fid[0]) snprintf(line, sizeof line, mine ? "(you challenged them: %s)" : "(challenged you: %s)", fid);
					else snprintf(line, sizeof line, "(challenge ended)");
				} else if (!strncmp(msg, "/me ", 4)) snprintf(line, sizeof line, "* %s", msg + 4);
				else snprintf(line, sizeof line, "%s", !strncmp(full, "//", 2) ? full + 1 : full); /* "//" escapes a leading slash */
				if (cv->count == PS_CONVO_LINES) {
					memmove(cv->lines[0], cv->lines[1], sizeof cv->lines[0] * (PS_CONVO_LINES - 1));
					memmove(&cv->mine[0], &cv->mine[1], sizeof cv->mine[0] * (PS_CONVO_LINES - 1));
					cv->count--;
				}
				COPY(cv->lines[cv->count], line);
				cv->mine[cv->count++] = mine;
				cv->last = ps_now_ms();
				/* challenge notes have their own banner; only real messages count as unread */
				if (!mine && strncmp(msg, "/challenge", 10)) { cv->unread++; event(c, PS_EV_PM, other); }
			}
		}
		if (!strncmp(msg, "/challenge", 10)) {
			const char *fmt = msg[10] == ' ' ? msg + 11 : "";
			if (!mine && *fmt) {
				char id[64];
				ps_toid(fmt, id, sizeof id);
				const char *u = isalnum((unsigned char)f[0][0]) ? f[0] : f[0] + 1;
				COPY(c->challenger, u);
				COPY(c->challenge_format, id);
				ps_log(c, "%s challenged you (%s).", u, id);
				event(c, PS_EV_CHALLENGE, u);
			} else if (!mine && same_user(f[0], c->challenger)) {
				c->challenger[0] = 0;
				ps_log(c, "The challenge was withdrawn.");
			}
		} else if (!strncmp(msg, "/error ", 7)) ps_log(c, "%s", msg + 7);
		else if (!strncmp(msg, "/text ", 6)) {
			ps_log(c, "%s", msg + 6);
			if (strstr(msg, "friend")) ps_friends_refresh(c); /* accepted / removed: list changed */
		}
		else if (msg[0] != '/' && !mine) ps_log(c, "[PM] %s: %s", other, full);
	} else if (!strcmp(type, "queryresponse") && n >= 2) {
		const char *json = rest + strlen(f[0]) + 1;
		json_t *root = json_loads(json, JSON_DECODE_ANY, NULL);
		if (!strcmp(f[0], "friends")) {
			c->friends_unavailable = !json_is_array(root);
			c->nfriends = 0;
			json_t *fr;
			size_t i;
			json_array_foreach(root, i, fr) {
				if (c->nfriends >= 64) break;
				PSFriend *x = &c->friends[c->nfriends++];
				COPY(x->name, str(fr, "name"));
				COPY(x->status, str(fr, "status"));
				x->online = flag(fr, "online");
			}
			c->friends_seq++;
		} else if (!strcmp(f[0], "roomlist") || !strcmp(f[0], "userdetails")) {
			c->nrooms = 0;
			json_t *rooms = json_object_get(root, "rooms");
			const char *key;
			json_t *r;
			json_object_foreach(rooms, key, r) {
				const char *id = key;
				while (*id && !isalnum((unsigned char)*id)) id++; /* auth symbol */
				if (strncmp(id, "battle-", 7) || c->nrooms >= 100) continue;
				PSRoomInfo *x = &c->rooms[c->nrooms++];
				COPY(x->room, id);
				const char *p1 = str(r, "p1"), *p2 = str(r, "p2");
				COPY(x->p1, p1 && *p1 == ' ' ? p1 + 1 : p1);
				COPY(x->p2, p2 && *p2 == ' ' ? p2 + 1 : p2);
				x->elo = (int)json_integer_value(json_object_get(r, "minElo"));
			}
			c->rooms_seq++;
		}
		json_decref(root);
	} else if (!strcmp(type, "init")) {
		bool watching = !strcmp(room, c->watch_room);
		/* your own battle replaces one you're watching; a battle you're watching waits for yours to end */
		if (n && !strcmp(f[0], "battle") && !(watching && c->battle.room[0] && !c->battle.ended && !c->battle.spectating && !in_battle) &&
				(!c->battle.room[0] || c->battle.ended || c->battle.spectating || in_battle)) {
			if (c->battle.room[0] && !in_battle) ps_leave_battle(c);
			memset(&c->battle, 0, sizeof c->battle);
			c->queue_len = 0;
			c->queue_lines = 0;
			free(c->deferred_request);
			c->deferred_request = NULL;
			COPY(c->battle.room, room);
			c->battle.spectating = watching;
			c->battle.side = -1;
			c->battle.gen = 9;
			COPY(c->battle.gametype, "singles");
			c->challenger[0] = 0;
			ps_log(c, "Battle started!");
			event(c, PS_EV_BATTLE_START, room);
		}
	} else if (in_battle && (!strcmp(type, "deinit") || !strcmp(type, "noinit"))) {
		memset(&c->battle, 0, sizeof c->battle);
	} else if (in_battle && (!strcmp(type, "c") || !strcmp(type, "chat") || !strcmp(type, "c:"))) {
		int u = type[1] == ':' ? 1 : 0;
		const char *p = rest;
		for (int i = 0; i <= u && p; i++) { p = strchr(p, '|'); if (p) p++; }
		if (p && n > u && p[0] != '/') ps_log(c, "%s: %s", f[u], p);
	} else if (!strcmp(type, "error")) {
		ps_log(c, "%s", rest);
		/* the old request is still open after an invalid choice */
		/* the request is still open after a rejected choice, unless the turn already moved on;
		   only once per request, so a choice the server keeps refusing can't loop */
		/* "[Unavailable choice]" (a move it didn't know was disabled) is followed by a fresh request instead */
		bool rejected = !strncmp(rest, "[Invalid choice]", 16);
		/* a corrected request waiting to be shown replaces the old one */
		if (in_battle && rejected && !strstr(rest, "too late") && !c->battle.ended && c->battle.request && !c->deferred_request &&
				c->battle.retried_rqid != c->battle.rqid + 1) {
			c->battle.retried_rqid = c->battle.rqid + 1;
			c->battle.pending = true;
			ps_decision_reset(c);
		}
	} else if (in_battle) battle_line(c, type, f, n, rest);
	free(dup);
}

void ps_handle_message(PSClient *c, char *data) {
	char room[96] = "";
	if (data[0] == '>') {
		char *nl = strchr(data, '\n');
		if (!nl) return;
		*nl = 0;
		COPY(room, data + 1);
		data = nl + 1;
	}
	while (data && *data) {
		char *nl = strchr(data, '\n');
		if (nl) *nl++ = 0;
		if (*data) handle_line(c, room, data, false);
		data = nl;
	}
}

/* ---------------- social ---------------- */

PSConvo *ps_convo(PSClient *c, const char *user, bool create) {
	for (int i = 0; i < c->nconvos; i++)
		if (same_user(c->convos[i].user, user)) return &c->convos[i];
	if (!create || !user[0]) return NULL;
	if (c->nconvos == PS_CONVOS) { /* drop the oldest conversation */
		int oldest = 0;
		for (int i = 1; i < c->nconvos; i++) if (c->convos[i].last < c->convos[oldest].last) oldest = i;
		c->convos[oldest] = c->convos[--c->nconvos];
	}
	PSConvo *cv = &c->convos[c->nconvos++];
	memset(cv, 0, sizeof *cv);
	COPY(cv->user, user);
	cv->last = ps_now_ms();
	return cv;
}

int ps_unread(const PSClient *c) {
	int n = 0;
	for (int i = 0; i < c->nconvos; i++) n += c->convos[i].unread;
	return n;
}

void ps_pm(PSClient *c, const char *user, const char *text) {
	if (strpbrk(user, ",|") || !text[0]) return;
	char cmd[400];
	/* a leading slash would be a command (except /me, an action as on the website);
	   the server echoes the message back as a |pm| */
	bool action = !strncmp(text, "/me ", 4);
	snprintf(cmd, sizeof cmd, "/msg %s, %s%s", user, text[0] == '/' && !action ? "/" : "", text);
	ps_send(c, "", cmd);
}

void ps_friends_refresh(PSClient *c) { ps_send(c, "", "/cmd friends"); }

void ps_friend(PSClient *c, const char *action, const char *user) {
	char cmd[128];
	if (strpbrk(user, ",|")) return;
	snprintf(cmd, sizeof cmd, "/friend %s %s", action, user);
	ps_send(c, "", cmd);
	if (!strcmp(action, "accept") || !strcmp(action, "reject"))
		for (int i = 0; i < c->nrequests; i++)
			if (same_user(c->friend_requests[i], user)) {
				memmove(c->friend_requests[i], c->friend_requests[i + 1], (size_t)(c->nrequests - i - 1) * PS_NAME);
				c->nrequests--;
				break;
			}
	ps_friends_refresh(c);
}

void ps_list_battles(PSClient *c, const char *format, int min_elo) {
	char cmd[128];
	snprintf(cmd, sizeof cmd, "/cmd roomlist %s,%d", format, min_elo);
	ps_send(c, "", cmd);
}

void ps_user_battles(PSClient *c, const char *user) {
	char cmd[96];
	if (strpbrk(user, ",|")) return;
	snprintf(cmd, sizeof cmd, "/cmd userdetails %s", user);
	ps_send(c, "", cmd);
}

void ps_watch(PSClient *c, const char *room) {
	if (strncmp(room, "battle-", 7) || strpbrk(room, " |,")) return;
	COPY(c->watch_room, room);
	char cmd[128];
	snprintf(cmd, sizeof cmd, "/join %s", room);
	ps_send(c, "", cmd);
}
