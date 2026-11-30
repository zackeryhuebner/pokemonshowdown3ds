/* Offline battles: Pokemon Showdown's battle engine running in QuickJS on its own thread, so the
   screens, animations and music keep going while it loads or works out a turn. Portable (3DS and PC). */
#ifndef ENGINE_H
#define ENGINE_H
#include <stdbool.h>
#include <stddef.h>

typedef enum { ENGINE_CLOSED, ENGINE_LOADING, ENGINE_READY, ENGINE_FAILED } EngineState;

/* a message from the engine, in the same form the server sends (">room\n|line\n..."); the
   callback may change it and may call engine_send */
typedef void (*EngineEmit)(void *data, char *message);

/* Starts the engine thread, which loads the packed engine from dir (romfs:/sim on the 3DS).
   memory_limit caps the engine's heap (0 = none); past reset_above bytes it starts afresh
   before a battle in another generation. */
bool engine_open(const char *dir, size_t memory_limit, size_t reset_above);
EngineState engine_state(void);
const char *engine_error(void);
void engine_set_emit(EngineEmit fn, void *data);

/* json: {"room", "format", "p1": {"name", "team"}, "p2": {...}, "level"}; teams packed or null for random */
void engine_start(const char *json);
/* the client's command for the battle: "/choose move 1|3", "/forfeit", chat... */
void engine_send(const char *text);
/* loads a format's generation ahead of a battle */
void engine_warm(const char *format);
/* asks for a random team for a format's generation; engine_take_team() returns it (free() it) once ready */
void engine_request_team(const char *format);
char *engine_take_team(void);

/* on the main thread, every frame: hands over the engine's messages */
void engine_poll(void);
/* a command is queued or being worked on (show "thinking...") */
bool engine_busy(void);
size_t engine_memory_used(void);
void engine_dump_memory(void *file);   /* a FILE *, for tests */
void engine_close(void);
#endif
