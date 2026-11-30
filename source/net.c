#include "net.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <curl/curl.h>
#include <jansson.h>

typedef struct { char *data; size_t len; } Buf;

static size_t grow(char *p, size_t a, size_t b, void *u) {
	Buf *buf = u;
	size_t n = a * b;
	if (buf->len + n > 256 * 1024) return 0;
	char *d = realloc(buf->data, buf->len + n + 1);
	if (!d) return 0;
	memcpy(d + buf->len, p, n);
	buf->data = d;
	buf->len += n;
	d[buf->len] = 0;
	return n;
}

static CURL *start(const char *url, const char *cafile, Buf *buf) {
	CURL *h = curl_easy_init();
	if (!h) return NULL;
	curl_easy_setopt(h, CURLOPT_URL, url);
	if (cafile && cafile[0]) curl_easy_setopt(h, CURLOPT_CAINFO, cafile);
	curl_easy_setopt(h, CURLOPT_TIMEOUT, 30L);
	curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, grow);
	curl_easy_setopt(h, CURLOPT_WRITEDATA, buf);
	return h;
}

/* "Format: gen9ou" in a paste's notes */
static void notes_format(const char *notes, char *out, size_t n) {
	out[0] = 0;
	const char *f = notes ? strstr(notes, "Format:") : NULL;
	if (!f) return;
	f += 7;
	while (*f == ' ') f++;
	size_t j = 0;
	for (; *f && !isspace((unsigned char)*f) && j + 1 < n; f++)
		if (isalnum((unsigned char)*f)) out[j++] = (char)tolower((unsigned char)*f);
	out[j] = 0;
}

bool paste_import(const char *base_url, const char *cafile, const char *input, const char *team_dir,
		char *saved, size_t pn, char *err, size_t en) {
	/* accept a bare code or a whole link */
	const char *code = strstr(input, "pokepast.es/");
	code = code ? code + 12 : input;
	char id[80];
	size_t n = 0;
	while (isalnum((unsigned char)code[n]) && n + 1 < sizeof id) { id[n] = code[n]; n++; }
	id[n] = 0;
	if (!n) { snprintf(err, en, "That isn't a pokepast.es code."); return false; }

	char url[256];
	snprintf(url, sizeof url, "%s%s/json", base_url, id);
	Buf buf = {0};
	CURL *h = start(url, cafile, &buf);
	long status = 0;
	CURLcode r = h ? curl_easy_perform(h) : CURLE_FAILED_INIT;
	if (h) { curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status); curl_easy_cleanup(h); }
	json_t *root = r == CURLE_OK && status == 200 && buf.data ? json_loads(buf.data, 0, NULL) : NULL;
	free(buf.data);
	const char *paste = json_string_value(json_object_get(root, "paste"));
	if (!paste) {
		snprintf(err, en, r != CURLE_OK ? "Could not reach pokepast.es." : "No paste found with that code.");
		json_decref(root);
		return false;
	}
	const char *title = json_string_value(json_object_get(root, "title"));
	char format[48];
	notes_format(json_string_value(json_object_get(root, "notes")), format, sizeof format);

	Team t;
	memset(&t, 0, sizeof t);
	if (!team_parse(&t, paste)) {
		snprintf(err, en, "That paste has no Pokemon in it.");
		json_decref(root);
		return false;
	}
	/* name it after the paste's title, keeping only characters safe for the team file */
	size_t j = 0;
	for (const char *p = title && title[0] ? title : id; *p && j + 1 < sizeof t.name; p++)
		if (*p != '|' && *p != '[' && *p != ']' && *p != '=' && (unsigned char)*p >= 32 && (unsigned char)*p < 127) t.name[j++] = *p;
	t.name[j] = 0;
	if (!t.name[0]) snprintf(t.name, sizeof t.name, "%.47s", id);
	snprintf(t.format, sizeof t.format, "%s", format);
	json_decref(root);
	team_new_path(team_dir, t.name, NULL, 0, t.file, sizeof t.file);
	bool ok = teams_save_file(&t, 1, t.file);
	free(t.packed);
	if (!ok) { snprintf(err, en, "Could not save the team to the SD card."); return false; }
	snprintf(saved, pn, "%s", t.file);
	return true;
}

bool paste_share(const char *base_url, const char *cafile, const Team *t, const char *author, char *out, size_t n) {
	char *text = malloc(64 * 1024);
	if (!text || !team_export(t, text, 64 * 1024)) { free(text); return false; }
	CURL *h = curl_easy_init();
	if (!h) { free(text); return false; }
	char *et = curl_easy_escape(h, text, 0), *ti = curl_easy_escape(h, t->name, 0);
	char *au = curl_easy_escape(h, author ? author : "", 0);
	char notes[96];
	snprintf(notes, sizeof notes, "Format: %s", t->format);
	char *no = curl_easy_escape(h, notes, 0);
	size_t len = strlen(et) + strlen(ti) + strlen(au) + strlen(no) + 64;
	char *body = malloc(len);
	bool ok = false;
	if (body) {
		snprintf(body, len, "title=%s&author=%s&notes=%s&paste=%s", ti, au, no, et);
		char url[256];
		snprintf(url, sizeof url, "%screate", base_url);
		Buf buf = {0};
		curl_easy_setopt(h, CURLOPT_URL, url);
		if (cafile && cafile[0]) curl_easy_setopt(h, CURLOPT_CAINFO, cafile);
		curl_easy_setopt(h, CURLOPT_TIMEOUT, 30L);
		curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(h, CURLOPT_POSTFIELDS, body);
		curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, grow);
		curl_easy_setopt(h, CURLOPT_WRITEDATA, &buf);
		/* the site answers with a redirect to the new paste */
		if (curl_easy_perform(h) == CURLE_OK) {
			char *where = NULL;
			curl_easy_getinfo(h, CURLINFO_REDIRECT_URL, &where);
			if (where && strstr(where, "pokepast.es/")) { snprintf(out, n, "%s", where); ok = true; }
			else if (where && where[0] == '/') { snprintf(out, n, "https://pokepast.es%s", where); ok = true; }
		}
		free(buf.data);
		free(body);
	}
	curl_free(et);
	curl_free(ti);
	curl_free(au);
	curl_free(no);
	curl_easy_cleanup(h);
	free(text);
	return ok;
}
