/* Feeds audio_render's output to the 3DS DSP from its own thread. */
#include <3ds.h>
#include <string.h>
#include "audio.h"
#include "audio3ds.h"

#define FRAMES 1024
#define BUFFERS 4

static LightLock lock;
static LightEvent wake;
static Thread thread;
static volatile bool quit;
static ndspWaveBuf bufs[BUFFERS];
static int16_t *mem;
static bool running;

void audio_lock(void) { LightLock_Lock(&lock); }
void audio_unlock(void) { LightLock_Unlock(&lock); }

static void on_dsp(void *data) {
	(void)data;
	LightEvent_Signal(&wake);
}

static void feed(void *arg) {
	(void)arg;
	audio_render_reset();
	while (!quit) {
		for (int i = 0; i < BUFFERS; i++) {
			ndspWaveBuf *b = &bufs[i];
			if (b->status != NDSP_WBUF_FREE && b->status != NDSP_WBUF_DONE) continue;
			audio_render(b->data_pcm16, FRAMES);
			DSP_FlushDataCache(b->data_pcm16, FRAMES * sizeof(int16_t));
			ndspChnWaveBufAdd(0, b);
		}
		LightEvent_Wait(&wake);
	}
	audio_render_reset();
}

bool audio3ds_start(void) {
	LightLock_Init(&lock);
	/* needs the DSP firmware, dumped once with the DSP1 homebrew */
	if (R_FAILED(ndspInit())) return false;
	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	ndspChnReset(0);
	ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
	ndspChnSetRate(0, AUDIO_RATE);
	ndspChnSetFormat(0, NDSP_FORMAT_MONO_PCM16);
	float mix[12] = {1.0f, 1.0f};
	ndspChnSetMix(0, mix);
	mem = linearAlloc(FRAMES * BUFFERS * sizeof(int16_t));
	if (!mem) { ndspExit(); return false; }
	memset(mem, 0, FRAMES * BUFFERS * sizeof(int16_t));
	memset(bufs, 0, sizeof bufs);
	for (int i = 0; i < BUFFERS; i++) {
		bufs[i].data_pcm16 = mem + i * FRAMES;
		bufs[i].nsamples = FRAMES;
		bufs[i].status = NDSP_WBUF_FREE;
	}
	LightEvent_Init(&wake, RESET_ONESHOT);
	ndspSetCallback(on_dsp, NULL);
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	quit = false;
	/* a little more urgent than the main loop, so the sound never starves */
	thread = threadCreate(feed, NULL, 64 * 1024, prio - 1, -2, false);
	if (!thread) { linearFree(mem); ndspExit(); return false; }
	running = true;
	return true;
}

void audio3ds_stop(void) {
	if (!running) return;
	quit = true;
	LightEvent_Signal(&wake);
	threadJoin(thread, U64_MAX);
	threadFree(thread);
	ndspChnWaveBufClear(0);
	ndspExit();
	linearFree(mem);
	running = false;
}
