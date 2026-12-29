// SPDX-License-Identifier: GPL-2.0-or-later
//
// The OPL interface of Chocolate Doom (opl.h) on the DBOPL emulator, for a program without threads:
// OPL_MixInto() makes the next samples and calls the callbacks of the music player on time.
// Parts are from opl_sdl.c and opl.c, Copyright(C) 2005-2014 Simon Howard.
//

#include <stdlib.h>
#include <string.h>

#include "dbopl.h"
#include "opl.h"
#include "opl_queue.h"
#include "opl_riscvdos.h"

#define BLOCK 512

static Chip chip;
static opl_callback_queue_t *queue;
static unsigned int rate = 48000;
static int ready, paused;
static uint64_t samples;            // samples made while not paused: the clock

static uint64_t Now(void)
{
    return samples * OPL_SECOND / rate;
}

void OPL_SetSampleRate(unsigned int r)
{
    // Not used: the setting of the player is ignored, see OPL_SetMixRate
}

void OPL_SetMixRate(unsigned int r)
{
    rate = r;
}

opl_init_result_t OPL_Init(unsigned int port_base)
{
    queue = OPL_Queue_Create();
    DBOPL_InitTables();
    Chip__Chip(&chip);
    Chip__Setup(&chip, rate);
    samples = 0;
    paused = 0;
    ready = 1;
    return OPL_INIT_OPL2;
}

void OPL_Shutdown(void)
{
    if (ready)
    {
        OPL_Queue_Destroy(queue);
        ready = 0;
    }
}

void OPL_WriteRegister(int reg, int value)
{
    // Not the timers: nobody reads them
    if (reg < OPL_REG_TIMER1 || reg > OPL_REG_TIMER_CTRL)
    {
        Chip__WriteReg(&chip, reg, value);
    }
}

void OPL_InitRegisters(int opl3)
{
    int r;

    // As Doom does it
    for (r = OPL_REGS_LEVEL; r <= OPL_REGS_LEVEL + OPL_NUM_OPERATORS; ++r)
    {
        OPL_WriteRegister(r, 0x3f);
    }
    for (r = OPL_REGS_ATTACK; r <= OPL_REGS_WAVEFORM + OPL_NUM_OPERATORS; ++r)
    {
        OPL_WriteRegister(r, 0x00);
    }
    for (r = 1; r < OPL_REGS_LEVEL; ++r)
    {
        OPL_WriteRegister(r, 0x00);
    }
    OPL_WriteRegister(OPL_REG_WAVEFORM_ENABLE, 0x20);
    OPL_WriteRegister(OPL_REG_FM_MODE, 0x40);
}

void OPL_SetCallback(uint64_t us, opl_callback_t callback, void *data)
{
    OPL_Queue_Push(queue, callback, data, Now() + us);
}

void OPL_AdjustCallbacks(float factor)
{
    OPL_Queue_AdjustCallbacks(queue, Now(), factor);
}

void OPL_ClearCallbacks(void) { OPL_Queue_Clear(queue); }
void OPL_SetPaused(int p) { paused = p; }

// There are no threads, so nothing to lock
void OPL_Lock(void) { }
void OPL_Unlock(void) { }

void OPL_MixInto(int32_t *stereo, unsigned int frames)
{
    static Bit32s mono[BLOCK];
    opl_callback_t callback;
    void *data;
    unsigned int i, n;

    if (!ready)
    {
        return;
    }
    while (frames > 0)
    {
        n = frames < BLOCK ? frames : BLOCK;
        if (!paused)
        {
            while (!OPL_Queue_IsEmpty(queue) && OPL_Queue_Peek(queue) <= Now())
            {
                if (!OPL_Queue_Pop(queue, &callback, &data))
                {
                    break;
                }
                callback(data);
            }
            // Stop at the next callback
            if (!OPL_Queue_IsEmpty(queue))
            {
                uint64_t until = ((OPL_Queue_Peek(queue) - Now()) * rate + OPL_SECOND - 1) / OPL_SECOND;

                if (until < n)
                {
                    n = until ? until : 1;
                }
            }
            samples += n;
        }
        memset(mono, 0, n * sizeof(*mono));
        Chip__GenerateBlock2(&chip, n, mono);
        for (i = 0; i < n; i++)
        {
            stereo[i * 2] += mono[i];
            stereo[i * 2 + 1] += mono[i];
        }
        stereo += n * 2;
        frames -= n;
    }
}
