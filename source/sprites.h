/* Images from the Showdown site (sprites, animated sprites, backgrounds), fetched when
   first needed and cached on the SD card. */
#ifndef SPRITES_H
#define SPRITES_H
#include <stdbool.h>
#include <stddef.h>

/* w, h: the texture's image; full_w, full_h: the file's size before shrinking to fit a texture */
typedef struct { void *tex; int w, h, full_w, full_h; } Sprite;

/* base_url is the site root, e.g. https://play.pokemonshowdown.com/ */
void sprites_init(const char *base_url, const char *cache_dir, const char *cafile);
/* Still pixel sprite. NULL while loading or if there is none. */
const Sprite *sprite_get(const char *species, bool back, bool shiny);
/* Animated pixel sprite showing the current frame; the still one where there's no animation. */
const Sprite *sprite_get_animated(const char *species, bool back, bool shiny);
/* Any image on the site by path, e.g. "fx/bg-forest.png". */
const Sprite *image_get(const char *path);
/* downloads an image to the SD card cache when nothing else is loading, without keeping it */
void sprites_prefetch(const char *path);
/* for the offline download (pack.c): the n-th file the app would try for a sprite (false when out of
   options), where it keeps a file, and the empty markers it leaves for files the site doesn't have */
bool sprites_candidate(const char *id, bool back, bool shiny, bool animated, int n, char *out, size_t size);
void sprites_cache_file(const char *name, char *out, size_t n);
bool sprites_known_missing(const char *name);
void sprites_mark_missing(const char *name);
void sprites_poll(void);   /* call once per frame */
int sprites_pending(void);
void sprites_free(void);
#endif
