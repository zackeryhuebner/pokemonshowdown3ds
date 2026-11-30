/* Reads teams on stdin (backup form, or one packed team per "=== ===" block) and prints,
   for each: a line "PACKED <packed>", then its export text, then a line "END". */
#include <stdio.h>
#include <stdlib.h>
#include "team.h"
int main(void) {
	static char text[1 << 24], out[1 << 16];
	static Team teams[TEAM_MAX * 64];
	size_t n = fread(text, 1, sizeof text - 1, stdin);
	text[n] = 0;
	int count = teams_parse(text, "x.txt", teams, 0, TEAM_MAX * 64);
	for (int i = 0; i < count; i++) {
		team_export(&teams[i], out, sizeof out);
		printf("PACKED %s\n%sEND\n", teams[i].packed ? teams[i].packed : "", out);
	}
	teams_free(teams, count);
	return 0;
}
