/* Layout, drawing and menu logic for both screens. Portable. */
#ifndef UI_H
#define UI_H
#include "ps.h"
#include "settings.h"
#include "team.h"

#define UI_BUTTONS 56
#define PICK_MAX 2048

typedef enum {
	ACT_NONE, ACT_CONNECT, ACT_GUEST, ACT_LOGIN, ACT_SEARCH, ACT_CANCEL, ACT_CHALLENGE,
	ACT_ACCEPT, ACT_REJECT, ACT_QUIT, ACT_QUIT_ASK,
	ACT_FORMATS, ACT_SECTION, ACT_PICK_FORMAT, ACT_FILTER, ACT_PAGE,
	ACT_TEAMS, ACT_PICK_TEAM, ACT_IMPORT, ACT_RELOAD,
	ACT_MOVE, ACT_GIMMICK, ACT_SWITCH, ACT_TARGET, ACT_PREVIEW, ACT_CONFIRM_PREVIEW, ACT_UNDO,
	ACT_BACK, ACT_LOG, ACT_CHAT, ACT_TIMER, ACT_FORFEIT, ACT_FORFEIT_YES, ACT_LEAVE,
	/* settings */
	ACT_SETTINGS, ACT_TOGGLE, ACT_VOLUME, ACT_LOGOUT,
	/* teambuilder */
	ACT_TEAMBUILDER, ACT_NEW_TEAM, ACT_TEAM_NAME, ACT_TEAM_FORMAT, ACT_SLOT, ACT_CHECK, ACT_SHARE,
	ACT_COPY_TEAM, ACT_DELETE_TEAM, ACT_SAVE_TEAM, ACT_FIELD, ACT_MOVE_UP, ACT_REMOVE_MON, ACT_SET_PAGE,
	ACT_PICK_ENTRY, ACT_PICK_SEARCH, ACT_PICK_ALL, ACT_PICK_CLEAR, ACT_STAT, ACT_STAT_PRESET,
	ACT_YES, ACT_NO, ACT_CANCEL_CONFIRM,
	/* friends, messages, watching */
	ACT_SOCIAL, ACT_SOCIAL_TAB, ACT_CONVO, ACT_FRIEND_ROW, ACT_ADD_FRIEND, ACT_REQUEST_ACCEPT, ACT_REQUEST_REJECT,
	ACT_NEW_PM, ACT_REPLY, ACT_QUICK, ACT_PM_CHALLENGE, ACT_PM_WATCH, ACT_PM_FRIEND, ACT_PM_ACCEPT, ACT_PM_REJECT,
	ACT_WATCH_ROOM, ACT_WATCH_SEARCH, ACT_WATCH_ALL, ACT_REFRESH,
	ACT_BACKGROUND, ACT_PICK_BG,
	ACT_PACK, ACT_PACK_GO, ACT_PACK_SHINY,   /* the offline download (settings) */
	/* offline battles against the computer (offline.c) */
	ACT_OFFLINE, ACT_OFF_GEN, ACT_OFF_TEAM, ACT_OFF_RANDOM, ACT_OFF_LEVEL, ACT_OFF_START, ACT_OFF_AGAIN, ACT_OFF_REMATCH
} UIAction;

typedef struct { UIAction act; int arg; bool enabled; float x, y, w, h; } UIButton;

typedef enum {
	VIEW_MAIN, VIEW_FORMATS, VIEW_TEAMS, VIEW_FORFEIT, VIEW_QUIT, VIEW_TARGET,
	VIEW_SETTINGS, VIEW_TEAM_EDIT, VIEW_SET_EDIT, VIEW_PICK, VIEW_STATS, VIEW_CONFIRM, VIEW_OFFLINE,
	VIEW_SOCIAL, VIEW_CONVO, VIEW_BACKGROUNDS, VIEW_PACK
} UIView;

typedef enum { PICK_SPECIES, PICK_ITEM, PICK_ABILITY, PICK_MOVE, PICK_NATURE, PICK_TERA } PickKind;
typedef enum { CONFIRM_SAVE, CONFIRM_DELETE_TEAM, CONFIRM_REMOVE_MON, CONFIRM_LOGOUT } ConfirmKind;
typedef enum { ASK_NONE, ASK_TEAM_NAME, ASK_NICKNAME, ASK_LEVEL, ASK_EV, ASK_IV, ASK_PICK_FILTER, ASK_FORMAT_FILTER,
	ASK_PM, ASK_PM_USER, ASK_ADD_FRIEND, ASK_WATCH_USER } AskKind;
/* fields of a set in the set editor */
typedef enum { F_SPECIES, F_NICK, F_ITEM, F_ABILITY, F_MOVE1, F_MOVE2, F_MOVE3, F_MOVE4, F_NATURE, F_TERA,
	F_STATS, F_LEVEL, F_GENDER, F_SHINY } SetField;
/* settings rows */
typedef enum { OPT_BATTLE_MUSIC, OPT_LOBBY_MUSIC, OPT_CRIES, OPT_SFX, OPT_ANIMATIONS, OPT_AUTO_LOGIN } SettingOption;

typedef struct {
	UIButton buttons[UI_BUTTONS];
	int count, cursor;
	UIView view;
	bool show_log, accepting; /* accepting: the team picker is answering a challenge */
	PSGimmick gimmick;
	int target_move;
	int section, page, switch_page, preview_page;
	char filter[32];
	char format[64];          /* selected format id */
	Team teams[TEAM_MAX];
	int nteams, team;         /* team: selected index, -1 if none */
	char team_name[48];
	char team_dir[200];
	int popups_seen;
	char key[256];            /* the state the current buttons were drawn for */
	char last_state[160];     /* for resetting the cursor on a new decision */
	char last_room[96];

	Settings settings;
	bool settings_changed;    /* the platform layer saves and applies them */

	/* teambuilder */
	bool teams_manage;        /* team list opened as the teambuilder, not to pick one */
	bool formats_for_team;    /* the format list sets the edited team's format */
	Team edit;                /* working copy */
	int edit_index;           /* index in teams, -1 for a new team */
	bool edit_dirty;
	int set_index, set_page;
	PickKind pick;
	int pick_field;           /* which move slot a move pick fills */
	int pick_list[PICK_MAX], pick_count, pick_page;
	char pick_filter[32];
	bool pick_all;
	ConfirmKind confirm;
	UIView confirm_from;
	char message[1200];       /* result of a legality check, share, or save */
	bool checking;
	int check_popups;
	struct { AskKind kind; int arg; char hint[48]; int max; bool numeric; char initial[64]; } ask;

	/* friends, messages, watching */
	int social_tab;           /* 0 friends, 1 messages, 2 watch */
	char convo_user[PS_NAME];
	bool watch_all, challenge_pending;
	uint32_t friends_asked, rooms_asked;
	int last_unread;
	char last_challenger[PS_NAME];

	/* hold Y to inspect; L/R picks a Pokemon on the field */
	bool inspect;
	int inspect_target;
	/* top-screen notice for PMs and challenges */
	char banner[200];
	uint32_t banner_until;

	/* offline battles (offline.c) */
	char engine_dir[200];          /* the packed battle engine: romfs:/sim on the 3DS */
	size_t engine_limit, engine_reset;
	int off_gen, off_level;        /* level: 0 easy, 1 normal, 2 hard */
	int off_team[2];               /* your team and the CPU's: an index in teams, -1 random */
	char off_team_name[2][48];     /* the same by name, to find them again after a reload */
	int offline_pick;              /* the team list is picking for offline: 1 yours, 2 the CPU's */
	int off_battles;
	char opp_saved_room[96];       /* the online battle whose opponent's team was last saved */
	char opp_saved_name[48];

	/* animation */
	float hp_shown[2][PS_SLOTS];
	char hp_species[2][PS_SLOTS][48];
	uint32_t last_frame;
} UI;

/* What the platform layer has to do after a button press */
typedef enum {
	UI_DONE, UI_QUIT, UI_NEED_CONNECT, UI_NEED_GUEST, UI_NEED_LOGIN, UI_NEED_OPPONENT, UI_NEED_CHAT,
	UI_NEED_TEXT, UI_NEED_IMPORT, UI_NEED_SHARE, UI_NEED_LOGOUT
} UINeed;

void ui_init(UI *ui, const char *team_dir);
void ui_free(UI *ui);
void ui_reload_teams(UI *ui);
/* Draws both screens and records where the buttons are. */
void ui_draw(UI *ui, PSClient *c);
/* False if the state changed since the last draw, so presses must be ignored. */
bool ui_current(const UI *ui, const PSClient *c);
void ui_navigate(UI *ui, int dx, int dy);
int ui_button_at(const UI *ui, int x, int y);
UINeed ui_activate(UI *ui, PSClient *c, int button);
/* the answer to a UI_NEED_TEXT keyboard prompt */
void ui_text_done(UI *ui, PSClient *c, const char *text);
void ui_back(UI *ui, PSClient *c);
void ui_shoulder(UI *ui, PSClient *c, int direction);    /* L and R */
const char *ui_format_of_edit(const UI *ui);
#endif
