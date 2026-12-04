/* ==========================================================================
 * DarkCurlyNights64 — Game Boy World Interactions, Quests, Datapads & Ending
 * src/gb/interact_gb.c
 *
 * FOR JUNIOR DEVELOPERS — HOW INTERACTIONS & PUZZLES WORK ON GAME BOY:
 * --------------------------------------------------------------------
 * Mirrors `src/c64/c64_interact.c` using the shared `TargetId` enum from
 * `src/common/game_constants.h`. When K-81 presses A in front of a console,
 * valve, locker, pylon, or Elara (or walks onto a Datapad/Medkit),
 * `story_handle_interaction(target_id)` updates `g_state` bitmasks and either:
 *   - Displays an inline modal dialog (`show_dialog_box`) or toast message, or
 *   - Sets `g_state.pending_script` / `pending_circuit` / `pending_ending` so
 *     `main_gb.c` switches video modes cleanly without deep cross-bank nesting!
 * ========================================================================== */
#pragma bank 255

#include <gb/gb.h>
#include <stdint.h>
#include <string.h>
#include "game_state_gb.h"

/* --------------------------------------------------------------------------
 * 6 Collectible Lore Datapads (adapted from dark-curly-web/js/story.js)
 * -------------------------------------------------------------------------- */
static const char* const DATAPAD_TITLES[6] = {
    "LOG 01: WHITE OSLO",
    "LOG 02: BALLAST",
    "LOG 03: CONTRABAND",
    "LOG 04: 24/7 SHIFT",
    "LOG 05: MAINFRAMES",
    "LOG 06: LOCKDOWN"
};

static const char* const DATAPAD_TEXTS[6] = {
    "OCT 2028 - Contingency WHITE OSLO signed in secret before the Gulf Stream collapsed. North Sea rigs reinforced into Hulls 1-4.",
    "ABYSSAL MAINT: 3 equalization valves regulate the -140m bulkhead. Crack the wheel before equalizing and the seal will rupture.",
    "WORKER MEMO: Hid Grandfather's last tin of Oslo roast in Locker B2. Mag-lock drops only when a cargo crate weighs down Pad-6.",
    "ELARA'S NOTE: Three generations awake so Leaders can dream. Still, I keep my old radio tuned for a sky that never answers.",
    "CORE ARCHITECT: Modern chips fried in the bloom. Only 1980s tape mainframes survived - enforcing 1 Year Awake / 5 Years Asleep.",
    "WARNING: Any attempt to hide from AI supervision or alter the population registry triggers lethal conduit lockdown."
};

void story_show_datapad(uint8_t pad_idx) BANKED {
    if (pad_idx >= 6) return;
    show_dialog_box(DATAPAD_TITLES[pad_idx], DATAPAD_TEXTS[pad_idx]);
}

void story_handle_interaction(uint8_t target_id) BANKED {
    uint8_t s = g_state.scene;

    /* Medkit Pickup */
    if (target_id == TARGET_MEDKIT_SUB) {
        g_state.sub_medkit_taken = 1;
        g_state.hearts = g_state.max_hearts;
        sfx_play(SFX_ITEM);
        set_toast_ram("VITALITY RESTORED!", 140);
        return;
    }

    /* Collectible Lore Datapads 1..6 */
    if (target_id >= TARGET_PAD_1 && target_id <= TARGET_PAD_6) {
        uint8_t idx = (uint8_t)(target_id - TARGET_PAD_1);
        g_state.datapad_bits |= (uint8_t)(1u << idx);
        sfx_play(SFX_ITEM);
        story_show_datapad(idx);
        set_toast_ram("DATAPAD DECRYPTED!", 120);
        return;
    }

    /* Puzzle 1: Submerged Corridor 3 Pressure Valves */
    if (target_id == TARGET_VALVE_1 || target_id == TARGET_VALVE_2 || target_id == TARGET_VALVE_3) {
        uint8_t bit = (uint8_t)(1u << (target_id - TARGET_VALVE_1));
        if (!(g_state.valve_bits & bit)) {
            g_state.valve_bits |= bit;
            uint8_t done = count_bits8(g_state.valve_bits);
            sfx_play(done == 3 ? SFX_ITEM : SFX_CONFIRM);
            char msg[21];
            if (done == 3) {
                strcpy(msg, "ALL 3 VALVES READY!");
            } else {
                strcpy(msg, "VALVES EQUALIZED 0/3");
                msg[17] = (char)('0' + done);
            }
            set_toast_ram(msg, 150);
        } else {
            set_toast_ram("VALVE ALREADY OPEN", 80);
        }
        return;
    }

    /* Puzzle 2: Elevator Shaft Hatch Breaker */
    if (target_id == TARGET_SHAFT_BREAKER) {
        if (!g_state.shaft_breaker) {
            g_state.shaft_breaker = 1;
            sfx_play(SFX_ITEM);
            set_toast_ram("TOP HATCH UNSEALED!", 160);
            g_state.pending_script = 75;
        } else {
            set_toast_ram("CLIMB TO TOP HATCH!", 90);
        }
        return;
    }

    /* Puzzle 5: Sector 7 3 Fusion Stabilizer Pylons */
    if (target_id == TARGET_PYLON_1 || target_id == TARGET_PYLON_2 || target_id == TARGET_PYLON_3) {
        uint8_t bit = (uint8_t)(1u << (target_id - TARGET_PYLON_1));
        if (!(g_state.pylon_bits & bit)) {
            g_state.pylon_bits |= bit;
            uint8_t done = count_bits8(g_state.pylon_bits);
            sfx_play(done == 3 ? SFX_ITEM : SFX_CONFIRM);
            char msg[21];
            if (done == 3) {
                strcpy(msg, "PYLONS 3/3! USE CRT");
            } else {
                strcpy(msg, "PYLONS CHARGED 0/3");
                msg[15] = (char)('0' + done);
            }
            set_toast_ram(msg, 150);
        } else {
            set_toast_ram("PYLON CHARGED", 80);
        }
        return;
    }

    switch (target_id) {
        case TARGET_CRT_STASIS:
            if (s <= 3) {
                g_state.scene = 3;
                g_state.pending_script = 3;
            } else {
                show_dialog_box("POD CONSOLE",
                    "IDENTITY CONFIRMED: K-81. Service Elevator unlocked on the NORTH wall.");
            }
            return;

        case TARGET_POD_PLAYER:
            if (s == 30) {
                g_state.pending_script = 30;
            } else {
                show_dialog_box("STASIS POD K-81",
                    "Your cracked cryo-pod, still slick with freezing emerald gel.");
            }
            return;

        case TARGET_POD_L12:
            show_dialog_box("DORMANT POD L-12",
                "SCRATCHED INTO GLASS: EVAC PROTOCOL: WHITE OSLO - NEVER FORGET.");
            return;

        case TARGET_POD_DORMANT:
            show_dialog_box("DORMANT POD",
                "LEADER CLASS OCCUPANT - 3 BPM - NEXT ROTATION: YEAR 2147.");
            return;

        case TARGET_PLAQUE_STASIS:
            show_dialog_box("BULKHEAD PLAQUE",
                "PROJECT AETHELRED - HULL 4 STASIS DECK. DEPTH: 140M BELOW ICE SHELF.");
            return;

        case TARGET_BYPASS_WHEEL: {
            uint8_t valves = count_bits8(g_state.valve_bits);
            if (valves < 3 && !g_state.bulkhead_opened) {
                sfx_play(SFX_DENY);
                show_dialog_box("PRESSURE LOCK",
                    "Hydraulic pressure too high! Turn all 3 corridor pressure valves first (dodge or B-DASH past the steam vents!).");
            } else if (!g_state.bulkhead_opened) {
                g_state.scene = 6;
                g_state.pending_script = 6;
            } else {
                set_toast_ram("GO EAST TO SHAFT!", 100);
            }
            return;
        }

        case TARGET_VIEWPORT:
            show_dialog_box("ABYSSAL VIEWPORT",
                "Bioluminescent creatures drift silently through pitch-black abyssal water 140m below the ice.");
            return;

        case TARGET_LOCKER_UNIFORM:
            if (!g_state.has_uniform) {
                g_state.pending_script = 9;
            } else {
                set_toast_ram("LEADER SUIT EQUIPPED", 90);
            }
            return;

        case TARGET_LOCKER_COFFEE: {
            uint8_t pad_ok = (g_state.maint_crate_tx == 6 && g_state.maint_crate_ty == 5) ? 1 : 0;
            if (g_state.has_coffee) {
                set_toast_ram("LOCKER IS EMPTY", 80);
            } else if (!pad_ok) {
                sfx_play(SFX_DENY);
                show_dialog_box("MAG-SEALED LOCKER",
                    "MAGNETIC LOCK ENGAGED! Push the amber Cargo Crate onto the glowing floor pressure pad below this locker to release the seal.");
            } else {
                g_state.has_coffee = 1;
                sfx_play(SFX_ITEM);
                show_dialog_box("OSLO COFFEE!",
                    "The mag-lock popped open! Inside sits a sealed tin of real pre-collapse Oslo coffee. Worth sharing with someone special.");
                set_toast_ram("GOT OSLO COFFEE!", 160);
            }
            return;
        }

        case TARGET_CRATE_PUSH:
            set_toast_ram("WALK INTO IT TO PUSH", 100);
            return;

        case TARGET_AI_KEYPAD:
            if (g_state.ai_core_unlocked) {
                set_toast_ram("GO EAST TO AI CORE!", 100);
            } else if (s >= 15) {
                g_state.pending_script = 15;
            } else {
                show_dialog_box("KEYPAD LOCKED",
                    "Speak with Elara and visit the Observation Deck first.");
            }
            return;

        case TARGET_SHUTTER_CONSOLE:
            if (!g_state.shutters_open && s == 12) {
                g_state.shutters_open = 1;
                sfx_play(SFX_DOOR);
                g_state.pending_script = 12;
            } else {
                show_dialog_box("SHUTTER CONSOLE",
                    "EXTERNAL TEMP: -68C. ICE SHELF SOLID. ASH DENSITY: SEVERE.");
            }
            return;

        case TARGET_PLAQUE_2028:
            show_dialog_box("FOUNDATION PLAQUE",
                "PROJECT AETHELRED - NORTH SEA COMPLEX. SECRET REINFORCEMENT INITIATED: YEAR 2028.");
            return;

        case TARGET_RELAY_PANEL:
            if (!g_state.ai_core_fixed && s == 16) {
                g_state.pending_circuit = 1;
            } else {
                set_toast_ram("RELAY STABILIZED", 90);
            }
            return;

        case TARGET_CRT_AI:
            if (s == 16 && !g_state.ai_core_fixed) {
                g_state.pending_script = 16;
            } else if (s == 19) {
                g_state.pending_script = 19;
            } else {
                show_dialog_box("AI MAINFRAME",
                    "SUBJECT K-81 // ROTATION: 1 YEAR AWAKE / 5 YEARS ASLEEP.");
            }
            return;

        case TARGET_CRT_STABILIZER: {
            uint8_t pylons = count_bits8(g_state.pylon_bits);
            if (s == 26 && pylons < 3) {
                sfx_play(SFX_DENY);
                show_dialog_box("HARMONIC LOCK",
                    "Charge all 3 Fusion Stabilizer Pylons around the reactor catwalk before calibration!");
            } else if (s == 26) {
                g_state.pending_script = 26;
            } else if (s == 27) {
                g_state.pending_script = 27;
            } else {
                show_dialog_box("FUSION TERMINAL",
                    g_state.reactor_stabilized
                        ? "FUSION OUTPUT MAX // DEEP FREEZE IN T-MINUS 720 HOURS."
                        : "Speak with Elara nearby or meet her in the Hidden Conduit.");
            }
            return;
        }

        case TARGET_FUSION_CORE:
            show_dialog_box("FUSION STABILIZER",
                "A towering column of cyan plasma keeping the last remnant of humanity warm beneath the ash.");
            return;

        case TARGET_ELARA:
            if (s <= 10) {
                g_state.scene = 10;
                g_state.pending_script = 10;
            } else if (s == 11 || s == 13 || s == 14 || s == 15 || s == 16 ||
                s == 19 || s == 20 || s == 21 || s == 25 || s == 28 || s == 29 || s == 30) {
                g_state.pending_script = s;
            } else if (s == 12) {
                g_state.shutters_open = 1;
                sfx_play(SFX_DOOR);
                g_state.pending_script = 12;
            } else {
                show_dialog_box("ELARA",
                    g_state.elara_bond >= 4
                        ? "Don't disappear on me down here, K-81."
                        : "Keep moving, Leader. The station doesn't fix itself.");
            }
            return;

        default:
            set_toast_ram("COLD RIVETED STEEL", 70);
            return;
    }
}

void story_show_gameover(void) BANKED {
    enter_story_video_mode();
    clear_rows(0, 17);

    draw_text_line(3, 1, "AI LOCKDOWN!");
    draw_wrapped_lines(1, 3, 11, 18,
        "POPULATION REGISTRY ANOMALY DETECTED! Station AI sealed the conduit and engaged lethal termination protocol.");

    draw_text_line(1, 13, "A: RETRY SCENE 28");
    draw_text_line(1, 15, "B: TITLE SCREEN");

    wait_for_release(J_A | J_B | J_START);
    while (1) {
        wait_vbl_done();
        uint8_t k = joypad();
        if (k & (J_A | J_START)) {
            sfx_play(SFX_CONFIRM);
            wait_for_release(J_A | J_START);
            state_retry_scene28();
            return;
        }
        if (k & J_B) {
            sfx_play(SFX_CURSOR);
            wait_for_release(J_B);
            g_state.pending_restart = 1;
            return;
        }
    }
}

void story_show_ending(void) BANKED {
    enter_story_video_mode();
    draw_intro_bitmap();
    clear_rows(ROW_TITLE, ROW_OPTIONS_END);
    draw_text_line(3, 10, "End of part 1");
    draw_text_line(1, 12, "Elara waits for you");
    draw_text_line(5, 13, "in part 2");
    wait_for_page_advance_arrow();

    clear_rows(0, 17);
    draw_text_line(2, 0, "MISSION SUMMARY");

    const char* rank = "DISTANT LEADER";
    if (g_state.elara_bond >= 8)      rank = "ETERNAL PROMISE";
    else if (g_state.elara_bond >= 5) rank = "SECRET COMPLICITY";
    else if (g_state.elara_bond >= 3) rank = "QUIET TRUST";

    draw_text_line(1, 2, "RANK:");
    draw_text_line(1, 3, rank);

    char line[21];
    strcpy(line, "ELARA BOND:  00 PTS");
    line[13] = (char)('0' + (g_state.elara_bond / 10));
    line[14] = (char)('0' + (g_state.elara_bond % 10));
    draw_text_line(1, 5, line);

    uint8_t items = (uint8_t)(g_state.has_uniform + g_state.has_multitool +
                              g_state.has_coffee + g_state.has_map);
    strcpy(line, "GEAR: 0/4");
    line[6] = (char)('0' + items);
    draw_text_line(1, 7, line);
    draw_text_line(1, 8, g_state.shared_coffee ? "COFFEE: SHARED" : "COFFEE: MISSED");

    strcpy(line, "LORE LOGS: 0/6");
    line[11] = (char)('0' + count_bits8(g_state.datapad_bits));
    draw_text_line(1, 10, line);

    draw_text_line(1, 11, g_state.ai_core_fixed ? "AI RELAY: STABILIZED" : "AI RELAY: BYPASSED");

    draw_text_line(1, 14, "A: PLAY AGAIN");
    draw_text_line(1, 16, "B: RETRY SCENE 28");

    wait_for_release(J_A | J_B | J_START);
    while (1) {
        wait_vbl_done();
        uint8_t k = joypad();
        if (k & (J_A | J_START)) {
            sfx_play(SFX_CONFIRM);
            wait_for_release(J_A | J_START);
            g_state.pending_restart = 1;
            return;
        }
        if (k & J_B) {
            sfx_play(SFX_CONFIRM);
            wait_for_release(J_B);
            state_retry_scene28();
            return;
        }
    }
}
