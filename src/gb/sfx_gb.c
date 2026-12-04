/* ==========================================================================
 * DarkCurlyNights64 — Game Boy Hardware APU Chiptune SFX Driver
 * src/gb/sfx_gb.c
 *
 * FOR JUNIOR DEVELOPERS — HOW THE GAME BOY SOUND CHIP (APU) WORKS:
 * ----------------------------------------------------------------
 * The Game Boy has 4 built-in sound channels controlled via `NRxx_REG`
 * hardware registers (so unlike C64 SID, the hardware itself handles pitch
 * sweeps and volume decay automatically with zero per-frame tick needed!):
 *   - Master Control : `NR52` (power), `NR50` (L/R volume), `NR51` (panning)
 *   - Channel 1 (`NR10..NR14`): Square wave WITH hardware pitch sweep
 *     (used for UI cursor ticks, confirm/item chimes, hurt/alarm glides)
 *   - Channel 2 (`NR21..NR24`): Second square wave (harmony & soft blips)
 *   - Channel 4 (`NR41..NR44`): LFSR white noise (footsteps, door thuds, dash)
 *
 * Setting bit 7 (`0x80`) of `NRx4_REG` triggers the note immediately.
 * ========================================================================== */
#pragma bank 255

#include <gb/gb.h>
#include <stdint.h>
#include "game_state_gb.h"

void sfx_init(void) BANKED {
    NR52_REG = 0x80u; /* Sound master on */
    NR50_REG = 0x77u; /* Max volume L/R */
    NR51_REG = 0xFFu; /* All channels to L/R */
}

void sfx_play(uint8_t sfx_id) BANKED {
    if (g_state.sound_muted) return;

    NR52_REG = 0x80u;
    NR50_REG = 0x77u;
    NR51_REG = 0xFFu;

    switch (sfx_id) {
        case SFX_CURSOR:
            /* Crisp high UI tick on CH1 */
            NR10_REG = 0x00u;
            NR11_REG = 0x80u;
            NR12_REG = 0x71u;
            NR13_REG = 0x40u;
            NR14_REG = 0xC6u;
            break;

        case SFX_CONFIRM:
            /* Rising two-step pulse chime on CH1 */
            NR10_REG = 0x16u; /* sweep up */
            NR11_REG = 0x80u;
            NR12_REG = 0xA2u;
            NR13_REG = 0x80u;
            NR14_REG = 0x85u;
            break;

        case SFX_BLIP:
            /* Soft dialogue/act blip on CH2 */
            NR21_REG = 0x40u;
            NR22_REG = 0x51u;
            NR23_REG = 0x20u;
            NR24_REG = 0xC6u;
            break;

        case SFX_STEP:
            /* Subtle metallic deck footstep on CH4 noise */
            NR41_REG = 0x3Au;
            NR42_REG = 0x31u;
            NR43_REG = 0x54u;
            NR44_REG = 0xC0u;
            break;

        case SFX_DOOR:
            /* Heavy pneumatic bulkhead thud on CH4 + low CH1 */
            NR41_REG = 0x20u;
            NR42_REG = 0xB2u;
            NR43_REG = 0x65u;
            NR44_REG = 0xC0u;
            NR10_REG = 0x2Du;
            NR11_REG = 0x80u;
            NR12_REG = 0x92u;
            NR13_REG = 0x40u;
            NR14_REG = 0x83u;
            break;

        case SFX_ITEM:
            /* Bright Zelda-style ascending item chime on CH1 + CH2 */
            NR10_REG = 0x15u;
            NR11_REG = 0x80u;
            NR12_REG = 0xC3u;
            NR13_REG = 0x60u;
            NR14_REG = 0x86u;
            NR21_REG = 0x80u;
            NR22_REG = 0xA3u;
            NR23_REG = 0xB0u;
            NR24_REG = 0x86u;
            break;

        case SFX_HURT:
            /* Harsh downward hit + noise burst */
            NR10_REG = 0x3Au; /* sweep down */
            NR11_REG = 0xC0u;
            NR12_REG = 0xE2u;
            NR13_REG = 0x30u;
            NR14_REG = 0x85u;
            NR41_REG = 0x20u;
            NR42_REG = 0xD2u;
            NR43_REG = 0x55u;
            NR44_REG = 0xC0u;
            break;

        case SFX_ALARM:
            /* Urgent alert klaxon */
            NR10_REG = 0x2Bu;
            NR11_REG = 0x80u;
            NR12_REG = 0xE3u;
            NR13_REG = 0x10u;
            NR14_REG = 0x86u;
            break;

        case SFX_DENY:
            /* Low buzz deny */
            NR21_REG = 0xC0u;
            NR22_REG = 0xA2u;
            NR23_REG = 0x80u;
            NR24_REG = 0x82u;
            break;

        case SFX_DASH:
            /* Whoosh noise + upward pulse */
            NR41_REG = 0x28u;
            NR42_REG = 0x81u;
            NR43_REG = 0x32u;
            NR44_REG = 0xC0u;
            NR10_REG = 0x14u;
            NR11_REG = 0x40u;
            NR12_REG = 0x71u;
            NR13_REG = 0x00u;
            NR14_REG = 0x86u;
            break;
    }
}
