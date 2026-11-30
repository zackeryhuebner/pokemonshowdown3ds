#ifndef AUDIO3DS_H
#define AUDIO3DS_H
#include <stdbool.h>
bool audio3ds_start(void);   /* false without the DSP firmware */
void audio3ds_stop(void);
#endif
