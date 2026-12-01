/* Hosts Pokemon Showdown's battle engine (tools/offline.js and the files tools/gen-sim.js packs)
   in QuickJS, on a thread of its own. The main thread queues commands; the engine thread runs them
   and queues the engine's messages, which engine_poll() hands to the client. The JavaScript runtime
   is only ever touched by the engine thread. */
#include "engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <malloc.h>
#include "quickjs/quickjs.h"

#ifdef __3DS__
#include <3ds.h>
static Thread thread;
static LightLock lock_;
static LightEvent wake_;
static void lock_init(void) { LightLock_Init(&lock_); LightEvent_Init(&wake_, RESET_ONESHOT); }
static void lock(void) { LightLock_Lock(&lock_); }
static void unlock(void) { LightLock_Unlock(&lock_); }
static void signal_worker(void) { LightEvent_Signal(&wake_); }
static void wait_for_work(void) { LightEvent_Wait(&wake_); }   /* called unlocked */
#define STACK_SIZE (1024 * 1024)
#else
#include <pthread.h>
static pthread_t thread;
static pthread_mutex_t lock_ = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake_ = PTHREAD_COND_INITIALIZER;
static bool signalled;
static void lock_init(void) {}
static void lock(void) { pthread_mutex_lock(&lock_); }
static void unlock(void) { pthread_mutex_unlock(&lock_); }
static void signal_worker(void) { pthread_mutex_lock(&lock_); signalled = true; pthread_cond_signal(&wake_); pthread_mutex_unlock(&lock_); }
static void wait_for_work(void) {
	pthread_mutex_lock(&lock_);
	while (!signalled) pthread_cond_wait(&wake_, &lock_);
	signalled = false;
	pthread_mutex_unlock(&lock_);
}
#define STACK_SIZE (1024 * 1024)
#endif

/* ---------- shared between the threads (guarded by lock) ---------- */

typedef enum { JOB_START, JOB_SEND, JOB_TEAM, JOB_WARM } JobKind;
typedef struct { JobKind kind; char *text; } Job;
typedef struct { char **items; size_t len, cap; } List;

static List out;                     /* messages for the client */
static Job *jobs;
static size_t njobs, jobs_cap;
static volatile EngineState state = ENGINE_CLOSED;
static volatile bool working, quit;
static char error[1024];
/* kept by the QuickJS copy in source/quickjs: the last allocation it refused */
extern size_t js_oom_size, js_oom_tracked;
extern const void *js_oom_at, *js_oom_throw;
extern unsigned js_oom_count, js_oom_null;
static char *team_result;
static size_t memory_used;
static bool started;

/* ---------- engine thread only ---------- */

static JSRuntime *rt;
static JSContext *ctx;
static char base[200];
static size_t limit, reset_above, active_limit;
static bool plain;  /* set by the first try failing */
static bool last_oom;  /* the last error was running out of memory */
/* for the error report when the engine fails: what the allocator saw, and what was loading */
static size_t live, failed_size;
static unsigned failed;
static char loading[64];
static char stage[32];   /* how the module being loaded got on: bytecode, source */

static int loaded_gen;

static EngineEmit emit_fn;
static void *emit_data;

static bool list_push(List *l, char *s) {
	if (l->len == l->cap) {
		size_t cap = l->cap ? l->cap * 2 : 32;
		char **p = realloc(l->items, cap * sizeof *p);
		if (!p) return false;
		l->items = p;
		l->cap = cap;
	}
	l->items[l->len++] = s;
	return true;
}

static char *read_file(const char *path, size_t *len) {
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *buf = n >= 0 ? malloc((size_t)n + 1) : NULL;
	if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); buf = NULL; }
	fclose(f);
	if (!buf) return NULL;
	buf[n] = 0;
	if (len) *len = (size_t)n;
	return buf;
}

static void set_error(const char *msg) {
	lock();
	snprintf(error, sizeof error, "%s", msg);
	unlock();
}

/* keeps the exception's message and stack for engine_error() */
static void take_exception(void) {
	JSValue e = JS_GetException(ctx);
	const char *msg = JS_ToCString(ctx, e);
	JSValue stack = JS_GetPropertyStr(ctx, e, "stack");
	const char *st = JS_IsUndefined(stack) ? NULL : JS_ToCString(ctx, stack);
	char note[440] = "";
	bool oom = !msg || !strcmp(msg, "null") || !strcmp(msg, "[uninitialized]") || strstr(msg, "out of memory") || strstr(msg, "Engine threw");
	last_oom = oom;
	if (oom) {
		/* enough to tell the engine's cap, the 3DS running out and anything else apart */
		size_t len = (size_t)snprintf(note, sizeof note, "\nEngine %.1f/%.1f MB%s, %u failed (%u B), %s [%s]",
			(double)live / 1048576, (double)active_limit / 1048576, plain ? " (plain)" : "", failed, (unsigned)failed_size,
			loading[0] ? (strrchr(loading, '/') ? strrchr(loading, '/') + 1 : loading) : "start", stage);
		/* the code addresses are looked up in this build's .elf */
		len += (size_t)snprintf(note + len, sizeof note - len, "\nRefused %u: last %lu B by %08lx (QJS %.1f MB), throw %08lx, null %u",
			js_oom_count, (unsigned long)js_oom_size, (unsigned long)(uintptr_t)js_oom_at, (double)js_oom_tracked / 1048576,
			(unsigned long)(uintptr_t)js_oom_throw, js_oom_null);
		/* offline.js's checks of iteration, run before anything loads */
		JSValue g = JS_GetGlobalObject(ctx), pr = JS_GetPropertyStr(ctx, g, "__probe");
		const char *ps = JS_IsString(pr) ? JS_ToCString(ctx, pr) : NULL;
		if (ps) { snprintf(note + len, sizeof note - len, "\nChecks %s", ps); JS_FreeCString(ctx, ps); }
		JS_FreeValue(ctx, pr);
		JS_FreeValue(ctx, g);
	}
	char buf[620];
	/* the loader's own stack says nothing when offline.js already named the module */
	if (st && msg && strstr(msg, "Engine threw")) { JS_FreeCString(ctx, st); st = NULL; }
	snprintf(buf, sizeof buf, "%.120s%s%s%.160s", oom ? (msg && strcmp(msg, "null") ? msg : "Engine error (no error object)") : msg, note, st ? "\n" : "", st ? st : "");
	set_error(buf);
	if (st) JS_FreeCString(ctx, st);
	if (msg) JS_FreeCString(ctx, msg);
	JS_FreeValue(ctx, stack);
	JS_FreeValue(ctx, e);
}

static void full_path(const char *rel, char *out, size_t n) { snprintf(out, n, "%s/%s", base, rel); }

/* __read(path): a packed file's text, or null */
static JSValue js_read(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1) return JS_NULL;
	const char *rel = JS_ToCString(c, argv[0]);
	if (!rel) return JS_EXCEPTION;
	char path[400];
	full_path(rel, path, sizeof path);
	JS_FreeCString(c, rel);
	size_t len = 0;
	char *text = read_file(path, &len);
	if (!text) return JS_NULL;
	JSValue s = JS_NewStringLen(c, text, len);
	free(text);
	return s;
}

/* __exists(path): whether a module is packed, as source or bytecode */
static JSValue js_exists(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1) return JS_FALSE;
	const char *rel = JS_ToCString(c, argv[0]);
	if (!rel) return JS_EXCEPTION;
	char path[400];
	full_path(rel, path, sizeof path);
	JS_FreeCString(c, rel);
	FILE *f = fopen(path, "rb");
	size_t n = strlen(path);
	if (!f && n > 3 && !strcmp(path + n - 3, ".js") && n + 2 < sizeof path) {
		strcpy(path + n - 3, ".qbc");
		f = fopen(path, "rb");
	}
	if (f) fclose(f);
	return JS_NewBool(c, f != NULL);
}

static JSValue compile_source(JSContext *c, const char *src, size_t len, const char *name) {
	static const char head[] = "(function(exports,require,module,__filename,__dirname){", tail[] = "\n})";
	char *code = malloc(len + sizeof head + sizeof tail);
	if (!code) return JS_ThrowOutOfMemory(c);
	memcpy(code, head, sizeof head - 1);
	memcpy(code + sizeof head - 1, src, len);
	memcpy(code + sizeof head - 1 + len, tail, sizeof tail);
	JSValue fn = JS_Eval(c, code, len + sizeof head - 1 + sizeof tail - 1, name, JS_EVAL_TYPE_GLOBAL);
	free(code);
	return fn;
}

/* __load(path): a module's wrapper function, from its precompiled bytecode (.qbc) when that
   loads, otherwise compiled from the source; null if neither is packed */
static JSValue js_load(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1) return JS_NULL;
	const char *rel = JS_ToCString(c, argv[0]);
	if (!rel) return JS_EXCEPTION;
	char path[400], name[300];
	full_path(rel, path, sizeof path);
	snprintf(name, sizeof name, "/%s", rel);
	snprintf(loading, sizeof loading, "%s", rel);
	snprintf(stage, sizeof stage, "start");
	JS_FreeCString(c, rel);
	size_t n = strlen(path), len;
	/* the plain retry reads sources only, in case the bytecode is what fails on the console */
	if (!plain && n > 3 && !strcmp(path + n - 3, ".js") && n + 2 < sizeof path) {
		strcpy(path + n - 3, ".qbc");
		char *bc = read_file(path, &len);
		strcpy(path + n - 3, ".js");
		if (bc) {
			snprintf(stage, sizeof stage, "bc read");
			JSValue obj = JS_ReadObject(c, (const uint8_t *)bc, len, JS_READ_OBJ_BYTECODE);
			snprintf(stage, sizeof stage, JS_IsException(obj) ? "bc bad" : "bc ok");
		if (getenv("ENGINE_TRACE")) fprintf(stderr, "bytecode %s: %s\n", path, JS_IsException(obj) ? "FAILED" : "ok");
			free(bc);
			if (!JS_IsException(obj)) {
				JSValue fn = JS_EvalFunction(c, obj);   /* frees obj */
				if (!JS_IsException(fn)) { snprintf(stage, sizeof stage, "bc run"); return fn; }
				snprintf(stage, sizeof stage, "bc eval bad");
			}
			JS_FreeValue(c, JS_GetException(c));   /* bytecode from another QuickJS version: use the source */
		}
	}
	char *src = read_file(path, &len);
	if (!src) return JS_NULL;
	snprintf(stage, sizeof stage, "src");
	JSValue fn = compile_source(c, src, len, name);
	if (JS_IsException(fn)) snprintf(stage, sizeof stage, "src bad");
	free(src);
	return fn;
}

/* __compile(src, name): kept for loading source that isn't a file */
static JSValue js_compile(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 2) return JS_UNDEFINED;
	size_t len;
	const char *src = JS_ToCStringLen(c, &len, argv[0]);
	const char *name = JS_ToCString(c, argv[1]);
	JSValue fn = src && name ? compile_source(c, src, len, name) : JS_EXCEPTION;
	if (src) JS_FreeCString(c, src);
	if (name) JS_FreeCString(c, name);
	return fn;
}

static JSValue js_emit(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1) return JS_UNDEFINED;
	const char *s = JS_ToCString(c, argv[0]);
	if (!s) return JS_EXCEPTION;
	char *copy = strdup(s);
	JS_FreeCString(c, s);
	lock();
	bool ok = copy && list_push(&out, copy);
	unlock();
	if (!ok) { free(copy); return JS_ThrowOutOfMemory(c); }
	return JS_UNDEFINED;
}

static JSValue js_quiet(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)c; (void)this_val; (void)argc; (void)argv;
	return JS_UNDEFINED;
}

static void core_free(void) {
	if (ctx) JS_FreeContext(ctx);
	if (rt) JS_FreeRuntime(rt);
	ctx = NULL;
	rt = NULL;
	loaded_gen = 0;
}

/* QuickJS's defaults read entropy from /dev/urandom and measure blocks with malloc_usable_size
   only on the systems it knows. The 3DS has neither as far as QuickJS can tell: without these,
   JS_NewRuntime fails outright there, and the memory limit can't see how much is in use. */
static int random_bytes(void *opaque, uint8_t *buf, size_t len) {
	(void)opaque;
#ifdef __3DS__
	if (!plain && R_SUCCEEDED(sslcGenerateRandomData(buf, (u32)len))) return 0;
	uint64_t x = svcGetSystemTick() | 1;
#else
	static uint64_t calls;
	uint64_t x = ((uint64_t)time(NULL) << 20 ^ (uint64_t)(uintptr_t)buf ^ ++calls * 0x9E3779B97F4A7C15ull) | 1;
#endif
	for (size_t i = 0; i < len; i++) {   /* xorshift64*: only seeds hash tables and Math.random */
		x ^= x >> 12;
		x ^= x << 25;
		x ^= x >> 27;
		buf[i] = (uint8_t)((x * 0x2545F4914F6CDD1Dull) >> 56);
	}
	return 0;
}

/* each block carries its size in front, so the memory limit counts exactly what QuickJS holds,
   whatever the C library can tell about its blocks */

#define HEAD 8
static void *mem_malloc(void *opaque, size_t size) {
	(void)opaque;
	unsigned char *p = size < ((size_t)-1 - HEAD) ? malloc(size + HEAD) : NULL;
	if (!p) { failed++; failed_size = size; return NULL; }
	*(size_t *)p = size;
	live += size;
	return p + HEAD;
}
static void *mem_calloc(void *opaque, size_t count, size_t size) {
	if (size && count > ((size_t)-1 - HEAD) / size) { failed++; failed_size = (size_t)-1; return NULL; }
	void *p = mem_malloc(opaque, count * size);
	if (p) memset(p, 0, count * size);
	return p;
}
static void mem_free(void *opaque, void *ptr) {
	(void)opaque;
	if (!ptr) return;
	unsigned char *p = (unsigned char *)ptr - HEAD;
	live -= *(size_t *)p;
	free(p);
}
static void *mem_realloc(void *opaque, void *ptr, size_t size) {
	(void)opaque;
	if (!ptr) return mem_malloc(opaque, size);
	unsigned char *old = (unsigned char *)ptr - HEAD;
	size_t was = *(size_t *)old;
	unsigned char *p = size < ((size_t)-1 - HEAD) ? realloc(old, size + HEAD) : NULL;
	if (!p) { failed++; failed_size = size; return NULL; }
	*(size_t *)p = size;
	live += size - was;
	return p + HEAD;
}
static size_t mem_usable(const void *ptr) { return ptr ? *(const size_t *)((const unsigned char *)ptr - HEAD) : 0; }
static const JSMallocFunctions MEMORY = {mem_calloc, mem_malloc, mem_free, mem_realloc, mem_usable};

static bool core_init(void) {
	/* plain: QuickJS's own allocator and no cap, the second try if the first fails */
	JSRuntimeOptions options = {.version = JS_RUNTIME_OPTIONS_VERSION, .malloc_functions = plain ? NULL : &MEMORY,
		.random_bytes = random_bytes};
	live = failed_size = 0;
	failed = 0;
	js_oom_size = js_oom_tracked = 0;
	js_oom_at = js_oom_throw = NULL;
	js_oom_count = js_oom_null = 0;
	loading[0] = 0;
	rt = JS_NewRuntime3(&options);
	if (!rt) { set_error("Not enough memory to start the battle engine."); return false; }
	active_limit = limit;
#ifdef __3DS__
	{   /* never more than the heap has free, keeping some for the rest of the app */
		struct mallinfo mi = mallinfo();
		size_t heap = envGetHeapSize(), used = (size_t)(mi.arena - mi.fordblks), reserve = 3u << 20;
		size_t room = heap > used + reserve + (4u << 20) ? heap - used - reserve : 4u << 20;
		if (!active_limit || active_limit > room) active_limit = room;
	}
#endif
	if (plain) active_limit = 0;
	if (active_limit) JS_SetMemoryLimit(rt, active_limit);
#ifdef __3DS__
	/* QuickJS finds the stack with __builtin_frame_address, which can't be trusted in this ARM build:
	   a bad value makes every call look like a stack overflow, and the error itself can't be built.
	   The engine's code is shallow, and the thread has its own 1 MB stack. */
	JS_SetMaxStackSize(rt, 0);
#else
	JS_SetMaxStackSize(rt, STACK_SIZE - 128 * 1024);
#endif
	ctx = JS_NewContext(rt);
	if (!ctx) { core_free(); set_error("Not enough memory to start the battle engine."); return false; }
	JSValue global = JS_GetGlobalObject(ctx);
	JS_SetPropertyStr(ctx, global, "__read", JS_NewCFunction(ctx, js_read, "__read", 1));
	JS_SetPropertyStr(ctx, global, "__exists", JS_NewCFunction(ctx, js_exists, "__exists", 1));
	JS_SetPropertyStr(ctx, global, "__load", JS_NewCFunction(ctx, js_load, "__load", 1));
	JS_SetPropertyStr(ctx, global, "__compile", JS_NewCFunction(ctx, js_compile, "__compile", 2));
	JS_SetPropertyStr(ctx, global, "__emit", JS_NewCFunction(ctx, js_emit, "__emit", 1));
	JSValue console = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, console, "log", JS_NewCFunction(ctx, js_quiet, "log", 1));
	JS_SetPropertyStr(ctx, console, "warn", JS_NewCFunction(ctx, js_quiet, "warn", 1));
	JS_SetPropertyStr(ctx, console, "error", JS_NewCFunction(ctx, js_quiet, "error", 1));
	JS_SetPropertyStr(ctx, global, "console", console);
	JS_FreeValue(ctx, global);

	char path[400];
	full_path("offline.js", path, sizeof path);
	size_t len;
	char *src = read_file(path, &len);
	if (!src) { set_error("The offline battle engine is missing from the app."); core_free(); return false; }
	JSValue r = JS_Eval(ctx, src, len, "offline.js", JS_EVAL_TYPE_GLOBAL);
	free(src);
	if (JS_IsException(r)) { take_exception(); core_free(); return false; }
	JS_FreeValue(ctx, r);
	return true;
}

/* calls a global function with one string; returns its result (caller frees) */
static JSValue call(const char *fn, const char *arg) {
	JSValue global = JS_GetGlobalObject(ctx);
	JSValue f = JS_GetPropertyStr(ctx, global, fn);
	JSValue a = JS_NewString(ctx, arg ? arg : "");
	JSValue r = JS_Call(ctx, f, global, 1, &a);
	if (JS_IsException(r)) take_exception();
	JS_FreeValue(ctx, a);
	JS_FreeValue(ctx, f);
	JS_FreeValue(ctx, global);
	return r;
}

/* the generation in a start command's JSON, or in a bare format id */
static int format_gen(const char *text) {
	const char *f = strstr(text, "\"format\":\"gen");
	if (f) return f[13] - '0';
	return !strncmp(text, "gen", 3) && text[3] >= '1' && text[3] <= '9' ? text[3] - '0' : 9;
}

static bool run_once(Job *job) {
	JSValue r = JS_UNDEFINED;
	if (job->kind == JOB_START) {
		/* a heap full of other generations' data: start afresh for this one */
		int gen = format_gen(job->text);
		if (reset_above && loaded_gen && gen != loaded_gen && engine_memory_used() > reset_above) {
			core_free();
			if (!core_init()) { state = ENGINE_FAILED; return true; }
		}
		loaded_gen = gen;
		JS_RunGC(rt);   /* the last battle's leftovers */
		r = call("offline_start", job->text);
	} else if (job->kind == JOB_SEND) {
		r = call("offline_send", job->text);
	} else if (job->kind == JOB_WARM) {
		int gen = format_gen(job->text);
		if (reset_above && loaded_gen && gen != loaded_gen && engine_memory_used() > reset_above) {
			core_free();
			if (!core_init()) { state = ENGINE_FAILED; return true; }
		}
		loaded_gen = gen;
		r = call("offline_warm", job->text);
	} else {
		r = call("offline_team", job->text);
		const char *s = JS_IsException(r) ? NULL : JS_ToCString(ctx, r);
		char *copy = strdup(s ? s : "");
		if (s) JS_FreeCString(ctx, s);
		lock();
		free(team_result);
		team_result = copy;
		unlock();
	}
	bool ok = !JS_IsException(r);
	JS_FreeValue(ctx, r);
	return ok;
}

static void run(Job *job) {
	last_oom = false;
	if (run_once(job) || !last_oom || plain || job->kind == JOB_SEND) return;
	/* out of memory with the engine's own allocator and cap: once more the plain way */
	char first[620];
	lock();
	snprintf(first, sizeof first, "%s", error);
	unlock();
	core_free();
	plain = true;
	if (!core_init()) { set_error(first); state = ENGINE_FAILED; return; }
	set_error("");
	if (!run_once(job)) {
		char second[620];
		lock();
		snprintf(second, sizeof second, "%s", error);
		unlock();
		char both[1024];
		snprintf(both, sizeof both, "%.480s\nRetry without bytecode:\n%.480s", first, second);
		set_error(both);
	}
}

static void worker_main(void *arg) {
	(void)arg;
	if (getenv("ENGINE_PLAIN")) plain = true;
	bool ok = core_init();
	if (!ok) {   /* once more the plain way; if that fails too, the first report is the useful one */
		char first[620];
		lock();
		snprintf(first, sizeof first, "%s", error);
		unlock();
		plain = true;
		ok = core_init();
		if (ok) set_error("");
		else {   /* both reports: the second one read sources only, no bytecode */
			char second[620], both[1024];
			lock();
			snprintf(second, sizeof second, "%s", error);
			unlock();
			snprintf(both, sizeof both, "%.480s\nRetry without bytecode:\n%.480s", first, second);
			set_error(both);
		}
	}
	state = ok ? ENGINE_READY : ENGINE_FAILED;
	while (!quit) {
		lock();
		bool have = njobs > 0;
		Job job = {0};
		if (have) {
			job = jobs[0];
			memmove(jobs, jobs + 1, --njobs * sizeof *jobs);
			working = true;
		}
		unlock();
		if (!have) { wait_for_work(); continue; }
		if (state == ENGINE_READY) run(&job);
		free(job.text);
		size_t used = 0;
		if (rt) {
			JSMemoryUsage u;
			JS_ComputeMemoryUsage(rt, &u);
			used = plain ? (size_t)u.memory_used_size : live;
		}
		lock();
		memory_used = used;
		working = false;
		unlock();
	}
	core_free();
}

#ifndef __3DS__
static void *worker_pthread(void *arg) { worker_main(arg); return NULL; }
#endif

/* ---------- main thread ---------- */

bool engine_open(const char *dir, size_t memory_limit, size_t reset) {
	if (started) return state != ENGINE_FAILED;
	snprintf(base, sizeof base, "%s", dir);
	limit = memory_limit;
	reset_above = reset;
	error[0] = 0;
	quit = false;
	state = ENGINE_LOADING;
	lock_init();
#ifdef __3DS__
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	/* below the main loop, so the screens stay smooth; it runs while the main loop waits for vsync */
	thread = threadCreate(worker_main, NULL, STACK_SIZE, prio + 1, -2, false);
	if (!thread) { state = ENGINE_FAILED; snprintf(error, sizeof error, "Could not start the battle engine."); return false; }
#else
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setstacksize(&a, STACK_SIZE);
	if (pthread_create(&thread, &a, worker_pthread, NULL)) { state = ENGINE_FAILED; return false; }
	pthread_attr_destroy(&a);
#endif
	started = true;
	return true;
}

EngineState engine_state(void) { return state; }

const char *engine_error(void) {
	static char copy[1024];
	lock();
	snprintf(copy, sizeof copy, "%s", error);
	unlock();
	return copy;
}

void engine_set_emit(EngineEmit fn, void *data) {
	emit_fn = fn;
	emit_data = data;
}

static void post(JobKind kind, const char *text) {
	if (!started) return;
	char *copy = strdup(text ? text : "");
	if (!copy) return;
	lock();
	if (njobs == jobs_cap) {
		size_t cap = jobs_cap ? jobs_cap * 2 : 16;
		Job *j = realloc(jobs, cap * sizeof *j);
		if (j) { jobs = j; jobs_cap = cap; }
	}
	if (njobs < jobs_cap) jobs[njobs++] = (Job){kind, copy};
	else free(copy);
	unlock();
	signal_worker();
}

void engine_start(const char *json) { post(JOB_START, json); }
void engine_send(const char *text) { post(JOB_SEND, text); }
void engine_warm(const char *format) { post(JOB_WARM, format); }
void engine_request_team(const char *format) {
	lock();
	free(team_result);
	team_result = NULL;
	unlock();
	post(JOB_TEAM, format);
}

char *engine_take_team(void) {
	lock();
	char *t = team_result;
	team_result = NULL;
	unlock();
	return t;
}

void engine_poll(void) {
	if (!started) return;
	/* take the whole list at once; the callback may queue a reply with engine_send */
	lock();
	List batch = out;
	out = (List){0};
	unlock();
	for (size_t i = 0; i < batch.len; i++) {
		if (emit_fn) emit_fn(emit_data, batch.items[i]);
		free(batch.items[i]);
	}
	free(batch.items);
}

bool engine_busy(void) {
	lock();
	bool b = working || njobs > 0;
	unlock();
	return b;
}

size_t engine_memory_used(void) {
	lock();
	size_t m = memory_used;
	unlock();
	return m;
}

void engine_dump_memory(void *file) {
	/* tests only, while the engine is idle */
	if (!rt) return;
	JSMemoryUsage u;
	JS_ComputeMemoryUsage(rt, &u);
	JS_DumpMemoryUsage(file, &u, rt);
}

void engine_close(void) {
	if (!started) return;
	quit = true;
	signal_worker();
#ifdef __3DS__
	threadJoin(thread, U64_MAX);
	threadFree(thread);
#else
	pthread_join(thread, NULL);
#endif
	lock();
	for (size_t i = 0; i < out.len; i++) free(out.items[i]);
	free(out.items);
	out = (List){0};
	for (size_t i = 0; i < njobs; i++) free(jobs[i].text);
	free(jobs);
	jobs = NULL;
	njobs = jobs_cap = 0;
	free(team_result);
	team_result = NULL;
	unlock();
	started = false;
	state = ENGINE_CLOSED;
}
