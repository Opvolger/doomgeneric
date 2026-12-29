// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef OPL_RISCVDOS_H
#define OPL_RISCVDOS_H

#include <stdint.h>

void OPL_SetMixRate(unsigned int rate);     // before OPL_Init

// Make the next samples of the music and add them to the buffer (left, right, left, ...)
void OPL_MixInto(int32_t *stereo, unsigned int frames);

#endif
