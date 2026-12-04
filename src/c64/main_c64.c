/* ==========================================================================
 * DarkCurlyNights64 — Commodore 64 Entry Point, Video Modes & Input Driver
 * src/c64/main_c64.c
 *
 * FOR JUNIOR DEVELOPERS — HOW THE C64 PORT SWITCHES BETWEEN TWO VIDEO MODES:
 * --------------------------------------------------------------------------
 * This file is the coordinator for the entire Commodore 64 game. It runs a
 * flat top-level loop that alternates between two VIC-II graphics modes,
 * both sharing VIC Bank 3 ($C000-$FFFF):
 *
 *   1. STORY MODE (`c64_enter_story_video_mode`, `c64_run_story_scene`):
 *      - VIC-II Standard Hires Bitmap Mode (320x200 monochrome art at $E000).
 *      - Top 100 pixels (12.5 rows) are streamed directly off the 1541 floppy
 *        disk (files "01".."30") into $E000 via KERNAL `cbm_k_load()`.
 *      - Bottom rows draw paginated narrative text & 1-3 choices directly
 *        into the bitmap using the C64 ROM font copied to $C800.
 *
 *   2. ACTION MODE (`c64_enter_action_video_mode`, `action_run_loop`):
 *      - VIC-II Standard 40x25 Character Mode using Screen RAM ($C000),
 *        Color RAM ($D800), ROM Font ($C800, codes 0..127), and our 59 custom
 *        1bpp action/circuit tiles ($CC00, codes 128..186), plus 8 layered
 *        24x21 hardware sprites ($C400-$C7FF).
 *
 * All 30 story texts live in `src/common/generated_story.h` (shared with GB).
 * ========================================================================== */
#include <cbm.h>
#include <c64.h>
#include <stdint.h>
#include <string.h>

#include "generated_story.h"
#include "c64_intro_rle.h"
#include "c64_state.h"

/* Memory addresses in VIC Bank 3 ($C000-$FFFF) */
#define BITMAP_RAM        ((uint8_t*)0xE000)
#define BITMAP_SCREEN_RAM ((uint8_t*)0xC000)
#define BITMAP_COLOR_RAM  ((uint8_t*)0xD800)
#define FONT_RAM          ((uint8_t*)0xC800)

/* VIC-II, CIA1, and system registers */
#define BORDER_COLOR       (*(volatile uint8_t*)0xD020)
#define BG_COLOR           (*(volatile uint8_t*)0xD021)
#define VIC_CTRL1          (*(volatile uint8_t*)0xD011)
#define VIC_RASTER         (*(volatile uint8_t*)0xD012)
#define VIC_SPR_ENABLE     (*(volatile uint8_t*)0xD015)
#define VIC_CTRL2          (*(volatile uint8_t*)0xD016)
#define VIC_MEMORY_CONTROL (*(volatile uint8_t*)0xD018)
#define VIC_BANK_SELECT    (*(volatile uint8_t*)0xDD00)
#define CIA1_PRA           (*(volatile uint8_t*)0xDC00)
#define CIA1_PRB           (*(volatile uint8_t*)0xDC01)
#define CIA1_DDRA          (*(volatile uint8_t*)0xDC02)
#define CIA1_DDRB          (*(volatile uint8_t*)0xDC03)
#define CPU_PORT           (*(volatile uint8_t*)0x0001)
#define KERNAL_LAST_DEVICE (*(volatile uint8_t*)0x00BA)

#define SCREEN_W 40
#define SCREEN_H 25
#define DESC_ROW_START 14
#define DESC_ROWS 7
#define OPTION_ROW_START 21
#define OPTION_ROWS 3
#define MAX_DESC_PAGES 8

#define BITMAP_CHAR_HEIGHT    8
#define BITMAP_ROW_STRIDE     320u
#define BITMAP_TOTAL_BYTES    8000u
#define BITMAP_TOP_HALF_BYTES 4000u
#define FONT_BYTES            1024u
#define BITMAP_LOAD_ADDR      ((void*)0xE000)

/* Shared Global Runtime State */
GameState g_state;
RoomState g_room;
char      g_toast[41];
uint8_t   g_toast_timer = 0;

static uint8_t loaded_bitmap_scene_id = 0xFFu;

/* --------------------------------------------------------------------------
 * Utilities & Shared Game State Lifecycle
 * -------------------------------------------------------------------------- */
uint8_t c64_count_bits8(uint8_t v) {
    uint8_t c = 0;
    while (v) { c += (v & 1u); v >>= 1; }
    return c;
}

void c64_set_toast(const char* text, uint8_t frames) {
    uint8_t i = 0;
    while (text[i] && i < 40u) {
        g_toast[i] = text[i];
        i++;
    }
    g_toast[i] = '\0';
    g_toast_timer = frames;
}

void c64_state_init_new_game(void) {
    memset(&g_state, 0, sizeof(g_state));
    g_state.scene = 1;
    g_state.room = ROOM_STASIS_BAY;
    g_state.player_tx = 4;
    g_state.player_ty = 6;
    g_state.player_dir = DIR_DOWN;
    g_state.inside_pod = 0;
    g_state.hp = 6;
    g_state.max_hp = 6;
    g_state.crate_tx = 8;
    g_state.crate_ty = 8;
    g_state.sound_enabled = 1;
    g_state.entered_rooms = 0x0001u;
    g_state.pending_room = 0xFFu;
    g_state.pending_script = 1;
}

void c64_state_retry_scene28(void) {
    g_state.scene = 28;
    g_state.room = ROOM_HIDDEN_TUNNEL;
    g_state.player_tx = 4;
    g_state.player_ty = 5;
    g_state.player_dir = DIR_RIGHT;
    g_state.hp = g_state.max_hp;
    g_state.pending_gameover = 0;
    g_state.pending_room = 0xFFu;
}

/* --------------------------------------------------------------------------
 * Hardware Timing & Direct CIA1 Keyboard + Joystick Port 2 Polling
 * -------------------------------------------------------------------------- */
/* Block until the VIC-II raster beam finishes drawing the active screen
 * (bit 7 of $D011 is the 9th bit of the raster line, which goes high at
 * raster line 256 in the lower border). Calling this once per frame locks
 * the action loop to a steady 50Hz (PAL) / 60Hz (NTSC) without flicker! */
void c64_wait_vblank(void) {
    while ((VIC_CTRL1 & 0x80u) == 0u) { }
    while ((VIC_CTRL1 & 0x80u) != 0u) { }
}

/* Read one row of the C64 8x8 keyboard matrix via CIA1 ($DC00 / $DC01).
 * The matrix is active-LOW: pulling one bit of PRA ($DC00) low grounds that
 * row, and any pressed key in that row pulls its PRB ($DC01) bit low.
 * Inverting with `~` gives us active-HIGH bits (1 = pressed). */
static uint8_t scan_key_col(uint8_t col_mask) {
    CIA1_PRA = (uint8_t)(~col_mask);
    return (uint8_t)(~CIA1_PRB);
}

/* Poll Joystick Port 2 AND the keyboard matrix simultaneously into one
 * unified `INP_*` bitmask so gameplay code doesn't care which device is used.
 * Interrupts (`sei`/`cli`) are briefly disabled during the scan so the
 * KERNAL's 60Hz keyboard IRQ doesn't overwrite CIA1_PRA mid-read. */
uint8_t c64_poll_input(void) {
    uint8_t mask = 0;
    __asm__("sei");

    /* 1. Joystick Port 2 (write $FF to PRA; switches pull bits 0..4 low cleanly!) */
    CIA1_PRA = 0xFFu;
    uint8_t joy2 = (uint8_t)(~CIA1_PRA);
    if (joy2 & 0x01u) mask |= INP_UP;
    if (joy2 & 0x02u) mask |= INP_DOWN;
    if (joy2 & 0x04u) mask |= INP_LEFT;
    if (joy2 & 0x08u) mask |= INP_RIGHT;
    if (joy2 & 0x10u) mask |= INP_ACT;

    /* 2. Direct CIA1 Keyboard Matrix Scan (WASD + Cursor Keys + SPACE + X/SHIFT + M/RET) */
    uint8_t c0 = scan_key_col(0x01u); /* bit1=RETURN, bit2=CRSR_RT, bit7=CRSR_DN */
    uint8_t c1 = scan_key_col(0x02u); /* bit1=W, bit2=A, bit5=S, bit7=LSHIFT */
    uint8_t c2 = scan_key_col(0x04u); /* bit2=D, bit7=X */
    uint8_t c4 = scan_key_col(0x10u); /* bit4=M */
    uint8_t c6 = scan_key_col(0x40u); /* bit4=RSHIFT */
    uint8_t c7 = scan_key_col(0x80u); /* bit4=SPACE, bit6=Q */

    uint8_t shifted = ((c1 & 0x80u) || (c6 & 0x10u)) ? 1u : 0u;

    if (c1 & 0x02u) mask |= INP_UP;    /* W */
    if (c1 & 0x20u) mask |= INP_DOWN;  /* S */
    if (c1 & 0x04u) mask |= INP_LEFT;  /* A */
    if (c2 & 0x04u) mask |= INP_RIGHT; /* D */

    /* C64 Cursor keys (Arrow keys in VICE!) */
    if (c0 & 0x80u) mask |= shifted ? INP_UP   : INP_DOWN;
    if (c0 & 0x04u) mask |= shifted ? INP_LEFT : INP_RIGHT;

    if (c7 & 0x10u) mask |= INP_ACT;   /* SPACE */
    if ((c2 & 0x80u) || ((c1 & 0x80u) && !(c0 & 0x84u))) mask |= INP_DASH; /* X or L-SHIFT */
    if ((c4 & 0x10u) || (c0 & 0x02u)) mask |= INP_MENU; /* M or RETURN */
    if (c7 & 0x40u) mask |= INP_QUIT;  /* Q */

    /* Restore CIA1 for KERNAL */
    CIA1_PRA = 0x7Fu;
    __asm__("cli");
    return mask;
}

void c64_wait_release(void) {
    while (c64_poll_input() != 0u) {
        c64_wait_vblank();
        sfx_tick();
    }
    /* Drain KERNAL key buffer so stale keys don't leak into story screens */
    while (cbm_k_getin() != 0u) { }
}

/* --------------------------------------------------------------------------
 * Character & Text-Mode (Action Mode) Helpers ($C000 Screen / $C800 Font)
 * -------------------------------------------------------------------------- */
static uint8_t ascii_to_screen(uint8_t c) {
    if (c >= 'a' && c <= 'z') c = (uint8_t)(c - ('a' - 'A'));
    if (c >= 64 && c <= 95)   return (uint8_t)(c - 64);
    if (c >= 32 && c <= 63)   return c;
    if (c >= 96 && c <= 127)  return (uint8_t)(c - 32);
    return 32;
}

void c64_draw_char_textmode(uint8_t col, uint8_t row, char ch, uint8_t color) {
    if (col >= SCREEN_W || row >= SCREEN_H) return;
    uint16_t off = (uint16_t)row * SCREEN_W + col;
    C64_SCREEN_RAM[off] = ascii_to_screen((uint8_t)ch);
    C64_COLOR_RAM[off]  = color;
}

void c64_draw_str_textmode(uint8_t col, uint8_t row, const char* s, uint8_t color) {
    while (*s && col < SCREEN_W) {
        c64_draw_char_textmode(col++, row, *s++, color);
    }
}

void c64_clear_textmode(uint8_t color) {
    for (uint16_t i = 0; i < 1000u; i++) {
        C64_SCREEN_RAM[i] = 32u;
        C64_COLOR_RAM[i]  = color;
    }
}

void c64_enter_action_video_mode(void) {
    VIC_SPR_ENABLE = 0x00u;
    memcpy(C64_TILES_RAM, C64_ACTION_CHARSET, (uint16_t)C64_ACTION_TILES_COUNT * 8u);
    VIC_BANK_SELECT    = (uint8_t)(VIC_BANK_SELECT & 0xFCu); /* VIC Bank 3: $C000-$FFFF */
    VIC_MEMORY_CONTROL = 0x02u; /* Screen = $C000, Charset = $C800 (ROM font + custom tiles!) */
    VIC_CTRL1          = 0x1Bu; /* Standard 40x25 Hires Character Mode */
    VIC_CTRL2          = 0x08u; /* 40 columns, hires */
    BORDER_COLOR       = COLOR_BLACK;
    BG_COLOR           = COLOR_BLACK;
}

/* Modal dialog box rendered cleanly in Action text mode */
void c64_show_dialog_box(const char* title, const char* body) {
    VIC_SPR_ENABLE = 0x00u;
    c64_enter_action_video_mode();
    /* Clear framed box rows 6..18 */
    for (uint8_t r = 6; r <= 18; r++) {
        for (uint8_t c = 2; c <= 37; c++) {
            char ch = ' ';
            uint8_t col = COLOR_WHITE;
            if (r == 6 || r == 18) { ch = '-'; col = COLOR_CYAN; }
            else if (c == 2 || c == 37) { ch = '|'; col = COLOR_CYAN; }
            c64_draw_char_textmode(c, r, ch, col);
        }
    }
    c64_draw_str_textmode(4, 8, title, COLOR_YELLOW);

    /* Word wrap body inside cols 4..35, rows 10..15 */
    uint8_t row = 10, col = 4;
    uint16_t idx = 0;
    while (body[idx] && row <= 15) {
        while (body[idx] == ' ') idx++;
        uint16_t ws = idx;
        uint8_t wl = 0;
        while (body[idx] && body[idx] != ' ') { idx++; wl++; }
        if (wl == 0) break;
        if (col > 4 && (uint8_t)(col + 1 + wl) > 36) {
            row++;
            col = 4;
            if (row > 15) break;
        }
        if (col > 4) col++;
        for (uint8_t i = 0; i < wl && col < 36; i++) {
            c64_draw_char_textmode(col++, row, body[ws + i], COLOR_WHITE);
        }
    }
    c64_draw_str_textmode(11, 17, "[SPACE / FIRE: OK]", COLOR_LIGHTGREEN);
    c64_wait_release();
    for (;;) {
        c64_wait_vblank();
        sfx_tick();
        if (c64_poll_input() & (INP_ACT | INP_DASH | INP_MENU)) {
            sfx_play(SFX_CURSOR);
            c64_wait_release();
            return;
        }
    }
}

/* --------------------------------------------------------------------------
 * Original C64 Hires Bitmap Story Mode Renderer ($E000 Bitmap / $C000 Colors)
 * -------------------------------------------------------------------------- */
static uint16_t bitmap_cell_offset(uint8_t row, uint8_t col) {
    return (uint16_t)row * BITMAP_ROW_STRIDE + (uint16_t)col * BITMAP_CHAR_HEIGHT;
}

/* Copy the C64's built-in 1 KB Character Generator ROM into RAM at $C800.
 * WHY? On the C64, the Character ROM at $D000 is normally hidden behind the
 * VIC-II/SID/CIA I/O registers! Clearing bit 2 (CHAREN) of the 6510 CPU I/O
 * port at $0001 temporarily exposes the Character ROM at $D000 so we can
 * copy its 128 glyphs into $C800 where VIC Bank 3 can read them directly.
 * Must be called with interrupts disabled (`sei`). */
static void copy_font_from_rom(void) {
    uint8_t saved = CPU_PORT;
    CPU_PORT = (uint8_t)(saved & 0xFBu);
    for (uint16_t i = 0; i < FONT_BYTES; ++i) {
        FONT_RAM[i] = ((uint8_t*)0xD000)[i];
    }
    CPU_PORT = saved;
}

static void clear_bitmap(void) {
    memset(BITMAP_RAM, 0x00, BITMAP_TOTAL_BYTES);
}

static void set_bitmap_cell_color(uint8_t row, uint8_t col, uint8_t fg_color, uint8_t bg_color) {
    uint16_t off = (uint16_t)row * SCREEN_W + col;
    BITMAP_SCREEN_RAM[off] = (uint8_t)((bg_color << 4) | (fg_color & 0x0Fu));
    BITMAP_COLOR_RAM[off]  = fg_color;
}

static void apply_monochrome_palette(void) {
    for (uint16_t i = 0; i < 1000u; ++i) {
        BITMAP_SCREEN_RAM[i] = 0x01u;
        BITMAP_COLOR_RAM[i]  = COLOR_WHITE;
    }
}

static void configure_bitmap_mode(void) {
    VIC_SPR_ENABLE     = 0x00u;
    VIC_BANK_SELECT    = (uint8_t)(VIC_BANK_SELECT & 0xFCu);
    VIC_MEMORY_CONTROL = 0x08u; /* Screen=$C000, Bitmap=$E000 */
    VIC_CTRL1          = (uint8_t)((VIC_CTRL1 & 0x80u) | 0x3Bu);
    VIC_CTRL2          = (uint8_t)((VIC_CTRL2 & 0xE0u) | 0x08u);
}

void c64_enter_story_video_mode(void) {
    configure_bitmap_mode();
    apply_monochrome_palette();
    loaded_bitmap_scene_id = 0xFFu;
}

static void clear_bitmap_cell(uint8_t row, uint8_t col, uint8_t fg, uint8_t bg) {
    uint16_t off = bitmap_cell_offset(row, col);
    for (uint8_t r = 0; r < 8; ++r) BITMAP_RAM[off + r] = 0x00;
    set_bitmap_cell_color(row, col, fg, bg);
}

static void clear_line(uint8_t row, uint8_t color) {
    for (uint8_t c = 0; c < SCREEN_W; ++c) clear_bitmap_cell(row, c, color, COLOR_BLACK);
}

static void draw_screen_code(uint8_t row, uint8_t col, uint8_t code, uint8_t color) {
    const uint8_t* glyph = &FONT_RAM[(uint16_t)code * BITMAP_CHAR_HEIGHT];
    uint16_t off = bitmap_cell_offset(row, col);
    for (uint8_t r = 0; r < 8; ++r) BITMAP_RAM[off + r] = glyph[r];
    set_bitmap_cell_color(row, col, color, COLOR_BLACK);
}

static void write_text(uint8_t row, uint8_t col, const char* text, uint8_t color) {
    while (*text && col < SCREEN_W) {
        draw_screen_code(row, col++, ascii_to_screen((uint8_t)*text++), color);
    }
}

static void write_text_centered(uint8_t row, const char* text, uint8_t color) {
    uint8_t len = (uint8_t)strlen(text);
    uint8_t col = (len < SCREEN_W) ? (uint8_t)((SCREEN_W - len) / 2u) : 0u;
    write_text(row, col, text, color);
}

static uint16_t render_description_page_rows(const char* text, uint16_t start, uint8_t draw,
                                             uint8_t row_start, uint8_t row_count, uint8_t show_more) {
    uint8_t row = row_start, col = 0, has_more = 0;
    uint16_t idx = start;
    uint8_t limit = (uint8_t)(row_start + row_count);

    while (text[idx] == ' ') ++idx;
    while (text[idx] != '\0' && row < limit) {
        uint16_t ws = idx;
        uint8_t wl = 0;
        while (text[idx] != '\0' && text[idx] != ' ') { ++idx; ++wl; }
        if (wl == 0) break;
        if (wl > SCREEN_W) wl = SCREEN_W;
        if (col != 0 && (uint8_t)(col + 1u + wl) > SCREEN_W) {
            ++row; col = 0; idx = ws; continue;
        }
        if (row >= limit) { has_more = 1; idx = ws; break; }
        if (col != 0) {
            if (draw) draw_screen_code(row, col, 32u, COLOR_WHITE);
            ++col;
        }
        for (uint8_t i = 0; i < wl && col < SCREEN_W; ++i) {
            if (draw) draw_screen_code(row, col, ascii_to_screen((uint8_t)text[ws + i]), COLOR_WHITE);
            ++col;
        }
        while (text[idx] == ' ') ++idx;
    }
    while (text[idx] == ' ') ++idx;
    if (has_more && draw && show_more && row_count > 0u) {
        write_text((uint8_t)(limit - 1u), 35, "(...)", COLOR_CYAN);
    }
    return idx;
}

static uint8_t compute_description_pages(const char* text, uint16_t* pages) {
    uint8_t count = 1;
    pages[0] = 0;
    while (count < MAX_DESC_PAGES) {
        uint16_t next = render_description_page_rows(text, pages[count - 1], 0, DESC_ROW_START, DESC_ROWS, 1);
        if (text[next] == '\0' || next == pages[count - 1]) break;
        pages[count++] = next;
    }
    return count;
}

static uint8_t load_scene_file_for_device(uint8_t scene_id, uint8_t device) {
    char filename[3] = { '0', '1', '\0' };
    if (scene_id == 0u || scene_id > 30u) return 0;
    filename[0] = (char)('0' + (scene_id / 10u));
    filename[1] = (char)('0' + (scene_id % 10u));

    cbm_k_setlfs(2, device, 0);
    cbm_k_setnam(filename);
    cbm_k_load(0, BITMAP_LOAD_ADDR);
    uint8_t st = cbm_k_readst();
    cbm_k_clall();
    if ((st & 0x3Fu) != 0) return 0;

    configure_bitmap_mode();
    memset(&BITMAP_RAM[BITMAP_TOP_HALF_BYTES], 0x00, BITMAP_TOP_HALF_BYTES);
    return 1;
}

static uint8_t load_bitmap_from_disk(uint8_t scene_id) {
    uint8_t cands[4], n = 0;
    uint8_t last = KERNAL_LAST_DEVICE;
    if (last >= 8u && last <= 11u) cands[n++] = last;
    for (uint8_t d = 8u; d <= 11u; d++) {
        if (d != last && n < 4) cands[n++] = d;
    }
    for (uint8_t i = 0; i < n; i++) {
        if (load_scene_file_for_device(scene_id, cands[i])) return 1;
    }
    return 0;
}

static uint8_t find_scene_index(uint8_t scene_id) {
    for (uint8_t i = 0; i < STORY_SCENE_COUNT; ++i) {
        if (STORY_SCENES[i].id == scene_id) return i;
    }
    return 0;
}

static uint8_t resolve_target(const StoryOption* opt) {
    if (opt->condition == STORY_COND_HAS_MULTITOOL && !g_state.has_multitool && opt->alt_target_scene != 255) {
        return opt->alt_target_scene;
    }
    if (opt->condition == STORY_COND_HAS_COFFEE && !g_state.has_coffee && opt->alt_target_scene != 255) {
        return opt->alt_target_scene;
    }
    return opt->target_scene;
}

/* Decompress the RLE-encoded intro bitmap (`src/c64/assets/c64_intro_rle.h`)
 * directly into Story Bitmap RAM at $E000.
 * Stream format:
 *   - header == 0x00        : End of stream
 *   - header & 0x80 != 0    : Repeat next byte (header & 0x7F) times
 *   - header & 0x80 == 0    : Copy next `header` literal bytes verbatim
 * Compressing the intro art saves ~4 KB of RAM & 16 blocks on the 1541 D64! */
static void unpack_intro_bitmap(void) {
    const uint8_t* s = INTRO_BITMAP_RLE;
    uint8_t* d = BITMAP_RAM;
    for (;;) {
        uint8_t hdr = *s++;
        if (hdr == 0u) break;
        if (hdr & 0x80u) {
            uint8_t n = (uint8_t)(hdr & 0x7Fu);
            uint8_t v = *s++;
            while (n--) *d++ = v;
        } else {
            while (hdr--) *d++ = *s++;
        }
    }
}

static void show_intro_screen(uint8_t* out_chapter_jump) {
    *out_chapter_jump = 0;
    c64_enter_story_video_mode();
    clear_bitmap();
    unpack_intro_bitmap();
    apply_monochrome_palette();
    for (uint8_t r = 16; r < 25; r++) clear_line(r, COLOR_WHITE);

    write_text_centered(18, "DARK CURLY NIGHTS PART 1", COLOR_YELLOW);
    write_text_centered(20, "C64 ACTION + STORY EDITION", COLOR_LIGHTGREEN);
    write_text_centered(22, "SPACE: START   C: CHAPTER JUMP", COLOR_CYAN);
    write_text_centered(24, "BY KJARTAN MICHALSEN", COLOR_GRAY3);

    for (;;) {
        c64_wait_vblank();
        uint8_t key = cbm_k_getin();
        if (key == ' ') return;
        if (key == 'c' || key == 'C') { *out_chapter_jump = 1; return; }
        if (c64_poll_input() & INP_ACT) { c64_wait_release(); return; }
    }
}

/* Decide whether a story scene should hand control back to real-time Action Mode! */
static uint8_t is_action_handoff_scene(uint8_t cur_sc, uint8_t next_sc) {
    /* Natural break points matching the Web & Game Boy editions */
    if (cur_sc == 2)  return 1; /* Emerged from pod -> Stasis Bay */
    if (cur_sc == 3)  return 1; /* Booted Stasis CRT -> Stasis Bay / Sub Corridor */
    if (cur_sc == 4 || cur_sc == 5) return 1; /* Submerged Corridor valves */
    if (cur_sc == 6)  return 1; /* Bypass wheel unlocked -> Elevator Shaft */
    if (cur_sc == 7)  return 1; /* Elevator Shaft climb & breaker */
    if (cur_sc == 8 || cur_sc == 9) return 1; /* Maintenance Bay lockers & crate */
    if (cur_sc == 11) return 1; /* Met Elara -> Observation Deck */
    if (cur_sc == 13) return 1; /* Shutters & History -> Talk Elara on Obs Deck */
    if (cur_sc == 15) return 1; /* Memory Check I -> AI Core Keypad / AI Core */
    if (cur_sc == 16 || cur_sc == 17 || cur_sc == 18) return 1; /* AI Core relay bypass */
    if (cur_sc == 19) return 1; /* AI Core fixed -> Sector 7 */
    if (cur_sc == 20) return 1; /* Sector 7 intro -> Obs Deck coffee / Pylons */
    if (cur_sc == 24) return 1; /* Obs Deck Romance -> Conduit / Sector 7 Pylons */
    if (cur_sc == 25) return 1; /* Conduit -> Sector 7 Pylons */
    if (cur_sc == 27) return 1; /* Core stabilized -> Conduit climax */
    if (cur_sc == 29 && next_sc == 30) return 1; /* Final scene -> Stasis Bay / Ending */
    return 0;
}

/* Interactive Story Scene Runner (uses original 30 C64 disk bitmaps!) */
void c64_run_story_scene(uint8_t start_scene_id) {
    uint8_t cur_id = start_scene_id;
    c64_enter_story_video_mode();
    while (cbm_k_getin() != 0u) { }

    for (;;) {
        uint8_t sidx = find_scene_index(cur_id);
        const StoryScene* scene = &STORY_SCENES[sidx];
        uint16_t pages[MAX_DESC_PAGES];
        uint8_t page_count = compute_description_pages(scene->description, pages);
        uint8_t page = 0;
        uint8_t loaded = 0;

        if (cur_id > g_state.scene) g_state.scene = cur_id;

        /* Grant story-driven flags cleanly */
        if (cur_id == 6)  g_state.elevator_unlocked = 1;
        if (cur_id == 9)  { g_state.has_uniform = 1; g_state.has_multitool = 1; }
        if (cur_id == 13) g_state.shutters_open = 1;
        if (cur_id == 16) g_state.ai_core_unlocked = 1;
        if (cur_id == 19) g_state.ai_core_fixed = 1;
        if (cur_id == 27) g_state.reactor_stabilized = 1;

        for (;;) {
            if (!loaded) {
                for (uint8_t r = 13; r < SCREEN_H; r++) clear_line(r, COLOR_WHITE);
                write_text(13, 0, "SCENE:", COLOR_YELLOW);
                write_text(13, 7, scene->title, COLOR_YELLOW);
                render_description_page_rows(scene->description, 0, 1, DESC_ROW_START, 10, 0);

                if (loaded_bitmap_scene_id != scene->id) {
                    if (load_bitmap_from_disk(scene->id)) {
                        loaded_bitmap_scene_id = scene->id;
                    }
                }
                loaded = 1;
            }

            /* Draw bounded description + pagination */
            for (uint8_t r = DESC_ROW_START; r < (uint8_t)(DESC_ROW_START + DESC_ROWS); r++) {
                clear_line(r, COLOR_WHITE);
            }
            write_text(13, 0, "SCENE:", COLOR_YELLOW);
            write_text(13, 7, scene->title, COLOR_YELLOW);
            if (page_count > 1) {
                char pb[7] = "PG 1/1";
                pb[3] = (char)('1' + page);
                pb[5] = (char)('0' + page_count);
                write_text(13, 33, pb, COLOR_CYAN);
            }
            render_description_page_rows(scene->description, pages[page], 1, DESC_ROW_START, DESC_ROWS, 1);

            /* Draw choices */
            for (uint8_t r = OPTION_ROW_START; r < SCREEN_H; r++) clear_line(r, COLOR_WHITE);
            if (scene->option_count == 0) {
                write_text(22, 0, "SPACE: CONTINUE TO EPILOGUE", COLOR_YELLOW);
            } else {
                for (uint8_t i = 0; i < scene->option_count && i < OPTION_ROWS; i++) {
                    const StoryOption* opt = &STORY_OPTIONS[scene->first_option + i];
                    char num[4] = { (char)('1' + i), ')', ' ', '\0' };
                    write_text((uint8_t)(OPTION_ROW_START + i), 0, num, COLOR_LIGHTGREEN);
                    write_text((uint8_t)(OPTION_ROW_START + i), 3, opt->text, COLOR_WHITE);
                }
                if (page_count > 1) {
                    write_text(24, 0, "SPACE:NEXT PAGE  1-3:CHOOSE", COLOR_CYAN);
                }
            }

            /* Wait for choice or page turn */
            uint8_t key = 0;
            do {
                key = cbm_k_getin();
                sfx_tick();
            } while (key == 0);

            if (key == ' ') {
                if (page_count > 1) {
                    page = (uint8_t)((page + 1) % page_count);
                    sfx_play(SFX_CURSOR);
                    continue;
                }
                if (scene->option_count == 0) {
                    g_state.pending_ending = 1;
                    return;
                }
            }

            if (scene->option_count == 0 && (key == 'r' || key == 'R')) {
                g_state.pending_restart = 1;
                return;
            }

            if (key >= '1' && key <= '3') {
                uint8_t ch = (uint8_t)(key - '1');
                if (ch < scene->option_count && ch < OPTION_ROWS) {
                    sfx_play(SFX_CONFIRM);
                    const StoryOption* opt = &STORY_OPTIONS[scene->first_option + ch];
                    uint8_t next_id = resolve_target(opt);

                    /* Track Elara bond on warm story choices */
                    if ((cur_id == 11 && ch == 1) || (cur_id == 14 && ch == 0) ||
                        (cur_id == 16 && ch == 0) || (cur_id == 23)) {
                        g_state.elara_bond++;
                    }
                    if (cur_id == 15 && ch == 2) {
                        g_state.ai_core_unlocked = 1;
                    }
                    /* Keep scene at 2 when exiting pod to check Stasis CRT so BOOT CRT triggers Scene 3! */
                    if (!(cur_id == 2 && next_id == 3) && next_id > g_state.scene) {
                        g_state.scene = next_id;
                    }

                    /* Return to real-time Action Exploration at story handoff points! */
                    if (is_action_handoff_scene(cur_id, next_id)) {
                        return;
                    }
                    cur_id = next_id;
                    break;
                }
            }
        }
    }
}

/* --------------------------------------------------------------------------
 * Top-Level Program Entry Point
 * -------------------------------------------------------------------------- */
int main(void) {
    BORDER_COLOR = COLOR_BLACK;
    BG_COLOR     = COLOR_BLACK;
    cbm_k_clrch();

    __asm__("sei");
    copy_font_from_rom();
    __asm__("cli");

    sfx_init();

    for (;;) {
        uint8_t do_jump = 0;
        show_intro_screen(&do_jump);
        c64_state_init_new_game();

        if (do_jump) {
            action_open_chapter_jump();
        }

        /* Unified Story <-> Real-Time Action Loop (matches Game Boy & Web editions!) */
        for (;;) {
            if (g_state.pending_restart) {
                break;
            }
            if (g_state.pending_gameover) {
                interact_show_gameover();
                continue;
            }
            if (g_state.pending_ending) {
                interact_show_ending();
                continue;
            }
            if (g_state.pending_circuit) {
                g_state.pending_circuit = 0;
                c64_enter_action_video_mode();
                if (action_run_circuit_puzzle()) {
                    g_state.ai_core_fixed = 1;
                    g_state.pending_script = 19;
                }
                continue;
            }
            if (g_state.pending_script != 0) {
                uint8_t sc = g_state.pending_script;
                g_state.pending_script = 0;
                c64_run_story_scene(sc);
                continue;
            }

            /* Enter real-time 50/60fps Action Exploration! */
            action_run_loop();
        }
    }
    return 0;
}
