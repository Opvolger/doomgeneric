// SPDX-License-Identifier: GPL-2.0-or-later
//
// Sound for RISC-V DOS: mixes the sound effects and the OPL music to 48 kHz, 16 bit, stereo.
// There are no threads or interrupts: I_RISCVDOS_Mix() is called often, at least with every frame,
// and keeps the queue of the kernel filled. The output functions are in riscvdos_int.h.
//

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "deh_str.h"
#include "doomtype.h"
#include "i_sound.h"
#include "i_sound_riscvdos.h"
#include "m_misc.h"
#include "w_wad.h"
#include "z_zone.h"

#include "opl/opl_riscvdos.h"
#include "riscvdos_int.h"

#define RATE 48000
#define AHEAD (RATE / 10)       // samples to have waiting: 100 ms, about 3 frames
#define BLOCK 512
#define NUM_CHANNELS 16

typedef struct
{
    const byte *data;           // 8 bit, unsigned, mono; NULL: nothing is playing
    uint32_t length;
    uint64_t pos, step;         // in samples, with 32 bits after the point
    int left, right;            // volume, 0 to 254
} mix_channel_t;

// What is kept in sfxinfo_t.driver_data
typedef struct
{
    const byte *data;
    uint32_t length;
    int rate;
} sample_t;

static mix_channel_t channels[NUM_CHANNELS];
static boolean is_open;
static boolean use_prefix;

// i_sound.c needs these settings; there is no libsamplerate here
int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;

static boolean OpenOutput(void)
{
    if (!is_open)
    {
        is_open = bios_sound_open(RATE);
    }
    return is_open;
}

static void MixChannel(mix_channel_t *c, int32_t *out, int frames)
{
    for (; frames > 0; frames--, out += 2)
    {
        uint32_t i = c->pos >> 32;
        int a, b, v;

        if (i >= c->length)
        {
            c->data = NULL;
            return;
        }

        // A straight line between two samples
        a = c->data[i] - 128;
        b = i + 1 < c->length ? c->data[i + 1] - 128 : 0;
        v = a * 256 + (b - a) * (int) ((c->pos >> 24) & 0xff);
        out[0] += v * c->left / 256;
        out[1] += v * c->right / 256;
        c->pos += c->step;
    }
}

static int16_t Clip(int32_t v)
{
    return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}

void I_RISCVDOS_Mix(void)
{
    static int32_t mix[BLOCK * 2];
    static int16_t out[BLOCK * 2];
    static int waiting, sent;   // samples in "out", and how many of those are gone
    int n, i;

    if (!is_open)
    {
        return;
    }
    while (bios_sound_queued() < AHEAD)
    {
        if (sent == waiting)
        {
            memset(mix, 0, sizeof(mix));
            for (i = 0; i < NUM_CHANNELS; i++)
            {
                if (channels[i].data != NULL)
                {
                    MixChannel(&channels[i], mix, BLOCK);
                }
            }
            OPL_MixInto(mix, BLOCK);
            for (i = 0; i < BLOCK * 2; i++)
            {
                out[i] = Clip(mix[i]);
            }
            waiting = BLOCK;
            sent = 0;
        }
        n = bios_sound_write(out + sent * 2, waiting - sent);
        if (n <= 0)
        {
            return;
        }
        sent += n;
    }
}

// ---- sound effects ----

static void GetLumpName(sfxinfo_t *sfx, char *buf, size_t size)
{
    if (sfx->link != NULL)
    {
        sfx = sfx->link;
    }
    M_snprintf(buf, size, use_prefix ? "ds%s" : "%s", DEH_String(sfx->name));
}

static sample_t *LoadSample(sfxinfo_t *sfx)
{
    const byte *data;
    unsigned int size, length;
    sample_t *s;

    if (sfx->driver_data != NULL)
    {
        return sfx->driver_data;
    }
    if (sfx->lumpnum < 0)
    {
        return NULL;
    }
    data = W_CacheLumpNum(sfx->lumpnum, PU_STATIC);     // stays in memory
    size = W_LumpLength(sfx->lumpnum);

    // Format 3, sample rate (16 bits), length (32 bits). The first and last 16 samples are not
    // sound; the DMX library skips them and refuses very short sounds.
    if (size < 8 || data[0] != 3 || data[1] != 0)
    {
        return NULL;
    }
    length = data[4] | data[5] << 8 | data[6] << 16 | (unsigned int) data[7] << 24;
    if (length > size - 8 || length <= 48)
    {
        return NULL;
    }
    s = malloc(sizeof(*s));
    if (s == NULL)
    {
        return NULL;
    }
    s->data = data + 8 + 16;
    s->length = length - 32;
    s->rate = data[2] | data[3] << 8;
    sfx->driver_data = s;
    return s;
}

static boolean SoundInit(boolean use_sfx_prefix)
{
    use_prefix = use_sfx_prefix;
    return OpenOutput();
}

static void SoundShutdown(void)
{
    memset(channels, 0, sizeof(channels));
    if (is_open)
    {
        bios_sound_stop();
        is_open = false;
    }
}

static int SoundLumpNum(sfxinfo_t *sfx)
{
    char name[9];

    GetLumpName(sfx, name, sizeof(name));
    return W_GetNumForName(name);
}

static void SoundParams(int channel, int vol, int sep)
{
    if (channel >= 0 && channel < NUM_CHANNELS)
    {
        channels[channel].left = (254 - sep) * vol / 127;
        channels[channel].right = sep * vol / 127;
    }
}

static int SoundStart(sfxinfo_t *sfx, int channel, int vol, int sep)
{
    mix_channel_t *c;
    sample_t *s;

    if (channel < 0 || channel >= NUM_CHANNELS)
    {
        return -1;
    }
    c = &channels[channel];
    c->data = NULL;
    s = LoadSample(sfx);
    if (s == NULL)
    {
        return -1;
    }
    c->length = s->length;
    c->pos = 0;
    c->step = ((uint64_t) s->rate << 32) / RATE;
    SoundParams(channel, vol, sep);
    c->data = s->data;
    return channel;
}

static void SoundStop(int channel)
{
    if (channel >= 0 && channel < NUM_CHANNELS)
    {
        channels[channel].data = NULL;
    }
}

static boolean SoundPlaying(int channel)
{
    return channel >= 0 && channel < NUM_CHANNELS && channels[channel].data != NULL;
}

static snddevice_t devices[] =
{
    SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER, SNDDEVICE_SOUNDCANVAS,
    SNDDEVICE_AWE32,
};

sound_module_t DG_sound_module =
{
    devices,
    arrlen(devices),
    SoundInit,
    SoundShutdown,
    SoundLumpNum,
    I_RISCVDOS_Mix,
    SoundParams,
    SoundStart,
    SoundStop,
    SoundPlaying,
    NULL,               // sounds are loaded when they are used first
};
