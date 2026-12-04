/* ==========================================================================
 * DarkCurlyNights64 — Commodore 64 SID 6581/8580 Chiptune SFX Driver
 * src/c64/c64_sfx.c
 *
 * FOR JUNIOR DEVELOPERS — HOW THE C64 SID SOUND CHIP WORKS:
 * ---------------------------------------------------------
 * The SID chip lives at memory-mapped I/O addresses $D400-$D418. It has 3
 * independent synthesizer voices; we use two so footsteps/whooshes never cut
 * off UI/melody sounds:
 *   - Voice 1 ($D400-$D406): Tonal effects (cursor, confirm, item, alarm, hurt)
 *   - Voice 2 ($D407-$D40D): White-noise percussion (steps, doors, dash, impact)
 *
 * Key registers per voice:
 *   - FREQLO / FREQHI : 16-bit pitch (higher value = higher musical pitch)
 *   - PWLO / PWHI     : 12-bit duty cycle for Pulse waveform (0x800 = 50% square)
 *   - AD / SR         : ADSR volume envelope (Attack/Decay, Sustain/Release)
 *   - CTRL            : Bit 0 = Gate (1 = press key, 0 = release key)
 *                       Bit 4 = Triangle (0x10), Bit 5 = Sawtooth (0x20),
 *                       Bit 6 = Pulse (0x40),    Bit 7 = Noise (0x80).
 *
 * Call `sfx_tick()` once per video frame (VBlank) to apply pitch sweeps and
 * clear the Gate bit when each effect's timer expires.
 * ========================================================================== */
#include <stdint.h>
#include "c64_state.h"

/* Voice 1 hardware registers ($D400-$D406) */
#define SID_V1_FREQLO (*(volatile uint8_t*)0xD400)
#define SID_V1_FREQHI (*(volatile uint8_t*)0xD401)
#define SID_V1_PWLO   (*(volatile uint8_t*)0xD402)
#define SID_V1_PWHI   (*(volatile uint8_t*)0xD403)
#define SID_V1_CTRL   (*(volatile uint8_t*)0xD404)
#define SID_V1_AD     (*(volatile uint8_t*)0xD405)
#define SID_V1_SR     (*(volatile uint8_t*)0xD406)

/* Voice 2 hardware registers ($D407-$D40D) */
#define SID_V2_FREQLO (*(volatile uint8_t*)0xD407)
#define SID_V2_FREQHI (*(volatile uint8_t*)0xD408)
#define SID_V2_CTRL   (*(volatile uint8_t*)0xD40B)
#define SID_V2_AD     (*(volatile uint8_t*)0xD40C)
#define SID_V2_SR     (*(volatile uint8_t*)0xD40D)

/* Master volume register ($D418): low nibble 0..15 sets output volume */
#define SID_VOL       (*(volatile uint8_t*)0xD418)

/* Per-frame software envelope timers & pitch sweep state */
static uint8_t s_v1_timer = 0; /* Frames left before Voice 1 gate releases */
static uint8_t s_v2_timer = 0; /* Frames left before Voice 2 gate releases */
static uint8_t s_v1_wave  = 0; /* Active CTRL byte for Voice 1 */
static uint8_t s_v2_wave  = 0; /* Active CTRL byte for Voice 2 */
static int8_t  s_v1_sweep = 0; /* Signed delta added to FREQHI each frame */
static uint8_t s_v1_hi    = 0; /* Cached Voice 1 FREQHI (SID regs are write-only!) */

/* Zero all 25 SID registers on boot and configure a 50% square wave on V1. */
void sfx_init(void) {
    for (uint8_t i = 0; i < 25; i++) {
        ((volatile uint8_t*)0xD400)[i] = 0;
    }
    SID_VOL = 0x0Fu;     /* Maximum master volume (15) */
    SID_V1_PWLO = 0x00u; /* Pulse width = $0800 (clean 50% square wave) */
    SID_V1_PWHI = 0x08u;
    s_v1_timer = 0;
    s_v2_timer = 0;
}

/* Advance active sound effects by 1 frame (called inside every VBlank loop). */
void sfx_tick(void) {
    if (s_v1_timer > 0) {
        s_v1_timer--;
        /* Apply linear pitch glide (positive = rising chirp, negative = falling) */
        if (s_v1_sweep != 0) {
            int16_t nh = (int16_t)s_v1_hi + s_v1_sweep;
            if (nh < 2) nh = 2;
            if (nh > 180) nh = 180;
            s_v1_hi = (uint8_t)nh;
            SID_V1_FREQHI = s_v1_hi;
        }
        if (s_v1_timer == 0) {
            /* Clear bit 0 (Gate) so the SID ADSR enters its Release phase */
            SID_V1_CTRL = (uint8_t)(s_v1_wave & 0xFEu);
        }
    }
    if (s_v2_timer > 0) {
        s_v2_timer--;
        if (s_v2_timer == 0) {
            SID_V2_CTRL = (uint8_t)(s_v2_wave & 0xFEu);
        }
    }
}

/* Trigger one of the platform-neutral SfxId sound effects from game_constants.h. */
void sfx_play(uint8_t sfx_id) {
    if (!g_state.sound_enabled) return;
    SID_VOL = 0x0Fu;

    switch (sfx_id) {
        case SFX_CURSOR:
            SID_V1_CTRL = 0x00u;
            SID_V1_FREQLO = 0x40u;
            s_v1_hi = 0x26u;
            SID_V1_FREQHI = s_v1_hi;
            SID_V1_AD = 0x02u;
            SID_V1_SR = 0x22u;
            s_v1_wave = 0x41u; /* pulse + gate */
            SID_V1_CTRL = s_v1_wave;
            s_v1_sweep = 0;
            s_v1_timer = 3;
            break;

        case SFX_CONFIRM:
            SID_V1_CTRL = 0x00u;
            s_v1_hi = 0x24u;
            SID_V1_FREQLO = 0x00u;
            SID_V1_FREQHI = s_v1_hi;
            SID_V1_AD = 0x04u;
            SID_V1_SR = 0x44u;
            s_v1_wave = 0x41u;
            SID_V1_CTRL = s_v1_wave;
            s_v1_sweep = 4;
            s_v1_timer = 6;
            break;

        case SFX_BLIP:
            SID_V1_CTRL = 0x00u;
            s_v1_hi = 0x1Cu;
            SID_V1_FREQLO = 0x00u;
            SID_V1_FREQHI = s_v1_hi;
            SID_V1_AD = 0x03u;
            SID_V1_SR = 0x23u;
            s_v1_wave = 0x11u; /* triangle */
            SID_V1_CTRL = s_v1_wave;
            s_v1_sweep = 2;
            s_v1_timer = 4;
            break;

        case SFX_STEP:
            SID_V2_CTRL = 0x00u;
            SID_V2_FREQLO = 0x00u;
            SID_V2_FREQHI = 0x0Cu;
            SID_V2_AD = 0x01u;
            SID_V2_SR = 0x01u;
            s_v2_wave = 0x81u; /* soft noise tick */
            SID_V2_CTRL = s_v2_wave;
            s_v2_timer = 2;
            break;

        case SFX_DOOR:
            SID_V2_CTRL = 0x00u;
            SID_V2_FREQLO = 0x00u;
            SID_V2_FREQHI = 0x16u;
            SID_V2_AD = 0x26u;
            SID_V2_SR = 0x35u;
            s_v2_wave = 0x81u;
            SID_V2_CTRL = s_v2_wave;
            s_v2_timer = 10;
            break;

        case SFX_ITEM:
            SID_V1_CTRL = 0x00u;
            s_v1_hi = 0x20u;
            SID_V1_FREQLO = 0x00u;
            SID_V1_FREQHI = s_v1_hi;
            SID_V1_AD = 0x06u;
            SID_V1_SR = 0x66u;
            s_v1_wave = 0x41u;
            SID_V1_CTRL = s_v1_wave;
            s_v1_sweep = 5;
            s_v1_timer = 12;
            break;

        case SFX_HURT:
            SID_V1_CTRL = 0x00u;
            s_v1_hi = 0x18u;
            SID_V1_FREQLO = 0x00u;
            SID_V1_FREQHI = s_v1_hi;
            SID_V1_AD = 0x05u;
            SID_V1_SR = 0x54u;
            s_v1_wave = 0x21u; /* sawtooth */
            SID_V1_CTRL = s_v1_wave;
            s_v1_sweep = -2;
            s_v1_timer = 9;
            SID_V2_CTRL = 0x00u;
            SID_V2_FREQHI = 0x10u;
            SID_V2_AD = 0x04u;
            SID_V2_SR = 0x44u;
            s_v2_wave = 0x81u;
            SID_V2_CTRL = s_v2_wave;
            s_v2_timer = 8;
            break;

        case SFX_ALARM:
            SID_V1_CTRL = 0x00u;
            s_v1_hi = 0x36u;
            SID_V1_FREQLO = 0x00u;
            SID_V1_FREQHI = s_v1_hi;
            SID_V1_AD = 0x08u;
            SID_V1_SR = 0x65u;
            s_v1_wave = 0x21u;
            SID_V1_CTRL = s_v1_wave;
            s_v1_sweep = -3;
            s_v1_timer = 14;
            break;

        case SFX_DENY:
            SID_V1_CTRL = 0x00u;
            s_v1_hi = 0x0Au;
            SID_V1_FREQLO = 0x00u;
            SID_V1_FREQHI = s_v1_hi;
            SID_V1_AD = 0x04u;
            SID_V1_SR = 0x44u;
            s_v1_wave = 0x21u;
            SID_V1_CTRL = s_v1_wave;
            s_v1_sweep = 0;
            s_v1_timer = 8;
            break;

        case SFX_DASH:
            SID_V2_CTRL = 0x00u;
            SID_V2_FREQLO = 0x00u;
            SID_V2_FREQHI = 0x44u;
            SID_V2_AD = 0x03u;
            SID_V2_SR = 0x33u;
            s_v2_wave = 0x81u;
            SID_V2_CTRL = s_v2_wave;
            s_v2_timer = 7;
            break;
    }
}
