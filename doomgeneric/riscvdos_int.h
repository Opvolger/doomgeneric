// SPDX-License-Identifier: GPL-2.0-or-later
//
// The kernel functions of RISC-V DOS that Doom uses, all in this file.
// An INT is an "ecall"; int_call() of the C library does it. Pointers are flat addresses.
//
#ifndef RISCVDOS_INT_H
#define RISCVDOS_INT_H

#include <dos.h>
#include <stdint.h>

static inline uint64_t dos_int(int nr, unsigned ax, uint64_t bx, uint64_t cx, uint64_t dx)
{
    struct dosregs r = { .ax = ax, .bx = bx, .cx = cx, .dx = dx };

    int_call(nr, &r);
    return r.ax;
}

// ---- INT 10h: screen ----

// 0x13 = 320x200 with 256 colours, 0x03 = text
static inline void bios_set_mode(int mode) { dos_int(0x10, mode, 0, 0, 0); }

// The 64000 byte drawing buffer of mode 13h
static inline uint8_t *bios_screen(void) { return (uint8_t *)dos_int(0x10, 0xf000, 0, 0, 0); }

// Show the drawing buffer; wait != 0: at the vertical blank
static inline void bios_show_screen(int wait) { dos_int(0x10, 0xf100 | !!wait, 0, 0, 0); }

// rgb: 3 bytes per colour, 6 bits each
static inline void bios_set_palette(int first, int count, const uint8_t *rgb)
{
    dos_int(0x10, 0x1012, first, count, (uintptr_t)rgb);
}

// Text mode: cursor, and a character with its attribute (the cursor does not move)
static inline void bios_set_cursor(int x, int y) { dos_int(0x10, 0x0200, 0, 0, y << 8 | x); }
static inline void bios_put_cell(int c, int attr) { dos_int(0x10, 0x0900 | c, attr, 1, 0); }

// ---- INT 16h: keyboard ----

// Next key event or 0. Bits 0-7: scan code (set 1), bit 8: extended (E0), bit 9: released
#define KEY_EXTENDED 0x100
#define KEY_RELEASED 0x200
static inline unsigned bios_key_event(void) { return dos_int(0x16, 0xf000, 0, 0, 0) & 0x3ff; }

// ---- INT 33h: mouse ----

// Movement since the last call (y: down is positive); returns the buttons: 1 left, 2 right, 4 middle
static inline int bios_mouse(int *dx, int *dy)
{
    struct dosregs r = { .ax = 0x0b };

    int_call(0x33, &r);
    *dx = (int16_t)r.cx;
    *dy = (int16_t)r.dx;
    r = (struct dosregs){ .ax = 3 };
    int_call(0x33, &r);
    return r.bx & 7;
}

// ---- time ----

static inline uint64_t bios_microseconds(void) { return dos_int(0x1a, 0xf000, 0, 0, 0); }

static inline void bios_wait(uint32_t us) { dos_int(0x15, 0x8600, 0, us >> 16, us & 0xffff); }

// ---- INT 66h: sound, see kernel/sound.c ----

#define SOUND_DEFAULT 1

// AH=00h: AX = version, 0 = no sound. AH=01h: BX = rate, CL = bits, CH = channels; AX = 0 if ok
static inline int bios_sound_open(int rate)
{
    return (dos_int(0x66, 0x0000, 0, 0, 0) & 0xffff) != 0
        && (dos_int(0x66, 0x0100, rate, 2 << 8 | 16, 0) & 0xffff) == 0;
}

// AH=02h: CX = frames (4 bytes: left, right), DX = pointer; AX = how many fitted. Never waits
static inline int bios_sound_write(const int16_t *stereo, int frames)
{
    return dos_int(0x66, 0x0200, 0, frames, (uintptr_t)stereo);
}

// AH=03h: AX = frames still to be played (all 32 bits)
static inline int bios_sound_queued(void) { return dos_int(0x66, 0x0300, 0, 0, 0); }

// AH=04h: stop and forget everything
static inline void bios_sound_stop(void) { dos_int(0x66, 0x0400, 0, 0, 0); }

#endif
