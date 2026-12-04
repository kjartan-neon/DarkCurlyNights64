/* ==========================================================================
 * DarkCurlyNights64 — Commodore 64 Real-Time Action Engine
 * c64_action.c
 *
 * 50/60fps Link's Awakening-style exploration on Commodore 64:
 *   - Entire 15x12 room rendered live in Hires 40x25 char mode + Tactical Side HUD
 *   - 8 Layered VIC-II Hardware Sprites (24x21):
 *       0,1 : K-81 (Hires Ink/Eyes/Beard + Multicolor Skin/Cryo-or-Leader Suit)
 *       2,3,4 : Elara (Hires Ink/Eyes + MC Skin/Blue Suit + Hires Golden-Chestnut Curls!)
 *       5   : Pegasus Dash Cyan Afterimage Ghost
 *       6   : Bouncing Yellow Objective Beacon / Tool-Swing Action Spark
 *       7   : Elara's Crisp Red Mouth Dot (or Timed Steam/Arc Hazard in hazard rooms)
 *   - Smooth pixel movement + forgiving feet collision + Zelda corner-nudge
 *   - Pegasus Dash + Crate Pushing + Timed Hazards + 3x3 Circuit Relay Bypass
 *   - Pause / Fast-Travel Station Map / Datapads Menu + Chapter Jump
 * ========================================================================== */
#include <cbm.h>
#include <c64.h>
#include <stdint.h>
#include <string.h>
#include "c64_state.h"

/* VIC-II Hardware Sprite Registers */
#define VIC_SPR_X(n)   (*(volatile uint8_t*)(0xD000 + ((n) * 2)))
#define VIC_SPR_Y(n)   (*(volatile uint8_t*)(0xD001 + ((n) * 2)))
#define VIC_SPR_XMSB   (*(volatile uint8_t*)0xD010)
#define VIC_SPR_ENA    (*(volatile uint8_t*)0xD015)
#define VIC_SPR_YEXP   (*(volatile uint8_t*)0xD017)
#define VIC_SPR_PRI    (*(volatile uint8_t*)0xD01B)
#define VIC_SPR_MC     (*(volatile uint8_t*)0xD01C)
#define VIC_SPR_XEXP   (*(volatile uint8_t*)0xD01D)
#define VIC_SPR_MC0    (*(volatile uint8_t*)0xD025)
#define VIC_SPR_MC1    (*(volatile uint8_t*)0xD026)
#define VIC_SPR_COL(n) (*(volatile uint8_t*)(0xD027 + (n)))

/* Runtime action physics & animation state */
static int16_t  s_px, s_py;
static uint16_t s_tick;
static uint8_t  s_walk_timer;
static uint8_t  s_action_timer;
static uint8_t  s_dash_timer;
static uint8_t  s_dash_cd;
static int8_t   s_dash_dx, s_dash_dy;
static int16_t  s_ghost_x, s_ghost_y;
static uint8_t  s_ghost_timer;
static uint8_t  s_invuln_timer;
static int8_t   s_knock_vx, s_knock_vy;
static uint8_t  s_knock_timer;
static uint8_t  s_push_timer;
static uint8_t  s_push_dir;
static uint8_t  s_prev_keys;
static uint8_t  s_hud_dirty;
static uint8_t  s_last_target;

/* Elara gentle station pacing */
static int8_t   s_elara_ox;
static int8_t   s_elara_pdir;
static uint8_t  s_elara_pcd;

/* Dynamic sprite upload cache */
static uint8_t  s_k81_cache = 0xFFu;
static uint8_t  s_elara_cache = 0xFFu;
static uint8_t  s_mouth_cache = 0xFFu;

/* --------------------------------------------------------------------------
 * Runtime Sprite Flipping & Live Outfit Remapping
 *
 * The C64 VIC-II hardware has NO built-in horizontal sprite-flip bit (unlike
 * Game Boy OAM)! To avoid doubling RAM usage for left/right frames, we store
 * only right-facing (K-81) or left-facing (Elara) frames in `c64_gfx.c` and
 * bit-reverse the 3 bytes of each 24-pixel row when uploading to $C400:
 *   - `rev_bits_1bpp()`: reverses 8 individual pixels (used by Hires layers)
 *   - `rev_bits_2bpp()`: reverses 4 pixel-pairs (2 bits each, Multicolor!)
 *   - `remap_leader_mc()`: swaps Multicolor index 11 (Cryo White) to 10
 *     (Leader Grey) on rows >= 8 (below K-81's head) so his eyes stay pure
 *     white while his jumpsuit changes live when he puts on the Leader suit!
 * -------------------------------------------------------------------------- */
static uint8_t rev_bits_1bpp(uint8_t b) {
    b = (uint8_t)(((b & 0xF0u) >> 4) | ((b & 0x0Fu) << 4));
    b = (uint8_t)(((b & 0xCCu) >> 2) | ((b & 0x33u) << 2));
    b = (uint8_t)(((b & 0xAAu) >> 1) | ((b & 0x55u) << 1));
    return b;
}

static uint8_t rev_bits_2bpp(uint8_t b) {
    b = (uint8_t)(((b & 0xF0u) >> 4) | ((b & 0x0Fu) << 4));
    b = (uint8_t)(((b & 0xCCu) >> 2) | ((b & 0x33u) << 2));
    return b;
}

/* Remap 2bpp MC byte: turn 11 (Cryo White) -> 10 (Leader Grey) on torso rows */
static uint8_t remap_leader_mc(uint8_t b) {
    uint8_t out = 0;
    for (uint8_t i = 0; i < 4; i++) {
        uint8_t pair = (uint8_t)((b >> (i * 2)) & 3u);
        if (pair == 3u) pair = 2u;
        out |= (uint8_t)(pair << (i * 2));
    }
    return out;
}

static void copy_spr_1bpp(uint8_t slot_ptr, const uint8_t* src, uint8_t flip_x) {
    uint8_t* dst = C64_SPR_RAM + (uint16_t)(slot_ptr - SPR_PTR_BASE) * 64u;
    if (!flip_x) {
        memcpy(dst, src, 63u);
    } else {
        for (uint8_t r = 0; r < 21; r++) {
            uint8_t o = (uint8_t)(r * 3u);
            dst[o + 0] = rev_bits_1bpp(src[o + 2]);
            dst[o + 1] = rev_bits_1bpp(src[o + 1]);
            dst[o + 2] = rev_bits_1bpp(src[o + 0]);
        }
    }
    dst[63] = 0;
}

static void copy_spr_mc(uint8_t slot_ptr, const uint8_t* src, uint8_t flip_x, uint8_t leader_remap) {
    uint8_t* dst = C64_SPR_RAM + (uint16_t)(slot_ptr - SPR_PTR_BASE) * 64u;
    for (uint8_t r = 0; r < 21; r++) {
        uint8_t o = (uint8_t)(r * 3u);
        uint8_t b0 = flip_x ? rev_bits_2bpp(src[o + 2]) : src[o + 0];
        uint8_t b1 = flip_x ? rev_bits_2bpp(src[o + 1]) : src[o + 1];
        uint8_t b2 = flip_x ? rev_bits_2bpp(src[o + 0]) : src[o + 2];
        if (leader_remap && r >= 9u) {
            b0 = remap_leader_mc(b0);
            b1 = remap_leader_mc(b1);
            b2 = remap_leader_mc(b2);
        }
        dst[o + 0] = b0;
        dst[o + 1] = b1;
        dst[o + 2] = b2;
    }
    dst[63] = 0;
}

/* Position hardware sprite `idx` (0..7) at VIC-II screen coordinates (sx, sy).
 * Because a C64 screen is 320 pixels wide (> 255), X coordinates are 9-bit:
 * the low 8 bits go to `$D000 + idx*2` and bit 8 goes into bit `idx` of
 * `$D010` (`VIC_SPR_XMSB`). Screen origin (0,0) of the playable area starts
 * at hardware sprite position (24, 50); our 24x21 sprites are centered over
 * 16x16 metatiles using offsets `(20 + px, 45 + py)`. */
static void set_hw_sprite_pos(uint8_t idx, int16_t sx, int16_t sy) {
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;
    VIC_SPR_X(idx) = (uint8_t)(sx & 0xFF);
    VIC_SPR_Y(idx) = (uint8_t)(sy & 0xFF);
    if (sx > 255) {
        VIC_SPR_XMSB |= (uint8_t)(1u << idx);
    } else {
        VIC_SPR_XMSB &= (uint8_t)~(1u << idx);
    }
}

static void init_action_sprites_hw(void) {
    s_k81_cache = 0xFFu;
    s_elara_cache = 0xFFu;
    s_mouth_cache = 0xFFu;

    /* Copy static FX sprites into $C580..$C6BF */
    /* C64_FX_SPRITES layout: [0]=mouth_front, [1]=mouth_side, [2]=beacon, [3]=spark, [4]=steam0, [5]=steam1, [6]=arc */
    copy_spr_1bpp(SPR_PTR_BEACON, &C64_FX_SPRITES[2u * 63u], 0);
    copy_spr_1bpp(SPR_PTR_SPARK,  &C64_FX_SPRITES[3u * 63u], 0);
    copy_spr_1bpp(SPR_PTR_STEAM0, &C64_FX_SPRITES[4u * 63u], 0);
    copy_spr_1bpp(SPR_PTR_STEAM1, &C64_FX_SPRITES[5u * 63u], 0);
    copy_spr_1bpp(SPR_PTR_ARC,    &C64_FX_SPRITES[6u * 63u], 0);

    VIC_SPR_ENA  = 0x00u;
    VIC_SPR_XEXP = 0x00u;
    VIC_SPR_YEXP = 0x00u;
    VIC_SPR_PRI  = 0x00u; /* all sprites in front of BG */
    /* Sprites 1 (K-81 MC) and 3 (Elara MC) are Multicolor; all others Hires! */
    VIC_SPR_MC   = (uint8_t)((1u << 1) | (1u << 3));
    VIC_SPR_MC0  = COLOR_LIGHTRED; /* warm peach skin for both K-81 & Elara! */
    VIC_SPR_MC1  = COLOR_WHITE;    /* pure white anime eye sparkles + cryo suit! */

    /* Fixed sprite layer assignments */
    C64_SPR_PTRS[0] = SPR_PTR_K81_OUT;
    C64_SPR_PTRS[1] = SPR_PTR_K81_MC;
    C64_SPR_PTRS[2] = SPR_PTR_ELARA_OUT;
    C64_SPR_PTRS[3] = SPR_PTR_ELARA_MC;
    C64_SPR_PTRS[4] = SPR_PTR_ELARA_HAIR;
    C64_SPR_PTRS[5] = SPR_PTR_K81_OUT; /* Cyan Dash Ghost reuses K-81 silhouette! */
    C64_SPR_PTRS[6] = SPR_PTR_BEACON;
    C64_SPR_PTRS[7] = SPR_PTR_ELARA_MOUTH;

    VIC_SPR_COL(0) = COLOR_BLACK;
    VIC_SPR_COL(1) = COLOR_GRAY2; /* K-81 grey beard (always) + Leader Grey suit! */
    VIC_SPR_COL(2) = COLOR_BLACK;
    VIC_SPR_COL(3) = COLOR_LIGHTBLUE;
    VIC_SPR_COL(4) = COLOR_ORANGE; /* Golden-chestnut curly hair! */
    VIC_SPR_COL(5) = COLOR_CYAN;
    VIC_SPR_COL(6) = COLOR_YELLOW;
    VIC_SPR_COL(7) = COLOR_RED;    /* Elara crisp red mouth dot! */
}

/* --------------------------------------------------------------------------
 * Tactical Side HUD (cols 30..39, rows 0..23) + Bottom Prompt/Toast (row 24)
 * -------------------------------------------------------------------------- */
static void hud_clear_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h) {
    for (uint8_t r = y; r < (uint8_t)(y + h); r++) {
        for (uint8_t c = x; c < (uint8_t)(x + w); c++) {
            c64_draw_char_textmode(c, r, ' ', COLOR_WHITE);
        }
    }
}

static void hud_render(void) {
    s_hud_dirty = 0;
    hud_clear_rect(HUD_COL, 0, 10, 24);
    hud_clear_rect(0, 24, 40, 1);

    /* Room name + Scene */
    c64_draw_str_textmode(HUD_COL, 0, rooms_get_name(g_room.id), COLOR_YELLOW);
    char sc_buf[11] = "SCENE  00 ";
    sc_buf[7] = (char)('0' + (g_state.scene / 10u));
    sc_buf[8] = (char)('0' + (g_state.scene % 10u));
    c64_draw_str_textmode(HUD_COL, 2, sc_buf, COLOR_CYAN);

    /* Health Hearts (PETSCII heart = screen code 83) */
    c64_draw_str_textmode(HUD_COL, 4, "HP:", COLOR_WHITE);
    for (uint8_t i = 0; i < 3; i++) {
        uint8_t full = (g_state.hp >= (uint8_t)((i + 1u) * 2u)) ? 1u : 0u;
        uint8_t half = (!full && g_state.hp == (uint8_t)(i * 2u + 1u)) ? 1u : 0u;
        uint16_t off = 4u * 40u + (uint16_t)(HUD_COL + 4u + i * 2u);
        C64_SCREEN_RAM[off] = 83u; /* C64 heart glyph! */
        C64_COLOR_RAM[off]  = full ? COLOR_LIGHTRED : (half ? COLOR_ORANGE : COLOR_GRAY1);
    }

    /* Suit & Gear */
    c64_draw_str_textmode(HUD_COL, 6, g_state.has_uniform ? "SUIT:LDR" : "SUIT:CRYO", COLOR_GRAY3);
    char pad_buf[11] = "LOGS: 0/6";
    pad_buf[6] = (char)('0' + c64_count_bits8(g_state.datapads_mask));
    c64_draw_str_textmode(HUD_COL, 7, pad_buf, COLOR_LIGHTGREEN);

    /* Dash indicator */
    c64_draw_str_textmode(HUD_COL, 9, s_dash_cd == 0 ? "DASH:RDY" : "DASH:...",
                          s_dash_cd == 0 ? COLOR_CYAN : COLOR_GRAY1);

    /* Objective */
    c64_draw_str_textmode(HUD_COL, 11, "OBJECTIVE:", COLOR_YELLOW);
    c64_draw_str_textmode(HUD_COL, 12, rooms_get_objective(), COLOR_WHITE);

    /* Compact controls guide */
    c64_draw_str_textmode(HUD_COL, 15, "CONTROLS:", COLOR_CYAN);
    c64_draw_str_textmode(HUD_COL, 16, "WASD/JOY2", COLOR_GRAY3);
    c64_draw_str_textmode(HUD_COL, 17, "SPC: ACT", COLOR_GRAY3);
    c64_draw_str_textmode(HUD_COL, 18, "X:   DASH", COLOR_GRAY3);
    c64_draw_str_textmode(HUD_COL, 19, "M:   MAP", COLOR_GRAY3);
    c64_draw_str_textmode(HUD_COL, 21, "C64 ACTION", COLOR_ORANGE);
    c64_draw_str_textmode(HUD_COL, 22, "AETHELRED", COLOR_GRAY1);

    /* Bottom row 24: Toast OR Context Action Prompt */
    if (g_toast_timer > 0) {
        c64_draw_str_textmode(0, 24, g_toast, COLOR_YELLOW);
    } else if (s_last_target != TARGET_NONE) {
        c64_draw_str_textmode(0, 24, "SPACE/FIRE: ", COLOR_CYAN);
        c64_draw_str_textmode(12, 24, rooms_get_target_prompt(s_last_target), COLOR_WHITE);
    } else {
        c64_draw_str_textmode(0, 24, "EXPLORE AETHELRED  [M:MAP/GEAR]", COLOR_GRAY2);
    }
}

/* --------------------------------------------------------------------------
 * Facing Target & Collision Helpers
 * -------------------------------------------------------------------------- */
static uint8_t get_facing_target(uint8_t* out_door_idx) {
    int8_t ox = 0, oy = 0;
    if (g_state.player_dir == DIR_UP)         oy = -1;
    else if (g_state.player_dir == DIR_DOWN)  oy =  1;
    else if (g_state.player_dir == DIR_LEFT)  ox = -1;
    else                                      ox =  1;

    uint8_t fx = (uint8_t)((int8_t)g_state.player_tx + ox);
    uint8_t fy = (uint8_t)((int8_t)g_state.player_ty + oy);

    if (g_room.has_elara && fx == g_room.elara_tx && fy == g_room.elara_ty) {
        return TARGET_ELARA;
    }

    for (uint8_t i = 0; i < g_room.prop_count; i++) {
        const RoomProp* p = &g_room.props[i];
        if (fx >= p->tx && fx < (uint8_t)(p->tx + p->w) &&
            fy >= p->ty && fy < (uint8_t)(p->ty + p->h)) {
            return p->target_id;
        }
    }

    for (uint8_t i = 0; i < g_room.door_count; i++) {
        const RoomDoor* d = &g_room.doors[i];
        if ((fx == d->tx && fy == d->ty) ||
            (g_state.player_tx == d->trigger_tx && g_state.player_ty == d->trigger_ty && g_state.player_dir == d->dir)) {
            if (out_door_idx) *out_door_idx = i;
            return (uint8_t)(TARGET_DOOR_0 + i);
        }
    }

    return TARGET_NONE;
}

/* Forgiving feet-box collision check (matches Link's Awakening & Web feel):
 * Instead of testing K-81's full 16x16 body, we only check a smaller 10x8
 * box around his boots (`px+3..px+12, py+7..py+14`) so his head can slightly
 * overlap upper walls for 2.5D depth and doorways feel easy to enter!
 * Dividing by 16 (`>> 4`) converts pixel coordinates to metatile indices. */
static uint8_t can_stand_at(int16_t px, int16_t py) {
    int16_t x0 = px + 3, x1 = px + 12;
    int16_t y0 = py + 7, y1 = py + 14;
    if (x0 < 0 || y0 < 0 || x1 >= ROOM_PX_W || y1 >= ROOM_PX_H) return 0;
    uint8_t tx0 = (uint8_t)(x0 >> 4), tx1 = (uint8_t)(x1 >> 4);
    uint8_t ty0 = (uint8_t)(y0 >> 4), ty1 = (uint8_t)(y1 >> 4);
    if (!rooms_is_tile_walkable(tx0, ty0)) return 0;
    if (!rooms_is_tile_walkable(tx1, ty0)) return 0;
    if (!rooms_is_tile_walkable(tx0, ty1)) return 0;
    if (!rooms_is_tile_walkable(tx1, ty1)) return 0;
    return 1;
}

static void sync_player_to_tile(void) {
    s_px = (int16_t)g_state.player_tx * META_PX;
    s_py = (int16_t)g_state.player_ty * META_PX;
    s_dash_timer = 0;
    s_knock_timer = 0;
    s_push_timer = 0;
    s_ghost_timer = 0;
    s_elara_ox = 0;
    s_elara_pdir = 0;
    s_elara_pcd = 55;
}

static void enter_room_now(uint8_t room_id, uint8_t sx, uint8_t sy, uint8_t sdir) {
    sfx_play(SFX_DOOR);
    g_state.room = room_id;
    g_state.player_tx = sx;
    g_state.player_ty = sy;
    g_state.player_dir = sdir;
    g_state.entered_rooms |= (uint16_t)(1u << room_id);
    sync_player_to_tile();
    rooms_build_active();
    rooms_render_active();
    init_action_sprites_hw();
    s_last_target = TARGET_NONE;
    s_hud_dirty = 1;
}

static void on_room_entered(uint8_t room_id) {
    g_state.entered_rooms |= (uint16_t)(1u << room_id);
    if (room_id == ROOM_SUBMERGED_CORRIDOR && g_state.scene <= 3) {
        g_state.pending_script = 4;
    } else if (room_id == ROOM_ELEVATOR_SHAFT && g_state.scene <= 6) {
        g_state.pending_script = 7;
    } else if (room_id == ROOM_MAINTENANCE_BAY && g_state.scene <= 7) {
        g_state.pending_script = 8;
    } else if (room_id == ROOM_MAIN_CORRIDOR && g_state.scene <= 9) {
        g_state.pending_script = 10;
    } else if (room_id == ROOM_OBSERVATION_DECK && g_state.scene <= 11) {
        g_state.pending_script = 12;
    } else if (room_id == ROOM_AI_CORE && g_state.scene <= 15) {
        g_state.pending_script = 16;
    } else if (room_id == ROOM_SECTOR_7 && g_state.scene <= 19) {
        g_state.pending_script = 20;
    } else if (room_id == ROOM_HIDDEN_TUNNEL && g_state.scene <= 24) {
        g_state.pending_script = 25;
    }
}

static uint8_t check_door_walk(int8_t mx, int8_t my) {
    for (uint8_t i = 0; i < g_room.door_count; i++) {
        const RoomDoor* d = &g_room.doors[i];
        if (g_state.player_tx != d->trigger_tx || g_state.player_ty != d->trigger_ty) continue;
        uint8_t pushing = 0;
        if (d->dir == DIR_UP && my < 0) pushing = 1;
        else if (d->dir == DIR_DOWN && my > 0) pushing = 1;
        else if (d->dir == DIR_LEFT && mx < 0) pushing = 1;
        else if (d->dir == DIR_RIGHT && mx > 0) pushing = 1;
        if (!pushing) continue;

        if (d->locked) {
            sfx_play(SFX_DENY);
            rooms_show_lock_message(d->lock_msg_id);
            c64_enter_action_video_mode();
            rooms_render_active();
            init_action_sprites_hw();
            s_hud_dirty = 1;
            return 1;
        }
        uint8_t tr = d->target_room;
        uint8_t sx = d->spawn_tx;
        uint8_t sy = d->spawn_ty;
        uint8_t sd = d->spawn_dir;
        enter_room_now(tr, sx, sy, sd);
        on_room_entered(tr);
        return 1;
    }
    return 0;
}

/* Maintenance Bay Crate-Push Puzzle:
 * Require K-81 to push steadily against the cargo crate for 12 frames (~0.2s)
 * so accidental brushes don't shove it into a corner. Once pushed onto tile
 * (6, 5), `rooms_build_active()` lights up the pressure pad and unlocks the
 * contraband Real Coffee supply locker! */
static void try_push_crate(uint8_t dir) {
    if (g_room.id != ROOM_MAINTENANCE_BAY) return;
    int8_t ox = 0, oy = 0;
    if (dir == DIR_UP) oy = -1;
    else if (dir == DIR_DOWN) oy = 1;
    else if (dir == DIR_LEFT) ox = -1;
    else ox = 1;

    uint8_t fx = (uint8_t)((int8_t)g_state.player_tx + ox);
    uint8_t fy = (uint8_t)((int8_t)g_state.player_ty + oy);
    if (fx != g_state.crate_tx || fy != g_state.crate_ty) {
        s_push_timer = 0;
        return;
    }
    if (s_push_dir != dir) {
        s_push_dir = dir;
        s_push_timer = 0;
    }
    s_push_timer++;
    if (s_push_timer < 12) return;
    s_push_timer = 0;

    uint8_t nx = (uint8_t)((int8_t)fx + ox);
    uint8_t ny = (uint8_t)((int8_t)fy + oy);
    if (nx < 2 || nx > 12 || ny < 3 || ny > 9) return;
    if (!rooms_is_tile_walkable(nx, ny)) return;

    g_state.crate_tx = nx;
    g_state.crate_ty = ny;
    sfx_play(SFX_CONFIRM);
    rooms_build_active();
    rooms_render_active();
    if (g_state.crate_solved) {
        sfx_play(SFX_ITEM);
        c64_set_toast("SENSOR LIT! SUPPLY LOCKER UNLOCKED!", 120);
    }
    s_hud_dirty = 1;
}

/* --------------------------------------------------------------------------
 * 3x3 Rotating Pipe Circuit Relay Bypass Puzzle (AI Core)
 *
 * HOW THE PUZZLE SOLVER WORKS:
 * Each of the 9 cells holds a pipe piece ID (0..5):
 *   0 = Horizontal (E+W), 1 = Vertical (N+S),
 *   2 = Elbow N+E, 3 = Elbow E+S, 4 = Elbow S+W, 5 = Elbow W+N.
 * `CONN[id]` stores a 4-bit openness mask: bit0=E, bit1=S, bit2=W, bit3=N.
 * On every render we run a tiny Breadth-First Search (BFS) starting at
 * top-left cell 0 (if its West edge is open to "IN>>") and follow connected
 * neighbor edges. Power reaches ">>OUT" when bottom-right cell 8 is visited
 * AND has its East edge open (`CONN[board[8]] & 0x01`)!
 * -------------------------------------------------------------------------- */
uint8_t action_run_circuit_puzzle(void) {
    /* 0=H, 1=V, 2=UR, 3=RD, 4=DL, 5=LU */
    static const uint8_t INIT_TILES[9] = { 1, 2, 1,  3, 0, 5,  2, 1, 0 };
    static const uint8_t GOAL_MASK[9]  = { 0x05, 0x05, 0x05, 0, 0, 0, 0, 0, 0 };
    /* Connection bitmask per tile type: bit0=E, bit1=S, bit2=W, bit3=N */
    static const uint8_t CONN[6] = { 0x05, 0x0A, 0x09, 0x03, 0x06, 0x0C };
    static const uint8_t NEXT_ROT[6] = { 1, 0, 3, 4, 5, 2 };

    uint8_t board[9];
    memcpy(board, INIT_TILES, 9);
    uint8_t cur = 0;

    VIC_SPR_ENA = 0x00u;
    c64_clear_textmode(COLOR_CYAN);
    c64_draw_str_textmode(6, 2, "=== AI CORE RELAY BYPASS ===", COLOR_YELLOW);
    c64_draw_str_textmode(4, 4, "CONNECT IN (LEFT) TO OUT (RIGHT)", COLOR_WHITE);
    c64_draw_str_textmode(4, 21, "ARROWS/WASD:MOVE  SPACE:ROTATE", COLOR_CYAN);
    c64_draw_str_textmode(4, 22, "M:CANCEL", COLOR_GRAY2);
    c64_wait_release();

    for (;;) {
        /* Trace power from cell 0 (west entry) via BFS */
        uint8_t pow_vis[9] = {0};
        if (CONN[board[0]] & 0x04u) {
            uint8_t q[9], qh = 0, qt = 0;
            pow_vis[0] = 1;
            q[qt++] = 0;
            while (qh < qt) {
                uint8_t idx = q[qh++];
                uint8_t r = idx / 3u, c = idx % 3u;
                uint8_t m = CONN[board[idx]];
                if ((m & 0x01u) && c < 2 && !pow_vis[idx + 1] && (CONN[board[idx + 1]] & 0x04u)) {
                    pow_vis[idx + 1] = 1; q[qt++] = (uint8_t)(idx + 1);
                }
                if ((m & 0x04u) && c > 0 && !pow_vis[idx - 1] && (CONN[board[idx - 1]] & 0x01u)) {
                    pow_vis[idx - 1] = 1; q[qt++] = (uint8_t)(idx - 1);
                }
                if ((m & 0x02u) && r < 2 && !pow_vis[idx + 3] && (CONN[board[idx + 3]] & 0x08u)) {
                    pow_vis[idx + 3] = 1; q[qt++] = (uint8_t)(idx + 3);
                }
                if ((m & 0x08u) && r > 0 && !pow_vis[idx - 3] && (CONN[board[idx - 3]] & 0x02u)) {
                    pow_vis[idx - 3] = 1; q[qt++] = (uint8_t)(idx - 3);
                }
            }
        }
        uint8_t solved = (pow_vis[8] && (CONN[board[8]] & 0x01u)) ? 1u : 0u;
        (void)GOAL_MASK;

        /* Draw 3x3 grid centered at col 14, row 8 */
        c64_draw_str_textmode(9, 9,  "IN>>", COLOR_LIGHTGREEN);
        c64_draw_str_textmode(27, 15, ">>OUT", solved ? COLOR_LIGHTGREEN : COLOR_RED);
        for (uint8_t i = 0; i < 9; i++) {
            uint8_t r = i / 3u, c = i % 3u;
            uint8_t sx = (uint8_t)(14u + c * 4u);
            uint8_t sy = (uint8_t)(8u + r * 3u);
            uint8_t col = (i == cur) ? COLOR_YELLOW : (pow_vis[i] ? COLOR_LIGHTGREEN : COLOR_GRAY2);
            uint8_t tile = (uint8_t)(C64_CIRCUIT_TILE_BASE + board[i]);
            c64_draw_char_textmode(sx,     sy,     (i == cur) ? '[' : ' ', COLOR_YELLOW);
            C64_SCREEN_RAM[(uint16_t)(sy + 1) * 40u + sx + 1] = tile;
            C64_COLOR_RAM[(uint16_t)(sy + 1) * 40u + sx + 1]  = col;
            c64_draw_char_textmode((uint8_t)(sx + 2), sy, (i == cur) ? ']' : ' ', COLOR_YELLOW);
        }

        if (solved) {
            sfx_play(SFX_ITEM);
            c64_draw_str_textmode(8, 19, "RELAY CIRCUIT STABILIZED!", COLOR_LIGHTGREEN);
            for (uint8_t w = 0; w < 55; w++) { c64_wait_vblank(); sfx_tick(); }
            return 1;
        }

        c64_wait_vblank();
        sfx_tick();
        uint8_t k = c64_poll_input();
        if (k & INP_UP)    { if (cur >= 3) cur -= 3; sfx_play(SFX_CURSOR); c64_wait_release(); }
        else if (k & INP_DOWN)  { if (cur < 6)  cur += 3; sfx_play(SFX_CURSOR); c64_wait_release(); }
        else if (k & INP_LEFT)  { if ((cur % 3) > 0) cur--; sfx_play(SFX_CURSOR); c64_wait_release(); }
        else if (k & INP_RIGHT) { if ((cur % 3) < 2) cur++; sfx_play(SFX_CURSOR); c64_wait_release(); }
        else if (k & INP_ACT)   { board[cur] = NEXT_ROT[board[cur]]; sfx_play(SFX_BLIP); c64_wait_release(); }
        else if (k & (INP_MENU | INP_DASH)) { c64_wait_release(); return 0; }
    }
}

/* --------------------------------------------------------------------------
 * Pause / Fast-Travel Station Map / Gear & Logs Menu
 * -------------------------------------------------------------------------- */
static void open_pause_menu(void) {
    uint8_t cur = 0;
    VIC_SPR_ENA = 0x00u;
    c64_clear_textmode(COLOR_CYAN);
    c64_draw_str_textmode(7, 1, "=== AETHELRED STATION MENU ===", COLOR_YELLOW);
    c64_draw_str_textmode(2, 3, "FAST-TRAVEL TO VISITED DECKS:", COLOR_CYAN);

    for (uint8_t i = 0; i < ROOM_COUNT; i++) {
        uint8_t visited = (g_state.entered_rooms & (1u << i)) ? 1u : 0u;
        c64_draw_str_textmode(5, (uint8_t)(5 + i), visited ? rooms_get_name(i) : "??????????",
                              (i == g_state.room) ? COLOR_YELLOW : (visited ? COLOR_WHITE : COLOR_GRAY1));
    }
    c64_draw_str_textmode(5, 15, "READ FOUND DATAPADS", COLOR_LIGHTGREEN);
    c64_draw_str_textmode(5, 16, g_state.sound_enabled ? "SID SOUND: ON " : "SID SOUND: OFF", COLOR_WHITE);
    c64_draw_str_textmode(5, 17, "RESUME EXPLORATION", COLOR_CYAN);
    c64_draw_str_textmode(5, 18, "RESTART NEW GAME", COLOR_LIGHTRED);

    c64_draw_str_textmode(2, 22, "UP/DOWN:SELECT  SPACE:GO  M:BACK", COLOR_GRAY2);
    c64_wait_release();

    for (;;) {
        for (uint8_t i = 0; i < 13; i++) {
            uint8_t row = (i < ROOM_COUNT) ? (uint8_t)(5 + i) : (uint8_t)(15 + (i - ROOM_COUNT));
            c64_draw_char_textmode(3, row, (i == cur) ? '>' : ' ', COLOR_YELLOW);
        }
        c64_wait_vblank();
        sfx_tick();
        uint8_t k = c64_poll_input();
        if (k & INP_UP)        { cur = (cur == 0) ? 12 : (uint8_t)(cur - 1); sfx_play(SFX_CURSOR); c64_wait_release(); }
        else if (k & INP_DOWN) { cur = (uint8_t)((cur + 1) % 13); sfx_play(SFX_CURSOR); c64_wait_release(); }
        else if (k & INP_MENU) { c64_wait_release(); return; }
        else if (k & INP_ACT) {
            c64_wait_release();
            if (cur < ROOM_COUNT) {
                if (g_state.entered_rooms & (1u << cur)) {
                    uint8_t sx, sy, sd;
                    rooms_get_spawn(cur, &sx, &sy, &sd);
                    g_state.pending_room = cur;
                    g_state.pending_spawn_tx = sx;
                    g_state.pending_spawn_ty = sy;
                    g_state.pending_spawn_dir = sd;
                    sfx_play(SFX_DOOR);
                    return;
                } else {
                    sfx_play(SFX_DENY);
                }
            } else if (cur == ROOM_COUNT) {
                /* Cycle through any collected datapads */
                uint8_t any = 0;
                for (uint8_t p = 0; p < 6; p++) {
                    if (g_state.datapads_mask & (1u << p)) {
                        interact_show_datapad(p);
                        any = 1;
                    }
                }
                if (!any) c64_show_dialog_box("DATAPADS", "NO DATAPADS COLLECTED YET.");
                return;
            } else if (cur == ROOM_COUNT + 1) {
                g_state.sound_enabled = !g_state.sound_enabled;
                c64_draw_str_textmode(5, 16, g_state.sound_enabled ? "SID SOUND: ON " : "SID SOUND: OFF", COLOR_WHITE);
                sfx_play(SFX_CURSOR);
            } else if (cur == ROOM_COUNT + 2) {
                return;
            } else {
                g_state.pending_restart = 1;
                return;
            }
        }
    }
}

void action_open_chapter_jump(void) {
    static const char* const LABELS[8] = {
        "1. STASIS BAY    (SC 02)",
        "2. SUB CORRIDOR  (SC 04)",
        "3. ELEV SHAFT    (SC 07)",
        "4. MAINT BAY     (SC 08)",
        "5. SEC-4 + ELARA (SC 10)",
        "6. AI CORE       (SC 16)",
        "7. FUSION CORE   (SC 26)",
        "8. CONDUIT CLIMAX(SC 28)"
    };
    c64_enter_action_video_mode();
    VIC_SPR_ENA = 0x00u;
    c64_clear_textmode(COLOR_CYAN);
    c64_draw_str_textmode(8, 2, "=== CHAPTER JUMP ===", COLOR_YELLOW);
    for (uint8_t i = 0; i < 8; i++) {
        c64_draw_str_textmode(6, (uint8_t)(5 + i * 2), LABELS[i], COLOR_WHITE);
    }
    c64_draw_str_textmode(4, 22, "1-8 OR SPACE:JUMP   M:CANCEL", COLOR_CYAN);

    uint8_t cur = 0;
    c64_wait_release();
    for (;;) {
        for (uint8_t i = 0; i < 8; i++) {
            c64_draw_char_textmode(4, (uint8_t)(5 + i * 2), (i == cur) ? '>' : ' ', COLOR_YELLOW);
        }
        c64_wait_vblank();
        sfx_tick();
        uint8_t gk = cbm_k_getin();
        uint8_t jump_now = 0;
        if (gk >= '1' && gk <= '8') { cur = (uint8_t)(gk - '1'); jump_now = 1; }
        uint8_t k = c64_poll_input();
        if (k & INP_UP)        { cur = (cur == 0) ? 7 : (uint8_t)(cur - 1); sfx_play(SFX_CURSOR); c64_wait_release(); }
        else if (k & INP_DOWN) { cur = (uint8_t)((cur + 1) % 8); sfx_play(SFX_CURSOR); c64_wait_release(); }
        else if (k & INP_MENU) { c64_wait_release(); return; }
        else if ((k & INP_ACT) || jump_now) {
            c64_wait_release();
            c64_state_init_new_game();
            g_state.inside_pod = 0;
            switch (cur) {
                case 0: g_state.scene = 2;  g_state.room = ROOM_STASIS_BAY;         g_state.player_tx = 4; g_state.player_ty = 6; break;
                case 1: g_state.scene = 4;  g_state.room = ROOM_SUBMERGED_CORRIDOR; g_state.player_tx = 2; g_state.player_ty = 6; g_state.entered_rooms |= 0x03u; break;
                case 2: g_state.scene = 7;  g_state.room = ROOM_ELEVATOR_SHAFT;     g_state.player_tx = 7; g_state.player_ty = 8; g_state.valves_mask = 0x07u; g_state.elevator_unlocked = 1; g_state.entered_rooms |= 0x07u; break;
                case 3: g_state.scene = 8;  g_state.room = ROOM_MAINTENANCE_BAY;    g_state.player_tx = 2; g_state.player_ty = 6; g_state.valves_mask = 0x07u; g_state.elevator_unlocked = 1; g_state.shaft_breaker = 1; g_state.entered_rooms |= 0x0Fu; break;
                case 4: g_state.scene = 10; g_state.room = ROOM_MAIN_CORRIDOR;      g_state.player_tx = 3; g_state.player_ty = 6; g_state.valves_mask = 0x07u; g_state.elevator_unlocked = 1; g_state.shaft_breaker = 1; g_state.crate_tx = 6; g_state.crate_ty = 5; g_state.crate_solved = 1; g_state.has_uniform = 1; g_state.has_multitool = 1; g_state.has_coffee = 1; g_state.entered_rooms |= 0x1Fu; break;
                case 5: g_state.scene = 16; g_state.room = ROOM_AI_CORE;            g_state.player_tx = 2; g_state.player_ty = 6; g_state.valves_mask = 0x07u; g_state.elevator_unlocked = 1; g_state.shaft_breaker = 1; g_state.crate_tx = 6; g_state.crate_ty = 5; g_state.crate_solved = 1; g_state.has_uniform = 1; g_state.has_multitool = 1; g_state.has_coffee = 1; g_state.shutters_open = 1; g_state.ai_core_unlocked = 1; g_state.entered_rooms |= 0x7Fu; break;
                case 6: g_state.scene = 26; g_state.room = ROOM_SECTOR_7;           g_state.player_tx = 7; g_state.player_ty = 3; g_state.valves_mask = 0x07u; g_state.elevator_unlocked = 1; g_state.shaft_breaker = 1; g_state.crate_tx = 6; g_state.crate_ty = 5; g_state.crate_solved = 1; g_state.has_uniform = 1; g_state.has_multitool = 1; g_state.has_coffee = 1; g_state.shutters_open = 1; g_state.ai_core_unlocked = 1; g_state.ai_core_fixed = 1; g_state.shared_coffee = 1; g_state.elara_bond = 6; g_state.entered_rooms |= 0x1FFu; break;
                case 7: g_state.scene = 28; g_state.room = ROOM_HIDDEN_TUNNEL;      g_state.player_tx = 4; g_state.player_ty = 5; g_state.valves_mask = 0x07u; g_state.elevator_unlocked = 1; g_state.shaft_breaker = 1; g_state.crate_tx = 6; g_state.crate_ty = 5; g_state.crate_solved = 1; g_state.has_uniform = 1; g_state.has_multitool = 1; g_state.has_coffee = 1; g_state.shutters_open = 1; g_state.ai_core_unlocked = 1; g_state.ai_core_fixed = 1; g_state.pylons_mask = 0x07u; g_state.reactor_stabilized = 1; g_state.shared_coffee = 1; g_state.elara_bond = 8; g_state.entered_rooms |= 0x1FFu; break;
            }
            g_state.pending_script = 0;
            return;
        }
    }
}

/* --------------------------------------------------------------------------
 * Update & Render All 8 Layered C64 Hardware Sprites Each Frame
 *
 * Note the sprite upload caches (`s_k81_cache`, `s_elara_cache`, `s_mouth_cache`):
 * copying & bit-flipping 63-byte sprite buffers takes CPU time on a 1 MHz
 * 6502, so we only re-upload sprite pixels to `$C400` when the character's
 * animation frame, flip direction, or uniform actually changes!
 * -------------------------------------------------------------------------- */
static void update_and_render_sprites(void) {
    uint8_t ena = 0;

    /* 1. K-81 (Sprites 0 & 1): 4-phase bending-knee walk + Cryo/Leader suit! */
    uint8_t p_flip  = (g_state.player_dir == DIR_LEFT) ? 1u : 0u;
    uint8_t p_frame = K81_FR_DOWN_IDLE;

    if (s_dash_timer > 0) {
        if (g_state.player_dir == DIR_LEFT || g_state.player_dir == DIR_RIGHT) {
            p_frame = K81_FR_SIDE_DASH;
        } else if (g_state.player_dir == DIR_UP) {
            p_frame = ((s_tick >> 2) & 1u) ? K81_FR_UP_W0 : K81_FR_UP_W2;
        } else {
            p_frame = ((s_tick >> 2) & 1u) ? K81_FR_DOWN_W0 : K81_FR_DOWN_W2;
        }
    } else if (s_walk_timer > 0) {
        uint8_t stride = (uint8_t)((s_walk_timer / 5u) & 3u);
        if (g_state.player_dir == DIR_DOWN) {
            p_frame = (stride == 0) ? K81_FR_DOWN_W0 : ((stride == 2) ? K81_FR_DOWN_W2 : K81_FR_DOWN_IDLE);
        } else if (g_state.player_dir == DIR_UP) {
            p_frame = (stride == 0) ? K81_FR_UP_W0 : ((stride == 2) ? K81_FR_UP_W2 : K81_FR_UP_IDLE);
        } else {
            if (stride == 0)      p_frame = K81_FR_SIDE_W0;
            else if (stride == 1) p_frame = K81_FR_SIDE_W1;
            else if (stride == 2) p_frame = K81_FR_SIDE_W2;
            else                  p_frame = K81_FR_SIDE_W3;
        }
    } else {
        if (g_state.player_dir == DIR_DOWN)    p_frame = K81_FR_DOWN_IDLE;
        else if (g_state.player_dir == DIR_UP) p_frame = K81_FR_UP_IDLE;
        else                                   p_frame = K81_FR_SIDE_IDLE;
    }

    uint8_t p_key = (uint8_t)((p_frame << 2) | (p_flip << 1) | (g_state.has_uniform ? 1u : 0u));
    if (p_key != s_k81_cache) {
        s_k81_cache = p_key;
        uint16_t off = (uint16_t)p_frame * 63u;
        copy_spr_1bpp(SPR_PTR_K81_OUT, &C64_K81_OUTLINE[off], p_flip);
        copy_spr_mc(SPR_PTR_K81_MC,    &C64_K81_MCFILL[off],  p_flip, g_state.has_uniform);
        VIC_SPR_COL(1) = COLOR_GRAY2; /* Keeps K-81's beard grey in both Cryo & Leader suits! */
    }

    if (!g_state.inside_pod && (s_invuln_timer == 0 || ((s_tick >> 2) & 1u))) {
        int16_t sx = 20 + s_px;
        int16_t sy = 45 + s_py;
        set_hw_sprite_pos(0, sx, sy);
        set_hw_sprite_pos(1, sx, sy);
        ena |= (uint8_t)((1u << 0) | (1u << 1));
    }

    /* 2. Pegasus Dash Cyan Ghost (Sprite 5) */
    if (s_ghost_timer > 0) {
        s_ghost_timer--;
        set_hw_sprite_pos(5, 20 + s_ghost_x, 45 + s_ghost_y);
        ena |= (uint8_t)(1u << 5);
    }

    /* 3. Elara (Sprites 2, 3, 4 + Sprite 7 Red Mouth Dot when no hazard active!) */
    uint8_t hazard_drawn = 0;
    for (uint8_t i = 0; i < g_room.hazard_count; i++) {
        const RoomHazard* h = &g_room.hazards[i];
        uint8_t t = (uint8_t)((s_tick + h->phase) % h->period);
        if (t < h->on_ticks) {
            int16_t hx = (int16_t)h->tx * META_PX;
            int16_t hy = (int16_t)h->ty * META_PX;
            if (!hazard_drawn) {
                hazard_drawn = 1;
                C64_SPR_PTRS[7] = (h->type == 2) ? SPR_PTR_ARC : (((s_tick >> 3) & 1u) ? SPR_PTR_STEAM1 : SPR_PTR_STEAM0);
                VIC_SPR_COL(7)  = (h->type == 2) ? COLOR_LIGHTRED : COLOR_CYAN;
                set_hw_sprite_pos(7, 20 + hx, 45 + hy);
                ena |= (uint8_t)(1u << 7);
            }
            /* Player hazard collision (Pegasus Dash grants invulnerability!) */
            if (s_dash_timer == 0 && s_invuln_timer == 0) {
                int16_t dx = s_px - hx, dy = s_py - hy;
                if (dx > -12 && dx < 12 && dy > -12 && dy < 12) {
                    if (g_state.hp > 0) g_state.hp--;
                    s_invuln_timer = 55;
                    s_knock_vx = (dx < 0) ? -2 : 2;
                    s_knock_vy = (dy < 0) ? -1 : 1;
                    s_knock_timer = 8;
                    sfx_play(SFX_HURT);
                    s_hud_dirty = 1;
                    if (g_state.hp == 0) {
                        g_state.pending_gameover = 1;
                    }
                }
            }
        }
    }

    if (g_room.has_elara) {
        int16_t base_ex = (int16_t)g_room.elara_tx * META_PX;
        int16_t ey      = (int16_t)g_room.elara_ty * META_PX;
        int16_t dx      = s_px - (base_ex + s_elara_ox);
        int16_t dy      = s_py - ey;
        uint8_t near_p  = (dx > -34 && dx < 34 && dy > -34 && dy < 34) ? 1u : 0u;

        uint8_t e_frame = ELARA_FR_DOWN_IDLE;
        uint8_t e_flip  = 0;
        uint8_t e_mouth_mode = 1; /* 0=none, 1=front, 2=side */
        int8_t  e_mdy   = 0;
        uint8_t pacing  = 0;

        if (!g_room.elara_welder && !near_p) {
            if (s_elara_pdir == 0) {
                if (s_elara_pcd > 0) s_elara_pcd--;
                else s_elara_pdir = (s_elara_ox >= 0) ? -1 : 1;
            } else {
                pacing = 1;
                if ((s_tick & 3u) == 0u) {
                    s_elara_ox += s_elara_pdir;
                    if (s_elara_ox >= 6 || s_elara_ox <= -6) {
                        s_elara_pdir = 0;
                        s_elara_pcd = 70;
                    }
                }
            }
        } else {
            s_elara_pdir = 0;
            s_elara_pcd = 45;
        }

        int16_t ex = base_ex + s_elara_ox;

        if (pacing) {
            uint8_t stride = (uint8_t)((s_tick >> 3) & 3u);
            e_flip = (s_elara_pdir > 0) ? 1u : 0u;
            e_mouth_mode = 2;
            if (stride == 0)      { e_frame = ELARA_FR_SIDE_W0; e_mdy = 1; }
            else if (stride == 1) { e_frame = ELARA_FR_SIDE_W1; }
            else if (stride == 2) { e_frame = ELARA_FR_SIDE_W2; e_mdy = 1; }
            else                  { e_frame = ELARA_FR_SIDE_W3; }
        } else {
            uint8_t dir = g_room.elara_dir;
            if (near_p) {
                int16_t adx = (dx < 0) ? -dx : dx;
                int16_t ady = (dy < 0) ? -dy : dy;
                if (adx > ady) dir = (dx > 0) ? DIR_RIGHT : DIR_LEFT;
                else           dir = (dy > 0) ? DIR_DOWN  : DIR_UP;
            }
            if (g_room.elara_welder && (dir == DIR_LEFT || dir == DIR_RIGHT)) {
                e_frame = ((s_tick >> 3) & 1u) ? ELARA_FR_SIDE_WELDER1 : ELARA_FR_SIDE_WELDER0;
                e_flip  = (dir == DIR_RIGHT) ? 1u : 0u;
                e_mouth_mode = 2;
            } else if (dir == DIR_LEFT || dir == DIR_RIGHT) {
                e_frame = ELARA_FR_SIDE_IDLE;
                e_flip  = (dir == DIR_RIGHT) ? 1u : 0u;
                e_mouth_mode = 2;
            } else if (dir == DIR_UP) {
                e_frame = ELARA_FR_UP_IDLE;
                e_mouth_mode = 0;
            } else {
                uint8_t blink = ((s_tick & 0x7Fu) >= 120u) ? 1u : 0u;
                e_frame = blink ? ELARA_FR_DOWN_BLINK : ELARA_FR_DOWN_IDLE;
                e_mouth_mode = 1;
            }
        }

        uint8_t e_key = (uint8_t)((e_frame << 1) | e_flip);
        if (e_key != s_elara_cache) {
            s_elara_cache = e_key;
            uint16_t off = (uint16_t)e_frame * 63u;
            copy_spr_1bpp(SPR_PTR_ELARA_OUT,  &C64_ELARA_OUTLINE[off], e_flip);
            copy_spr_mc(SPR_PTR_ELARA_MC,     &C64_ELARA_MCFILL[off],  e_flip, 0);
            copy_spr_1bpp(SPR_PTR_ELARA_HAIR, &C64_ELARA_HAIR[off],    e_flip);
        }

        int16_t sx = 20 + ex;
        int16_t sy = 45 + ey;
        set_hw_sprite_pos(2, sx, sy);
        set_hw_sprite_pos(3, sx, sy);
        set_hw_sprite_pos(4, sx, sy);
        ena |= (uint8_t)((1u << 2) | (1u << 3) | (1u << 4));

        /* Crisp RED MOUTH DOT on Sprite 7 whenever no hazard needs Sprite 7! */
        if (!hazard_drawn && e_mouth_mode != 0) {
            uint8_t mkey = (uint8_t)((e_mouth_mode << 1) | e_flip);
            if (mkey != s_mouth_cache) {
                s_mouth_cache = mkey;
                const uint8_t* msrc = (e_mouth_mode == 1)
                    ? &C64_FX_SPRITES[0u]
                    : &C64_FX_SPRITES[63u];
                copy_spr_1bpp(SPR_PTR_ELARA_MOUTH, msrc, (e_mouth_mode == 2) ? e_flip : 0u);
            }
            C64_SPR_PTRS[7] = SPR_PTR_ELARA_MOUTH;
            VIC_SPR_COL(7)  = COLOR_RED;
            set_hw_sprite_pos(7, sx, sy + e_mdy);
            ena |= (uint8_t)(1u << 7);
        }
    }

    /* 4. Action Spark OR Bouncing Yellow Objective Beacon (Sprite 6) */
    if (s_action_timer > 0) {
        s_action_timer--;
        int8_t rx = 0, ry = 0;
        if (g_state.player_dir == DIR_UP) ry = -12;
        else if (g_state.player_dir == DIR_DOWN) ry = 12;
        else if (g_state.player_dir == DIR_LEFT) rx = -12;
        else rx = 12;
        C64_SPR_PTRS[6] = SPR_PTR_SPARK;
        VIC_SPR_COL(6)  = COLOR_YELLOW;
        set_hw_sprite_pos(6, 20 + s_px + rx, 45 + s_py + ry);
        ena |= (uint8_t)(1u << 6);
    } else if (g_room.beacon_active) {
        static const int8_t BOUNCE[8] = { 0, -1, -2, -3, -3, -2, -1, 0 };
        uint8_t over_elara = (g_room.has_elara &&
                              g_room.beacon_tx == g_room.elara_tx &&
                              g_room.beacon_ty == g_room.elara_ty) ? 1u : 0u;
        int16_t bx = 20 + (int16_t)g_room.beacon_tx * META_PX;
        int16_t by = 45 + (int16_t)g_room.beacon_ty * META_PX - (over_elara ? 10 : 6) + BOUNCE[(s_tick >> 2) & 7u];
        C64_SPR_PTRS[6] = SPR_PTR_BEACON;
        VIC_SPR_COL(6)  = COLOR_YELLOW;
        set_hw_sprite_pos(6, bx, by);
        ena |= (uint8_t)(1u << 6);
    }

    VIC_SPR_ENA = ena;
}

/* --------------------------------------------------------------------------
 * Main C64 Action Loop
 * -------------------------------------------------------------------------- */
void action_run_loop(void) {
    c64_enter_action_video_mode();
    sync_player_to_tile();
    rooms_build_active();
    rooms_render_active();
    init_action_sprites_hw();
    s_prev_keys = c64_poll_input();
    s_last_target = TARGET_NONE;
    s_hud_dirty = 1;

    for (;;) {
        c64_wait_vblank();
        sfx_tick();
        s_tick++;

        if (s_dash_cd > 0) {
            s_dash_cd--;
            if (s_dash_cd == 0) s_hud_dirty = 1;
        }
        if (s_invuln_timer > 0) s_invuln_timer--;
        if (g_toast_timer > 0) {
            g_toast_timer--;
            if (g_toast_timer == 0) s_hud_dirty = 1;
        }

        if (g_state.pending_restart || g_state.pending_gameover || g_state.pending_ending) {
            VIC_SPR_ENA = 0x00u;
            return;
        }
        if (g_state.pending_room != 0xFFu) {
            uint8_t tr = g_state.pending_room;
            uint8_t sx = g_state.pending_spawn_tx;
            uint8_t sy = g_state.pending_spawn_ty;
            uint8_t sd = g_state.pending_spawn_dir;
            g_state.pending_room = 0xFFu;
            enter_room_now(tr, sx, sy, sd);
            on_room_entered(tr);
        }
        if (g_state.pending_script != 0 || g_state.pending_circuit != 0) {
            VIC_SPR_ENA = 0x00u;
            return;
        }

        uint8_t keys = c64_poll_input();
        uint8_t pressed = (uint8_t)(keys & ~s_prev_keys);
        s_prev_keys = keys;

        /* M: Pause / Fast-Travel Map & Gear Menu */
        if (pressed & INP_MENU) {
            sfx_play(SFX_CURSOR);
            open_pause_menu();
            if (g_state.pending_restart) { VIC_SPR_ENA = 0x00u; return; }
            if (g_state.pending_room != 0xFFu) continue;
            c64_enter_action_video_mode();
            rooms_render_active();
            init_action_sprites_hw();
            s_hud_dirty = 1;
            s_prev_keys = c64_poll_input();
            continue;
        }

        /* X / SHIFT: Pegasus Dash Burst! */
        if ((pressed & INP_DASH) && s_dash_cd == 0 && s_dash_timer == 0) {
            int8_t dx = 0, dy = 0;
            if (keys & INP_LEFT) dx = -1;
            else if (keys & INP_RIGHT) dx = 1;
            if (keys & INP_UP) dy = -1;
            else if (keys & INP_DOWN) dy = 1;
            if (dx == 0 && dy == 0) {
                if (g_state.player_dir == DIR_LEFT) dx = -1;
                else if (g_state.player_dir == DIR_RIGHT) dx = 1;
                else if (g_state.player_dir == DIR_UP) dy = -1;
                else dy = 1;
            }
            s_dash_dx = dx;
            s_dash_dy = dy;
            s_dash_timer = 10;
            s_dash_cd = 28;
            s_ghost_x = s_px;
            s_ghost_y = s_py;
            s_ghost_timer = 8;
            sfx_play(SFX_DASH);
            s_hud_dirty = 1;
        }

        /* SPACE / FIRE: Interact / Tool Swing */
        if (pressed & INP_ACT) {
            s_action_timer = 10;
            uint8_t door_idx = 0;
            uint8_t target = get_facing_target(&door_idx);
            if (target == TARGET_NONE) {
                sfx_play(SFX_BLIP);
            } else if (target >= TARGET_DOOR_0 && target <= TARGET_DOOR_3) {
                const RoomDoor* d = &g_room.doors[door_idx];
                if (d->locked) {
                    sfx_play(SFX_DENY);
                    rooms_show_lock_message(d->lock_msg_id);
                    c64_enter_action_video_mode();
                    rooms_render_active();
                    init_action_sprites_hw();
                    s_hud_dirty = 1;
                } else {
                    uint8_t tr = d->target_room;
                    uint8_t sx = d->spawn_tx;
                    uint8_t sy = d->spawn_ty;
                    uint8_t sd = d->spawn_dir;
                    enter_room_now(tr, sx, sy, sd);
                    on_room_entered(tr);
                }
                s_prev_keys = c64_poll_input();
                continue;
            } else {
                sfx_play(SFX_CONFIRM);
                interact_handle(target);
                if (g_state.pending_script != 0 || g_state.pending_circuit != 0 ||
                    g_state.pending_gameover != 0 || g_state.pending_ending != 0 ||
                    g_state.pending_room != 0xFFu) {
                    continue;
                }
                c64_enter_action_video_mode();
                rooms_build_active();
                rooms_render_active();
                init_action_sprites_hw();
                s_hud_dirty = 1;
                s_prev_keys = c64_poll_input();
                continue;
            }
        }

        /* Movement Delta */
        int8_t mx = 0, my = 0;
        if (s_dash_timer > 0) {
            s_dash_timer--;
            mx = (int8_t)(s_dash_dx * 3);
            my = (int8_t)(s_dash_dy * 3);
            if ((s_tick & 3u) == 0u) {
                s_ghost_x = s_px;
                s_ghost_y = s_py;
                s_ghost_timer = 6;
            }
        } else if (s_knock_timer > 0) {
            s_knock_timer--;
            mx = s_knock_vx;
            my = s_knock_vy;
        } else {
            int8_t spd = (g_state.has_uniform && (s_tick & 1u)) ? 2 : 1;
            if (keys & INP_LEFT)       { mx = (int8_t)-spd; g_state.player_dir = DIR_LEFT; }
            else if (keys & INP_RIGHT) { mx = spd;          g_state.player_dir = DIR_RIGHT; }
            if (keys & INP_UP)         { my = (int8_t)-spd; g_state.player_dir = DIR_UP; }
            else if (keys & INP_DOWN)  { my = spd;          g_state.player_dir = DIR_DOWN; }

            if (mx != 0 || my != 0) {
                s_walk_timer++;
                if ((s_walk_timer & 15u) == 1u) sfx_play(SFX_STEP);
            } else {
                s_walk_timer = 0;
                s_push_timer = 0;
            }
        }

        if (mx != 0 || my != 0) {
            uint8_t blocked = 0;
            if (mx != 0) {
                if (can_stand_at(s_px + mx, s_py))          s_px += mx;
                else if (can_stand_at(s_px + mx, s_py + 4)) s_py += 1;
                else if (can_stand_at(s_px + mx, s_py - 4)) s_py -= 1;
                else blocked = 1;
            }
            if (my != 0) {
                if (can_stand_at(s_px, s_py + my))          s_py += my;
                else if (can_stand_at(s_px + 4, s_py + my)) s_px += 1;
                else if (can_stand_at(s_px - 4, s_py + my)) s_px -= 1;
                else blocked = 1;
            }
            if (blocked && s_dash_timer == 0 && s_knock_timer == 0) {
                try_push_crate(g_state.player_dir);
            }

            g_state.player_tx = (uint8_t)((s_px + 8) >> 4);
            g_state.player_ty = (uint8_t)((s_py + 11) >> 4);

            if (check_door_walk(mx, my)) {
                s_prev_keys = c64_poll_input();
                continue;
            }

            /* Elevator shaft top hatch step-through */
            if (g_room.id == ROOM_ELEVATOR_SHAFT && g_state.shaft_breaker &&
                g_state.player_tx == 7 && g_state.player_ty <= 2) {
                enter_room_now(ROOM_MAINTENANCE_BAY, 2, 6, DIR_RIGHT);
                on_room_entered(ROOM_MAINTENANCE_BAY);
                s_prev_keys = c64_poll_input();
                continue;
            }

            /* Auto-pickup Datapads & Medkit */
            for (uint8_t i = 0; i < g_room.prop_count; i++) {
                const RoomProp* p = &g_room.props[i];
                if (!(p->flags & PROP_PICKUP)) continue;
                if (g_state.player_tx == p->tx && g_state.player_ty == p->ty) {
                    interact_handle(p->target_id);
                    c64_enter_action_video_mode();
                    rooms_build_active();
                    rooms_render_active();
                    init_action_sprites_hw();
                    s_hud_dirty = 1;
                    s_prev_keys = c64_poll_input();
                    break;
                }
            }
        }

        /* Update Hardware Sprites & HUD */
        update_and_render_sprites();

        uint8_t cur_t = get_facing_target(NULL);
        if (cur_t != s_last_target) {
            s_last_target = cur_t;
            s_hud_dirty = 1;
        }
        if (s_hud_dirty) {
            hud_render();
        }
    }
}
