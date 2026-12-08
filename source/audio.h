/* Sound: battle music and cries from the Showdown site, an original synthesized lobby tune,
   and synthesized button sounds, mixed into one mono stream. Portable; the platform layer
   calls audio_render from its output thread. */
#ifndef AUDIO_H
#define AUDIO_H
#include <stdbool.h>
#include <stdint.h>

#define AUDIO_RATE 22050

typedef enum { SFX_SELECT, SFX_BACK, SFX_ERROR, SFX_TURN, SFX_CHALLENGE, SFX_HIT, SFX_WIN, SFX_LOSE, SFX_PM, SFX_COUNT } Sfx;

typedef struct {
	bool battle_music, lobby_music, cries, sfx;
	int volume;              /* music, 0..100 */
	int sfx_volume;          /* cries and sound effects, 0..100 */
} AudioSettings;

void audio_init(const char *cache_dir, const char *base_url, const char *cafile);
void audio_settings(const AudioSettings *s);
void audio_poll(void);                       /* main thread, once per frame: downloads */
void audio_scene(bool battle);               /* battle track or lobby tune */
void audio_cry(const char *species);
void audio_sfx(Sfx s);
void audio_render(int16_t *out, int frames); /* output thread */
const char *audio_track_name(void);          /* the battle track playing, or "" */
/* the battle music list, for the offline download */
int audio_track_count(void);
const char *audio_track_file(int i);
void audio_shutdown(void);
void audio_render_reset(void);               /* output thread, before the first render and after the last */

/* provided by the platform layer */
void audio_lock(void);
void audio_unlock(void);
#endif
