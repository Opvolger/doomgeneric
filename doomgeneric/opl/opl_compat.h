// SPDX-License-Identifier: GPL-2.0-or-later
//
// What i_oplmusic.c of Chocolate Doom 2.2.1 expects and doomgeneric does not have. The compiler
// includes this before every file in this directory (-include).
//
#ifndef OPL_COMPAT_H
#define OPL_COMPAT_H

typedef enum { opl_v_old, opl_v_new } opl_driver_ver_t;

// midifile.c: MIDI files are big-endian, this computer is little-endian
#define SDL_SwapBE16(x) __builtin_bswap16(x)
#define SDL_SwapBE32(x) __builtin_bswap32(x)

#define music_opl_module DG_music_module

#endif
