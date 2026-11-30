/* Smoke test against the real server: connect, read the format list, take an unregistered name. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ps.h"
int main(void) {
	static PSClient c;
	curl_global_init(CURL_GLOBAL_DEFAULT);
	ps_init(&c, "");
	if (ps_connect(&c, "https://sim3.psim.us/showdown/websocket")) {
		for (int t = 0; t < 1000 && !(c.challstr[0] && c.nformats); t++) { ps_poll(&c); usleep(10000); }
		char name[19];
		snprintf(name, sizeof name, "ctr test %u", (unsigned)(time(NULL) % 1000000));
		if (ps_login(&c, name, "")) for (int t = 0; t < 1000 && !c.named; t++) { ps_poll(&c); usleep(10000); }
	}
	for (int i = 0; i < c.log_count && i < PS_LOG_LINES; i++) printf("  log: %s\n", c.log[i]);
	printf("connected=%d named=%d formats=%d\n", c.connected, c.named, c.nformats);
	const char *want[] = {"gen9randombattle", "gen9nationaldex", "gen9ou", "gen9randomdoublesbattle", "gen9nationaldexubers", "gen8randombattle"};
	for (int i = 0; i < 6; i++) {
		const PSFormat *f = ps_format(&c, want[i]);
		printf("  %-26s %s\n", want[i], f ? f->section : "MISSING");
	}
	char last[40] = "";
	printf("sections:");
	for (int i = 0; i < c.nformats; i++) if (strcmp(last, c.formats[i].section)) { snprintf(last, sizeof last, "%s", c.formats[i].section); printf(" [%s]", last); }
	printf("\n");
	int ok = c.named && c.nformats > 50;
	ps_free(&c);
	curl_global_cleanup();
	return !ok;
}
