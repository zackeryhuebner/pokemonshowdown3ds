/* pokepast.es import and sharing; portable so it can be tested on a PC */
#ifndef NET_H
#define NET_H
#include <stdbool.h>
#include <stddef.h>
#include "team.h"

/* Downloads a paste and saves it as a team file. Returns false with a reason in err. */
bool paste_import(const char *base_url, const char *cafile, const char *code_or_link, const char *team_dir,
	char *saved_path, size_t pn, char *err, size_t en);
/* Uploads a team; writes the link to out. */
bool paste_share(const char *base_url, const char *cafile, const Team *t, const char *author, char *out, size_t n);
#endif
