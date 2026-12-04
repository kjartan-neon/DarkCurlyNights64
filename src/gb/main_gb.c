/* ==========================================================================
 * DarkCurlyNights64 — Game Boy Entry Point & Bank 0 Coordinator
 * src/gb/main_gb.c
 *
 * FOR JUNIOR DEVELOPERS — WHY THIS FILE LIVES IN ROM BANK 0 (HOME):
 * -----------------------------------------------------------------
 * On Game Boy, code in one switchable ROM bank cannot directly read data from
 * another switchable ROM bank without switching banks via MBC5. Because
 * `main_gb.c` has NO `#pragma bank 255`, it stays permanently resident in
 * Bank 0 so it can safely:
 *   1. Switch banks to copy any of the 30 scene bitmaps (`src/gb/assets/`)
 *      into VRAM (`draw_scene_bitmap()`).
 *   2. Provide shared text, font, dialog box, and VBlank helpers callable
 *      from every banked module (`story_gb.c`, `action_gb.c`, `rooms_gb.c`).
 *   3. Run the flat top-level loop alternating between Story Mode, Action
 *      Mode, the 3x3 Circuit Bypass puzzle, Game Over, and Ending screens.
 * ========================================================================== */

#include <gb/gb.h>
#include <gb/cgb.h>
#include <stdint.h>
#include <string.h>

#include "game_state_gb.h"

/* Per-scene 2bpp bitmap headers (auto-banked in ROM banks 1..16) */
#include "intro_bitmap_gb.h"
#include "scene01_bitmap_gb.h"
#include "scene02_bitmap_gb.h"
#include "scene03_bitmap_gb.h"
#include "scene04_bitmap_gb.h"
#include "scene05_bitmap_gb.h"
#include "scene06_bitmap_gb.h"
#include "scene07_bitmap_gb.h"
#include "scene08_bitmap_gb.h"
#include "scene09_bitmap_gb.h"
#include "scene10_bitmap_gb.h"
#include "scene11_bitmap_gb.h"
#include "scene12_bitmap_gb.h"
#include "scene13_bitmap_gb.h"
#include "scene14_bitmap_gb.h"
#include "scene15_bitmap_gb.h"
#include "scene16_bitmap_gb.h"
#include "scene17_bitmap_gb.h"
#include "scene18_bitmap_gb.h"
#include "scene19_bitmap_gb.h"
#include "scene20_bitmap_gb.h"
#include "scene21_bitmap_gb.h"
#include "scene22_bitmap_gb.h"
#include "scene23_bitmap_gb.h"
#include "scene24_bitmap_gb.h"
#include "scene25_bitmap_gb.h"
#include "scene26_bitmap_gb.h"
#include "scene27_bitmap_gb.h"
#include "scene28_bitmap_gb.h"
#include "scene29_bitmap_gb.h"
#include "scene30_bitmap_gb.h"

#define UI_FONT_CHARS " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz.,!?':;\"-()/*"
#define UI_FONT_TILE_COUNT ((uint8_t)(sizeof(UI_FONT_CHARS) - 1u))
#define PALETTE_NORMAL 0xE4u

extern const uint8_t font_ibm_fixed_tiles[];

/* Global WRAM game state shared across all banked modules */
GameState  g_state;
ActiveRoom g_room;
char       g_toast_buf[21];
uint8_t    g_toast_timer = 0;

/* --------------------------------------------------------------------------
 * Bit-count utility
 * -------------------------------------------------------------------------- */
uint8_t count_bits8(uint8_t v) {
    uint8_t c = 0;
    while (v) {
        c += (uint8_t)(v & 1u);
        v >>= 1;
    }
    return c;
}

/* --------------------------------------------------------------------------
 * State initialization & Scene 28 retry checkpoint
 * -------------------------------------------------------------------------- */
void state_init_new_game(void) {
    memset(&g_state, 0, sizeof(g_state));
    g_state.scene = 1;
    g_state.room = ROOM_STASIS_BAY;
    g_state.player_tx = 4;
    g_state.player_ty = 5;
    g_state.player_dir = DIR_DOWN;
    g_state.hearts = 6;
    g_state.max_hearts = 6;
    g_state.inside_pod = 1;
    g_state.maint_crate_tx = 7;
    g_state.maint_crate_ty = 4;
    g_state.entered_rooms = (uint16_t)(1u << ROOM_STASIS_BAY);
    g_state.pending_room = 0xFFu;
    g_state.pending_script = 1;
    g_toast_timer = 0;
    g_toast_buf[0] = '\0';
}

void state_retry_scene28(void) {
    g_state.scene = 28;
    g_state.room = ROOM_HIDDEN_TUNNEL;
    g_state.player_tx = 6;
    g_state.player_ty = 5;
    g_state.player_dir = DIR_RIGHT;
    g_state.inside_pod = 0;
    g_state.completed = 0;
    g_state.entered_rooms |= (uint16_t)(1u << ROOM_HIDDEN_TUNNEL);
    g_state.pending_room = 0xFFu;
    g_state.pending_script = 28;
    g_state.pending_gameover = 0;
    g_state.pending_ending = 0;
    g_state.pending_restart = 0;
}

void set_toast_ram(const char* text, uint8_t frames) {
    uint8_t i = 0;
    while (i < 20 && text[i] != '\0') {
        g_toast_buf[i] = text[i];
        i++;
    }
    g_toast_buf[i] = '\0';
    g_toast_timer = frames;
}

/* --------------------------------------------------------------------------
 * Font & Text Drawing (HOME segment — callable from any bank)
 * -------------------------------------------------------------------------- */
static void load_ui_font_tiles(void) {
    uint8_t tile_data[16];
    for (uint8_t idx = 0; idx < UI_FONT_TILE_COUNT; idx++) {
        uint8_t ascii = (uint8_t)UI_FONT_CHARS[idx];
        const uint8_t* source = font_ibm_fixed_tiles + ((uint16_t)ascii * 8u);
        for (uint8_t row = 0; row < 8u; row++) {
            uint8_t bits = source[row];
            tile_data[(uint8_t)(row * 2u)]      = bits;
            tile_data[(uint8_t)(row * 2u + 1u)] = bits;
        }
        set_bkg_data((uint8_t)(TILE_BASE_FONT + idx), 1, tile_data);
    }
}

uint8_t ui_tile_for_char(char ch) {
    for (uint8_t idx = 0; idx < UI_FONT_TILE_COUNT; idx++) {
        if (UI_FONT_CHARS[idx] == ch) {
            return (uint8_t)(TILE_BASE_FONT + idx);
        }
    }
    for (uint8_t idx = 0; idx < UI_FONT_TILE_COUNT; idx++) {
        if (UI_FONT_CHARS[idx] == '?') {
            return (uint8_t)(TILE_BASE_FONT + idx);
        }
    }
    return TILE_BLANK;
}

static char peek_display_char(const char* text, uint8_t* advance) {
    const unsigned char* p = (const unsigned char*)text;
    if (p[0] == 0) { *advance = 0; return '\0'; }
    if (p[0] < 0x80) { *advance = 1; return (char)p[0]; }
    if (p[0] == 0xE2 && p[1] == 0x80) {
        if (p[2] == 0x94) { *advance = 3; return '-'; }
        if (p[2] == 0x99) { *advance = 3; return '\''; }
    }
    *advance = 1;
    return '?';
}

static char next_display_char(const char** text) {
    uint8_t adv;
    char ch = peek_display_char(*text, &adv);
    *text += adv;
    return ch;
}

void draw_char_xy(uint8_t x, uint8_t y, char ch) {
    if (x < SCREEN_TILES_X && y < SCREEN_TILES_Y) {
        set_bkg_tile_xy(x, y, ui_tile_for_char(ch));
    }
}

void draw_text_line(uint8_t x, uint8_t y, const char* text) {
    while (*text != '\0' && x < SCREEN_TILES_X) {
        draw_char_xy(x, y, next_display_char(&text));
        x++;
    }
}

void clear_rows(uint8_t from_row, uint8_t to_row) {
    for (uint8_t y = from_row; y <= to_row; y++) {
        for (uint8_t x = 0; x < SCREEN_TILES_X; x++) {
            set_bkg_tile_xy(x, y, TILE_BLANK);
        }
    }
}

uint8_t draw_wrapped_lines(uint8_t x, uint8_t start_row, uint8_t end_row, uint8_t width, const char* text) {
    uint8_t row = start_row;
    uint8_t col = 0;
    uint8_t lines = 1;
    const char* p = text;

    while (*p && row <= end_row) {
        uint8_t advance;
        char ch = peek_display_char(p, &advance);

        if (ch == '\n') {
            p += advance;
            row++;
            lines++;
            col = 0;
            continue;
        }
        if (ch == ' ' && col == 0) {
            p += advance;
            continue;
        }

        const char* word_end = p;
        uint8_t word_len = 0;
        while (*word_end) {
            uint8_t wa;
            char wc = peek_display_char(word_end, &wa);
            if (wc == ' ' || wc == '\n' || wc == '\0') break;
            word_len++;
            word_end += wa;
        }

        if (col + word_len > width && col > 0) {
            row++;
            lines++;
            col = 0;
            if (row > end_row) break;
        }

        while (p < word_end && row <= end_row) {
            uint8_t wa;
            char wc = peek_display_char(p, &wa);
            draw_char_xy((uint8_t)(x + col), row, wc);
            col++;
            if (col >= width) {
                col = 0;
                row++;
                if (row <= end_row) lines++;
            }
            p += wa;
        }

        ch = peek_display_char(p, &advance);
        if (ch == ' ') {
            if (col > 0 && col < width - 1 && row <= end_row) {
                draw_char_xy((uint8_t)(x + col), row, ' ');
                col++;
            }
            p += advance;
        }
    }
    return lines;
}

void wait_for_release(uint8_t keys) {
    while (joypad() & keys) {
        wait_vbl_done();
    }
}

void wait_for_page_advance_arrow(void) {
    uint16_t frame_count = 0;
    uint8_t visible = 1;
    const uint8_t ax = SCREEN_TILES_X - 1;
    const uint8_t ay = ROW_BOTTOM_END;

    draw_char_xy(ax, ay, '*');
    wait_for_release(J_A | J_B | J_START);

    while (!(joypad() & (J_A | J_B | J_START))) {
        frame_count++;
        if ((frame_count % 28u) == 0u) {
            visible = !visible;
            draw_char_xy(ax, ay, visible ? '*' : ' ');
        }
        wait_vbl_done();
    }

    draw_char_xy(ax, ay, ' ');
    wait_for_release(J_A | J_B | J_START);
}

/* --------------------------------------------------------------------------
 * Video Mode Switching & Scene Bitmap Upload (HOME segment)
 * -------------------------------------------------------------------------- */
void enter_story_video_mode(void) {
    HIDE_SPRITES;
    HIDE_WIN;
    for (uint8_t i = 0; i < 40; i++) move_sprite(i, 0, 0);
    SCX_REG = 0;
    SCY_REG = 0;
    BGP_REG = PALETTE_NORMAL;

    if (_cpu == CGB_TYPE) {
        VBK_REG = 1;
        fill_bkg_rect(0, 0, 32, 32, 0);
        VBK_REG = 0;
        set_default_palette();
    }
    SHOW_BKG;
}

void show_dialog_box(const char* title, const char* body) {
    enter_story_video_mode();
    clear_rows(0, 17);
    draw_text_line(0, 1, "--------------------");
    draw_text_line(1, 2, title);
    draw_text_line(0, 3, "--------------------");
    draw_wrapped_lines(1, 5, 15, 18, body);
    draw_text_line(0, 16, "--------------------");
    wait_for_page_advance_arrow();
}

static void get_scene_bitmap(uint8_t scene_id, const uint8_t** data, uint8_t* bank) {
    switch (scene_id) {
        case  1: *data = SCENE01_BITMAP_GB_DATA; *bank = BANK(SCENE01_BITMAP_GB_DATA); return;
        case  2: *data = SCENE02_BITMAP_GB_DATA; *bank = BANK(SCENE02_BITMAP_GB_DATA); return;
        case  3: *data = SCENE03_BITMAP_GB_DATA; *bank = BANK(SCENE03_BITMAP_GB_DATA); return;
        case  4: *data = SCENE04_BITMAP_GB_DATA; *bank = BANK(SCENE04_BITMAP_GB_DATA); return;
        case  5: *data = SCENE05_BITMAP_GB_DATA; *bank = BANK(SCENE05_BITMAP_GB_DATA); return;
        case  6: *data = SCENE06_BITMAP_GB_DATA; *bank = BANK(SCENE06_BITMAP_GB_DATA); return;
        case  7: *data = SCENE07_BITMAP_GB_DATA; *bank = BANK(SCENE07_BITMAP_GB_DATA); return;
        case  8: *data = SCENE08_BITMAP_GB_DATA; *bank = BANK(SCENE08_BITMAP_GB_DATA); return;
        case  9: *data = SCENE09_BITMAP_GB_DATA; *bank = BANK(SCENE09_BITMAP_GB_DATA); return;
        case 10: *data = SCENE10_BITMAP_GB_DATA; *bank = BANK(SCENE10_BITMAP_GB_DATA); return;
        case 11: *data = SCENE11_BITMAP_GB_DATA; *bank = BANK(SCENE11_BITMAP_GB_DATA); return;
        case 12: *data = SCENE12_BITMAP_GB_DATA; *bank = BANK(SCENE12_BITMAP_GB_DATA); return;
        case 13: *data = SCENE13_BITMAP_GB_DATA; *bank = BANK(SCENE13_BITMAP_GB_DATA); return;
        case 14: *data = SCENE14_BITMAP_GB_DATA; *bank = BANK(SCENE14_BITMAP_GB_DATA); return;
        case 15: *data = SCENE15_BITMAP_GB_DATA; *bank = BANK(SCENE15_BITMAP_GB_DATA); return;
        case 16: *data = SCENE16_BITMAP_GB_DATA; *bank = BANK(SCENE16_BITMAP_GB_DATA); return;
        case 17: *data = SCENE17_BITMAP_GB_DATA; *bank = BANK(SCENE17_BITMAP_GB_DATA); return;
        case 18: *data = SCENE18_BITMAP_GB_DATA; *bank = BANK(SCENE18_BITMAP_GB_DATA); return;
        case 19: *data = SCENE19_BITMAP_GB_DATA; *bank = BANK(SCENE19_BITMAP_GB_DATA); return;
        case 20: *data = SCENE20_BITMAP_GB_DATA; *bank = BANK(SCENE20_BITMAP_GB_DATA); return;
        case 21: *data = SCENE21_BITMAP_GB_DATA; *bank = BANK(SCENE21_BITMAP_GB_DATA); return;
        case 22: *data = SCENE22_BITMAP_GB_DATA; *bank = BANK(SCENE22_BITMAP_GB_DATA); return;
        case 23: *data = SCENE23_BITMAP_GB_DATA; *bank = BANK(SCENE23_BITMAP_GB_DATA); return;
        case 24: *data = SCENE24_BITMAP_GB_DATA; *bank = BANK(SCENE24_BITMAP_GB_DATA); return;
        case 25: *data = SCENE25_BITMAP_GB_DATA; *bank = BANK(SCENE25_BITMAP_GB_DATA); return;
        case 26: *data = SCENE26_BITMAP_GB_DATA; *bank = BANK(SCENE26_BITMAP_GB_DATA); return;
        case 27: *data = SCENE27_BITMAP_GB_DATA; *bank = BANK(SCENE27_BITMAP_GB_DATA); return;
        case 28: *data = SCENE28_BITMAP_GB_DATA; *bank = BANK(SCENE28_BITMAP_GB_DATA); return;
        case 29: *data = SCENE29_BITMAP_GB_DATA; *bank = BANK(SCENE29_BITMAP_GB_DATA); return;
        case 30: *data = SCENE30_BITMAP_GB_DATA; *bank = BANK(SCENE30_BITMAP_GB_DATA); return;
        default: *data = SCENE01_BITMAP_GB_DATA; *bank = BANK(SCENE01_BITMAP_GB_DATA); return;
    }
}

void draw_scene_bitmap(uint8_t scene_id) {
    const uint8_t* data;
    uint8_t data_bank;
    uint8_t previous_bank = CURRENT_BANK;

    get_scene_bitmap(scene_id, &data, &data_bank);

    SWITCH_ROM(data_bank);
    set_bkg_data(TILE_BASE_SCENE, IMAGE_TILE_COUNT, data);
    SWITCH_ROM(previous_bank);

    uint8_t tile_idx = 0;
    for (uint8_t row = ROW_IMAGE_START; row <= ROW_IMAGE_END; row++) {
        for (uint8_t col = 0; col < SCREEN_TILES_X; col++) {
            set_bkg_tile_xy(col, row, (uint8_t)(TILE_BASE_SCENE + tile_idx++));
        }
    }
}

void draw_intro_bitmap(void) {
    uint8_t previous_bank = CURRENT_BANK;
    SWITCH_ROM(BANK(INTRO_BITMAP_GB_DATA));
    set_bkg_data(TILE_BASE_SCENE, IMAGE_TILE_COUNT, INTRO_BITMAP_GB_DATA);
    SWITCH_ROM(previous_bank);

    uint8_t tile_idx = 0;
    for (uint8_t row = 0; row <= ROW_IMAGE_END; row++) {
        for (uint8_t col = 0; col < SCREEN_TILES_X; col++) {
            set_bkg_tile_xy(col, row, (uint8_t)(TILE_BASE_SCENE + tile_idx++));
        }
    }
}

/* Returns 1 if SELECT was pressed (Chapter Jump), 0 for normal New Game */
static uint8_t show_intro_screen(void) {
    enter_story_video_mode();
    draw_intro_bitmap();
    clear_rows(ROW_TITLE, ROW_OPTIONS_END);

    draw_text_line(2, 9,  "DARK CURLY NIGHTS");
    draw_text_line(7, 10, "PART 1");
    draw_text_line(0, 11, "BY KJARTAN MICHALSEN");
    draw_text_line(2, 13, "PRESS A TO START");
    draw_text_line(2, 15, "SELECT: CHAPTERS");

    uint16_t frame_count = 0;
    uint8_t blink = 1;

    wait_for_release(J_A | J_START | J_SELECT | J_B);
    while (!(joypad() & (J_A | J_START | J_SELECT))) {
        frame_count++;
        if ((frame_count % 30u) == 0u) {
            blink = !blink;
            draw_text_line(2, 13, blink ? "PRESS A TO START" : "                ");
        }
        wait_vbl_done();
    }

    uint8_t is_select = (joypad() & J_SELECT) ? 1 : 0;
    sfx_play(SFX_CONFIRM);
    wait_for_release(J_A | J_START | J_SELECT | J_B);
    return is_select;
}

/* --------------------------------------------------------------------------
 * main() — Game Boy Entry Point
 * -------------------------------------------------------------------------- */
void main(void) {
    DISPLAY_OFF;
    load_ui_font_tiles();
    enter_story_video_mode();
    fill_bkg_rect(0, 0, 32, 32, TILE_BLANK);
    SHOW_BKG;
    DISPLAY_ON;

    sfx_init();

    while (1) {
        uint8_t open_chapters = show_intro_screen();
        state_init_new_game();

        if (open_chapters) {
            action_open_debug_menu();
        }

        while (!g_state.pending_restart) {
            if (g_state.pending_gameover) {
                g_state.pending_gameover = 0;
                story_show_gameover();
            } else if (g_state.pending_ending) {
                g_state.pending_ending = 0;
                story_show_ending();
            } else if (g_state.pending_circuit) {
                g_state.pending_circuit = 0;
                uint8_t solved = action_run_circuit_puzzle();
                if (solved) {
                    g_state.ai_core_fixed = 1;
                    g_state.scene = 17;
                    g_state.pending_script = 17;
                    set_toast_ram("RELAY STABILIZED!", 150);
                } else {
                    g_state.scene = 18;
                    g_state.pending_script = 18;
                }
            } else if (g_state.pending_script != 0) {
                uint8_t sc = g_state.pending_script;
                g_state.pending_script = 0;
                story_run_scene(sc);
            } else {
                action_run_loop();
            }
        }
    }
}
