/* Nintendo 3DS platform layer. */
#include <3ds.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "anims.h"
#include "audio.h"
#include "audio3ds.h"
#include "gfx3ds.h"
#include "net.h"
#include "pack.h"
#include "sprites.h"
#include "ui.h"
#include "uikit.h"

#define SERVER_URL "https://sim3.psim.us/showdown/websocket"
#define SITE_URL "https://play.pokemonshowdown.com/"
#define SPRITE_URL SITE_URL
#define PASTE_URL "https://pokepast.es/"
#define CA_FILE "romfs:/cacert.pem"
#define HOME_DIR "sdmc:/3ds/showdown3ds"
#define SETTINGS_FILE HOME_DIR "/settings.txt"
#define SOC_SIZE 0x100000

u32 __stacksize__ = 128 * 1024;
/* How the app's memory is split, replacing libctru's default (which gives the linear heap, for
   textures, sound and GPU buffers, up to 32 MB, leaving the regular heap as little as 15 MB when
   the Homebrew Launcher has less memory to give). Textures here need far less, and the regular
   heap carries sprites, music and the offline battle engine: a quarter goes to the linear heap,
   between 8 and 16 MB. */
extern u32 __ctru_heap, __ctru_linear_heap, __ctru_heap_size, __ctru_linear_heap_size;
extern char *fake_heap_start, *fake_heap_end;
void __system_allocateHeaps(void) {
	Handle limits = 0;
	if (R_FAILED(svcGetResourceLimit(&limits, CUR_PROCESS_HANDLE))) svcBreak(USERBREAK_PANIC);
	s64 max = 0, used = 0;
	ResourceLimitType type = RESLIMIT_COMMIT;
	svcGetResourceLimitLimitValues(&max, limits, &type, 1);
	svcGetResourceLimitCurrentValues(&used, limits, &type, 1);
	svcCloseHandle(limits);
	u32 remaining = (u32)(max - used) & ~0xFFFu, linear = (remaining / 4) & ~0xFFFu;
	if (linear < (8u << 20)) linear = 8u << 20;
	if (linear > (16u << 20)) linear = 16u << 20;
	if (linear > remaining / 2) linear = (remaining / 2) & ~0xFFFu;
	__ctru_linear_heap_size = linear;
	__ctru_heap_size = remaining - linear;
	if (R_FAILED(svcControlMemory(&__ctru_heap, OS_HEAP_AREA_BEGIN, 0, __ctru_heap_size, MEMOP_ALLOC, MEMPERM_READ | MEMPERM_WRITE)))
		svcBreak(USERBREAK_PANIC);
	if (R_FAILED(svcControlMemory(&__ctru_linear_heap, 0, 0, __ctru_linear_heap_size, MEMOP_ALLOC_LINEAR, MEMPERM_READ | MEMPERM_WRITE)))
		svcBreak(USERBREAK_PANIC);
	mappableInit(OS_MAP_AREA_BEGIN, OS_MAP_AREA_END);
	fake_heap_start = (char *)__ctru_heap;
	fake_heap_end = fake_heap_start + __ctru_heap_size;
}

static PSClient client;
static UI ui;
static bool sound;
static char typed_name[PS_NAME];

static void draw(void) {
	gfx3ds_begin();
	ui_draw(&ui, &client);
	gfx3ds_end();
}

/* show a message before a call that blocks */
static void busy(const char *msg) {
	ps_log(&client, "%s", msg);
	ui.show_log = true;
	draw();
}

static bool ask(const char *hint, char *out, size_t n, bool secret, bool numeric, bool allow_empty, const char *initial) {
	SwkbdState kb;
	swkbdInit(&kb, numeric ? SWKBD_TYPE_NUMPAD : SWKBD_TYPE_NORMAL, 2, (int)n - 1);
	swkbdSetHintText(&kb, hint);
	swkbdSetValidation(&kb, allow_empty ? SWKBD_ANYTHING : SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
	if (secret) swkbdSetPasswordMode(&kb, SWKBD_PASSWORD_HIDE_DELAY);
	if (initial && initial[0]) swkbdSetInitialText(&kb, initial);
	out[0] = 0;
	return swkbdInputText(&kb, out, n) == SWKBD_BUTTON_CONFIRM;
}

static void apply_settings(void) {
	const Settings *s = &ui.settings;
	AudioSettings a = {s->battle_music, s->lobby_music, s->cries, s->sfx, s->volume, s->sfx_volume};
	if (sound) audio_settings(&a);
	client.anim_speed = s->animations ? 100 : 0;
	settings_save(s, SETTINGS_FILE);
}

static void save_login(void) {
	if (!ui.settings.auto_login) return;
	if (client.session[0]) {
		snprintf(ui.settings.session, sizeof ui.settings.session, "%s", client.session);
		ui.settings.name[0] = 0;
	}
	settings_save(&ui.settings, SETTINGS_FILE);
}

static void auto_login(void) {
	u64 start = osGetTime();
	while (client.connected && !client.challstr[0] && osGetTime() - start < 10000) {
		ps_poll(&client);
		gspWaitForVBlank();
	}
	if (ui.settings.session[0]) {
		if (!ps_login_session(&client, ui.settings.session)) {
			ui.settings.session[0] = 0;   /* expired: ask for the password again */
			settings_save(&ui.settings, SETTINGS_FILE);
		}
	} else if (ui.settings.name[0]) ps_login(&client, ui.settings.name, "");
}

static void connect_server(void) {
	u32 wifi = 0;
	if (R_SUCCEEDED(ACU_GetWifiStatus(&wifi)) && !wifi) {
		ps_log(&client, "No Wi-Fi. Turn on wireless and try again.");
		ui.show_log = true;
		return;
	}
	busy("Connecting...");
	if (!ps_connect(&client, SERVER_URL)) {
		ps_log(&client, "Check Wi-Fi and the system date and time.");
		return;
	}
	ui.show_log = false;
	/* log back in; the server then restores any battle in progress */
	if (ui.settings.auto_login) auto_login();
}

static void on_event(void *data, PSEvent ev, const char *arg) {
	(void)data;
	if (!sound) return;
	switch (ev) {
	case PS_EV_SWITCH: case PS_EV_FAINT: audio_cry(arg); break;
	case PS_EV_HIT: audio_sfx(SFX_HIT); break;
	case PS_EV_BATTLE_START: audio_scene(true); break;
	case PS_EV_BATTLE_END: audio_sfx(!strcmp(arg, "win") ? SFX_WIN : SFX_LOSE); break;
	case PS_EV_YOUR_TURN: audio_sfx(SFX_TURN); break;
	case PS_EV_CHALLENGE: audio_sfx(SFX_CHALLENGE); break;
	case PS_EV_PM: audio_sfx(SFX_PM); break;
	}
}

static bool handle(UINeed need) {
	char text[300], name[19];
	switch (need) {
	case UI_QUIT: return false;
	case UI_NEED_CONNECT: connect_server(); break;
	case UI_NEED_GUEST:
	case UI_NEED_LOGIN: {
		char pass[128] = "";
		if (!ask("Username", name, sizeof name, false, false, false, typed_name)) break;
		snprintf(typed_name, sizeof typed_name, "%s", name);
		if (need == UI_NEED_LOGIN && !ask("Password", pass, sizeof pass, true, false, false, NULL)) break;
		busy("Logging in...");
		if (ps_login(&client, name, pass)) {
			if (!pass[0] && ui.settings.auto_login) {
				snprintf(ui.settings.name, sizeof ui.settings.name, "%s", name);
				ui.settings.session[0] = 0;
				settings_save(&ui.settings, SETTINGS_FILE);
			}
			save_login();
			ui.show_log = false;
		}
		memset(pass, 0, sizeof pass);
		break;
	}
	case UI_NEED_OPPONENT:
		if (ask("Friend's username", name, sizeof name, false, false, false, NULL)) {
			const PSFormat *f = ps_format(&client, ui.format);
			bool need_team = f && f->need_team;
			if (!need_team || ui.team >= 0)
				ps_challenge(&client, name, ui.format, need_team ? ui.teams[ui.team].packed : NULL);
			ui.show_log = true;
		}
		break;
	case UI_NEED_CHAT:
		/* keep chat from being read as a command */
		if (ask("Message", text + 1, 200, false, false, false, NULL)) {
			text[0] = text[1] == '!' ? ' ' : '/';
			ps_send(&client, client.battle.room, text[1] == '/' || text[1] == '!' ? text : text + 1);
		}
		break;
	case UI_NEED_TEXT: {
		size_t max = ui.ask.max > 0 && ui.ask.max < 250 ? (size_t)ui.ask.max + 1 : 64;
		bool empty_ok = ui.ask.kind == ASK_NICKNAME;
		if (ask(ui.ask.hint, text, max, false, ui.ask.numeric, empty_ok, ui.ask.initial)) ui_text_done(&ui, &client, text);
		else ui.ask.kind = ASK_NONE;
		break;
	}
	case UI_NEED_IMPORT: {
		char path[200], err[96];
		if (!ask("pokepast.es code or link", text, 96, false, false, false, NULL)) break;
		busy("Downloading team...");
		bool ok = paste_import(PASTE_URL, CA_FILE, text, ui.team_dir, path, sizeof path, err, sizeof err);
		ps_log(&client, ok ? "Team imported." : "%s", err);
		ui_reload_teams(&ui);
		ui.show_log = false;
		break;
	}
	case UI_NEED_SHARE: {
		draw();
		char link[160];
		bool ok = paste_share(PASTE_URL, CA_FILE, &ui.edit, client.named ? client.username : "", link, sizeof link);
		snprintf(ui.message, sizeof ui.message, ok ? "Shared! Open this on any device:\n%s" : "Could not upload to pokepast.es.%s", ok ? link : "");
		break;
	}
	case UI_NEED_LOGOUT:
		if (ui.settings.session[0]) { busy("Logging out..."); ps_logout_session(&client, ui.settings.session); }
		else if (client.connected) ps_send(&client, "", "/logout");
		ui.settings.session[0] = ui.settings.name[0] = 0;
		settings_save(&ui.settings, SETTINGS_FILE);
		ui.show_log = false;
		break;
	default: break;
	}
	return true;
}

int main(void) {
	gfxInitDefault();
	acInit();
	if (!gfx3ds_init()) {
		acExit();
		gfxExit();
		return 1;
	}
	osSetSpeedupEnable(true); /* New 3DS: faster CPU */
	ps_init(&client, CA_FILE);
	client.on_event = on_event;

	mkdir("sdmc:/3ds", 0777);
	mkdir(HOME_DIR, 0777);
	mkdir(HOME_DIR "/teams", 0777);
	ui_init(&ui, HOME_DIR "/teams");
	/* offline battles: the packed engine, and how much memory it may use on this model */
	bool new3ds = false;
	APT_CheckNew3DS(&new3ds);
	snprintf(ui.engine_dir, sizeof ui.engine_dir, "romfs:/sim");
	/* what the heap can spare after the rest of the app (sprites, music, the network) */
	size_t heap = envGetHeapSize(), keep = 14u << 20, cap = (new3ds ? 48u : 24u) << 20;
	ui.engine_limit = heap > keep + cap ? cap : heap > keep + (8u << 20) ? heap - keep : 8u << 20;
	ui.engine_reset = ui.engine_limit * 5 / 8;
	settings_load(&ui.settings, SETTINGS_FILE);
	if (ui.settings.format[0]) snprintf(ui.format, sizeof ui.format, "%s", ui.settings.format);
	if (ui.settings.team[0]) { snprintf(ui.team_name, sizeof ui.team_name, "%s", ui.settings.team); ui_reload_teams(&ui); }

	u32 *soc = memalign(0x1000, SOC_SIZE);
	bool ready = R_SUCCEEDED(romfsInit());
	ready = ready && soc && R_SUCCEEDED(socInit(soc, SOC_SIZE));
	ready = ready && R_SUCCEEDED(sslcInit(0)); /* random numbers for TLS */
	ready = ready && curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
	if (ready) {
		sprites_init(SPRITE_URL, HOME_DIR "/sprites", CA_FILE);
		pack_init(SPRITE_URL, HOME_DIR "/sprites", HOME_DIR "/audio", CA_FILE);
		if (anims_open("romfs:/anims.bin")) field_prefetch();
		audio_init(HOME_DIR "/audio", SITE_URL, CA_FILE);
		sound = audio3ds_start();
	}
	apply_settings();
	ps_log(&client, ready ? "D-pad + A or touch to select. B: back. L/R: battle log." : "Startup failed. Press START.");
	if (ready && !sound) ps_log(&client, "No sound: run DSP1 once to dump the sound firmware.");
	/* straight to the lobby: connect right away, logging in if there's a saved login */
	if (ready) connect_server();

	bool was_battling = false;
	while (aptMainLoop()) {
		hidScanInput();
		u32 down = hidKeysDown();
		if (!ready) {
			if (down & KEY_START) break;
		} else {
			ps_poll(&client);
			sprites_poll();
			audio_poll();
			bool battling = client.battle.room[0];
			if (was_battling && !battling && sound) audio_scene(false);
			was_battling = battling;
			if (client.session[0] && strcmp(client.session, ui.settings.session)) save_login();
			/* hold Y to inspect; L/R then steps through the Pokemon on the field */
			u32 held = hidKeysHeld();
			ui.inspect = held & KEY_Y;
			if (!ui.inspect) ui.inspect_target = -1;
			else if (down & (KEY_L | KEY_R)) {
				ui.inspect_target = ui.inspect_target < 0 ? 0 : ui.inspect_target + ((down & KEY_R) ? 1 : 5);
				down &= ~(u32)(KEY_L | KEY_R);
			}
			/* D-pad, Circle Pad and C-stick move the cursor; holding repeats */
			u32 dirs = held & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_CSTICK_UP | KEY_CSTICK_DOWN | KEY_CSTICK_LEFT | KEY_CSTICK_RIGHT);
			static u64 repeat_at;
			static u32 last_dirs;
			u64 now_ms = osGetTime();
			u32 step = 0;
			if (dirs != last_dirs) { step = dirs; repeat_at = now_ms + 380; }
			else if (dirs && now_ms >= repeat_at) { step = dirs; repeat_at = now_ms + 90; }
			last_dirs = dirs;
			/* never apply a press to a menu the player has not seen yet */
			if (ui_current(&ui, &client)) {
				int choice = -1;
				if (step & (KEY_UP | KEY_CSTICK_UP)) ui_navigate(&ui, 0, -1);
				else if (step & (KEY_DOWN | KEY_CSTICK_DOWN)) ui_navigate(&ui, 0, 1);
				else if (step & (KEY_LEFT | KEY_CSTICK_LEFT)) ui_navigate(&ui, -1, 0);
				else if (step & (KEY_RIGHT | KEY_CSTICK_RIGHT)) ui_navigate(&ui, 1, 0);
				if (down & KEY_A) choice = ui.cursor;
				if (down & KEY_TOUCH) {
					touchPosition t;
					hidTouchRead(&t);
					choice = ui_button_at(&ui, t.px, t.py);
				}
				if (down & KEY_START) ui.view = VIEW_QUIT;
				else if (down & KEY_B) { ui_back(&ui, &client); if (sound) audio_sfx(SFX_BACK); }
				else if (down & KEY_L) ui_shoulder(&ui, &client, -1);
				else if (down & KEY_R) ui_shoulder(&ui, &client, 1);
				else if (choice >= 0 && choice < ui.count) {
					if (sound) audio_sfx(ui.buttons[choice].enabled ? SFX_SELECT : SFX_ERROR);
					if (!handle(ui_activate(&ui, &client, choice))) break;
				}
			}
			if (ui.settings_changed) { ui.settings_changed = false; apply_settings(); }
		}
		draw();
	}

	offline_shutdown();
	pack_shutdown();   /* cuts its downloads short and waits for its threads */
	audio3ds_stop();
	audio_shutdown();
	sprites_free();
	ps_free(&client);
	ui_free(&ui);
	curl_global_cleanup();
	sslcExit();
	socExit();
	free(soc);
	anims_close();   /* its file is on romfs: close it while romfs is still there */
	romfsExit();
	gfx3ds_exit();
	acExit();
	gfxExit();
	return 0;
}
