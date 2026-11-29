// =====================================================================================
// GimliDS Copyright (c) 2025-2026 Dave Bernazzani (wavemotion-dave)
//
// As GimliDS is a port of the Frodo emulator for the DS/DSi/XL/LL handhelds,
// any copying or distribution of this emulator, its source code and associated
// readme files, with or without modification, are permitted per the original
// Frodo emulator license shown below.  Hugest thanks to Christian Bauer for his
// efforts to provide a clean open-source emulation base for the C64.
//
// Numerous hacks and 'unsafe' optimizations have been performed on the original
// Frodo emulator codebase to get it running on the small handheld system. You
// are strongly encouraged to seek out the official Frodo sources if you're at
// all interested in this emulator code.
//
// The GimliDS emulator is offered as-is, without any warranty. Please see readme.md
// =====================================================================================

/*
 *  SID.cpp - 6581 emulation
 *
 *  Frodo Copyright (C) Christian Bauer
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

/*
 * Incompatibilities:
 * ------------------
 *
 *  - Lots of empirically determined constants in the filter calculations
 */

#include <nds.h>
#include "sysdeps.h"
#include "VIC.h"
#include <maxmod9.h>
#include "soundbank.h"
#include "soundbank_bin.h"

#include <stdio.h>
#include <math.h>

#include "SID.h"
#include "1541d64.h"

#define FIXPOINT_PREC           16    // number of fractional bits used in fixpoint representation
#define PRECOMPUTE_RESONANCE    1     // For a bit of added speed
#define ldSINTAB                9     // size of sinus table (0 to 90 degrees)

#include "FixPoint.h"

uint8 regs[32]                __attribute__((section(".dtcm")));  // Copies of the 32 write-only SID registers
uint8 last_sid_byte           __attribute__((section(".dtcm")));  // Last value written to SID
uint32_t sid_random_seed      __attribute__((section(".dtcm")));  // Random seed - global so it's deterministic

// Timestamped register-write queue (declared in SID.h). The big array lives in main RAM; only the
// indices and the line counter are hot enough to deserve DTCM.
SIDEvent sid_q[SID_Q_SIZE];
volatile uint32_t sid_q_head       __attribute__((section(".dtcm"))) = 0;
volatile uint32_t sid_q_tail       __attribute__((section(".dtcm"))) = 0;
volatile uint32_t sid_q_flush_to   __attribute__((section(".dtcm"))) = 0;
volatile uint8_t  sid_q_flush_req  __attribute__((section(".dtcm"))) = 0;
uint32_t sid_emu_line              __attribute__((section(".dtcm"))) = 0;

// Audio-side clock: position in emulated scanlines (integer + 16-bit fraction) that the mixer has rendered up to
static uint32_t rl_int             __attribute__((section(".dtcm"))) = 0;
static uint32_t rl_frac            __attribute__((section(".dtcm"))) = 0;

static inline void sid_queue_flush(void)
{
    sid_q_flush_to  = sid_q_head;       // Consumer will drop everything queued before now...
    sid_q_flush_req = 1;                // ...at the start of its next block
}


/*
 *  Resonance frequency polynomials
 */

#define CALC_RESONANCE_LP(f) (227.755 - 1.7635 * f - 0.0176385 * f * f + 0.00333484 * f * f * f)
#define CALC_RESONANCE_HP(f) (366.374 - 14.0052 * f + 0.603212 * f * f - 0.000880196 * f * f * f)

/*
 *  Random number generator for noise waveform
 */
static uint8 sid_random(void)
{
    sid_random_seed = sid_random_seed * 1103515245 + 12345;
    return sid_random_seed >> 16;
}


/*
 *  Constructor
 */

MOS6581::MOS6581(C64 *c64) : the_c64(c64)
{
    the_renderer = NULL;
    for (int i=0; i<32; i++)
        regs[i] = 0;
    fake_v2_count = 0;

    // Open the renderer
    open_close_renderer(SIDTYPE_NONE, SIDTYPE_DIGITAL);
}


/*
 *  Destructor
 */

MOS6581::~MOS6581()
{
    // Close the renderer
    open_close_renderer(SIDTYPE_DIGITAL, SIDTYPE_NONE);
}


/*
 *  Reset the SID
 */

void MOS6581::Reset(void)
{
    for (int i=0; i<32; i++)
    {
        regs[i] = 0;
    }
    last_sid_byte = 0;
    fake_v3_count = 0x555555;
    fake_v2_count = 0;
    sid_random_seed = 1;
    sid_queue_flush();

    // Reset the renderer
    if (the_renderer != NULL)
    {
        the_renderer->Reset();
    }
}


/*
 *  Preferences may have changed
 */

void MOS6581::NewPrefs(DrivePrefs *prefs)
{
    open_close_renderer(SIDTYPE_DIGITAL, SIDTYPE_DIGITAL);
    if (the_renderer != NULL)
    {
        the_renderer->NewPrefs(prefs);
    }
}


/*
 *  Pause sound output
 */

void MOS6581::PauseSound(void)
{
    if (the_renderer != NULL)
    {
        the_renderer->Pause();
    }
}


/*
 *  Resume sound output
 */

void MOS6581::ResumeSound(void)
{
    if (the_renderer != NULL)
    {
        the_renderer->Resume();
    }
}


/*
 *  Get SID state
 */

void MOS6581::GetState(MOS6581State *ss)
{
    ss->freq_lo_1 = regs[0];
    ss->freq_hi_1 = regs[1];
    ss->pw_lo_1 = regs[2];
    ss->pw_hi_1 = regs[3];
    ss->ctrl_1 = regs[4];
    ss->AD_1 = regs[5];
    ss->SR_1 = regs[6];

    ss->freq_lo_2 = regs[7];
    ss->freq_hi_2 = regs[8];
    ss->pw_lo_2 = regs[9];
    ss->pw_hi_2 = regs[10];
    ss->ctrl_2 = regs[11];
    ss->AD_2 = regs[12];
    ss->SR_2 = regs[13];

    ss->freq_lo_3 = regs[14];
    ss->freq_hi_3 = regs[15];
    ss->pw_lo_3 = regs[16];
    ss->pw_hi_3 = regs[17];
    ss->ctrl_3 = regs[18];
    ss->AD_3 = regs[19];
    ss->SR_3 = regs[20];

    ss->fc_lo = regs[21];
    ss->fc_hi = regs[22];
    ss->res_filt = regs[23];
    ss->mode_vol = regs[24];

    ss->pot_x = 0xff;
    ss->pot_y = 0xff;
    ss->osc_3 = 0;
    ss->env_3 = 0;

    ss->v3_count    = fake_v3_count;
    ss->v3_eg_level = fake_v3_eg_level;
    ss->v3_eg_state = fake_v3_eg_state;
    ss->sid_seed    = sid_random_seed;

    ss->spare1 = 0;
    ss->spare2 = 0;
    ss->spare3 = 0;
    ss->spare4 = fake_v2_count;     // Was unused: voice 2 phase (old save states hold 0 here, which is fine)
}


/*
 *  Restore SID state
 */

void MOS6581::SetState(MOS6581State *ss)
{
    regs[0] = ss->freq_lo_1;
    regs[1] = ss->freq_hi_1;
    regs[2] = ss->pw_lo_1;
    regs[3] = ss->pw_hi_1;
    regs[4] = ss->ctrl_1;
    regs[5] = ss->AD_1;
    regs[6] = ss->SR_1;

    regs[7] = ss->freq_lo_2;
    regs[8] = ss->freq_hi_2;
    regs[9] = ss->pw_lo_2;
    regs[10] = ss->pw_hi_2;
    regs[11] = ss->ctrl_2;
    regs[12] = ss->AD_2;
    regs[13] = ss->SR_2;

    regs[14] = ss->freq_lo_3;
    regs[15] = ss->freq_hi_3;
    regs[16] = ss->pw_lo_3;
    regs[17] = ss->pw_hi_3;
    regs[18] = ss->ctrl_3;
    regs[19] = ss->AD_3;
    regs[20] = ss->SR_3;

    regs[21] = ss->fc_lo;
    regs[22] = ss->fc_hi;
    regs[23] = ss->res_filt;
    regs[24] = ss->mode_vol;

    fake_v3_count = ss->v3_count;
    fake_v2_count = ss->spare4 & 0xffffff;
    fake_v3_eg_level = ss->v3_eg_level;
    fake_v3_eg_state = ss->v3_eg_state;
    sid_random_seed = ss->sid_seed;
    sid_queue_flush();

    // Stuff the new register values into the renderer
    if (the_renderer != NULL)
        for (int i=0; i<25; i++)
            the_renderer->WriteRegister(i, regs[i]);
}


/**
 **  Renderer for digital SID emulation (SIDTYPE_DIGITAL)
 **/

const uint32 SID_FREQ           = 985248;                                 // SID frequency in Hz

const uint32 SAMPLE_FREQ        = (24000);                                // NDS Sample Rate - normal sample rate for older DS hardware
const uint32 SID_CYCLES_FIX     = ((SID_FREQ << 11)/SAMPLE_FREQ)<<5;      // # of SID clocks per sample frame * 65536

const uint32 SAMPLE_FREQ_DSI    = (48000);                                // NDS Sample Rate - improved sample rate for DSi and above
const uint32 SID_CYCLES_FIX_DSI = ((SID_FREQ << 11)/SAMPLE_FREQ_DSI)<<5;  // # of SID clocks per sample frame * 65536

// The mixer renders the SID this many emulated scanlines *behind* the emulation so that every register
// write for the block being rendered has already been queued. The lag is (one block) + SID_LAG_LINES.
// 312 = one PAL frame, which covers an emulation loop that produces a frame's lines in a burst.
// Lower it to cut tone latency (risking late writes), raise it if you hear timing wobble.
#define SID_LAG_LINES   312
#define SID_LAG_SLACK   312     // How far the lag may drift above target before the render clock is pulled back in

// -----------------------------------------------------------------------------------------
// Quality / speed switches. Set any of these to 0 to get the original behaviour back for A/B
// testing (they can also be overridden on the compiler command line with -DNAME=0).
// -----------------------------------------------------------------------------------------
#ifndef SID_LFSR_NOISE
#define SID_LFSR_NOISE       1  // Real 23-bit LFSR noise instead of a white-noise LCG; handles >1 noise clock per sample
#endif
#ifndef SID_VOICE3_MUTE_FIX
#define SID_VOICE3_MUTE_FIX  1  // "Voice 3 off" only mutes the output; the oscillator keeps running (sync/ring source)
#endif
#ifndef SID_SYNC_FRACTIONAL
#define SID_SYNC_FRACTIONAL  1  // Hard-sync resets land at the exact sub-sample position instead of a whole-sample boundary
#endif
#ifndef SID_SOFTCLIP
#define SID_SOFTCLIP         1  // Soft knee instead of hard clipping when loud chords exceed 16 bits
#endif
#ifndef SID_SOFTCLIP_SHIFT
#define SID_SOFTCLIP_SHIFT   12 // Knee width = 2^SHIFT below full scale (12 = narrow, leaves mid levels alone; 13-14 = wider, more compression)
#endif
#ifndef SID_OUT_SHIFT
#define SID_OUT_SHIFT        13 // Output gain: the 4-bit volume mix is shifted right by this. 14 = 6 dB quieter but a 3-voice chord can no longer clip
#endif
#ifndef SID_POLYBLEP
#define SID_POLYBLEP         1  // Band-limit the saw and pulse edges (big reduction in aliasing, small CPU cost)
#endif
#ifndef SID_SPREAD_WRITES
#define SID_SPREAD_WRITES    1  // When 2+ SID writes were stamped with the same scanline, spread them across that line (in order) instead of
                                // applying them all on the same output sample. A line with one write behaves exactly as before.
#endif
#ifndef SID_SPREAD_SPAN
#define SID_SPREAD_SPAN      65536  // How much of the line to spread over: 65536 = the whole line, 32768 = the first half, and so on
#endif
#ifndef SID_DIGI_BOOST
#define SID_DIGI_BOOST       2  // Level of $D418 volume-register samples (digi drums/speech). 1 = the old level. A real 6581 is roughly 16-24.
                                // Keep this at 32 or below. Needs SID_DC_BLOCK so the extra DC offset doesn't eat the headroom.
#endif
#ifndef SID_DC_BLOCK
#define SID_DC_BLOCK         1  // ~15 Hz high-pass on the output: removes the steady DC offset (like the real chip's output coupling)
#endif
#ifndef SID_MODE_XFADE
#define SID_MODE_XFADE       1  // When the filter mode (LP/BP/HP) changes, fade from the old filter to the new over ~4 ms instead of
                                // restarting the filter from zero (which clicks). Only costs anything for those few milliseconds.
#endif

// SID waveforms
enum {
    WAVE_NONE,
    WAVE_TRI,
    WAVE_SAW,
    WAVE_TRISAW,
    WAVE_RECT,
    WAVE_TRIRECT,
    WAVE_SAWRECT,
    WAVE_TRISAWRECT,
    WAVE_NOISE
};


// Filter types
enum {
    FILT_NONE,
    FILT_LP,
    FILT_BP,
    FILT_LPBP,
    FILT_HP,
    FILT_NOTCH,
    FILT_HPBP,
    FILT_ALL
};

// Structure for one voice
struct DRVoice {
    int wave;        // Selected waveform
    int eg_state;    // Current state of EG
    DRVoice *mod_by; // Voice that modulates this one
    DRVoice *mod_to; // Voice that is modulated by this one

    uint32 count;   // Counter for waveform generator, 8.16 fixed
    uint32 add;     // Added to counter in every frame
    uint32 inv_add; // 0xffffffff / add (0 if add is 0) - lets us divide by 'add' with a multiply
    uint32 lfsr;    // 23-bit noise shift register
    bool blep_ok;   // Band-limiting allowed: not in test mode and 0 < add < half the sample rate

    uint16 freq;    // SID frequency value
    uint16 pw;      // SID pulse-width value

    int32 a_add;    // EG parameters
    int32 d_sub;
    int32 s_level;
    int32 r_sub;
    int32 eg_level;    // Current EG level, 8.16 fixed

    uint32 noise;   // Last noise generator output value

    bool gate;      // EG gate bit
    bool ring;      // Ring modulation bit
    bool test;      // Test bit

                    // The following bit is set for the modulating
                    // voice, not for the modulated one (as the SID bits)
    bool sync;      // Sync modulation bit
    bool mute;      // Voice muted (voice 3 only)
};

DRVoice voice[3] __attribute__((section(".dtcm"))); // Data for 3 voices

static inline bool blep_allowed(const DRVoice *v)
{
    return !v->test && (uint32_t)(v->add - 1) < 0x7fffff;
}

// Renderer class
class DigitalRenderer : public SIDRenderer {
public:

    DigitalRenderer();
    virtual ~DigitalRenderer();

    virtual void Reset(void);
    virtual void EmulateLine(void);
    virtual void WriteRegister(uint16 adr, uint8 byte);
    virtual void NewPrefs(DrivePrefs *prefs);
    virtual void Pause(void);
    virtual void Resume(void);
    int16 calc_buffer(int16 *buf, long count);
    //bool ready;                     // Flag: Renderer has initialized and is ready
private:
    void init_sound(void);
    void calc_filter(void);
    friend class MOS6581;           // read_osc3() uses the combined-waveform tables below
    uint8 volume;                   // Master volume
    uint8_t res_filt;				// RES/FILT register

    static const uint16 TriSawTable[0x100];
    static const uint16 TriRectTable[0x100];
    static const uint16 SawRectTable[0x100];
    static const uint16 TriSawRectTable[0x100];
    static const int32_t EGTable[16];      // Increment/decrement values for all A/D/R settings
    static const int32_t EGTableDSi[16];   // Increment/decrement values for all A/D/R settings

    uint8 f_type;                   // Filter type
    uint8 f_freq;                   // SID filter frequency (upper 8 bits)
    uint8 f_freq_low;               // SID filter frequency (lower 4 bits)
    uint8 f_res;                    // Filter resonance (0..15)
    FixPoint f_ampl;
    FixPoint d1, d2, g1, g2;
    int32 xn1, xn2, yn1, yn2;       // can become very large
    FixPoint sidquot;
#if SID_DC_BLOCK
    int32 dcb_est;                  // Output DC-blocker state (running DC estimate, scaled up by 2^shift)
#endif
#if SID_MODE_XFADE
    FixPoint o_ampl, o_d1, o_d2, o_g1, o_g2;    // Outgoing filter (kept running during a mode-change crossfade)
    int32 oxn1, oxn2, oyn1, oyn2;
    int32 xf_w, xf_step;                        // Weight of the new filter (Q16) and its per-sample increment
    bool  xf_active;
    int32 xf_blend(int32 raw, int32 new_out);
#endif
#ifdef PRECOMPUTE_RESONANCE
    FixPoint resonanceLP[257];
    FixPoint resonanceHP[257];
#endif
};


// Sampled from a 6581R4
const uint16 DigitalRenderer::TriSawTable[0x100] = {
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0808,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x1010, 0x3C3C,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0808,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x1010, 0x3C3C
};

const uint16 DigitalRenderer::TriRectTable[0x100] = {
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x8080,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x8080,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x8080, 0xC0C0,
    0x0000, 0x8080, 0x8080, 0xE0E0, 0x8080, 0xE0E0, 0xF0F0, 0xFCFC,
    0xFFFF, 0xFCFC, 0xFAFA, 0xF0F0, 0xF6F6, 0xE0E0, 0xE0E0, 0x8080,
    0xEEEE, 0xE0E0, 0xE0E0, 0x8080, 0xC0C0, 0x0000, 0x0000, 0x0000,
    0xDEDE, 0xC0C0, 0xC0C0, 0x0000, 0x8080, 0x0000, 0x0000, 0x0000,
    0x8080, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0xBEBE, 0x8080, 0x8080, 0x0000, 0x8080, 0x0000, 0x0000, 0x0000,
    0x8080, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x7E7E, 0x4040, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
};

const uint16 DigitalRenderer::SawRectTable[0x100] = {
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x7878,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x7878
};

const uint16 DigitalRenderer::TriSawRectTable[0x100] = {
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
};

int16_t EGDivTable[16] __attribute__((section(".dtcm"))) = {
    9, 32,
    63, 95,
    149, 220,
    267, 313,
    392, 977,
    1954, 3126,
    3906, 11720,
    19531, 31251
};

 const int32_t DigitalRenderer::EGTable[16] = {
    SID_CYCLES_FIX / 9,     SID_CYCLES_FIX / 32,
    SID_CYCLES_FIX / 63,    SID_CYCLES_FIX / 95,
    SID_CYCLES_FIX / 149,   SID_CYCLES_FIX / 220,
    SID_CYCLES_FIX / 267,   SID_CYCLES_FIX / 313,
    SID_CYCLES_FIX / 392,   SID_CYCLES_FIX / 977,
    SID_CYCLES_FIX / 1954,  SID_CYCLES_FIX / 3126,
    SID_CYCLES_FIX / 3906,  SID_CYCLES_FIX / 11720,
    SID_CYCLES_FIX / 19531, SID_CYCLES_FIX / 31251
};

 const int32_t DigitalRenderer::EGTableDSi[16] = {
    SID_CYCLES_FIX_DSI / 9,     SID_CYCLES_FIX_DSI / 32,
    SID_CYCLES_FIX_DSI / 63,    SID_CYCLES_FIX_DSI / 95,
    SID_CYCLES_FIX_DSI / 149,   SID_CYCLES_FIX_DSI / 220,
    SID_CYCLES_FIX_DSI / 267,   SID_CYCLES_FIX_DSI / 313,
    SID_CYCLES_FIX_DSI / 392,   SID_CYCLES_FIX_DSI / 977,
    SID_CYCLES_FIX_DSI / 1954,  SID_CYCLES_FIX_DSI / 3126,
    SID_CYCLES_FIX_DSI / 3906,  SID_CYCLES_FIX_DSI / 11720,
    SID_CYCLES_FIX_DSI / 19531, SID_CYCLES_FIX_DSI / 31251
};


uint8_t EGDRShift[256] __attribute__((section(".dtcm"))) = {
    5,5,5,5,5,5,5,5,4,4,4,4,4,4,4,4,
    3,3,3,3,3,3,3,3,3,3,3,3,2,2,2,2,
    2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,
    2,2,2,2,2,2,2,2,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};

/*
 *  Constructor
 */

DigitalRenderer::DigitalRenderer()
{
    // Link voices together
    voice[0].mod_by = &voice[2];
    voice[1].mod_by = &voice[0];
    voice[2].mod_by = &voice[1];
    voice[0].mod_to = &voice[1];
    voice[1].mod_to = &voice[2];
    voice[2].mod_to = &voice[0];

#ifdef PRECOMPUTE_RESONANCE
    // slow floating point doesn't matter much on startup!
    for (int i=0; i<257; i++) {
      resonanceLP[i] = FixNo(CALC_RESONANCE_LP(i));
      resonanceHP[i] = FixNo(CALC_RESONANCE_HP(i));
    }
    // Pre-compute the quotient. No problem since int-part is small enough
    sidquot = (isDSiMode() ? SID_CYCLES_FIX_DSI : SID_CYCLES_FIX);
    // compute lookup table for sin and cos
    InitFixSinTab();
#endif

    Reset();

    // System specific initialization
    init_sound();
}


/*
 *  Reset emulation
 */

void DigitalRenderer::Reset(void)
{
    volume = 0;
    res_filt = 0;

    for (int v=0; v<3; v++) {
        voice[v].wave = WAVE_NONE;
        voice[v].eg_state = EG_RELEASE;
        voice[v].count = 0x555555;
        voice[v].add = 0;
        voice[v].inv_add = 0;
        voice[v].lfsr = 0x7ffff8;
        voice[v].blep_ok = false;
        voice[v].freq = voice[v].pw = 0;
        voice[v].eg_level = voice[v].s_level = 0;
        voice[v].a_add = voice[v].d_sub = voice[v].r_sub = (isDSiMode() ? EGTableDSi[0] : EGTable[0]);
        voice[v].gate = voice[v].ring = voice[v].test = false;
        voice[v].sync = voice[v].mute = false;
    }

    f_type = FILT_NONE;
    f_freq = f_res = 0;
    f_freq_low = 0;
    f_ampl = FixNo(1);
    d1 = d2 = g1 = g2 = 0;
    xn1 = xn2 = yn1 = yn2 = 0;
#if SID_DC_BLOCK
    dcb_est = 0;
#endif
#if SID_MODE_XFADE
    o_ampl = o_d1 = o_d2 = o_g1 = o_g2 = 0;
    oxn1 = oxn2 = oyn1 = oyn2 = 0;
    xf_w = 0;
    xf_step = 65536 / ((isDSiMode() ? SAMPLE_FREQ_DSI : SAMPLE_FREQ) / 250);    // ~4 ms
    xf_active = false;
#endif

    // -------------------------------------------------------------------
    // Copy sawtooth tables to VRAM where they are a bit faster to access
    // -------------------------------------------------------------------
    u16 *ptr1 = (u16*) 0x068A0000;
    u16 *ptr2 = (u16*) 0x068A1000;
    u16 *ptr3 = (u16*) 0x068A2000;
    u16 *ptr4 = (u16*) 0x068A3000;

    for (int i=0; i<256; i++)
    {
        ptr1[i] = TriSawTable[i];
        ptr2[i] = TriRectTable[i];
        ptr3[i] = SawRectTable[i];
        ptr4[i] = TriSawRectTable[i];
    }
}


/*
 *  Write to register
 */

void DigitalRenderer::WriteRegister(uint16 adr, uint8 byte)
{
    int v = adr/7;  // Voice number

    switch (adr) {
        case 0:
        case 7:
        case 14:
            voice[v].freq = (voice[v].freq & 0xff00) | byte;
            voice[v].add = sidquot.imul((int)voice[v].freq);
            voice[v].inv_add = voice[v].add ? (0xffffffffu / voice[v].add) : 0;
            voice[v].blep_ok = blep_allowed(&voice[v]);
            break;

        case 1:
        case 8:
        case 15:
            voice[v].freq = (voice[v].freq & 0xff) | (byte << 8);
            voice[v].add = sidquot.imul((int)voice[v].freq);
            voice[v].inv_add = voice[v].add ? (0xffffffffu / voice[v].add) : 0;
            voice[v].blep_ok = blep_allowed(&voice[v]);
            break;

        case 2:
        case 9:
        case 16:
            voice[v].pw = (voice[v].pw & 0x0f00) | byte;
            break;

        case 3:
        case 10:
        case 17:
            voice[v].pw = (voice[v].pw & 0xff) | ((byte & 0xf) << 8);
            break;

        case 4:
        case 11:
        case 18:
            voice[v].wave = (byte >> 4) & 0xf;
            if ((byte & 1) != voice[v].gate)
            {
                if (byte & 1)   // Gate turned on
                    voice[v].eg_state = EG_ATTACK;
                else            // Gate turned off
                {
                    voice[v].eg_state = EG_RELEASE;
                }
            }
            voice[v].gate = byte & 1;
            voice[v].mod_by->sync = byte & 2;
            voice[v].ring = byte & 4;
            if ((voice[v].test = byte & 8) != 0)
                voice[v].count = 0;
            voice[v].blep_ok = blep_allowed(&voice[v]);
            break;

        case 5:
        case 12:
        case 19:
            voice[v].a_add = (isDSiMode() ? EGTableDSi[byte >> 4] : EGTable[byte >> 4]);
            voice[v].d_sub = (isDSiMode() ? EGTableDSi[byte & 0xf] : EGTable[byte & 0xf]);
            break;

        case 6:
        case 13:
        case 20:
            voice[v].s_level = (byte >> 4) * 0x111111;
            voice[v].r_sub = (isDSiMode() ? EGTableDSi[byte & 0xf] : EGTable[byte & 0xf]);
            break;

        case 21: // Filter Frequency - lower 3 bits
            f_freq_low = ((byte & 0x7) > 3) ? 1:0;
            calc_filter();
            break;

        case 22: // Filter Frequency - upper 8 bits
            f_freq = byte;
            calc_filter();
            break;

        case 23:
            res_filt = byte;
            if ((byte >> 4) != f_res) {
                f_res = byte >> 4;
                calc_filter();
            }
            break;

        case 24:
            volume = byte & 0xf;
            voice[2].mute = byte & 0x80;
            if (((byte >> 4) & 7) != f_type) {
#if SID_MODE_XFADE
                // Keep the outgoing filter (coefficients and state) running and fade to the new one
                o_ampl = f_ampl; o_d1 = d1; o_d2 = d2; o_g1 = g1; o_g2 = g2;
                oxn1 = xn1; oxn2 = xn2; oyn1 = yn1; oyn2 = yn2;
                xf_w = 0;
                xf_active = true;
#endif
                f_type = (byte >> 4) & 7;
                xn1 = xn2 = yn1 = yn2 = 0;
                calc_filter();
            }
            break;
    }
}


/*
 *  Preferences may have changed
 */

void DigitalRenderer::NewPrefs(DrivePrefs *prefs)
{
    calc_filter();
}


/*
 *  Calculate IIR filter coefficients
 */

void DigitalRenderer::calc_filter(void)
{
    FixPoint fr, arg;

    if (f_type == FILT_ALL)
    {
        d1 = 0; d2 = 0; g1 = 0; g2 = 0; f_ampl = FixNo(1); return;
    }
    else if (f_type == FILT_NONE)
    {
        d1 = 0; d2 = 0; g1 = 0; g2 = 0; f_ampl = 0; return;
    }

    // Calculate resonance frequency
    if (f_type == FILT_LP || f_type == FILT_LPBP)
#ifdef PRECOMPUTE_RESONANCE
        fr = resonanceLP[f_freq + f_freq_low];
#else
        fr = CALC_RESONANCE_LP(f_freq);
#endif
    else
#ifdef PRECOMPUTE_RESONANCE
        fr = resonanceHP[f_freq+f_freq_low];
#else
        fr = CALC_RESONANCE_HP(f_freq);
#endif

    // explanations see below.
    arg = fr / (int)((isDSiMode() ? SAMPLE_FREQ_DSI : SAMPLE_FREQ) >> 1);

    if (arg > FixNo(0.99)) {arg = FixNo(0.99);}
    if (arg < FixNo(0.01)) {arg = FixNo(0.01);}

    g2 = FixNo(0.55) + FixNo(1.2) * arg * (arg - 1) + FixNo(0.0133333333) * f_res;
    g1 = FixNo(-2) * g2.sqrt() * fixcos(arg);

    if (f_type == FILT_LPBP || f_type == FILT_HPBP) {g2 += FixNo(0.1);}

    if (g1.abs() >= g2 + 1)
    {
      if (g1 > 0) {g1 = g2 + FixNo(0.99);}
      else {g1 = -(g2 + FixNo(0.99));}
    }

    switch (f_type)
    {
      case FILT_LPBP:
      case FILT_LP:
        d1 = FixNo(2); d2 = FixNo(1); f_ampl = FixNo(0.25) * (1 + g1 + g2); break;
      case FILT_HPBP:
      case FILT_HP:
        d1 = FixNo(-2); d2 = FixNo(1); f_ampl = FixNo(0.25) * (1 - g1 + g2); break;
      case FILT_BP:
        d1 = 0; d2 = FixNo(-1);
        {
        FixPoint c = fixsqrt(g2*g2 + FixNo(2.0)*g2 - g1*g1 + FixNo(1.0));
        f_ampl = FixNo(0.25) * (FixNo(-2.0)*g2*g2 - (FixNo(4.0)+FixNo(2.0)*c)*g2 - FixNo(2.0)*c + (c+FixNo(2.0))*g1*g1 - FixNo(2.0)) / (-g2*g2 - (c+FixNo(2.0))*g2 - c + g1*g1 - FixNo(1.0));
        }

        break;
      case FILT_NOTCH:
        d1 = FixNo(-2) * fixcos(arg); d2 = FixNo(1);
        f_ampl = FixNo(0.25) * (1 + g1 + g2) * (1 + fixcos(arg)) / fixsin(arg);
        break;
      default: break;
    }
}


/*
 *  Fill one audio buffer with calculated SID sound
 */

// -----------------------------------------------------------------------------------------
// Rarely-executed slow paths of the mixer. These are deliberately NOT ITCM_CODE and not inlined:
// calc_buffer() lives in the (small) ITCM, and each of these only runs near a waveform edge, on a
// hard-sync wrap, or on a noise clock, so the cached main-RAM copy costs next to nothing while
// keeping the hot loop small. (Define SID_COLD as "" if you ever want them inlined again.)
// -----------------------------------------------------------------------------------------
#ifndef SID_COLD
#define SID_COLD __attribute__((noinline))
#endif

#if SID_POLYBLEP
// PolyBLEP residual for a step edge, Q16 fixed point (-65536 .. +65536).
//   pos = phase since the edge (24-bit, modulo 2^24)
//   add = phase advance per output sample,  inv = 0xffffffff / add
// Returns <0 for the output sample just after the edge, >0 for the sample just before it, else 0.
// For a step of height H the correction to apply to the naive waveform is (H/2 * residual) >> 16,
// i.e. residual >> 1 for our 16-bit waveforms.
static inline int32_t blep_residual(uint32_t pos, uint32_t add, uint32_t inv)
{
    if (pos < add)                                              // Sample just after the edge
    {
        uint32_t x = (uint32_t)(((uint64_t)pos * inv) >> 16);   // Edge position within the sample, 0..65535
        return (int32_t)(2*x) - (int32_t)((x*x) >> 16) - 65536;
    }
    uint32_t e = (0x1000000 - pos) & 0xffffff;                  // Phase left until the edge
    if (e <= add)                                               // Sample just before the edge
    {
        uint32_t y = (uint32_t)(((uint64_t)(add - e) * inv) >> 16);
        return (int32_t)((y*y) >> 16);
    }
    return 0;
}

static inline uint16 blep_clamp(int32_t o)
{
    return (o < 0) ? 0 : (o > 0xffff) ? 0xffff : o;
}

// Saw: one falling edge at the counter wrap
SID_COLD static uint16 blep_saw(uint16 output, uint32_t count, uint32_t add, uint32_t inv)
{
    return blep_clamp((int32_t)output - (blep_residual(count, add, inv) >> 1));
}

// Pulse: falling edge at the counter wrap, rising edge at the pulse width
SID_COLD static uint16 blep_rect(uint16 output, uint32_t count, uint32_t pw, uint32_t add, uint32_t inv)
{
    if (pw == 0)    // Always high, no edges
        return output;
    int32_t r_fall = blep_residual(count, add, inv);
    int32_t r_rise = blep_residual((count - (pw << 12)) & 0xffffff, add, inv);
    return blep_clamp((int32_t)output + ((r_rise - r_fall) >> 1));
}
#endif

#if SID_SYNC_FRACTIONAL
// The master wrapped part-way through this sample. Put the slave where it would be had it really been
// reset at that instant, rather than snapping it to a whole-sample boundary.
SID_COLD static void sync_reset(DRVoice *v)
{
    DRVoice *m = v->mod_to;
    uint32 frac = (uint32)(((uint64_t)(v->count - 0x1000000) * v->inv_add) >> 16);  // Q16 of a sample since the wrap
    uint32 ph   = (uint32)(((uint64_t)frac * m->add) >> 16);                        // Phase the slave gains in that time
    if (m > v)  // Slave is processed later this sample and will add its own increment first
        m->count = (m->test || m->mute) ? 0 : (ph - m->add);   // (wraps mod 2^32 on purpose)
    else        // Slave was already processed this sample
        m->count = ph;
}
#endif

#if SID_LFSR_NOISE
// Clock the 23-bit noise shift register n times and return the new 16-bit noise sample
SID_COLD static uint32_t noise_clock(DRVoice *v, uint32_t n)
{
    uint32_t s = v->lfsr;
    do { s = ((s << 1) | (((s >> 22) ^ (s >> 17)) & 1)) & 0x7fffff; } while (--n);
    v->lfsr = s;
    // Output taps: bits 22,20,16,13,11,7,4,2 -> top 8 bits of the 16-bit waveform
    return ((s & 0x400000) >> 7) | ((s & 0x100000) >> 6) | ((s & 0x010000) >> 3) | ((s & 0x002000) >> 1)
         |  (s & 0x000800)       | ((s & 0x000080) << 3) | ((s & 0x000010) << 5) | ((s & 0x000004) << 6);
}
#endif

#if SID_MODE_XFADE
// Runs the outgoing filter for one sample and blends it into the new filter's output. Only called for the
// few milliseconds after a filter-mode change, so it lives in main RAM (not ITCM).
SID_COLD int32 DigitalRenderer::xf_blend(int32 raw, int32 new_out)
{
    int32 xn = o_ampl.imul(raw);
    int32 yn = xn+o_d1.imul(oxn1)+o_d2.imul(oxn2)-o_g1.imul(oyn1)-o_g2.imul(oyn2);
    oyn2 = oyn1; oyn1 = yn; oxn2 = oxn1; oxn1 = xn;

    int32 out = yn + (int32)(((int64_t)(new_out - yn) * xf_w) >> 16);
    xf_w += xf_step;
    if (xf_w >= 65536)
        xf_active = false;
    return out;
}
#endif

#if SID_SPREAD_WRITES
static uint32_t sq_line __attribute__((section(".dtcm")));   // Scanline of the group of same-line writes being consumed
static uint32_t sq_idx  __attribute__((section(".dtcm")));   // How many of that group have been applied
static uint32_t sq_k    __attribute__((section(".dtcm")));   // How many there are in the group (0 = no group in progress)
static uint32_t sq_frac __attribute__((section(".dtcm")));   // Position within the line (16 bits) of the group's next write

// Called when the oldest unapplied write is due: count the writes that share its scanline.
// (The render clock runs well behind the emulation, so every write for a due line is already queued.)
SID_COLD static void sq_group_start(uint32_t t)
{
    uint32_t line = sid_q[t & SID_Q_MASK].line;
    uint32_t k = 1;
    for (uint32_t u = t + 1; u != sid_q_head && sid_q[u & SID_Q_MASK].line == line; u++)
        k++;
    sq_line = line;
    sq_k    = k;
    sq_idx  = 0;
    sq_frac = 0;
}

// One write of the group has been applied: move on to the next slot, or finish the group
SID_COLD static void sq_group_next(void)
{
    if (++sq_idx >= sq_k)
        sq_k = 0;
    else
        sq_frac = (sq_idx * SID_SPREAD_SPAN) / sq_k;
}
#endif

ITCM_CODE int16 DigitalRenderer::calc_buffer(int16 *buf, long count)
{
    // Pick up writes that Reset()/SetState() asked us to discard
    if (sid_q_flush_req)
    {
        sid_q_tail = sid_q_flush_to;
        sid_q_flush_req = 0;
#if SID_SPREAD_WRITES
        sq_k = 0;
#endif
    }

    // Local copies of the filter coefficients and the two registers read every sample. They only change
    // when a queued write is applied below (and that is the only place anything modifies the renderer).
    FixPoint cf_ampl = f_ampl;
    FixPoint cd1 = d1, cd2 = d2, cg1 = g1, cg2 = g2;
    uint8_t master_volume = volume;
    uint8_t res_filt_bits = res_filt & 7;

    // Output DC offset
    int32_t dc_offset = 0x100000 * SID_DIGI_BOOST;
#if SID_DC_BLOCK
    int32_t dc_est = dcb_est;
    const int dc_shift = isDSiMode() ? 9 : 8;       // Corner about 15 Hz at either sample rate
#endif

    count >>= 1;    // 16 bit mono output, count is in bytes

    // Emulated scanlines per output sample, 16.16 fixed (computed once per block, not per sample)
    const uint32 line_step = ((TOTAL_RASTERS_PAL * SCREEN_FREQ_PAL) << 16) / (isDSiMode() ? SAMPLE_FREQ_DSI : SAMPLE_FREQ);
    const int32_t span     = (int32_t)(((uint32)count * line_step) >> 16);    // Scanlines this block will cover

    // Keep the render clock a sane distance behind the emulation. If it has drifted outside the window
    // (startup, pause, emulator running fast or slow) re-anchor it. Re-anchoring forward just applies all
    // the intervening writes at once, so no register write is ever lost.
    uint32_t r_int  = rl_int;
    uint32_t r_frac = rl_frac;
    const int32_t target = span + SID_LAG_LINES;
    int32_t lag = (int32_t)(sid_emu_line - r_int);
    if (lag < span || lag > target + SID_LAG_SLACK)
    {
        r_int  = sid_emu_line - target;
        r_frac = 0;
    }

    while (count--)
    {
        // Apply every queued register write that is due at (or before) the current render position
        if (sid_q_tail != sid_q_head)
        {
            uint32_t t = sid_q_tail;
            bool dirty = false;
#if SID_SPREAD_WRITES
            while (t != sid_q_head)
            {
                if (sq_k == 0)                                              // Not inside a group: is the next write due yet?
                {
                    if ((int32_t)(sid_q[t & SID_Q_MASK].line - r_int) > 0)
                        break;
                    sq_group_start(t);
                }
                int32_t dl = (int32_t)(sq_line - r_int);
                if (dl > 0 || (dl == 0 && sq_frac > r_frac))                // This write's slot within its line hasn't come yet
                    break;

                DigitalRenderer::WriteRegister(sid_q[t & SID_Q_MASK].reg, sid_q[t & SID_Q_MASK].val);
                t++;
                dirty = true;
                sq_group_next();
            }
#else
            while (t != sid_q_head && (int32_t)(sid_q[t & SID_Q_MASK].line - r_int) <= 0)
            {
                DigitalRenderer::WriteRegister(sid_q[t & SID_Q_MASK].reg, sid_q[t & SID_Q_MASK].val);
                t++;
                dirty = true;
            }
#endif
            sid_q_tail = t;

            if (dirty)  // A write may have changed the filter, master volume or filter routing
            {
                cf_ampl = f_ampl;
                cd1 = d1; cd2 = d2; cg1 = g1; cg2 = g2;
                master_volume = volume;
                res_filt_bits = res_filt & 7;
            }
        }

        int32_t sum_output = 0;
        int32 sum_output_filter = 0;

        // Loop for all three voices
        for (int j=0; j<3; j++)
        {
            DRVoice *v = &voice[j];

            // Envelope generator
            uint16 envelope;

            switch (v->eg_state) {
                case EG_ATTACK:
                    v->eg_level += v->a_add;
                    if (v->eg_level > 0xffffff) {
                        v->eg_level = 0xffffff;
                        v->eg_state = EG_DECAY_SUSTAIN;
                    }
                    break;
                case EG_DECAY_SUSTAIN:
                    v->eg_level -= v->d_sub >> EGDRShift[v->eg_level >> 16];
                    if (v->eg_level < v->s_level) {
                        v->eg_level = v->s_level;
                    }
                    break;
                case EG_RELEASE:
                    v->eg_level -= v->r_sub >> EGDRShift[v->eg_level >> 16];
                    if (v->eg_level < 0) {
                        v->eg_level = 0;
                    }
                    break;
            }
            envelope = v->eg_level >> 16;

            // Waveform generator
#if !SID_VOICE3_MUTE_FIX
            if (v->mute)
                continue;
#endif
            uint16 output;

            if (!v->test)
                v->count += v->add;

#if SID_SYNC_FRACTIONAL
            if (v->sync && (v->count > 0x1000000))
                sync_reset(v);
#else
            if (v->sync && (v->count > 0x1000000))
                v->mod_to->count = 0;
#endif

            v->count &= 0xffffff;

            switch (v->wave)
            {
                case WAVE_TRI: {
                        uint32_t ctrl = v->count;
                        if (v->ring) {
                            ctrl ^= v->mod_by->count;
                        }
                        if (ctrl & 0x800000) {
                            output = (v->count >> 7) ^ 0xffff;
                        } else {
                            output = v->count >> 7;
                        }
                    }
                    break;
                case WAVE_SAW:
                    output = v->count >> 8;
#if SID_POLYBLEP
                    // Only touch the slow path within one sample of the counter wrap
                    if (v->blep_ok && ((v->count + v->add) & 0xffffff) < (v->add << 1))
                        output = blep_saw(output, v->count, v->add, v->inv_add);
#endif
                    break;
                case WAVE_RECT:
                    if (v->test || v->count >= (uint32_t)(v->pw << 12))
                        output = 0xffff;
                    else
                        output = 0;
#if SID_POLYBLEP
                    // Only touch the slow path within one sample of either edge (counter wrap / pulse width)
                    if (v->blep_ok && ((((v->count + v->add) & 0xffffff) < (v->add << 1)) ||
                                       (((v->count - (v->pw << 12) + v->add) & 0xffffff) < (v->add << 1))))
                        output = blep_rect(output, v->count, v->pw, v->add, v->inv_add);
#endif
                    break;
                case WAVE_TRISAW:
                    output = ((u16*) 0x068A0000)[v->count >> 16];
                    break;
                case WAVE_TRIRECT:
                    if (v->test || v->count >= (uint32_t)(v->pw << 12))
                    {
                        uint32_t ctrl = v->count;
                        if (v->ring)
                        {
                            ctrl ^= ~(v->mod_by->count) & 0x800000;
                        }
                        output = TriRectTable[ctrl >> 16];
                    }
                    else
                    {
                        output = 0;
                    }
                    break;
                case WAVE_SAWRECT:
                    if (v->test || v->count >= (uint32_t)(v->pw << 12))
                        output = ((u16*) 0x068A2000)[v->count >> 16];
                    else
                        output = 0;
                    break;
                case WAVE_TRISAWRECT:
                    if (v->test || v->count >= (uint32_t)(v->pw << 12))
                        output = ((u16*) 0x068A3000)[v->count >> 16];
                    else
                        output = 0;
                    break;
                case WAVE_NOISE:
#if SID_LFSR_NOISE
                {
                    uint32_t n = v->count >> 20;        // Noise clocks this sample (accumulator bit 19 rising edges)
                    if (n)
                    {
                        v->count &= 0xfffff;
                        v->noise = noise_clock(v, n);
                    }
                    output = v->noise;
                }
#else
                    if (v->count > 0x100000) {
                        output = v->noise = sid_random() << 8;
                        v->count &= 0xfffff;
                    } else
                        output = v->noise;
#endif
                    break;
                default:
                    output = 0x8000;
                    break;
            }

#if SID_VOICE3_MUTE_FIX
            // Voice 3 OFF only disconnects it from the direct output - the oscillator keeps running (for
            // sync/ring/OSC3) and it still reaches the filter if routed there
            if (v->mute && !(res_filt_bits & (1 << j)))
                continue;
#endif

            // Route voice through filter if selected
 			if (res_filt_bits & (1 << j))
                sum_output_filter += (int16)(output ^ 0x8000) * envelope;
            else
                sum_output += (int16)(output ^ 0x8000) * envelope;
        }

        // Filter
#if SID_MODE_XFADE
        int32 raw_in = sum_output_filter;
#endif
        int32 xn = cf_ampl.imul(sum_output_filter);
        int32 yn = xn+cd1.imul(xn1)+cd2.imul(xn2)-cg1.imul(yn1)-cg2.imul(yn2);
        yn2 = yn1; yn1 = yn; xn2 = xn1; xn1 = xn;
        sum_output_filter = yn;
#if SID_MODE_XFADE
        if (__builtin_expect(xf_active, 0))
            sum_output_filter = xf_blend(raw_in, yn);
#endif

        int32_t ext_output = (sum_output - sum_output_filter + dc_offset) * master_volume;
        ext_output >>= SID_OUT_SHIFT;

#if SID_DC_BLOCK
        ext_output -= (dc_est >> dc_shift);     // Subtract the running DC estimate...
        dc_est += ext_output;                   // ...and let the estimate follow what is left (one-pole high-pass, no dead band)
#endif

#if SID_SOFTCLIP
        // Soft knee: linear up to +/-(32767-R), then a quadratic roll-off (R = 2^SID_SOFTCLIP_SHIFT) that reaches
        // +/-32767 with zero slope - no sharp corner, unlike chopping the waveform flat. Only costs anything on loud peaks.
        if (ext_output > (32767 - (1 << SID_SOFTCLIP_SHIFT)) || ext_output < -(32767 - (1 << SID_SOFTCLIP_SHIFT)))
        {
            int32_t mag = (ext_output < 0) ? -ext_output : ext_output;
            int32_t d   = mag - (32767 - (1 << SID_SOFTCLIP_SHIFT));
            mag = (d >= (2 << SID_SOFTCLIP_SHIFT)) ? 32767 : ((32767 - (1 << SID_SOFTCLIP_SHIFT)) + d - ((d * d) >> (SID_SOFTCLIP_SHIFT + 2)));
            ext_output = (ext_output < 0) ? -mag : mag;
        }
#else
        // Write to buffer
        if (ext_output & 0xFFFF8000) // Check clipping only if some high bits are set...
        {
            if (ext_output & 0x80000000) // Is negative?
            {
                if (ext_output < -0x8000) ext_output = -0x8000;
            }
            else // Had to be above 32K
            {
                ext_output = 0x7fff;
            }
        }
#endif

        *buf++ = ext_output;

        // Advance the render clock by one output sample's worth of scanlines
        r_frac += line_step;
        r_int  += r_frac >> 16;
        r_frac &= 0xffff;
    }

    rl_int  = r_int;
    rl_frac = r_frac;
#if SID_DC_BLOCK
    dcb_est = dc_est;
#endif

    buf--; return *buf;
}

DigitalRenderer* p   __attribute__((section(".dtcm")));
bool paused          __attribute__((section(".dtcm"))) = false;
int16 last_sample    __attribute__((section(".dtcm"))) = 0x8000;

ITCM_CODE mm_word SoundMixCallback(mm_word len, mm_addr stream, mm_stream_formats format)
{
    if (paused)
    {
        s16 *p = (s16*)stream;
        for (mm_word i=0; i<len; i++)
        {
           *p++ = last_sample;      // To prevent pops and clicks... just keep outputting the last sample
           *p++ = last_sample;      // To prevent pops and clicks... just keep outputting the last sample
        }
    }
    else
    {
        last_sample = p->calc_buffer((int16*)stream, len*2);
    }
    return len;
}

void init_maxmod(void)
{
    //----------------------------------------------------------------
    //  initialize maxmod with our small 3-effect soundbank
    //----------------------------------------------------------------
    mmInitDefaultMem((mm_addr)soundbank_bin);

    mmLoadEffect(SFX_FLOPPY);
    mmLoadEffect(SFX_KEYCLICK);
    mmLoadEffect(SFX_MUS_INTRO);
}

void DigitalRenderer::init_sound(void)
{
    p = this;

    mm_stream mstream;
    memset(&mstream, 0, sizeof(mstream));
    mstream.sampling_rate = (isDSiMode() ? SAMPLE_FREQ_DSI : SAMPLE_FREQ);
    mstream.buffer_length = 0x138 * 2;
    mstream.callback = SoundMixCallback;
    mstream.format = MM_STREAM_16BIT_MONO;
    mstream.timer = MM_TIMER2;
    mstream.manual = false;
    DC_FlushAll();
    mmStreamOpen(&mstream);
}

DigitalRenderer::~DigitalRenderer()
{

}

void DigitalRenderer::EmulateLine(void)
{
    // Nothing to do per scanline any more - register writes are timestamped and queued (see SID.h)
}

void DigitalRenderer::Pause(void)
{
    paused = true;
}

void DigitalRenderer::Resume(void)
{
    paused = false;
}


/*
 *  Open/close the renderer, according to old and new prefs
 */

void MOS6581::open_close_renderer(int old_type, int new_type)
{
    if (old_type == new_type)
        return;

    // Delete the old renderer
    delete the_renderer;

    // Create new renderer
    the_renderer = new DigitalRenderer;

    // Stuff the current register values into the new renderer
    if (the_renderer != NULL)
        for (int i=0; i<25; i++)
            the_renderer->WriteRegister(i, regs[i]);
}

/*
 *  Simulate oscillator 3 read-back
 */
uint8_t MOS6581::read_osc3() const
{
    const uint8_t  v3_ctrl = regs[0x12];            // Voice 3 control register
    const uint32_t count   = fake_v3_count;
    const uint32_t pw      = ((regs[0x11] & 0x0f) << 8) | regs[0x10];

    switch (v3_ctrl >> 4)                           // Waveform select bits (triangle, saw, pulse, noise)
    {
        case 0x1:   // Triangle
        {
            uint32_t fold = count;
            if (v3_ctrl & 0x04)                     // Ring modulation: voice 2's MSB flips the fold of voice 3's triangle
                fold ^= fake_v2_count;
            if (fold & 0x800000)
                return (count >> 15) ^ 0xff;
            else
                return count >> 15;
        }

        case 0x2:   // Sawtooth
            return count >> 16;

        case 0x4:   // Rectangle
            return (count > (pw << 12)) ? 0xff : 0x00;

        case 0x8:   // Noise
            return sid_random();

        // Combined waveforms use the same lookup tables as the audio renderer. The pulse
        // comparator gates the ones that include the pulse wave (and the test bit forces it on).
        case 0x3:   // Triangle + Sawtooth
            return DigitalRenderer::TriSawTable[count >> 16] >> 8;

        case 0x5:   // Triangle + Pulse
            return ((v3_ctrl & 0x08) || count >= (pw << 12)) ? (DigitalRenderer::TriRectTable[count >> 16] >> 8) : 0;

        case 0x6:   // Sawtooth + Pulse
            return ((v3_ctrl & 0x08) || count >= (pw << 12)) ? (DigitalRenderer::SawRectTable[count >> 16] >> 8) : 0;

        case 0x7:   // Triangle + Sawtooth + Pulse
            return ((v3_ctrl & 0x08) || count >= (pw << 12)) ? (DigitalRenderer::TriSawRectTable[count >> 16] >> 8) : 0;

        default:    // No waveform, or noise combined with another waveform (the real chip outputs 0 for those)
            return 0;
    }
}


/*
 *  Simulate EG 3 read-back
 */

uint8_t MOS6581::read_env3() const
{
    return (uint8_t)(fake_v3_eg_level >> 16);
}

