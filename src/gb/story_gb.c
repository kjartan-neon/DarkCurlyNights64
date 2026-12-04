/* ==========================================================================
 * DarkCurlyNights64 — Game Boy Story Mode Renderer & Narrative Bridge
 * src/gb/story_gb.c
 *
 * FOR JUNIOR DEVELOPERS — HOW STORY MODE WORKS ON GAME BOY:
 * ---------------------------------------------------------
 * Reads the exact same 30-scene branching narrative (`src/common/generated_story.h`)
 * used by the Commodore 64 port!
 *   - Top half of screen (rows 0..8, 160x72 px): Displays the banked 2bpp
 *     scene illustration via `draw_scene_bitmap()` in `main_gb.c`.
 *   - Bottom half of screen (rows 9..17, 20x9 chars): Word-wraps narrative
 *     text across as many pages as needed, normalizing UTF-8 em-dashes and
 *     smart quotes (0xE2 0x80 xx) to plain ASCII font tiles on the fly.
 *   - After reading a scene, presents up to 3 choices + "Read scene again",
 *     updates progression flags in `g_state`, and hands control back to
 *     real-time Action Mode at natural gameplay checkpoints!
 * ========================================================================== */
#pragma bank 255

#include <gb/gb.h>
#include <stdint.h>
#include <string.h>
#include "game_state_gb.h"
#include "generated_story.h"

/* --------------------------------------------------------------------------
 * Story Scene Lookup & Paged Display Helpers
 * -------------------------------------------------------------------------- */
static const StoryScene* find_scene(uint8_t scene_id) {
    for (uint8_t i = 0; i < STORY_SCENE_COUNT; i++) {
        if (STORY_SCENES[i].id == scene_id) {
            return &STORY_SCENES[i];
        }
    }
    return NULL;
}

/* Word-wrapped page renderer for bottom 9 rows (rows 9..17) */
static const char* render_story_page(uint8_t start_row, uint8_t end_row, const char* text) {
    uint8_t row = start_row;
    uint8_t col = 0;
    const char* p = text;

    clear_rows(start_row, end_row);

    while (*p && row <= end_row) {
        if (*p == '\n') {
            p++;
            row++;
            col = 0;
            continue;
        }
        if (*p == ' ' && col == 0) {
            p++;
            continue;
        }

        const char* wend = p;
        uint8_t wlen = 0;
        while (*wend && *wend != ' ' && *wend != '\n') {
            if ((uint8_t)wend[0] == 0xE2 && (uint8_t)wend[1] == 0x80) {
                wend += 3;
            } else {
                wend++;
            }
            wlen++;
        }

        if (col + wlen > SCREEN_TILES_X && col > 0) {
            row++;
            col = 0;
            if (row > end_row) break;
        }

        while (p < wend && row <= end_row) {
            char ch = *p;
            if ((uint8_t)p[0] == 0xE2 && (uint8_t)p[1] == 0x80) {
                ch = ((uint8_t)p[2] == 0x94) ? '-' : '\'';
                p += 3;
            } else {
                p++;
            }
            draw_char_xy(col, row, ch);
            col++;
            if (col >= SCREEN_TILES_X) {
                col = 0;
                row++;
            }
        }

        if (*p == ' ') {
            if (col > 0 && col < SCREEN_TILES_X - 1 && row <= end_row) {
                draw_char_xy(col, row, ' ');
                col++;
            }
            p++;
        }
    }

    while (*p == ' ' || *p == '\n') p++;
    return p;
}

static void show_scene_pages_with_bitmap(uint8_t bitmap_scene_id, const char* text) {
    enter_story_video_mode();
    draw_scene_bitmap(bitmap_scene_id);

    const char* ptr = text;
    while (1) {
        ptr = render_story_page(ROW_BOTTOM_START, ROW_BOTTOM_END, ptr);
        wait_for_page_advance_arrow();
        sfx_play(SFX_CURSOR);
        if (*ptr == '\0') break;
    }
}

/* Present full-screen choice menu (up to 3 story choices + "Read scene again").
 * Returns 0..(count-1) for chosen option index. */
static uint8_t prompt_choices(uint8_t bitmap_scene_id, const char* story_text,
                              const char* const* labels, uint8_t count) {
    uint8_t total = (uint8_t)(count + 1); /* +1 for Read scene again */
    if (total > 4) total = 4;
    uint8_t cur = 0;

    while (1) {
        enter_story_video_mode();
        clear_rows(0, 17);
        draw_text_line(2, 0, "What do you do?");

        for (uint8_t i = 0; i < total; i++) {
            uint8_t row = (uint8_t)(2 + i * 4);
            const char* lbl = (i < count) ? labels[i] : "Read scene again";
            draw_char_xy(0, row, (i == cur) ? '*' : (char)('1' + i));
            draw_wrapped_lines(2, row, (uint8_t)(row + 2), 18, lbl);
        }

        wait_for_release(J_UP | J_DOWN | J_A | J_START);
        uint8_t blink = 0;
        uint8_t blink_st = 1;

        while (1) {
            wait_vbl_done();
            blink++;
            if (blink >= 24) {
                blink = 0;
                blink_st = !blink_st;
                draw_char_xy(0, (uint8_t)(2 + cur * 4), blink_st ? '*' : (char)('1' + cur));
            }

            uint8_t k = joypad();
            if (k & J_DOWN) {
                if (cur + 1 < total) {
                    draw_char_xy(0, (uint8_t)(2 + cur * 4), (char)('1' + cur));
                    cur++;
                    blink = 0;
                    blink_st = 1;
                    draw_char_xy(0, (uint8_t)(2 + cur * 4), '*');
                    sfx_play(SFX_CURSOR);
                }
                wait_for_release(J_DOWN);
            } else if (k & J_UP) {
                if (cur > 0) {
                    draw_char_xy(0, (uint8_t)(2 + cur * 4), (char)('1' + cur));
                    cur--;
                    blink = 0;
                    blink_st = 1;
                    draw_char_xy(0, (uint8_t)(2 + cur * 4), '*');
                    sfx_play(SFX_CURSOR);
                }
                wait_for_release(J_UP);
            } else if (k & (J_A | J_START)) {
                sfx_play(SFX_CONFIRM);
                wait_for_release(J_A | J_START);
                if (cur == count) {
                    /* Read scene again */
                    show_scene_pages_with_bitmap(bitmap_scene_id, story_text);
                    cur = 0;
                    break;
                }
                return cur;
            }
        }
    }
}

/* Helper to gather labels directly from generated_story.h for a scene */
static uint8_t prompt_scene_options(const StoryScene* sc) {
    const char* labels[3];
    uint8_t n = sc->option_count;
    if (n > 3) n = 3;
    for (uint8_t i = 0; i < n; i++) {
        labels[i] = STORY_OPTIONS[(uint8_t)(sc->first_option + i)].text;
    }
    return prompt_choices(sc->id, sc->description, labels, n);
}

/* --------------------------------------------------------------------------
 * Public: Run any of the 30 Story Scenes (+ 75 = Maintenance Ledge Breaker)
 * Preserves all 30 GB scene bitmaps & texts while connecting seamlessly to
 * the 9-room Link's Awakening action-adventure progression!
 * -------------------------------------------------------------------------- */
void story_run_scene(uint8_t scene_id) BANKED {
    /* Special Scene 7.5: Maintenance Ledge Breaker choice inside Elevator Shaft */
    if (scene_id == 75) {
        static const char* const LEDGE_TEXT =
            "The breaker slams home! The dry-level hatch overhead floods with white LED light. Your bare palms are raw and blistered from the climb.";
        static const char* const LEDGE_OPTS[2] = {
            "Keep climbing toward the hum",
            "Rest briefly on ledge (-1 HP)"
        };
        show_scene_pages_with_bitmap(7, LEDGE_TEXT);
        uint8_t ch = prompt_choices(7, LEDGE_TEXT, LEDGE_OPTS, 2);
        g_state.choices_made++;
        g_state.climbed_prompt_shown = 1;
        if (ch == 1) {
            g_state.weak_from_rest = 1;
            if (g_state.hearts > 2) g_state.hearts--;
            sfx_play(SFX_HURT);
            show_dialog_box("STIFF CHILL",
                "You pause on the freezing grate, and your muscles stiffen. Climb UP through the bright hatch!");
        }
        return;
    }

    const StoryScene* sc = find_scene(scene_id);
    if (!sc) return;

    show_scene_pages_with_bitmap(sc->id, sc->description);

    switch (scene_id) {
        case 1: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 1) {
                if (g_state.hearts > 2) g_state.hearts--;
                sfx_play(SFX_HURT);
                show_dialog_box("BRUISED RIBS",
                    "You wrench violently against the straps as cryo pressure equalizes. (-1 Vitality)");
            }
            g_state.scene = 2;
            g_state.pending_script = 2;
            break;
        }

        case 2: {
            g_state.inside_pod = 0;
            g_state.scene = 2;
            show_dialog_box("STASIS BAY",
                "Use D-PAD to explore, A to interact, B to DASH, START for Map and Gear. Boot the Pod Console beside your pod or go EAST!");
            set_toast_ram("BOOT POD CRT OR EAST", 160);
            break;
        }

        case 3: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 1) {
                /* WHITE OSLO! */
                sfx_play(SFX_CONFIRM);
                g_state.scene = 5;
                g_state.pending_script = 5;
            } else {
                g_state.wrong_answers++;
                sfx_play(SFX_ALARM);
                show_dialog_box("SYSTEM LOCKED",
                    "WRONG PROTOCOL! Hint: Inspect Dormant Pod L-12 or pick up the glowing Datapad on the Stasis Bay floor.");
                g_state.scene = 2;
            }
            break;
        }

        case 4: {
            /* Submerged Corridor intro -> drop into Valve + Steam action room! */
            show_dialog_box("TACTICAL SCAN",
                "140m underwater! Dodge or B-DASH past the scalding steam vents, turn all 3 pressure valves, then turn the east Bypass Wheel!");
            set_toast_ram("TURN 3 VALVES (0/3)", 160);
            break;
        }

        case 5: {
            g_state.elevator_unlocked = 1;
            g_state.has_map = 1;
            if (g_state.scene < 5) g_state.scene = 5;
            sfx_play(SFX_ITEM);
            show_dialog_box("ACCESS GRANTED",
                "Platform Map downloaded (press START anytime)! North Service Elevator unlocked - head NORTH to ascend.");
            set_toast_ram("NORTH LIFT UNLOCKED!", 160);
            break;
        }

        case 6: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            g_state.bulkhead_opened = 1;
            g_state.bulkhead_leaking = 1;
            if (ch == 1) {
                sfx_play(SFX_HURT);
                show_dialog_box("ICY JET",
                    "Freezing water sprays from the cracked seal! You lunge through the open doorway into the Elevator Shaft!");
            }
            g_state.scene = 6;
            g_state.pending_room = ROOM_ELEVATOR_SHAFT;
            g_state.pending_spawn_tx = 7;
            g_state.pending_spawn_ty = 8;
            g_state.pending_spawn_dir = DIR_UP;
            break;
        }

        case 7: {
            g_state.scene = 7;
            show_dialog_box("ELEVATOR SHAFT",
                "Climb UP the ladder, step onto the right ledge to flip the Hatch Power Breaker, then ascend through the top hatch!");
            set_toast_ram("FLIP LEDGE BREAKER", 160);
            break;
        }

        case 8: {
            g_state.scene = 8;
            show_dialog_box("MAINTENANCE BAY",
                "Leader lockers line the north wall. Push the amber Cargo Crate onto the glowing floor pad to unlock the Contraband Locker!");
            set_toast_ram("CHECK LOCKERS/CRATE", 160);
            break;
        }

        case 9: {
            g_state.has_uniform = 1;
            g_state.has_multitool = 1;
            g_state.hearts = g_state.max_hearts;
            if (g_state.scene < 9) g_state.scene = 9;
            sfx_play(SFX_ITEM);
            show_dialog_box("GEAR EQUIPPED",
                "Equipped grey Leader Jumpsuit (faster), healed full vitality, and got Multi-Tool! Push crate onto pad for Coffee or go EAST.");
            set_toast_ram("SUIT AND MULTI-TOOL", 160);
            break;
        }

        case 10: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 0) {
                g_state.elara_bond++;
            } else {
                g_state.elara_suspicious = 1;
            }
            g_state.scene = 11;
            g_state.pending_script = 11;
            break;
        }

        case 11: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 0) g_state.elara_bond++;
            g_state.scene = 12;
            show_dialog_box("ELARA",
                "Follow me NORTH to the Observation Deck. You need to see what is outside.");
            set_toast_ram("OBS DECK OPEN NORTH!", 160);
            break;
        }

        case 12: {
            g_state.shutters_open = 1;
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            g_state.scene = 13;
            g_state.pending_script = 13;
            break;
        }

        case 13: {
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            g_state.scene = 14;
            g_state.pending_script = 14;
            break;
        }

        case 14: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 1) g_state.elara_bond++;
            g_state.scene = 15;
            show_dialog_box("ELARA",
                "Check the brass plaque here on the north wall if your memory is hazy, then meet me SOUTH at the EAST AI Core keypad.");
            set_toast_ram("UNLOCK AI KEYPAD", 160);
            break;
        }

        case 15: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 2) {
                /* Code: 2028! */
                g_state.ai_core_unlocked = 1;
                g_state.scene = 16;
                sfx_play(SFX_CONFIRM);
                show_dialog_box("BULKHEAD UNLOCKED",
                    "CODE 2028 VERIFIED! Step EAST into the AI Core Vault.");
                set_toast_ram("ENTER AI CORE EAST!", 160);
            } else {
                g_state.wrong_answers++;
                g_state.elara_suspicious = 1;
                sfx_play(SFX_ALARM);
                show_dialog_box("ACCESS DENIED",
                    "WRONG CODE! Elara eyes you suspiciously. Hint: Read the brass plaque on the Observation Deck wall!");
            }
            break;
        }

        case 16: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 0) {
                /* Launch interactive 3x3 Circuit Relay Bypass Puzzle! */
                g_state.pending_circuit = 1;
            } else {
                g_state.scene = 18;
                g_state.pending_script = 18;
            }
            break;
        }

        case 17: {
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            g_state.ai_core_fixed = 1;
            g_state.elara_bond += 2;
            g_state.scene = 19;
            g_state.pending_script = 19;
            break;
        }

        case 18: {
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            g_state.ai_core_fixed = 1;
            g_state.scene = 19;
            g_state.pending_script = 19;
            break;
        }

        case 19: {
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            g_state.scene = 20;
            sfx_play(SFX_CONFIRM);
            show_dialog_box("SECTOR 7 UNLOCKED",
                "Remember your rotation: 1 Year Awake / 5 Years Asleep. Head SOUTH from Sector 4 Hub to the Fusion Core!");
            set_toast_ram("SECTOR 7 OPEN SOUTH!", 160);
            break;
        }

        case 20: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 0) g_state.elara_bond++;
            g_state.scene = 21;
            show_dialog_box("ELARA",
                "Off shift in ten. Meet me up on the Observation Deck NORTH! Tip: Press START, STATION MAP to fast-travel.");
            set_toast_ram("MEET ELARA OBS DECK", 160);
            break;
        }

        case 21: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 0) {
                if (g_state.has_coffee) {
                    g_state.scene = 22;
                    g_state.pending_script = 22;
                } else {
                    show_dialog_box("EMPTY POCKETS",
                        "You never unlocked the Contraband Coffee Locker back in the Maintenance Bay...");
                    g_state.scene = 23;
                    g_state.pending_script = 23;
                }
            } else {
                g_state.scene = 23;
                g_state.pending_script = 23;
            }
            break;
        }

        case 22: {
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            g_state.shared_coffee = 1;
            g_state.elara_bond += 2;
            g_state.scene = 24;
            g_state.pending_script = 24;
            break;
        }

        case 23: {
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            if (g_state.has_coffee) {
                g_state.shared_coffee = 1;
                g_state.elara_bond += 1;
            }
            g_state.scene = 24;
            g_state.pending_script = 24;
            break;
        }

        case 24: {
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            g_state.elara_bond += 2;
            g_state.scene = 25;
            sfx_play(SFX_CONFIRM);
            show_dialog_box("CONDUIT UNLOCKED",
                "Hidden maintenance tunnel opened EAST of Sector 7! Meet Elara there (or use START, MAP to reach Sector 7).");
            set_toast_ram("CONDUIT EAST SEC-7!", 160);
            break;
        }

        case 25: {
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            g_state.scene = 26;
            sfx_play(SFX_CONFIRM);
            show_dialog_box("MONTH 11",
                "Step back into Sector 7, charge all 3 Fusion Stabilizer Pylons around the core, then calibrate the Fusion Terminal!");
            set_toast_ram("CHARGE 3 PYLONS S7!", 160);
            break;
        }

        case 26: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 1) {
                /* 1 Year Awake / 5 Years Asleep! */
                g_state.reactor_stabilized = 1;
                g_state.scene = 27;
                sfx_play(SFX_ITEM);
                g_state.pending_script = 27;
            } else {
                g_state.wrong_answers++;
                sfx_play(SFX_ALARM);
                show_dialog_box("CRITICAL SURGE",
                    "WRONG ROTATION PATTERN! Check Log 05 or Scene 19 (1 Year Awake / 5 Years Asleep) and retry at the terminal.");
            }
            break;
        }

        case 27: {
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            g_state.scene = 28;
            show_dialog_box("ONE MONTH LEFT",
                "Seek out Elara immediately in the Hidden Conduit (EAST of Sector 7)!");
            set_toast_ram("FIND ELARA CONDUIT!", 160);
            break;
        }

        case 28: {
            uint8_t ch = prompt_scene_options(sc);
            (void)ch;
            g_state.choices_made++;
            g_state.scene = 29;
            g_state.pending_script = 29;
            break;
        }

        case 29: {
            uint8_t ch = prompt_scene_options(sc);
            g_state.choices_made++;
            if (ch == 0) {
                /* Attempt to hide / sabotage -> AI Lockdown Game Over! */
                g_state.wrong_answers++;
                sfx_play(SFX_ALARM);
                g_state.pending_gameover = 1;
            } else {
                /* Acceptance -> Final Hour in Stasis Bay! */
                g_state.scene = 30;
                g_state.elevator_unlocked = 1;
                sfx_play(SFX_CONFIRM);
                show_dialog_box("THE FINAL DAYS",
                    "You choose to keep her alive. Thirty precious days pass like meltwater... until the final hour arrives back in the Stasis Bay.");
                g_state.pending_room = ROOM_STASIS_BAY;
                g_state.pending_spawn_tx = 4;
                g_state.pending_spawn_ty = 6;
                g_state.pending_spawn_dir = DIR_UP;
            }
            break;
        }

        case 30: {
            g_state.completed = 1;
            g_state.inside_pod = 1;
            g_state.pending_ending = 1;
            break;
        }
    }
}
