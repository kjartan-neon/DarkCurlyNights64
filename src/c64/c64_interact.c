/* ==========================================================================
 * DarkCurlyNights64 — Commodore 64 Interactions, Quests, Datapads & Endings
 * src/c64/c64_interact.c
 *
 * FOR JUNIOR DEVELOPERS — HOW INTERACTIONS & QUEST PROGRESSION WORK:
 * ------------------------------------------------------------------
 * Whenever K-81 presses SPACE/Fire in front of an object (or walks over an
 * auto-pickup like a Datapad/Medkit), `c64_action.c` resolves the tile to a
 * `TargetId` (defined in src/common/game_constants.h) and calls
 * `interact_handle(target_id)` here.
 *
 * Notice an important design pattern:
 *   - Short text popups call `c64_show_dialog_box()` directly.
 *   - Full-screen mode changes (playing a Story Scene bitmap from disk,
 *     launching the 3x3 Circuit Bypass puzzle, or showing the Ending) do NOT
 *     call those functions directly! Instead they set `g_state.pending_*`
 *     and return cleanly so `main()` handles the video mode transition at
 *     the top of its loop with zero nested stack growth.
 * ========================================================================== */
#include <c64.h>
#include <stdint.h>
#include "c64_state.h"

static const char* const PAD_TITLES[6] = {
    "DATAPAD 1: CRYO LOG",
    "DATAPAD 2: FLOODING",
    "DATAPAD 3: RATIONS",
    "DATAPAD 4: SECTOR 4",
    "DATAPAD 5: AI DRIFT",
    "DATAPAD 6: CORE LOG"
};

static const char* const PAD_TEXTS[6] = {
    "CYCLE 412. POD K-81 SEALS DEGRADING. LEADER CLASS ROTATION DELAYED BY 19 YEARS.",
    "SUB-LEVEL FLOODING RISING. CLOSE VALVES 1-3 BEFORE ENGAGING EAST BYPASS WHEEL.",
    "SUPPLY LOCKER LOCKED BY PRESSURE PAD. PUSH HEAVY CARGO CRATE ONTO SENSOR TILE.",
    "MAINTENANCE WORKERS ARE BARRED FROM LEADER DECKS. VIOLATORS FACE RE-FREEZE.",
    "AI CORE RELAY DRIFTING. OVERRIDE CODE 2028. MANUAL 3X3 CIRCUIT BYPASS REQUIRED.",
    "SECTOR 7 FUSION CORE UNSTABLE. BALANCE ALL 3 PYLONS THEN COMMIT AT STABILIZER."
};

/* Display one of the 6 collectible lore logs (called on pickup & from Map menu). */
void interact_show_datapad(uint8_t pad_idx) {
    if (pad_idx >= 6) return;
    c64_show_dialog_box(PAD_TITLES[pad_idx], PAD_TEXTS[pad_idx]);
}

/* Mark datapad bit `idx` as collected in `g_state.datapads_mask` and read it. */
static void pickup_pad(uint8_t idx) {
    g_state.datapads_mask |= (uint8_t)(1u << idx);
    sfx_play(SFX_ITEM);
    interact_show_datapad(idx);
}

/* Central dispatcher for every non-door interactive object across all 9 rooms. */
void interact_handle(uint8_t target_id) {
    switch (target_id) {
        case TARGET_POD_PLAYER:
            if (g_state.scene == 30) {
                g_state.pending_script = 30;
            } else {
                c64_show_dialog_box("STASIS POD K-81",
                    "CRACKED CRYO GLASS AND FREEZING GEL. YOUR 1-YEAR DUTY CYCLE HAS BEGUN.");
            }
            break;

        case TARGET_POD_L12:
            c64_show_dialog_box("STASIS POD L-12",
                "LEADER L-12 REMAINS IN DEEP FREEZE. FROST COVERS THE BIOMETRIC PANEL.");
            break;

        case TARGET_POD_DORMANT:
            c64_show_dialog_box("DORMANT POD",
                "OCCUPANT STABLE. SLEEP TIMER READS 847 YEARS REMAINING.");
            break;

        case TARGET_PLAQUE_STASIS:
            c64_show_dialog_box("AETHELRED PLAQUE",
                "PROJECT AETHELRED. NORTH SEA DEEP PLATFORM. EST. 2028. KEEP HUMANITY ALIVE.");
            break;

        case TARGET_CRT_STASIS:
            if (g_state.scene <= 2) {
                g_state.pending_script = 3;
            } else {
                c64_show_dialog_box("STASIS CRT",
                    "DIAGNOSTICS: SUB-LEVEL FLOODED. HEAD EAST TO SUBMERGED CORRIDOR.");
            }
            break;

        case TARGET_PAD_1: pickup_pad(0); break;
        case TARGET_PAD_2: pickup_pad(1); break;
        case TARGET_PAD_3: pickup_pad(2); break;
        case TARGET_PAD_4: pickup_pad(3); break;
        case TARGET_PAD_5: pickup_pad(4); break;
        case TARGET_PAD_6: pickup_pad(5); break;

        case TARGET_MEDKIT_SUB:
            g_state.medkit_taken = 1;
            g_state.hp = g_state.max_hp;
            sfx_play(SFX_ITEM);
            c64_set_toast("MEDKIT USED! HEALTH FULL!", 90);
            break;

        case TARGET_VALVE_1:
        case TARGET_VALVE_2:
        case TARGET_VALVE_3: {
            uint8_t bit = (uint8_t)(1u << (target_id - TARGET_VALVE_1));
            if (g_state.valves_mask & bit) {
                c64_set_toast("VALVE ALREADY CLOSED.", 70);
            } else {
                g_state.valves_mask |= bit;
                sfx_play(SFX_ITEM);
                uint8_t cnt = c64_count_bits8(g_state.valves_mask);
                if (cnt >= 3) {
                    c64_set_toast("ALL 3 VALVES SHUT! TURN BYPASS WHEEL!", 110);
                } else {
                    c64_set_toast("VALVE SEALED! PRESSURIZING...", 80);
                }
            }
            break;
        }

        case TARGET_BYPASS_WHEEL:
            if (g_state.elevator_unlocked) {
                c64_set_toast("EAST BULKHEAD ALREADY OPEN.", 70);
            } else if ((g_state.valves_mask & 0x07u) != 0x07u) {
                sfx_play(SFX_DENY);
                c64_show_dialog_box("BYPASS WHEEL",
                    "STEAM PRESSURE TOO HIGH! CLOSE ALL 3 VALVES FIRST.");
            } else {
                g_state.elevator_unlocked = 1;
                sfx_play(SFX_ITEM);
                if (g_state.scene < 6) {
                    g_state.pending_script = 6;
                } else {
                    c64_set_toast("BULKHEADS UNLOCKED! HEAD EAST!", 100);
                }
            }
            break;

        case TARGET_SHAFT_BREAKER:
            if (!g_state.shaft_breaker) {
                g_state.shaft_breaker = 1;
                sfx_play(SFX_ITEM);
                c64_set_toast("HATCH POWERED! CLIMB TO TOP!", 100);
            } else {
                c64_set_toast("SHAFT BREAKER ALREADY ON.", 70);
            }
            break;

        case TARGET_LOCKER_UNIFORM:
            if (!g_state.has_uniform) {
                g_state.has_uniform = 1;
                g_state.has_multitool = 1;
                sfx_play(SFX_ITEM);
                if (g_state.scene < 9) {
                    g_state.pending_script = 9;
                } else {
                    c64_set_toast("LEADER SUIT + MULTITOOL EQUIPPED!", 110);
                }
            } else {
                c64_set_toast("LOCKER EMPTY.", 60);
            }
            break;

        case TARGET_LOCKER_COFFEE:
            if (g_state.has_coffee) {
                c64_set_toast("SUPPLY LOCKER EMPTY.", 60);
            } else if (!g_state.crate_solved) {
                sfx_play(SFX_DENY);
                c64_show_dialog_box("SUPPLY LOCKER",
                    "MAG-LOCK ACTIVE! PUSH THE CARGO CRATE ONTO THE SENSOR PAD.");
            } else {
                g_state.has_coffee = 1;
                sfx_play(SFX_ITEM);
                c64_show_dialog_box("REAL COFFEE FOUND!",
                    "SEALED TIN OF REAL COFFEE! ELARA WOULD TREASURE THIS ON THE OBS DECK.");
            }
            break;

        case TARGET_CRATE_PUSH:
            c64_show_dialog_box("HEAVY CARGO CRATE",
                "WALK INTO THE CRATE TO PUSH IT ONTO THE FLOOR SENSOR PAD.");
            break;

        case TARGET_AI_KEYPAD:
            if (g_state.ai_core_unlocked) {
                c64_set_toast("AI CORE ALREADY UNLOCKED.", 70);
            } else if (g_state.scene < 15) {
                sfx_play(SFX_DENY);
                c64_show_dialog_box("AI CORE KEYPAD",
                    "LOCKED. VISIT THE OBSERVATION DECK WITH ELARA FIRST.");
            } else {
                g_state.ai_core_unlocked = 1;
                sfx_play(SFX_ITEM);
                c64_show_dialog_box("ACCESS GRANTED: 2028",
                    "CODE 2028 ACCEPTED! AI CORE BULKHEAD TO THE EAST IS NOW OPEN.");
            }
            break;

        case TARGET_SHUTTER_CONSOLE:
            if (!g_state.shutters_open) {
                g_state.shutters_open = 1;
                sfx_play(SFX_DOOR);
                if (g_state.scene <= 12) {
                    g_state.pending_script = 12;
                } else if (g_state.scene == 13) {
                    g_state.pending_script = 13;
                } else {
                    c64_set_toast("STORM SHUTTERS OPENED!", 90);
                }
            } else {
                c64_show_dialog_box("OBSERVATION DECK",
                    "THE FROZEN NORTH SEA STRETCHES TO A DEAD HORIZON.");
            }
            break;

        case TARGET_PLAQUE_2028:
            c64_show_dialog_box("FOUNDATION PLAQUE",
                "IN MEMORY OF THE LAST WARM WINTER — 2028. OVERRIDE CODE: 2028.");
            break;

        case TARGET_RELAY_PANEL:
            if (g_state.ai_core_fixed) {
                c64_set_toast("CIRCUIT RELAY STABLE.", 70);
            } else {
                g_state.pending_circuit = 1;
            }
            break;

        case TARGET_CRT_AI:
            if (!g_state.ai_core_fixed) {
                c64_show_dialog_box("AI MAINFRAME",
                    "WARNING: RELAY FAULT! REPAIR THE CIRCUIT PANEL TO THE EAST.");
            } else if (g_state.scene < 20) {
                g_state.pending_script = 19;
            } else {
                c64_show_dialog_box("AI MAINFRAME",
                    "CORE NOMINAL. PROCEED SOUTH FROM SECTOR 4 TO SECTOR 7 REACTOR.");
            }
            break;

        case TARGET_PYLON_1:
        case TARGET_PYLON_2:
        case TARGET_PYLON_3: {
            uint8_t bit = (uint8_t)(1u << (target_id - TARGET_PYLON_1));
            if (g_state.pylons_mask & bit) {
                c64_set_toast("PYLON ALREADY BALANCED.", 70);
            } else {
                g_state.pylons_mask |= bit;
                sfx_play(SFX_ITEM);
                if (c64_count_bits8(g_state.pylons_mask) >= 3) {
                    c64_set_toast("ALL 3 PYLONS ONLINE! USE STABILIZER!", 110);
                } else {
                    c64_set_toast("PYLON BALANCED!", 80);
                }
            }
            break;
        }

        case TARGET_CRT_STABILIZER:
            if (g_state.reactor_stabilized) {
                c64_set_toast("FUSION CORE STABLE. HEAD EAST!", 80);
            } else if ((g_state.pylons_mask & 0x07u) != 0x07u) {
                sfx_play(SFX_DENY);
                c64_show_dialog_box("STABILIZER CRT",
                    "BALANCE ALL 3 REACTOR PYLONS BEFORE ENGAGING STABILIZER!");
            } else {
                g_state.reactor_stabilized = 1;
                sfx_play(SFX_ITEM);
                g_state.pending_script = 26;
            }
            break;

        case TARGET_FUSION_CORE:
            c64_show_dialog_box("FUSION CORE",
                g_state.reactor_stabilized
                    ? "PLASMA CONTAINMENT HOLDING AT 99.8%. AETHELRED SURVIVES."
                    : "CORE RADIATING HEAT! BALANCE ALL 3 PYLONS IMMEDIATELY.");
            break;

        /* Elara NPC interaction — her dialogue & triggered Story Scene depend on
         * WHICH room you meet her in and WHICH story chapter (`g_state.scene`)
         * you have reached! */
        case TARGET_ELARA:
            if (g_room.id == ROOM_MAIN_CORRIDOR && g_state.scene <= 11) {
                g_state.pending_script = 10;
            } else if (g_room.id == ROOM_MAIN_CORRIDOR && g_state.scene == 15) {
                c64_show_dialog_box("ELARA",
                    "TRY CODE 2028 ON THE AI CORE KEYPAD JUST BESIDE US!");
            } else if (g_room.id == ROOM_OBSERVATION_DECK) {
                if (g_state.scene <= 14) {
                    g_state.pending_script = 14;
                } else if (g_state.scene <= 24) {
                    if (g_state.has_coffee && !g_state.shared_coffee) {
                        g_state.shared_coffee = 1;
                        g_state.elara_bond += 2;
                        g_state.pending_script = 22;
                    } else {
                        g_state.pending_script = 23;
                    }
                }
            } else if (g_room.id == ROOM_AI_CORE) {
                if (!g_state.ai_core_fixed) {
                    c64_show_dialog_box("ELARA",
                        "DODGE THE ARC AND ALIGN THE 3X3 RELAY PANEL TO THE EAST!");
                } else {
                    g_state.pending_script = 19;
                }
            } else if (g_room.id == ROOM_SECTOR_7) {
                g_state.pending_script = 20;
            } else if (g_room.id == ROOM_HIDDEN_TUNNEL) {
                if (g_state.scene < 28) {
                    g_state.pending_script = 25;
                } else {
                    g_state.pending_script = 28;
                }
            } else if (g_room.id == ROOM_STASIS_BAY && g_state.scene == 30) {
                g_state.pending_script = 30;
            } else {
                c64_show_dialog_box("ELARA",
                    "STAY SHARP, LEADER. AETHELRED STILL NEEDS US.");
            }
            break;

        default:
            c64_set_toast("NOTHING UNUSUAL HERE.", 60);
            break;
    }
}

/* Full-screen "SIGNAL LOST" screen shown if K-81 loses all 3 hearts to hazards. */
void interact_show_gameover(void) {
    sfx_play(SFX_ALARM);
    c64_enter_action_video_mode();
    c64_clear_textmode(COLOR_RED);
    c64_draw_str_textmode(11, 7,  "=== SIGNAL LOST ===", COLOR_LIGHTRED);
    c64_draw_str_textmode(5,  10, "K-81 COLLAPSED IN THE FREEZING", COLOR_WHITE);
    c64_draw_str_textmode(5,  11, "CORRIDORS OF AETHELRED.", COLOR_WHITE);
    c64_draw_str_textmode(7,  15, "FIRE / SPACE : RETRY ROOM", COLOR_YELLOW);
    c64_draw_str_textmode(7,  17, "M : NEW GAME", COLOR_CYAN);
    c64_wait_release();
    for (;;) {
        c64_wait_vblank();
        sfx_tick();
        uint8_t k = c64_poll_input();
        if (k & INP_ACT) {
            g_state.hp = g_state.max_hp;
            g_state.pending_gameover = 0;
            rooms_get_spawn(g_state.room, &g_state.player_tx, &g_state.player_ty, &g_state.player_dir);
            c64_wait_release();
            return;
        }
        if (k & INP_MENU) {
            g_state.pending_restart = 1;
            c64_wait_release();
            return;
        }
    }
}

/* Final Part 1 Epilogue summary showing Elara Bond rank & Datapad completion. */
void interact_show_ending(void) {
    sfx_play(SFX_ITEM);
    c64_enter_action_video_mode();
    c64_clear_textmode(COLOR_CYAN);
    c64_draw_str_textmode(6,  4, "DARK CURLY NIGHTS - PART 1", COLOR_YELLOW);
    c64_draw_str_textmode(9,  6, "=== MISSION COMPLETE ===", COLOR_LIGHTGREEN);

    const char* rank = "DISTANT ALLIES";
    if (g_state.elara_bond >= 6)      rank = "ETERNAL PROMISE";
    else if (g_state.elara_bond >= 4) rank = "SECRET COMPLICITY";
    else if (g_state.elara_bond >= 2) rank = "QUIET TRUST";

    c64_draw_str_textmode(6,  9,  "ELARA BOND:", COLOR_CYAN);
    c64_draw_str_textmode(18, 9,  rank, COLOR_WHITE);

    char pads_line[] = "DATAPADS FOUND: 0/6";
    pads_line[16] = (char)('0' + c64_count_bits8(g_state.datapads_mask));
    c64_draw_str_textmode(6, 11, pads_line, COLOR_WHITE);

    c64_draw_str_textmode(4, 14, "ELARA WAITS FOR YOU IN PART 2...", COLOR_LIGHTRED);
    c64_draw_str_textmode(6, 18, "FIRE / SPACE : PLAY AGAIN", COLOR_YELLOW);

    c64_wait_release();
    for (;;) {
        c64_wait_vblank();
        sfx_tick();
        if (c64_poll_input() & INP_ACT) {
            g_state.pending_restart = 1;
            c64_wait_release();
            return;
        }
    }
}
