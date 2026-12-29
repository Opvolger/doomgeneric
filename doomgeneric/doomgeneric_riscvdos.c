// SPDX-License-Identifier: GPL-2.0-or-later
//
// doomgeneric for RISC-V DOS: screen mode 13h, key events and the clock through INT calls.
//
// Extra options: -novsync (do not wait for the vertical blank), -sound (see riscvdos_int.h).
//

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "doomkeys.h"
#include "doomtype.h"
#include "i_endoom.h"
#include "i_sound_riscvdos.h"
#include "i_system.h"
#include "i_video.h"
#include "m_argv.h"
#include "m_controls.h"

#include "doomgeneric.h"
#include "riscvdos_int.h"

#if DOOMGENERIC_RESX != 320 || DOOMGENERIC_RESY != 200 || !defined(CMAP256)
#error "Build with -DCMAP256 -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200"
#endif

#define ZONE_MB "32"    // the default of doomgeneric, 6 MB, is too little on 64-bit

static int graphics, vsync;

static void TextMode(void)
{
    if (graphics)
    {
        graphics = 0;
        bios_set_mode(0x03);
    }
}

static void Leave(void)
{
    exit(0);            // I_Quit does not do this
}

void DG_Init()
{
    // These run last, because D_DoomMain adds its own after them
    I_AtExit(Leave, false);
    I_AtExit(TextMode, true);

    // The keys of the original game. The default KEY_FIRE and KEY_USE of doomgeneric cannot be
    // stored in the configuration file, and with KEY_USE there is no space in savegame names.
    key_fire = KEY_RCTRL;
    key_use = ' ';
    key_strafeleft = ',';
    key_straferight = '.';

    // No waiting when measuring the speed
    vsync = !M_CheckParm("-novsync") && !M_CheckParm("-timedemo");
}

static void SetPalette(void)
{
    uint8_t rgb[256 * 3];
    int i;

    for (i = 0; i < 256; i++)
    {
        rgb[i * 3] = colors[i].r >> 2;
        rgb[i * 3 + 1] = colors[i].g >> 2;
        rgb[i * 3 + 2] = colors[i].b >> 2;
    }
    bios_set_palette(0, 256, rgb);
}

void DG_DrawFrame()
{
    // Text mode until the first frame, so that the messages at the start can be read
    if (!graphics)
    {
        void *first = DG_ScreenBuffer;
        uint8_t *screen;

        bios_set_mode(0x13);
        graphics = 1;
        screen = bios_screen();
        memcpy(screen, first, DOOMGENERIC_RESX * DOOMGENERIC_RESY);
        free(first);
        DG_ScreenBuffer = screen;       // from now on Doom copies straight to it
        palette_changed = true;
    }
    if (palette_changed)
    {
        SetPalette();
        palette_changed = false;
    }
    I_RISCVDOS_Mix();
    bios_show_screen(vsync);
}

void DG_SleepMs(uint32_t ms)
{
    bios_wait(ms * 1000);
}

uint32_t DG_GetTicksMs()
{
    static uint64_t start;
    uint64_t now = bios_microseconds();

    // From 1: i_timer.c takes 0 for "not started"
    if (!start)
    {
        start = now;
    }
    return (now - start) / 1000 + 1;
}

// Scan codes of a US keyboard. The number pad gives arrow keys, as if Num Lock is off.
static const unsigned char scan_to_doom[128] =
{
    0, KEY_ESCAPE, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', KEY_BACKSPACE, KEY_TAB,
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', KEY_ENTER, KEY_RCTRL, 'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', KEY_RSHIFT, '\\', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', KEY_RSHIFT, KEYP_MULTIPLY, KEY_RALT, ' ', KEY_CAPSLOCK,
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10,
    [0x46] = KEY_SCRLCK, KEYP_7, KEYP_8, KEYP_9, KEYP_MINUS, KEYP_4, KEYP_5, KEYP_6, KEYP_PLUS,
    KEYP_1, KEYP_2, KEYP_3, KEY_INS, KEY_DEL,
    [0x56] = '\\', [0x57] = KEY_F11, [0x58] = KEY_F12,
};

static unsigned char TranslateScanCode(unsigned event)
{
    unsigned code = event & 0x7f;

    if (event & KEY_EXTENDED)
    {
        switch (code)
        {
            case 0x35: return '/';
            case 0x37: return KEY_PRTSCR;
            case 0x45: case 0x46: return KEY_PAUSE;
            case 0x1c: case 0x1d: case 0x38:            // Enter, Ctrl, Alt on the right
            case 0x47: case 0x48: case 0x49: case 0x4b: case 0x4d:
            case 0x4f: case 0x50: case 0x51: case 0x52: case 0x53:
                break;
            default: return 0;      // also the "fake shift" codes around the arrow keys
        }
    }
    else if (code == 0x45)
    {
        return KEY_NUMLOCK;
    }
    return scan_to_doom[code];
}

// As I_ReadMouse of the original: once per I_StartTic
static void ReadMouse(void)
{
    static int old_buttons;
    int dx, dy, buttons = bios_mouse(&dx, &dy);
    event_t event;

    if (dx || dy || buttons != old_buttons)
    {
        old_buttons = buttons;
        memset(&event, 0, sizeof(event));
        event.type = ev_mouse;
        event.data1 = buttons;
        event.data2 = dx * 4;
        event.data3 = -dy * 4;
        D_PostEvent(&event);
    }
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    // Which keys are down, by scan code (index 128 and up: extended)
    static byte down[256];
    unsigned event;

    while ((event = bios_key_event()) != 0)
    {
        byte *state = &down[(event & 0x7f) | (event & KEY_EXTENDED ? 0x80 : 0)];

        *key = TranslateScanCode(event);
        *pressed = !(event & KEY_RELEASED);
        if (*key == 0)
        {
            continue;
        }

        // Doom counts Shift keys, so it must not see a repeated key, nor the release of
        // a key that was already down when the game started. Other keys may repeat.
        if (*pressed ? *state && *key == KEY_RSHIFT : !*state)
        {
            continue;
        }
        *state = *pressed;
        return 1;
    }
    ReadMouse();        // the keys are done
    return 0;
}

void DG_SetWindowTitle(const char *title)
{
}

// The text screen at the end. This replaces i_endoom.c.
void I_Endoom(byte *data)
{
    int x, y;

    TextMode();
    for (y = 0; y < 25; y++)
    {
        for (x = 0; x < 80; x++, data += 2)
        {
            bios_set_cursor(x, y);
            bios_put_cell(data[0], data[1]);
        }
    }
    bios_set_cursor(0, 23);
}

int main(int argc, char **argv)
{
    static char *args[80];
    int i;

    for (i = 0; i < argc && i < 70; i++)
    {
        args[i] = argv[i];
    }
    myargc = i;
    myargv = args;
    if (!M_CheckParm("-mb"))
    {
        args[i++] = "-mb";
        args[i++] = ZONE_MB;
    }
    if (!M_CheckParm("-extraconfig"))   // the name that Doom uses is too long for DOS
    {
        args[i++] = "-extraconfig";
        args[i++] = "DOOMEXT.CFG";
    }
    if (!SOUND_DEFAULT && !M_CheckParm("-sound"))
    {
        args[i++] = "-nosound";
    }

    doomgeneric_Create(i, args);
    for (;;)
    {
        doomgeneric_Tick();
    }
}
