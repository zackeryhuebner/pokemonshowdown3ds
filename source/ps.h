/* Portable Pokemon Showdown client core (3DS and PC). */
#ifndef PS_H
#define PS_H
#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#include <stdint.h>
#include <curl/curl.h>

#define PS_LOG_LINES 80
#define PS_LOG_WIDTH 160
#define PS_NAME 64
#define PS_MAX_TEAM 24
#define PS_MAX_MOVES 8
#define PS_SLOTS 3          /* most active Pokemon one half of the field can have */
#define PS_MAX_FORMATS 400

typedef struct {
	char name[72], id[64], section[40];
	bool need_team, search, challenge;
} PSFormat;

typedef struct {
	char id[32], name[40], target[24];
	int pp, maxpp;
	bool disabled;
	char zname[48], ztarget[24];          /* empty if no Z-Move */
	char maxid[32], maxtarget[24];        /* empty if no Max Move */
	bool maxdisabled;
} PSMove;

/* choices offered to one active Pokemon */
typedef struct {
	PSMove moves[PS_MAX_MOVES];
	int nmoves;
	bool trapped, can_mega, can_megax, can_megay, can_ultra, can_zmove, can_dynamax, has_max;
	char tera[16];          /* Tera type if it can Terastallize */
} PSSlot;

typedef struct {
	char species[48], condition[32];
	bool active, reviving, commanding, shiny;
	/* from the request: your own Pokemon's full details */
	int stats[5], level;
	char item[48], ability[48], tera[16], moves[4][32];
} PSMember;

/* what's been seen of a Pokemon in battle (any side) */
typedef struct {
	char name[48], species[48], condition[32], item[48], ability[48], tera[16];
	char moves[8][40];
	int nmoves, level;
	bool fainted, shiny, item_gone;
} PSKnown;

#define PS_VOLATILES 8
#define PS_CONDITIONS 8

/* a Pokemon standing on the field */
typedef struct {
	char species[48], condition[32], tera[16], name[48];
	int level, side;
	bool shiny, dynamax, substitute;
	int boosts[7];                          /* atk def spa spd spe accuracy evasion */
	char volatiles[PS_VOLATILES][24];       /* confusion, taunt, leech seed, ... */
	int nvolatiles;
} PSMon;

typedef enum { PS_REQ_NONE, PS_REQ_MOVE, PS_REQ_SWITCH, PS_REQ_PREVIEW } PSRequest;
typedef enum { PS_NONE, PS_MEGA, PS_MEGAX, PS_MEGAY, PS_ULTRA, PS_ZMOVE, PS_DYNAMAX, PS_TERA, PS_GIMMICKS } PSGimmick;
typedef enum { PS_PICK_NONE, PS_PICK_PASS, PS_PICK_MOVE, PS_PICK_SWITCH } PSPickType;
typedef struct { PSPickType type; int index, target; PSGimmick gimmick; } PSPick;

typedef struct {
	char room[96];          /* empty = not in a battle */
	char gametype[16];
	int gen, side;          /* side: 0..3 for p1..p4, -1 until known */
	char players[4][PS_NAME];
	int teamsize[4], fainted[4];
	char preview[4][PS_MAX_TEAM][48];
	int npreview[4];
	PSMon field[2][PS_SLOTS];   /* [half][position letter]; p1 and p3 are half 0 */
	PSKnown known[4][PS_MAX_TEAM];   /* every Pokemon seen so far, per side */
	int nknown[4];
	char conditions[4][PS_CONDITIONS][24];  /* Stealth Rock, Reflect, ... per side */
	int condition_layers[4][PS_CONDITIONS], nconditions[4];
	char weather[24], fields[4][24];  /* fields: terrain, Trick Room, Gravity... */
	int nfields;
	bool spectating;
	int turn;
	bool ended, unsupported;
	/* the current decision */
	PSRequest request;
	bool pending;
	int rqid, nactive, max_chosen;
	int retried_rqid;       /* rqid + 1 of a request already reopened after an error */
	PSSlot slot[PS_SLOTS];
	bool force[PS_SLOTS];
	PSMember team[PS_MAX_TEAM];
	int nteam;
	PSPick pick[PS_SLOTS];
	int cur;                /* active slot being decided */
	int order[PS_MAX_TEAM]; /* team preview picks, in order */
	int norder;
} PSBattle;

/* ANIM_REC: one of the website's recorded animations (anims.c) plays */
typedef enum { ANIM_NONE, ANIM_SWITCH, ANIM_MOVE, ANIM_DAMAGE, ANIM_HEAL, ANIM_FAINT, ANIM_REC } PSAnimKind;
typedef struct {
	PSAnimKind kind;
	int half, slot;          /* who it happens to (or the attacker) */
	int target_half, target_slot;
	uint32_t start, length;  /* ms */
	char move[32];           /* move id for ANIM_MOVE */
	bool spread, strong;     /* hits several targets; a super-effective or critical hit */
	/* ANIM_REC: the recording, its arrangement, and who takes part (the user first) */
	int rec, variant, nparts;
	int8_t part_half[4], part_slot[4];
	uint16_t rec_length;     /* the recording's own length, before the speed setting */
} PSAnim;

/* things the sound layer reacts to */
typedef enum {
	PS_EV_SWITCH, PS_EV_FAINT, PS_EV_HIT, PS_EV_BATTLE_START, PS_EV_BATTLE_END, PS_EV_YOUR_TURN, PS_EV_CHALLENGE, PS_EV_PM
} PSEvent;

#define PS_CONVOS 12
#define PS_CONVO_LINES 40
typedef struct {
	char user[PS_NAME];
	char lines[PS_CONVO_LINES][200];
	bool mine[PS_CONVO_LINES];
	int count, unread;
	uint32_t last;
} PSConvo;
typedef struct { char name[PS_NAME], status[24]; bool online; } PSFriend;
typedef struct { char room[96], p1[PS_NAME], p2[PS_NAME]; int elo; } PSRoomInfo;

typedef struct {
	CURL *ws;
	bool connected, named, searching;
	char cafile[256];
	char challstr[1024];
	char username[PS_NAME];
	char challenger[PS_NAME], challenge_format[64];
	PSFormat *formats;
	int nformats;
	PSBattle battle;
	char log[PS_LOG_LINES][PS_LOG_WIDTH];
	int log_count;          /* total lines ever logged */
	int popups;             /* increments for each server popup */
	char popup[1200];       /* the latest popup's text, lines separated by '\n' */
	char login_url[160];
	char session[600];      /* login server session after a password login, to remember */
	/* animation: battle lines wait in a queue and play one at a time */
	int anim_speed;         /* percent; 0 shows everything at once */
	PSAnim anim;
	char *queue, *deferred_request;
	size_t queue_len, queue_cap;
	int queue_lines;
	uint32_t busy_until;
	/* private messages, friends, battles to watch */
	PSConvo convos[PS_CONVOS];
	int nconvos;
	PSFriend friends[64];
	int nfriends, friends_seq;     /* friends_seq counts answers to /cmd friends */
	bool friends_unavailable;
	char friend_requests[8][PS_NAME];
	int nrequests;
	PSRoomInfo rooms[100];
	int nrooms, rooms_seq;
	char watch_room[96];
	void (*on_event)(void *data, PSEvent ev, const char *arg);
	void *event_data;
	/* an offline battle: commands for local_room go to local_send instead of the server, and
	   local_poll (called by ps_poll) hands over the engine's messages */
	char local_room[96];
	bool (*local_send)(void *data, const char *text);
	void (*local_poll)(void *data);
	void *local_data;
	/* websocket buffers */
	unsigned char *rx, *msg;
	size_t rx_len, rx_cap, msg_len, msg_cap;
	time_t last_rx, last_ping;
} PSClient;

void ps_init(PSClient *c, const char *cafile);
void ps_free(PSClient *c);
bool ps_connect(PSClient *c, const char *url); /* http(s)://host/showdown/websocket */
void ps_disconnect(PSClient *c);
void ps_poll(PSClient *c);
bool ps_send(PSClient *c, const char *room, const char *text);
void ps_log(PSClient *c, const char *fmt, ...);
void ps_toid(const char *in, char *out, size_t n);

/* password NULL or "" = use an unregistered name. After a password login c->session holds a session to save. */
bool ps_login(PSClient *c, const char *name, const char *password);
/* logs in with a saved session; false if it has expired */
bool ps_login_session(PSClient *c, const char *session);
/* ends a saved session on the login server */
void ps_logout_session(PSClient *c, const char *session);
uint32_t ps_now_ms(void);
/* true while battle lines are still waiting to be shown */
bool ps_animating(const PSClient *c);

const PSFormat *ps_format(const PSClient *c, const char *id);
/* team: packed team, or NULL for formats that generate one */
void ps_search(PSClient *c, const char *format, const char *team);
void ps_cancel_search(PSClient *c);
void ps_challenge(PSClient *c, const char *user, const char *format, const char *team);
void ps_accept(PSClient *c, const char *team);
void ps_reject(PSClient *c);
void ps_leave_battle(PSClient *c);

/* ---- battle decisions (battle.c) ---- */
void ps_decision_reset(PSClient *c);
int ps_per_half(const PSBattle *b);
int ps_my_position(const PSBattle *b, int slot);          /* field position of my active slot */
bool ps_fainted(const char *condition);
bool ps_gimmick_ok(const PSClient *c, PSGimmick g);       /* offered to the current slot */
bool ps_move_ok(const PSClient *c, int move, PSGimmick g);
bool ps_needs_target(const PSClient *c, int move, PSGimmick g);
/* loc: +n is the opposing half, -n is your own half */
bool ps_target_ok(const PSClient *c, int move, PSGimmick g, int loc);
bool ps_choose_move(PSClient *c, int move, PSGimmick g, int target);
bool ps_can_switch(const PSClient *c, int member);
bool ps_choose_switch(PSClient *c, int member);
bool ps_can_go_back(const PSClient *c);
void ps_go_back(PSClient *c);
int ps_preview_need(const PSBattle *b);                   /* picks required before confirming */
void ps_preview_toggle(PSClient *c, int member);
bool ps_preview_confirm(PSClient *c);

/* ---- social ---- */
PSConvo *ps_convo(PSClient *c, const char *user, bool create);
int ps_unread(const PSClient *c);
void ps_pm(PSClient *c, const char *user, const char *text);
void ps_friends_refresh(PSClient *c);
void ps_friend(PSClient *c, const char *action, const char *user);   /* add, remove, accept, reject */
void ps_list_battles(PSClient *c, const char *format, int min_elo);   /* format "" = all */
void ps_user_battles(PSClient *c, const char *user);
void ps_watch(PSClient *c, const char *room);

/* the battle on screen is an offline one */
bool ps_is_local(const PSClient *c);
/* in a battle that can be played: online and connected, or offline */
bool ps_battle_live(const PSClient *c);

/* exposed for tests */
void ps_handle_message(PSClient *c, char *data);
#endif
