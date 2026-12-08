/* Drawing helpers shared by the screens in ui.c and tb.c */
#ifndef UIKIT_H
#define UIKIT_H
#include <stdint.h>
#include "gfx.h"
#include "ui.h"

#define WHITE   0xFFFFFFFFu
#define BLACK   0x000000FFu
#define TEXT    0xE8E8E8FFu
#define MUTED   0x9AA0AAFFu
#define BG      0x444444FFu
#define PANEL   0x14181FFFu
#define BUTTON  0xE9E9E4FFu
#define BLUE    0x6F8FC4FFu
#define ORANGE  0xD9784AFFu
#define GOLD    0xF2C94CFFu
#define RED     0xC94F4FFFu
#define ROW     0x222833FFu
#define ROW_ON  0x33405AFFu

uint32_t type_color(const char *type);
uint32_t pale(uint32_t c, int percent);
void uformat(char *out, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void fit(float x, float y, float px, float w, uint32_t color, Align align, const char *s);
/* word-wrapped text; returns the y below the last line */
float wrap(float x, float y, float px, float w, uint32_t color, const char *s, int max_lines);
int button(UI *ui, UIAction act, int arg, bool enabled, float x, float y, float w, float h, uint32_t face);
void cursor_mark(const UI *ui, int i);
void backdrop(float w, float top);
int labeled(UI *ui, UIAction act, int arg, bool enabled, float x, float y, float w, float h,
	uint32_t face, uint32_t ink, float px, const char *label);
void draw_sprite(const char *species, bool back, bool shiny, float x, float y, float size, int dim);
void hp_bar(float x, float y, float w, float h, int pct);
void stat_bar(float x, float y, float w, float h, int value, int max);
/* the highlighted button's arg if it has this action, else -1 */
int cursor_arg(const UI *ui, UIAction act);

void hp_of(const char *condition, int *pct, char *status, size_t n);
uint32_t status_color(const char *status);
void upper(char *s);

/* battle top screen (field.c) */
void field_draw(UI *ui, PSClient *c);
/* fetches the images move animations use, ahead of time */
void field_prefetch(void);
int field_files(const char **out, int max);
void log_draw(const PSClient *c, float y, float bottom, float px, float x, float w);
void inspect_draw(UI *ui, PSClient *c);
void field_background(const Settings *s, const PSBattle *b, char *out, size_t n);
extern const char *const BACKGROUNDS[];
extern const int NBACKGROUNDS;
void background_label(const char *path, char *out, size_t n);

/* friends, messages, watching (social.c) */
void social_draw(UI *ui, PSClient *c);
UINeed social_activate(UI *ui, PSClient *c, UIButton b);
void social_text_done(UI *ui, PSClient *c, const char *text);
void social_back(UI *ui);
void social_sync(UI *ui, PSClient *c);
void banner_draw(UI *ui);

/* offline battles (offline.c) */
void offline_draw(UI *ui, PSClient *c);
UINeed offline_activate(UI *ui, PSClient *c, UIButton b);
void offline_sync(UI *ui, PSClient *c);
void offline_team_picked(UI *ui, int team);
void offline_shutdown(void);

/* teambuilder screens (tb.c) */
void tb_draw(UI *ui, PSClient *c);
UINeed tb_activate(UI *ui, PSClient *c, UIButton b);
void tb_text_done(UI *ui, PSClient *c, const char *text);
void tb_back(UI *ui);
void tb_sync(UI *ui, PSClient *c);
void tb_open_team(UI *ui, int index);
#endif
