/* Precompiles the packed battle engine to QuickJS bytecode, so the 3DS skips parsing it:
   every .js file under the folder gets a .qbc next to it, wrapped the way engine.c loads modules.
   Build: gcc -O2 -Isource tools/simc.c source/quickjs/{quickjs,libregexp,libunicode,dtoa}.c -lm -o simc
   Usage: simc romfs/sim */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "quickjs/quickjs.h"

static JSContext *ctx;
static int files, failures;
static size_t total;
static size_t root_len;   /* names are relative to the folder: "/sim/dex.js" */

static void compile(const char *path) {
	FILE *f = fopen(path, "rb");
	if (!f) return;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	static const char head[] = "(function(exports,require,module,__filename,__dirname){", tail[] = "\n})";
	char *code = malloc((size_t)n + sizeof head + sizeof tail);
	memcpy(code, head, sizeof head - 1);
	size_t got = fread(code + sizeof head - 1, 1, (size_t)n, f);
	fclose(f);
	memcpy(code + sizeof head - 1 + got, tail, sizeof tail);
	/* the module's name as the engine's loader knows it: "/sim/dex.js" */
	const char *name = path + root_len;
	JSValue obj = JS_Eval(ctx, code, got + sizeof head - 1 + sizeof tail - 1, name, JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
	free(code);
	if (JS_IsException(obj)) {
		JSValue e = JS_GetException(ctx);
		const char *m = JS_ToCString(ctx, e);
		fprintf(stderr, "%s: %s\n", path, m ? m : "error");
		JS_FreeCString(ctx, m);
		JS_FreeValue(ctx, e);
		failures++;
		return;
	}
	size_t size;
	uint8_t *bc = JS_WriteObject(ctx, &size, obj, JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE);
	JS_FreeValue(ctx, obj);
	char out[600];
	snprintf(out, sizeof out, "%.*s.qbc", (int)(strlen(path) - 3), path);
	FILE *o = fopen(out, "wb");
	if (!o || !bc || fwrite(bc, 1, size, o) != size) failures++;
	if (o) fclose(o);
	js_free(ctx, bc);
	files++;
	total += size;
}

static void walk(const char *dir) {
	DIR *d = opendir(dir);
	if (!d) return;
	struct dirent *e;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.') continue;
		char path[600];
		snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
		struct stat st;
		if (stat(path, &st)) continue;
		size_t len = strlen(e->d_name);
		if (S_ISDIR(st.st_mode)) walk(path);
		else if (len > 3 && !strcmp(e->d_name + len - 3, ".js") && strcmp(e->d_name, "offline.js")) compile(path);
	}
	closedir(d);
}

int main(int argc, char **argv) {
	if (argc < 2) { fprintf(stderr, "usage: simc <packed engine folder>\n"); return 2; }
	JSRuntime *rt = JS_NewRuntime();
	ctx = JS_NewContext(rt);
	char root[400];
	snprintf(root, sizeof root, "%s", argv[1]);
	while (strlen(root) > 1 && root[strlen(root) - 1] == '/') root[strlen(root) - 1] = 0;
	root_len = strlen(root);
	walk(root);
	fprintf(stderr, "%d modules compiled, %.1f MB of bytecode, %d failed\n", files, total / 1048576.0, failures);
	JS_FreeContext(ctx);
	JS_FreeRuntime(rt);
	return failures != 0;
}
