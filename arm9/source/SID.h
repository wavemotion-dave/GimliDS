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
 *  SID.h - 6581 emulation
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

#ifndef _SID_H
#define _SID_H
#include <nds.h>
#include <stdlib.h>

extern uint8 regs[32];
extern uint8 last_sid_byte;

// -------------------------------------------------------------------------------------
// Timestamped SID register-write queue.
//   Producer: the emulation (MOS6581::WriteRegister) - stamps each write with the current
//             emulated scanline count.
//   Consumer: the audio mix callback (DigitalRenderer::calc_buffer) - applies each write
//             at the output sample that corresponds to that scanline.
// Single producer / single consumer, so volatile head/tail is sufficient on the ARM9.
// -------------------------------------------------------------------------------------
#define SID_Q_SIZE   2048                   // Must be a power of 2
#define SID_Q_MASK   (SID_Q_SIZE-1)

struct SIDEvent {
    uint32_t line;                          // Emulated scanline count when the write happened
    uint8_t  reg;                           // SID register 0..24
    uint8_t  val;                           // Value written
};

extern SIDEvent sid_q[SID_Q_SIZE];
extern volatile uint32_t sid_q_head;        // Next slot the emulation will write
extern volatile uint32_t sid_q_tail;        // Next slot the audio callback will read
extern volatile uint32_t sid_q_flush_to;    // Reset/SetState: discard everything older than this
extern volatile uint8_t  sid_q_flush_req;
extern uint32_t sid_emu_line;               // Free-running count of emulated scanlines

static inline void sid_queue_push(uint8_t reg, uint8_t val)
{
    uint32_t h = sid_q_head;
    if ((h - sid_q_tail) >= SID_Q_SIZE) return;     // Full - drop the newest write rather than block
    SIDEvent *e = &sid_q[h & SID_Q_MASK];
    e->line = sid_emu_line;
    e->reg  = reg;
    e->val  = val;
    asm volatile("" ::: "memory");                  // Data must be written before head is published
    sid_q_head = h + 1;
}
extern int16_t EGDivTable[16];    // Clock divisors for A/D/R settings
extern uint8_t EGDRShift[256];    // For exponential approximation of D/R

class DrivePrefs;
class C64;
class SIDRenderer;
struct MOS6581State;

// SID types
enum {
    SIDTYPE_NONE,       // SID emulation off
    SIDTYPE_DIGITAL,    // Digital SID emulation
    SIDTYPE_SIDCARD     // SID card
};


// Class for administrative functions
class MOS6581 {
public:
    MOS6581(C64 *c64);
    ~MOS6581();

    void Reset(void);
    uint8 ReadRegister(uint16 adr);
    void WriteRegister(uint16 adr, uint8 byte);
    void NewPrefs(DrivePrefs *prefs);
    void PauseSound(void);
    void ResumeSound(void);
    void GetState(MOS6581State *ss);
    void SetState(MOS6581State *ss);
    void EmulateLine(int);
private:
    void open_close_renderer(int old_type, int new_type);

    C64 *the_c64;               // Pointer to C64 object
    SIDRenderer *the_renderer;  // Pointer to current renderer
    uint32_t fake_v3_count;     // Fake voice 3 phase accumulator for oscillator read-back
    int32_t fake_v3_eg_level;   // Fake voice 3 EG level (8.16 fixed) for EG read-back
    int16   fake_v3_eg_state;   // Fake voice 3 EG state
    uint32_t fake_v2_count;     // Fake voice 2 phase accumulator (ring-mod source for the voice 3 oscillator read-back)

    uint8_t read_osc3() const;
    uint8_t read_env3() const;
};

// EG states
 enum {
    EG_ATTACK,
    EG_DECAY_SUSTAIN,
    EG_RELEASE
 };


// Renderers do the actual audio data processing
class SIDRenderer {
public:
    virtual ~SIDRenderer() {}
    virtual void Reset(void)=0;
    virtual void EmulateLine(void)=0;
    virtual void WriteRegister(uint16 adr, uint8 byte)=0;
    virtual void NewPrefs(DrivePrefs *prefs)=0;
    virtual void Pause(void)=0;
    virtual void Resume(void)=0;
};


// SID state
struct MOS6581State {
    uint8 freq_lo_1;
    uint8 freq_hi_1;
    uint8 pw_lo_1;
    uint8 pw_hi_1;
    uint8 ctrl_1;
    uint8 AD_1;
    uint8 SR_1;

    uint8 freq_lo_2;
    uint8 freq_hi_2;
    uint8 pw_lo_2;
    uint8 pw_hi_2;
    uint8 ctrl_2;
    uint8 AD_2;
    uint8 SR_2;

    uint8 freq_lo_3;
    uint8 freq_hi_3;
    uint8 pw_lo_3;
    uint8 pw_hi_3;
    uint8 ctrl_3;
    uint8 AD_3;
    uint8 SR_3;

    uint8 fc_lo;
    uint8 fc_hi;
    uint8 res_filt;
    uint8 mode_vol;

    uint8 pot_x;
    uint8 pot_y;
    uint8 osc_3;
    uint8 env_3;
    
    uint32 v3_count;
    int32_t v3_eg_level;
    int16 v3_eg_state;
    uint32 sid_seed;
    
    uint8 spare1;
    uint8 spare2;
    uint16 spare3;
    uint32 spare4;    
};


/*
 * Fill buffer (for Unix sound routines), sample volume (for sampled voice)
 */

inline void MOS6581::EmulateLine(int cycles)
{
    // Simulate voice 3 phase accumulator
    if (regs[0x12] & 0x08)  // Voice 3 control register
    {
        fake_v3_count = 0;
    } 
    else 
    {
        uint32_t add = (regs[0x0f] << 8) | regs[0x0e];
        fake_v3_count = (fake_v3_count + add * 63) & 0xffffff;
    }

    // Simulate voice 2 phase accumulator (only used as the ring-mod source for voice 3 read-back)
    if (regs[0x0b] & 0x08)  // Voice 2 control register - test bit
    {
        fake_v2_count = 0;
    }
    else
    {
        uint32_t add2 = (regs[0x08] << 8) | regs[0x07];
        fake_v2_count = (fake_v2_count + add2 * 63) & 0xffffff;
    }

    // Simulate voice 3 envelope generator
    switch (fake_v3_eg_state) 
    {
        case EG_ATTACK:
            fake_v3_eg_level +=  (cycles << 16) / EGDivTable[regs[0x13] >> 4];
            if (fake_v3_eg_level > 0xffffff)
            {
                fake_v3_eg_level = 0xffffff;
                fake_v3_eg_state = EG_DECAY_SUSTAIN;
            }
            break;
        case EG_DECAY_SUSTAIN: 
        {
            int32_t s_level = (regs[0x14] >> 4) * 0x111111;
            fake_v3_eg_level -= ((cycles << 16) / EGDivTable[regs[0x13] & 0x0f]) >> EGDRShift[fake_v3_eg_level >> 16];
            if (fake_v3_eg_level < s_level) 
            {
                fake_v3_eg_level = s_level;
            }
            break;
        }
        case EG_RELEASE:
            if (fake_v3_eg_level != 0) 
            {
                fake_v3_eg_level -= ((cycles << 16) / EGDivTable[regs[0x14] & 0x0f]) >> EGDRShift[fake_v3_eg_level >> 16];
                if (fake_v3_eg_level < 0) 
                {
                    fake_v3_eg_level = 0;
                }
            }
            break;
    }
    
    // One more emulated scanline has gone by. The renderer needs no per-line work any more: it
    // consumes the timestamped register-write queue (see sid_queue_push) from the audio callback.
    sid_emu_line++;
}


/*
 *  Read from register
 */

inline uint8 MOS6581::ReadRegister(uint16 adr)
{
    // A/D converters
    if (adr == 0x19 || adr == 0x1a) {
        last_sid_byte = 0;
        return 0xff;
    }

    // Voice 3 oscillator
    else if (adr == 0x1b) {
        last_sid_byte = 0;
        return read_osc3();
    }

    // Voice 3 Envelope
    else if (adr == 0x1c) {
        last_sid_byte = 0;
        return read_env3();
    }

    // Write-only register: Return last value written to SID
    return last_sid_byte;
}


/*
 *  Write to register
 */

inline void MOS6581::WriteRegister(uint16 adr, uint8 byte)
{
    // Handle fake voice 3 EG state
    if (adr == 0x12) {  // Voice 3 control register
        uint8_t gate = byte & 0x01;
        if ((regs[0x12] & 0x01) != gate) {
            if (gate) {     // Gate turned on
                fake_v3_eg_state = EG_ATTACK;
            } else {        // Gate turned off
                fake_v3_eg_state = EG_RELEASE;
            }
        }
    }    
    
    // Queue the write for the audio side. A write that repeats the previous value of the same
    // register is a no-op for the renderer, so it is not queued (keeps $D418 digis cheap).
    if (adr <= 24 && the_renderer != NULL && regs[adr] != byte)
        sid_queue_push((uint8_t)adr, byte);

    // Keep a local copy of the register values
    last_sid_byte = regs[adr] = byte;
}

#endif
