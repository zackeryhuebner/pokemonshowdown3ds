/* The offline pack: downloads every picture and sound the app can use, ahead of time, into the
   same SD card caches the app fills as it goes. Afterwards offline battles show every sprite and
   play every cry, and online ones don't wait for downloads. */
#ifndef PACK_H
#define PACK_H
#include <stdbool.h>

typedef enum {
	PACK_IDLE,      /* not started this session */
	PACK_RUNNING,
	PACK_STOPPING,  /* asked to stop: finishing the files in progress */
	PACK_STOPPED,   /* stopped by the player; Start picks up where it left off */
	PACK_DONE,      /* went through everything (some may have failed: see failed) */
	PACK_NO_NETWORK /* gave up after the connection failed again and again */
} PackState;

typedef struct {
	PackState state;
	bool shinies;
	int total;      /* files to check */
	int done;       /* checked so far */
	int saved;      /* already on the SD card */
	int fetched;    /* downloaded this time */
	int missing;    /* the site doesn't have them (normal: not every Pokemon has every sprite) */
	int failed;     /* network errors: Start again to retry them */
	double bytes;   /* downloaded this time */
} PackStatus;

/* site: where the images and sounds come from (".../"); the two cache folders the app uses */
void pack_init(const char *site, const char *sprite_cache, const char *audio_cache, const char *cafile);
bool pack_start(bool shinies);
void pack_stop(void);
PackStatus pack_status(void);
/* files and megabytes to expect for a full download (with or without shinies), before starting */
void pack_estimate(bool shinies, int *files, double *megabytes);
/* stops and waits for the download threads (on exit) */
void pack_shutdown(void);
#endif
