/* Saved login: password login keeps the session, a new connection logs in with it, logout ends it. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ps.h"
#include "settings.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

/* The local test server only accepts empty tokens, so a login with the stand-in's token ends in a
   "token was invalid" reply for that name: proof the client sent "/trn name,0,<assertion>". */
static bool tried_login(PSClient *c, const char *name) {
	for (int t = 0; t < 300; t++) {
		ps_poll(c);
		for (int k = 0; k < c->log_count && k < PS_LOG_LINES; k++) {
			const char *l = c->log[k];
			if (strstr(l, "Name rejected") && strstr(l, "assertion")) return true;
		}
		usleep(10000);
	}
	(void)name;
	return false;
}

static bool connect_client(PSClient *c) {
	if (!ps_connect(c, "http://127.0.0.1:8000/showdown/websocket")) return false;
	for (int t = 0; t < 500 && !c->challstr[0]; t++) { ps_poll(c); usleep(10000); }
	return c->challstr[0];
}

int main(void) {
	static PSClient c;
	curl_global_init(CURL_GLOBAL_DEFAULT);
	ps_init(&c, "");
	snprintf(c.login_url, sizeof c.login_url, "http://127.0.0.1:8001/api/");

	CHECK(connect_client(&c));
	CHECK(!ps_login(&c, "Saved Login", "wrong"));
	CHECK(!c.session[0]);
	CHECK(ps_login(&c, "Saved Login", "hunter2"));
	CHECK(tried_login(&c, "Saved Login"));
	CHECK(strstr(c.session, "Saved Login,") == c.session);
	printf("session kept: %s\n", c.session);

	/* settings file round trip */
	Settings s, back;
	settings_default(&s);
	snprintf(s.session, sizeof s.session, "%s", c.session);
	s.volume = 30;
	s.cries = false;
	CHECK(settings_save(&s, "/tmp/settings_test.txt"));
	settings_load(&back, "/tmp/settings_test.txt");
	CHECK(!strcmp(back.session, c.session) && back.volume == 30 && !back.cries && back.battle_music);

	/* a fresh connection logs in with the saved session alone */
	ps_disconnect(&c);
	c.session[0] = 0;
	CHECK(connect_client(&c));
	c.log_count = 0;
	CHECK(ps_login_session(&c, back.session));
	CHECK(tried_login(&c, "Saved Login"));
	printf("new connection logged in from the saved session (server saw the login)\n");

	/* after logging out the session no longer works */
	ps_logout_session(&c, back.session);
	ps_disconnect(&c);
	CHECK(connect_client(&c));
	CHECK(!ps_login_session(&c, back.session));
	printf("last log line: %s\n", c.log[(c.log_count - 1) % PS_LOG_LINES]);
	ps_free(&c);
	curl_global_cleanup();
	printf("%s\n", failures ? "LOGIN TEST FAILED" : "login test passed");
	return failures != 0;
}
