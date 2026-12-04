/* ==========================================================================
 * DarkCurlyNights64 — Game Boy Real-Time Action Engine
 * src/gb/action_gb.c
 *
 * FOR JUNIOR DEVELOPERS — KEY GAME BOY TECHNIQUES USED IN THIS FILE:
 * ------------------------------------------------------------------
 * 1. Hardware Smooth Scrolling + Window HUD:
 *    Each room is 240x192 pixels (15x12 metatiles), larger than the 160x144
 *    Game Boy screen. We pan the background smoothly using `SCX_REG`/`SCY_REG`
 *    while locking the bottom 24 pixels (`WY_REG = 120`) to the Window layer
 *    for a flicker-free HUD (Room Name, Hearts, Dash Ready, Live Objective).
 *
 * 2. Stacked OAM Sprites & Priority Order (`OAM_PLAYER_FACE` < `OAM_PLAYER`):
 *    Game Boy sprites only have 3 visible colors + transparency per 8x8 tile.
 *    To give K-81 and Elara crisp anime eye catchlights, Elara's red mouth
 *    dot, and cascading curly side hair, we place small 8x8 overlay sprites
 *    at LOWER OAM indices (0, 13, 14) than the 6-tile character body sprites
 *    (1..6, 15..20) — on both CGB and equal-X DMG, lower OAM index draws ON TOP!
 *
 * 3. VBlank-Safe Updates:
 *    All scroll register writes (`SCX_REG`/`SCY_REG`) and dynamic sprite tile
 *    uploads (`sprites_upload_player`/`sprites_upload_elara`) happen right
 *    after `wait_vbl_done()` to avoid tearing or VRAM-locked drops on hardware.
 * ========================================================================== */
#pragma bank 255

#include <gb/gb.h>
#include <gb/cgb.h>
#include <stdint.h>
#include <string.h>
#include "game_state_gb.h"

/* --------------------------------------------------------------------------
 * Local runtime physics & animation state (in WRAM)
 * -------------------------------------------------------------------------- */
static int16_t  s_px, s_py;          /* Player world pixels (top-left of 16x16) */
static int16_t  s_cam_x, s_cam_y;    /* Smooth camera scroll (0..80, 0..72) */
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
static uint8_t  s_shake_timer;
static uint8_t  s_flash_timer;
static uint8_t  s_push_timer;
static uint8_t  s_push_dir;
static uint8_t  s_prev_keys;
static uint8_t  s_hud_dirty;
static uint8_t  s_last_facing_target;
static uint8_t  s_next_scx, s_next_scy;
static uint8_t  s_next_p_frame, s_next_p_suit;
static uint8_t  s_next_e_frame;
static int8_t   s_elara_ox;       /* Elara gentle idle pacing offset (-6..+6 px) */
static int8_t   s_elara_pace_dir; /* -1, 0, or +1 */
static uint8_t  s_elara_pace_cd;  /* pause ticks between paces */

/* OAM sprite slots (overlays placed BEFORE base sprites for CGB & equal-X DMG priority!) */
#define OAM_PLAYER_FACE  0   /* 0 */
#define OAM_PLAYER       1   /* 1..6 */
#define OAM_GHOST        7   /* 7..12 */
#define OAM_ELARA_FACE  13   /* 13 */
#define OAM_ELARA_HAIR  14   /* 14 (side-pose cascading curly hair tail!) */
#define OAM_ELARA       15   /* 15..20 */
#define OAM_BEACON      21   /* 21 */
#define OAM_SPARK       22   /* 22 */
#define OAM_HAZARD0     23   /* 23..24 */
#define OAM_HAZARD1     25   /* 25..26 */
#define OAM_USED        27

/* --------------------------------------------------------------------------
 * Hardware sprite helpers
 * -------------------------------------------------------------------------- */
static void hide_all_sprites(void) {
    for (uint8_t i = 0; i < 40; i++) {
        move_sprite(i, 0, 0);
    }
}

/* Place a 16x24 character (2 tiles wide x 3 tiles tall = 6 OAM sprites) at
 * world pixel coordinates `(wx, wy)`.
 * NOTE on Game Boy OAM screen coordinates:
 *   Hardware sprite X=8 is screen pixel 0, and Y=16 is screen pixel 0!
 *   Subtracting 7 from `wy` anchors the character's boots neatly inside a
 *   16x16 floor metatile while letting their head rise slightly above for
 *   classic Link's Awakening 2.5D depth. */
static void place_sprite_16x24(uint8_t oam_base, uint8_t tile_base, int16_t wx, int16_t wy,
                               uint8_t flip_x, uint8_t head_pal, uint8_t body_pal) {
    /* Anchor feet cleanly to the 16x16 tile footprint (head rises 7px above) */
    int16_t sx = wx - s_cam_x + 8;
    int16_t sy = (wy - 7) - s_cam_y + 16;

    if (sx < -8 || sx > 168 || sy < -16 || sy >= (int16_t)(ACTION_WIN_Y + 16)) {
        for (uint8_t i = 0; i < 6; i++) move_sprite((uint8_t)(oam_base + i), 0, 0);
        return;
    }

    uint8_t p_head = head_pal & 0x07u;
    uint8_t p_body = body_pal & 0x07u;
    if (flip_x) {
        p_head |= S_FLIPX;
        p_body |= S_FLIPX;
    }
    if (_cpu != CGB_TYPE && body_pal == 4u) {
        p_head |= S_PALETTE;
        p_body |= S_PALETTE;
    }

    for (uint8_t row = 0; row < 3; row++) {
        uint8_t oam_l = (uint8_t)(oam_base + row * 2);
        uint8_t oam_r = (uint8_t)(oam_l + 1);
        uint8_t t_l   = (uint8_t)(tile_base + row * 2);
        uint8_t t_r   = (uint8_t)(t_l + 1);
        uint8_t prop  = (row == 0) ? p_head : p_body;
        int16_t ry    = sy + (int16_t)(row * 8);

        if (!flip_x) {
            set_sprite_tile(oam_l, t_l);
            set_sprite_tile(oam_r, t_r);
        } else {
            set_sprite_tile(oam_l, t_r);
            set_sprite_tile(oam_r, t_l);
        }
        set_sprite_prop(oam_l, prop);
        set_sprite_prop(oam_r, prop);

        if (ry >= 8 && ry < (int16_t)(ACTION_WIN_Y + 16)) {
            move_sprite(oam_l, (uint8_t)sx,       (uint8_t)ry);
            move_sprite(oam_r, (uint8_t)(sx + 8), (uint8_t)ry);
        } else {
            move_sprite(oam_l, 0, 0);
            move_sprite(oam_r, 0, 0);
        }
    }
}

static void place_sprite_8x8(uint8_t oam, uint8_t tile, int16_t wx, int16_t wy, uint8_t cgb_pal) {
    int16_t sx = wx - s_cam_x + 8;
    int16_t sy = wy - s_cam_y + 16;
    if (sx < 0 || sx > 168 || sy < 8 || sy >= (int16_t)(ACTION_WIN_Y + 16)) {
        move_sprite(oam, 0, 0);
        return;
    }
    set_sprite_tile(oam, tile);
    uint8_t prop = (uint8_t)(cgb_pal & 0x07u);
    if (_cpu != CGB_TYPE && (cgb_pal == 4u || cgb_pal == 3u)) prop |= S_PALETTE;
    set_sprite_prop(oam, prop);
    move_sprite(oam, (uint8_t)sx, (uint8_t)sy);
}

static void place_face_overlay(uint8_t oam, uint8_t tile, int16_t wx, int16_t wy,
                               int8_t dy, uint8_t flip_x) {
    if (tile == 0xFFu) {
        move_sprite(oam, 0, 0);
        return;
    }
    int16_t sx = (wx + 4) - s_cam_x + 8;
    int16_t sy = (wy - 7 + dy) - s_cam_y + 16;
    if (sx < 0 || sx > 168 || sy < 8 || sy >= (int16_t)(ACTION_WIN_Y + 16)) {
        move_sprite(oam, 0, 0);
        return;
    }
    set_sprite_tile(oam, tile);
    uint8_t prop = 5u; /* CGB pal 5: Pure White eye-shine + Vivid Red mouth dot */
    if (flip_x) prop |= S_FLIPX;
    if (_cpu != CGB_TYPE) prop |= S_PALETTE; /* DMG OBP1: Pure White eye-shine + soft mouth dot */
    set_sprite_prop(oam, prop);
    move_sprite(oam, (uint8_t)sx, (uint8_t)sy);
}

static void place_elara_side_hair(uint8_t tile, int16_t wx, int16_t wy,
                                  int8_t dy, uint8_t flip_x) {
    if (tile == 0xFFu) {
        move_sprite(OAM_ELARA_HAIR, 0, 0);
        return;
    }
    /* Facing LEFT (flip_x=0): cascade down right side (wx+8); facing RIGHT (flip_x=1): wx+0! */
    int16_t sx = (wx + (flip_x ? 0 : 8)) - s_cam_x + 8;
    int16_t sy = (wy - 7 + 8 + dy) - s_cam_y + 16;
    if (sx < 0 || sx > 168 || sy < 8 || sy >= (int16_t)(ACTION_WIN_Y + 16)) {
        move_sprite(OAM_ELARA_HAIR, 0, 0);
        return;
    }
    set_sprite_tile(OAM_ELARA_HAIR, tile);
    uint8_t prop = 6u; /* CGB pal 6: golden-chestnut curly hair; DMG OBP0 */
    if (flip_x) prop |= S_FLIPX;
    set_sprite_prop(OAM_ELARA_HAIR, prop);
    move_sprite(OAM_ELARA_HAIR, (uint8_t)sx, (uint8_t)sy);
}

/* --------------------------------------------------------------------------
 * Window HUD Renderer (3 tile rows at bottom: WY = 120)
 * -------------------------------------------------------------------------- */
static void win_draw_char(uint8_t x, uint8_t y, char ch) {
    if (x < SCREEN_TILES_X && y < 3) {
        set_win_tile_xy(x, y, ui_tile_for_char(ch));
    }
}

static void win_draw_text(uint8_t x, uint8_t y, const char* txt) {
    while (*txt && x < SCREEN_TILES_X) {
        win_draw_char(x++, y, *txt++);
    }
}

static void win_clear_row(uint8_t y) {
    for (uint8_t x = 0; x < SCREEN_TILES_X; x++) {
        set_win_tile_xy(x, y, TILE_BLANK);
    }
}

static void hud_init_attrs(void) {
    if (_cpu == CGB_TYPE) {
        VBK_REG = 1;
        fill_win_rect(0, 0, 20, 3, 7); /* PAL_HUD */
        /* Ruby-red palette for the 3 vitality hearts on row 0 cols 17..19 */
        set_win_tile_xy(17, 0, 4);
        set_win_tile_xy(18, 0, 4);
        set_win_tile_xy(19, 0, 4);
        VBK_REG = 0;
    }
}

static uint8_t get_facing_target(uint8_t* out_door_idx) {
    int16_t cx = s_px + 8;
    int16_t cy = s_py + 10;
    int8_t rx = 0, ry = 0;
    if (g_state.player_dir == DIR_UP)         ry = -12;
    else if (g_state.player_dir == DIR_DOWN)  ry = 11;
    else if (g_state.player_dir == DIR_LEFT)  rx = -12;
    else                                      rx = 12;

    int16_t fpx = cx + rx;
    int16_t fpy = cy + ry;
    if (fpx < 0 || fpy < 0) return TARGET_NONE;
    uint8_t fx = (uint8_t)(fpx >> 4);
    uint8_t fy = (uint8_t)(fpy >> 4);

    if (g_room.has_elara && g_room.elara_tx == fx && g_room.elara_ty == fy) {
        return TARGET_ELARA;
    }

    for (uint8_t i = 0; i < g_room.prop_count; i++) {
        const RoomProp* p = &g_room.props[i];
        if (fx >= p->tx && fx < (uint8_t)(p->tx + p->w) &&
            fy >= p->ty && fy < (uint8_t)(p->ty + p->h)) {
            return p->target_id;
        }
    }

    for (uint8_t i = 0; i < g_room.inter_count; i++) {
        if (g_room.inters[i].tx == fx && g_room.inters[i].ty == fy) {
            return g_room.inters[i].target_id;
        }
    }

    for (uint8_t i = 0; i < g_room.door_count; i++) {
        if (g_room.doors[i].tx == fx && g_room.doors[i].ty == fy) {
            if (out_door_idx) *out_door_idx = i;
            return (uint8_t)(TARGET_DOOR_0 + i);
        }
    }

    return TARGET_NONE;
}

static void hud_render(void) {
    char buf[22];

    /* Row 0: Room Name (left) + Scene + 3 Vitality Hearts (right) */
    win_clear_row(0);
    rooms_get_name(g_state.room, buf);
    win_draw_text(0, 0, buf);

    /* Scene tag S01..S30 at col 12..14 */
    win_draw_char(12, 0, 'S');
    win_draw_char(13, 0, (char)('0' + (g_state.scene / 10)));
    win_draw_char(14, 0, (char)('0' + (g_state.scene % 10)));

    /* 3 Vitality Hearts (6 half-hearts) at cols 17..19 */
    for (uint8_t i = 0; i < 3; i++) {
        uint8_t base = (uint8_t)(i * 2);
        uint8_t tile;
        if (g_state.hearts >= base + 2) tile = HUD_TILE_HEART_FULL;
        else if (g_state.hearts == base + 1) tile = HUD_TILE_HEART_HALF;
        else tile = HUD_TILE_HEART_EMPTY;
        set_win_tile_xy((uint8_t)(17 + i), 0, tile);
    }

    /* Row 1: Toast OR Contextual Action Prompt OR Controls hint */
    win_clear_row(1);
    if (g_toast_timer > 0) {
        win_draw_text(0, 1, g_toast_buf);
    } else {
        uint8_t target = get_facing_target(NULL);
        if (target != TARGET_NONE) {
            rooms_get_target_prompt(target, buf);
            win_draw_text(0, 1, buf);
        } else {
            win_draw_text(0, 1, "B:DASH  START:MENU");
        }
    }

    /* Row 2: Live Objective */
    win_clear_row(2);
    rooms_get_objective(buf);
    win_draw_text(0, 2, buf);

    s_hud_dirty = 0;
}

/* --------------------------------------------------------------------------
 * Setup / Sync Action Video Mode
 * -------------------------------------------------------------------------- */
static void sync_player_to_tile(void) {
    s_px = (int16_t)g_state.player_tx * META_PX;
    s_py = (int16_t)g_state.player_ty * META_PX;
    s_dash_timer = 0;
    s_knock_timer = 0;
    s_push_timer = 0;
    s_ghost_timer = 0;
    s_elara_ox = 0;
    s_elara_pace_dir = 0;
    s_elara_pace_cd = 60;

    int16_t tx = s_px + 8 - (ACTION_VIEW_W / 2);
    int16_t ty = s_py + 8 - (ACTION_VIEW_H / 2);
    if (tx < 0) tx = 0;
    if (tx > CAM_MAX_X) tx = CAM_MAX_X;
    if (ty < 0) ty = 0;
    if (ty > CAM_MAX_Y) ty = CAM_MAX_Y;
    s_cam_x = tx;
    s_cam_y = ty;
}

static void enter_action_video_mode(void) {
    DISPLAY_OFF;
    HIDE_SPRITES;
    HIDE_WIN;
    hide_all_sprites();

    gfx_load_action_assets();
    sprites_reset_cache();
    rooms_build_active();
    rooms_render_active();

    move_win(7, ACTION_WIN_Y);
    hud_init_attrs();
    hud_render();

    SCX_REG = (uint8_t)s_cam_x;
    SCY_REG = (uint8_t)s_cam_y;
    s_next_scx = (uint8_t)s_cam_x;
    s_next_scy = (uint8_t)s_cam_y;
    s_next_p_frame = K81_FR_DOWN_IDLE;
    s_next_p_suit  = g_state.has_uniform;
    s_next_e_frame = ELARA_FR_DOWN_IDLE0;
    sprites_upload_player(s_next_p_frame, s_next_p_suit);
    if (g_room.has_elara) sprites_upload_elara(s_next_e_frame);

    SPRITES_8x8;
    SHOW_BKG;
    SHOW_SPRITES;
    SHOW_WIN;
    DISPLAY_ON;
}

static void fade_room_transition(uint8_t target_room, uint8_t sx, uint8_t sy, uint8_t sdir) {
    sfx_play(SFX_DOOR);
    /* Quick classic GB fade-out blink */
    BGP_REG = 0xF9u;
    for (uint8_t i = 0; i < 4; i++) wait_vbl_done();
    BGP_REG = 0xFFu;
    for (uint8_t i = 0; i < 4; i++) wait_vbl_done();

    g_state.room = target_room;
    g_state.player_tx = sx;
    g_state.player_ty = sy;
    g_state.player_dir = sdir;
    g_state.entered_rooms |= (uint16_t)(1u << target_room);

    sync_player_to_tile();
    enter_action_video_mode();
}

/* --------------------------------------------------------------------------
 * on_room_entered() — triggers web-version story beats when entering rooms!
 * -------------------------------------------------------------------------- */
static void on_room_entered(uint8_t room_id) {
    g_state.entered_rooms |= (uint16_t)(1u << room_id);

    if (room_id == ROOM_SUBMERGED_CORRIDOR && g_state.scene <= 3) {
        g_state.scene = 4;
        g_state.pending_script = 4;
    } else if (room_id == ROOM_ELEVATOR_SHAFT && g_state.scene <= 6) {
        g_state.scene = 7;
        g_state.pending_script = 7;
    } else if (room_id == ROOM_MAINTENANCE_BAY && g_state.scene <= 7) {
        g_state.scene = 8;
        g_state.pending_script = 8;
    } else if (room_id == ROOM_MAIN_CORRIDOR && g_state.scene <= 9) {
        g_state.scene = 10;
        g_state.pending_script = 10;
    } else if (room_id == ROOM_OBSERVATION_DECK && g_state.scene == 12 && !g_state.shutters_open) {
        set_toast_ram("USE CONSOLE:SHUTTERS", 160);
    } else if (room_id == ROOM_AI_CORE && g_state.scene == 16 && !g_state.ai_core_fixed) {
        g_state.pending_script = 16;
    } else if (room_id == ROOM_SECTOR_7 && g_state.scene == 20) {
        g_state.pending_script = 20;
    } else if (room_id == ROOM_OBSERVATION_DECK && g_state.scene == 21) {
        g_state.pending_script = 21;
    } else if (room_id == ROOM_HIDDEN_TUNNEL && g_state.scene == 25) {
        g_state.pending_script = 25;
    } else if (room_id == ROOM_HIDDEN_TUNNEL && g_state.scene == 28) {
        g_state.pending_script = 28;
    } else if (room_id == ROOM_STASIS_BAY && g_state.scene == 30) {
        set_toast_ram("GO TO POD K-81", 180);
    }
    s_hud_dirty = 1;
}

/* --------------------------------------------------------------------------
 * Forgiving Link's Awakening Feet Collision (10x8 box in lower half of 16x16)
 * -------------------------------------------------------------------------- */
static uint8_t can_stand_at(int16_t px, int16_t py) {
    if (px < 0 || py < 0) return 0;
    uint8_t left  = (uint8_t)((px + 3) >> 4);
    uint8_t right = (uint8_t)((px + 12) >> 4);
    uint8_t top   = (uint8_t)((py + 7) >> 4);
    uint8_t bot   = (uint8_t)((py + 14) >> 4);

    if (!rooms_is_tile_walkable(left, top)) return 0;
    if (!rooms_is_tile_walkable(right, top)) return 0;
    if (!rooms_is_tile_walkable(left, bot)) return 0;
    if (!rooms_is_tile_walkable(right, bot)) return 0;
    return 1;
}

/* Pushable Cargo Crate in Maintenance Bay */
static uint8_t try_push_crate(uint8_t dir) {
    if (g_room.id != ROOM_MAINTENANCE_BAY) return 0;

    int8_t dx = 0, dy = 0;
    if (dir == DIR_UP)         dy = -1;
    else if (dir == DIR_DOWN)  dy = 1;
    else if (dir == DIR_LEFT)  dx = -1;
    else                       dx = 1;

    uint8_t cx = (uint8_t)((s_px + 8 + dx * 9) >> 4);
    uint8_t cy = (uint8_t)((s_py + 11 + dy * 8) >> 4);

    if (cx != g_state.maint_crate_tx || cy != g_state.maint_crate_ty) {
        s_push_timer = 0;
        return 0;
    }

    if (s_push_dir == dir) s_push_timer++;
    else { s_push_dir = dir; s_push_timer = 1; }

    if (s_push_timer >= 10) {
        s_push_timer = 0;
        int8_t ntx = (int8_t)cx + dx;
        int8_t nty = (int8_t)cy + dy;
        if (ntx >= 1 && ntx < ROOM_COLS - 1 && nty >= 2 && nty < ROOM_ROWS - 1 &&
            rooms_is_tile_walkable((uint8_t)ntx, (uint8_t)nty)) {
            g_state.maint_crate_tx = (uint8_t)ntx;
            g_state.maint_crate_ty = (uint8_t)nty;
            s_shake_timer = 8;
            sfx_play(SFX_DOOR);
            rooms_build_active();
            rooms_render_active();
            if (ntx == 6 && nty == 5) {
                sfx_play(SFX_ITEM);
                set_toast_ram("COFFEE LOCKER OPEN!", 180);
            } else {
                set_toast_ram("PUSHED CARGO CRATE", 80);
            }
            s_hud_dirty = 1;
            return 1;
        }
    }
    return 0;
}

/* Check walking into an open or locked doorway */
static uint8_t check_door_walk(int8_t mx, int8_t my) {
    uint8_t ptx = (uint8_t)((s_px + 8) >> 4);
    uint8_t pty = (uint8_t)((s_py + 11) >> 4);

    for (uint8_t i = 0; i < g_room.door_count; i++) {
        const RoomDoor* d = &g_room.doors[i];
        if (ptx != d->trigger_tx || pty != d->trigger_ty) continue;

        uint8_t pushing = 0;
        uint8_t near_edge = 0;
        if (d->dir == DIR_UP && my < 0) {
            pushing = 1;
            near_edge = (s_py <= (int16_t)d->trigger_ty * META_PX + 2) ? 1 : 0;
        } else if (d->dir == DIR_DOWN && my > 0) {
            pushing = 1;
            near_edge = (s_py >= (int16_t)d->trigger_ty * META_PX - 2) ? 1 : 0;
        } else if (d->dir == DIR_LEFT && mx < 0) {
            pushing = 1;
            near_edge = (s_px <= (int16_t)d->trigger_tx * META_PX + 2) ? 1 : 0;
        } else if (d->dir == DIR_RIGHT && mx > 0) {
            pushing = 1;
            near_edge = (s_px >= (int16_t)d->trigger_tx * META_PX - 2) ? 1 : 0;
        }

        if (pushing && near_edge) {
            if (d->locked) {
                sfx_play(SFX_DENY);
                s_shake_timer = 6;
                rooms_show_lock_message(d->lock_msg_id);
                enter_action_video_mode();
            } else {
                uint8_t tr = d->target_room;
                uint8_t sx = d->spawn_tx;
                uint8_t sy = d->spawn_ty;
                uint8_t sd = d->spawn_dir;
                fade_room_transition(tr, sx, sy, sd);
                on_room_entered(tr);
            }
            return 1;
        }
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * Interactive 3x3 Circuit Relay Bypass Puzzle (AI Core Scene 16)
 * Exact port of dark-curly-web/js/main.js lines 448-528!
 * -------------------------------------------------------------------------- */
typedef struct {
    uint8_t type; /* 0 = straight, 1 = elbow */
    uint8_t rot;  /* 0..3 (90 deg clockwise steps) */
} CircuitCell;

/* Port directions: 0=Up, 1=Right, 2=Down, 3=Left */
static uint8_t circuit_port_mask(uint8_t type, uint8_t rot) {
    uint8_t p0, p1;
    if (type == 0) {
        p0 = (uint8_t)((1 + rot) & 3u);
        p1 = (uint8_t)((3 + rot) & 3u);
    } else {
        p0 = (uint8_t)((0 + rot) & 3u);
        p1 = (uint8_t)((1 + rot) & 3u);
    }
    return (uint8_t)((1u << p0) | (1u << p1));
}

static uint8_t evaluate_circuit(const CircuitCell cells[9], uint16_t* powered_mask) {
    uint16_t powered = 0;
    uint8_t queue[9];
    uint8_t qh = 0, qt = 0;

    /* Cell 0 receives power from Left (dir 3) */
    if (circuit_port_mask(cells[0].type, cells[0].rot) & (1u << 3)) {
        powered |= 1u;
        queue[qt++] = 0;
    }

    static const int8_t DR[4] = { -1, 0, 1, 0 };
    static const int8_t DC[4] = { 0, 1, 0, -1 };
    static const uint8_t OPP[4] = { 2, 3, 0, 1 };

    while (qh < qt) {
        uint8_t idx = queue[qh++];
        uint8_t r = idx / 3;
        uint8_t c = idx % 3;
        uint8_t mask = circuit_port_mask(cells[idx].type, cells[idx].rot);

        for (uint8_t d = 0; d < 4; d++) {
            if (!(mask & (1u << d))) continue;
            int8_t nr = (int8_t)r + DR[d];
            int8_t nc = (int8_t)c + DC[d];
            if (nr < 0 || nr > 2 || nc < 0 || nc > 2) continue;
            uint8_t nidx = (uint8_t)(nr * 3 + nc);
            if (powered & (uint16_t)(1u << nidx)) continue;
            if (circuit_port_mask(cells[nidx].type, cells[nidx].rot) & (1u << OPP[d])) {
                powered |= (uint16_t)(1u << nidx);
                queue[qt++] = nidx;
            }
        }
    }

    *powered_mask = powered;
    /* Solved if cell 8 is powered AND exits Right (dir 1) */
    if ((powered & (1u << 8)) && (circuit_port_mask(cells[8].type, cells[8].rot) & (1u << 1))) {
        return 1;
    }
    return 0;
}

static void draw_circuit_cell(uint8_t idx, const CircuitCell* cell, uint8_t is_powered, uint8_t is_selected) {
    uint8_t r = idx / 3;
    uint8_t c = idx % 3;
    uint8_t bx = (uint8_t)(4 + c * 4);
    uint8_t by = (uint8_t)(3 + r * 4);
    uint8_t mask = circuit_port_mask(cell->type, cell->rot);

    uint8_t t_bg = (uint8_t)(TILE_BASE_ACT_BG + 0);
    uint8_t t_h  = (uint8_t)(TILE_BASE_ACT_BG + (is_powered ? 3 : 1));
    uint8_t t_v  = (uint8_t)(TILE_BASE_ACT_BG + (is_powered ? 4 : 2));
    uint8_t t_c  = (uint8_t)(TILE_BASE_ACT_BG + (is_powered ? 6 : 5));
    uint8_t pal  = is_powered ? 1u : (is_selected ? 2u : 0u);

    for (uint8_t dy = 0; dy < 3; dy++) {
        for (uint8_t dx = 0; dx < 3; dx++) {
            uint8_t t = t_bg;
            if (dx == 1 && dy == 1) t = t_c;
            else if (dx == 1 && dy == 0 && (mask & (1u << 0))) t = t_v;
            else if (dx == 2 && dy == 1 && (mask & (1u << 1))) t = t_h;
            else if (dx == 1 && dy == 2 && (mask & (1u << 2))) t = t_v;
            else if (dx == 0 && dy == 1 && (mask & (1u << 3))) t = t_h;

            if (_cpu == CGB_TYPE) {
                VBK_REG = 1;
                set_bkg_tile_xy((uint8_t)(bx + dx), (uint8_t)(by + dy), pal);
                VBK_REG = 0;
            }
            set_bkg_tile_xy((uint8_t)(bx + dx), (uint8_t)(by + dy), t);
        }
    }

    /* Selection indicator brackets at cell corners */
    draw_char_xy((uint8_t)(bx - 1), (uint8_t)(by + 1), is_selected ? '*' : ' ');
}

uint8_t action_run_circuit_puzzle(void) BANKED {
    CircuitCell cells[9] = {
        { 0, 1 }, { 1, 0 }, { 1, 3 },
        { 1, 2 }, { 0, 0 }, { 0, 1 },
        { 1, 1 }, { 0, 1 }, { 1, 0 }
    };

    enter_story_video_mode();
    gfx_load_circuit_tiles();
    clear_rows(0, 17);

    draw_text_line(1, 0, "AI RELAY BYPASS");
    draw_text_line(1, 1, "CONNECT IN TO OUT");
    draw_text_line(0, 4, "IN-");
    draw_text_line(16, 12, "-OUT");
    draw_text_line(0, 15, "A:ROTATE");
    if (g_state.has_multitool) {
        draw_text_line(9, 15, "B:AUTO-SYNC");
    }
    draw_text_line(0, 16, "SELECT:STAND BACK");

    uint8_t cur = 0;
    uint16_t powered = 0;
    uint8_t solved = evaluate_circuit(cells, &powered);

    for (uint8_t i = 0; i < 9; i++) {
        draw_circuit_cell(i, &cells[i], (powered & (uint16_t)(1u << i)) ? 1 : 0, (i == cur) ? 1 : 0);
    }

    wait_for_release(J_A | J_B | J_START | J_SELECT | J_UP | J_DOWN | J_LEFT | J_RIGHT);

    while (!solved) {
        wait_vbl_done();
        uint8_t k = joypad();
        uint8_t redraw = 0;
        uint8_t prev = cur;

        if (k & J_LEFT) {
            if ((cur % 3) > 0) cur--;
            wait_for_release(J_LEFT);
        } else if (k & J_RIGHT) {
            if ((cur % 3) < 2) cur++;
            wait_for_release(J_RIGHT);
        } else if (k & J_UP) {
            if (cur >= 3) cur -= 3;
            wait_for_release(J_UP);
        } else if (k & J_DOWN) {
            if (cur < 6) cur += 3;
            wait_for_release(J_DOWN);
        } else if (k & J_A) {
            cells[cur].rot = (uint8_t)((cells[cur].rot + 1) & 3u);
            sfx_play(SFX_CURSOR);
            redraw = 1;
            wait_for_release(J_A);
        } else if ((k & J_B) && g_state.has_multitool) {
            /* Multi-Tool auto-sync! */
            sfx_play(SFX_ITEM);
            draw_text_line(1, 17, "MULTI-TOOL SYNCED!");
            for (uint8_t f = 0; f < 30; f++) wait_vbl_done();
            return 1;
        } else if (k & J_SELECT) {
            sfx_play(SFX_DENY);
            wait_for_release(J_SELECT);
            return 0;
        }

        if (prev != cur) {
            sfx_play(SFX_CURSOR);
            redraw = 1;
        }

        if (redraw) {
            solved = evaluate_circuit(cells, &powered);
            for (uint8_t i = 0; i < 9; i++) {
                draw_circuit_cell(i, &cells[i], (powered & (uint16_t)(1u << i)) ? 1 : 0, (i == cur) ? 1 : 0);
            }
        }
    }

    sfx_play(SFX_ITEM);
    draw_text_line(2, 17, "CIRCUIT ALIGNED!");
    for (uint8_t f = 0; f < 36; f++) wait_vbl_done();
    return 1;
}

/* --------------------------------------------------------------------------
 * START Menu: Fast-Travel Station Map + Gear & Lore Datapads + Settings
 * -------------------------------------------------------------------------- */
static uint8_t open_map_menu(void) {
    enter_story_video_mode();
    clear_rows(0, 17);
    draw_text_line(2, 0, "STATION MAP");
    draw_text_line(1, 1, "A:TRAVEL  B:BACK");

    uint8_t cur = g_state.room;
    char name_buf[16];

    for (uint8_t r = 0; r < ROOM_COUNT; r++) {
        uint8_t row = (uint8_t)(3 + r);
        uint8_t visited = (g_state.entered_rooms & (uint16_t)(1u << r)) ? 1 : 0;
        draw_char_xy(1, row, (r == cur) ? '*' : ' ');
        if (visited) {
            rooms_get_name(r, name_buf);
            draw_text_line(3, row, name_buf);
            if (r == g_state.room) draw_text_line(14, row, "(HERE)");
        } else {
            draw_text_line(3, row, "LOCKED");
        }
    }

    wait_for_release(J_UP | J_DOWN | J_A | J_B | J_START);
    while (1) {
        wait_vbl_done();
        uint8_t k = joypad();
        if (k & J_UP) {
            draw_char_xy(1, (uint8_t)(3 + cur), ' ');
            cur = (cur == 0) ? (ROOM_COUNT - 1) : (uint8_t)(cur - 1);
            draw_char_xy(1, (uint8_t)(3 + cur), '*');
            sfx_play(SFX_CURSOR);
            wait_for_release(J_UP);
        } else if (k & J_DOWN) {
            draw_char_xy(1, (uint8_t)(3 + cur), ' ');
            cur = (uint8_t)((cur + 1) % ROOM_COUNT);
            draw_char_xy(1, (uint8_t)(3 + cur), '*');
            sfx_play(SFX_CURSOR);
            wait_for_release(J_DOWN);
        } else if (k & (J_B | J_START)) {
            sfx_play(SFX_CURSOR);
            wait_for_release(J_B | J_START);
            return 0;
        } else if (k & J_A) {
            wait_for_release(J_A);
            uint8_t visited = (g_state.entered_rooms & (uint16_t)(1u << cur)) ? 1 : 0;
            if (visited && cur != g_state.room) {
                uint8_t sx, sy, sdir;
                rooms_get_spawn(cur, &sx, &sy, &sdir);
                g_state.pending_room = cur;
                g_state.pending_spawn_tx = sx;
                g_state.pending_spawn_ty = sy;
                g_state.pending_spawn_dir = sdir;
                sfx_play(SFX_CONFIRM);
                return 1;
            } else {
                sfx_play(SFX_DENY);
            }
        }
    }
}

static void open_gear_logs_menu(void) {
    enter_story_video_mode();
    uint8_t cur = 0;

    while (1) {
        clear_rows(0, 17);
        draw_text_line(2, 0, "GEAR AND LOGS");

        draw_text_line(1, 2, g_state.has_uniform   ? "* LEADER JUMPSUIT" : "- NO UNIFORM");
        draw_text_line(1, 3, g_state.has_multitool ? "* MULTI-TOOL"      : "- NO MULTI-TOOL");
        draw_text_line(1, 4, g_state.has_coffee    ? "* OSLO COFFEE"     : "- NO COFFEE");
        draw_text_line(1, 5, g_state.has_map       ? "* PLATFORM MAP"    : "- NO MAP");

        char stat_line[21];
        strcpy(stat_line, "BOND:00  LOGS:0/6");
        stat_line[5]  = (char)('0' + (g_state.elara_bond / 10));
        stat_line[6]  = (char)('0' + (g_state.elara_bond % 10));
        stat_line[14] = (char)('0' + count_bits8(g_state.datapad_bits));
        draw_text_line(1, 7, stat_line);

        draw_text_line(1, 9, "DATAPADS (A:READ):");
        for (uint8_t i = 0; i < 6; i++) {
            uint8_t found = (g_state.datapad_bits & (uint8_t)(1u << i)) ? 1 : 0;
            uint8_t row = (uint8_t)(10 + i);
            draw_char_xy(1, row, (i == cur) ? '*' : ' ');
            char lbuf[18];
            if (found) {
                strcpy(lbuf, "LOG 01 DECRYPTED");
                lbuf[5] = (char)('1' + i);
            } else {
                strcpy(lbuf, "LOG 01 ---");
                lbuf[5] = (char)('1' + i);
            }
            draw_text_line(3, row, lbuf);
        }
        draw_text_line(1, 17, "A:READ   B:BACK");

        wait_for_release(J_UP | J_DOWN | J_A | J_B | J_START);
        while (1) {
            wait_vbl_done();
            uint8_t k = joypad();
            if (k & J_UP) {
                draw_char_xy(1, (uint8_t)(10 + cur), ' ');
                cur = (cur == 0) ? 5 : (uint8_t)(cur - 1);
                draw_char_xy(1, (uint8_t)(10 + cur), '*');
                sfx_play(SFX_CURSOR);
                wait_for_release(J_UP);
            } else if (k & J_DOWN) {
                draw_char_xy(1, (uint8_t)(10 + cur), ' ');
                cur = (uint8_t)((cur + 1) % 6);
                draw_char_xy(1, (uint8_t)(10 + cur), '*');
                sfx_play(SFX_CURSOR);
                wait_for_release(J_DOWN);
            } else if (k & (J_B | J_START)) {
                sfx_play(SFX_CURSOR);
                wait_for_release(J_B | J_START);
                return;
            } else if (k & J_A) {
                wait_for_release(J_A);
                if (g_state.datapad_bits & (uint8_t)(1u << cur)) {
                    sfx_play(SFX_CONFIRM);
                    story_show_datapad(cur);
                    break;
                } else {
                    sfx_play(SFX_DENY);
                }
            }
        }
    }
}

static uint8_t open_pause_menu(void) {
    enter_story_video_mode();
    uint8_t cur = 0;
    uint8_t count = (g_state.room == ROOM_MAINTENANCE_BAY) ? 6 : 5;
    char obj[22];

    while (1) {
        clear_rows(0, 17);
        draw_text_line(3, 0, "AETHELRED OS");
        rooms_get_objective(obj);
        draw_text_line(0, 2, "GOAL:");
        draw_text_line(0, 3, obj);

        draw_text_line(3, 5, "RESUME");
        draw_text_line(3, 6, "STATION MAP");
        draw_text_line(3, 7, "GEAR AND LOGS");
        draw_text_line(3, 8, g_state.sound_muted ? "SOUND: OFF" : "SOUND: ON");
        if (g_state.room == ROOM_MAINTENANCE_BAY) {
            draw_text_line(3, 9,  "RESET CRATE");
            draw_text_line(3, 10, "TITLE SCREEN");
        } else {
            draw_text_line(3, 9,  "TITLE SCREEN");
        }

        draw_char_xy(1, (uint8_t)(5 + cur), '*');
        draw_text_line(1, 15, "A:SELECT  B:RESUME");

        wait_for_release(J_UP | J_DOWN | J_A | J_B | J_START);
        while (1) {
            wait_vbl_done();
            uint8_t k = joypad();
            if (k & J_UP) {
                draw_char_xy(1, (uint8_t)(5 + cur), ' ');
                cur = (cur == 0) ? (uint8_t)(count - 1) : (uint8_t)(cur - 1);
                draw_char_xy(1, (uint8_t)(5 + cur), '*');
                sfx_play(SFX_CURSOR);
                wait_for_release(J_UP);
            } else if (k & J_DOWN) {
                draw_char_xy(1, (uint8_t)(5 + cur), ' ');
                cur = (uint8_t)((cur + 1) % count);
                draw_char_xy(1, (uint8_t)(5 + cur), '*');
                sfx_play(SFX_CURSOR);
                wait_for_release(J_DOWN);
            } else if (k & (J_B | J_START)) {
                sfx_play(SFX_CURSOR);
                wait_for_release(J_B | J_START);
                return 0;
            } else if (k & J_A) {
                sfx_play(SFX_CONFIRM);
                wait_for_release(J_A);
                if (cur == 0) return 0;
                if (cur == 1) {
                    if (open_map_menu()) return 1;
                    break;
                }
                if (cur == 2) {
                    open_gear_logs_menu();
                    break;
                }
                if (cur == 3) {
                    g_state.sound_muted = !g_state.sound_muted;
                    draw_text_line(3, 8, g_state.sound_muted ? "SOUND: OFF" : "SOUND: ON ");
                    if (!g_state.sound_muted) sfx_play(SFX_CONFIRM);
                    continue;
                }
                if (g_state.room == ROOM_MAINTENANCE_BAY && cur == 4) {
                    g_state.maint_crate_tx = 7;
                    g_state.maint_crate_ty = 4;
                    set_toast_ram("CRATE RESET", 90);
                    return 0;
                }
                /* Title screen / restart */
                g_state.pending_restart = 1;
                return 1;
            }
        }
    }
}

/* --------------------------------------------------------------------------
 * Debug Quick-Jump Menu (accessible from Title Screen via SELECT)
 * Allows instant testing of any action sequence / puzzle / climax!
 * -------------------------------------------------------------------------- */
void action_open_debug_menu(void) BANKED {
    static const char* const LABELS[8] = {
        "1.STASIS BAY (SC02)",
        "2.STEAM VALVES(S04)",
        "3.ELEV SHAFT (SC07)",
        "4.CRATE/COFFEE(S08)",
        "5.ELARA/OBS  (SC10)",
        "6.AI CIRCUIT (SC16)",
        "7.FUSION CORE(SC26)",
        "8.CLIMAX     (SC28)"
    };
    enter_story_video_mode();
    clear_rows(0, 17);
    draw_text_line(2, 0, "CHAPTER JUMP");
    for (uint8_t i = 0; i < 8; i++) {
        draw_text_line(1, (uint8_t)(3 + i), LABELS[i]);
    }
    draw_text_line(1, 15, "A:JUMP  B:CANCEL");

    uint8_t cur = 0;
    draw_char_xy(0, 3, '*');

    wait_for_release(J_UP | J_DOWN | J_A | J_B | J_SELECT);
    while (1) {
        wait_vbl_done();
        uint8_t k = joypad();
        if (k & J_UP) {
            draw_char_xy(0, (uint8_t)(3 + cur), ' ');
            cur = (cur == 0) ? 7 : (uint8_t)(cur - 1);
            draw_char_xy(0, (uint8_t)(3 + cur), '*');
            sfx_play(SFX_CURSOR);
            wait_for_release(J_UP);
        } else if (k & J_DOWN) {
            draw_char_xy(0, (uint8_t)(3 + cur), ' ');
            cur = (uint8_t)((cur + 1) % 8);
            draw_char_xy(0, (uint8_t)(3 + cur), '*');
            sfx_play(SFX_CURSOR);
            wait_for_release(J_DOWN);
        } else if (k & J_B) {
            wait_for_release(J_B);
            return;
        } else if (k & J_A) {
            wait_for_release(J_A);
            state_init_new_game();
            g_state.inside_pod = 0;
            switch (cur) {
                case 0: g_state.scene = 2; g_state.room = ROOM_STASIS_BAY; g_state.player_tx = 4; g_state.player_ty = 6; break;
                case 1: g_state.scene = 4; g_state.room = ROOM_SUBMERGED_CORRIDOR; g_state.player_tx = 2; g_state.player_ty = 6; g_state.entered_rooms |= (1u << ROOM_SUBMERGED_CORRIDOR); break;
                case 2: g_state.scene = 7; g_state.room = ROOM_ELEVATOR_SHAFT; g_state.player_tx = 7; g_state.player_ty = 8; g_state.elevator_unlocked = 1; g_state.entered_rooms |= (1u << ROOM_ELEVATOR_SHAFT); break;
                case 3: g_state.scene = 8; g_state.room = ROOM_MAINTENANCE_BAY; g_state.player_tx = 2; g_state.player_ty = 6; g_state.elevator_unlocked = 1; g_state.shaft_breaker = 1; g_state.entered_rooms |= (1u << ROOM_MAINTENANCE_BAY); break;
                case 4: g_state.scene = 10; g_state.room = ROOM_MAIN_CORRIDOR; g_state.player_tx = 3; g_state.player_ty = 6; g_state.has_uniform = 1; g_state.has_multitool = 1; g_state.has_coffee = 1; g_state.entered_rooms |= 0x1Fu; break;
                case 5: g_state.scene = 16; g_state.room = ROOM_AI_CORE; g_state.player_tx = 2; g_state.player_ty = 6; g_state.has_uniform = 1; g_state.has_multitool = 1; g_state.has_coffee = 1; g_state.shutters_open = 1; g_state.ai_core_unlocked = 1; g_state.entered_rooms |= 0x7Fu; break;
                case 6: g_state.scene = 26; g_state.room = ROOM_SECTOR_7; g_state.player_tx = 7; g_state.player_ty = 3; g_state.has_uniform = 1; g_state.has_multitool = 1; g_state.has_coffee = 1; g_state.shutters_open = 1; g_state.ai_core_unlocked = 1; g_state.ai_core_fixed = 1; g_state.shared_coffee = 1; g_state.elara_bond = 6; g_state.entered_rooms |= 0x1FFu; break;
                case 7: g_state.scene = 28; g_state.room = ROOM_HIDDEN_TUNNEL; g_state.player_tx = 4; g_state.player_ty = 5; g_state.has_uniform = 1; g_state.has_multitool = 1; g_state.has_coffee = 1; g_state.shutters_open = 1; g_state.ai_core_unlocked = 1; g_state.ai_core_fixed = 1; g_state.reactor_stabilized = 1; g_state.shared_coffee = 1; g_state.elara_bond = 8; g_state.entered_rooms |= 0x1FFu; break;
            }
            g_state.pending_script = 0;
            return;
        }
    }
}

/* --------------------------------------------------------------------------
 * Render all animated OAM sprites (16x24 Manga K-81 & Elara, Beacon, Hazards)
 * -------------------------------------------------------------------------- */
static void update_and_render_sprites(void) {
    /* 1. Player K-81 — 4-phase knee-bending walk, anime sclera overlay, blink, dash, tool swing */
    uint8_t p_flip = (g_state.player_dir == DIR_LEFT) ? 1u : 0u;
    uint8_t p_frame = K81_FR_DOWN_IDLE;
    uint8_t p_face  = 0xFFu;
    int8_t  p_fdy   = 0;

    if (s_action_timer > 0) {
        if (g_state.player_dir == DIR_DOWN)      { p_frame = K81_FR_DOWN_ACT; p_face = SPR_FACE_K81_DOWN; }
        else if (g_state.player_dir == DIR_UP)   { p_frame = K81_FR_UP_ACT; }
        else                                     { p_frame = K81_FR_SIDE_ACT; p_face = SPR_FACE_K81_SIDE; p_fdy = 1; }
    } else if (s_dash_timer > 0) {
        if (g_state.player_dir == DIR_LEFT || g_state.player_dir == DIR_RIGHT) {
            p_frame = K81_FR_SIDE_DASH;
            p_face  = SPR_FACE_K81_SIDE;
            p_fdy   = 1;
        } else if (g_state.player_dir == DIR_UP) {
            p_frame = ((s_tick >> 2) & 1u) ? K81_FR_UP_W0 : K81_FR_UP_W2;
        } else {
            p_frame = ((s_tick >> 2) & 1u) ? K81_FR_DOWN_W0 : K81_FR_DOWN_W2;
            p_face  = SPR_FACE_K81_DOWN;
            p_fdy   = 1;
        }
    } else if (s_walk_timer > 0) {
        uint8_t stride = (uint8_t)((s_walk_timer / (g_state.has_uniform ? 5u : 6u)) & 3u);
        if (g_state.player_dir == DIR_DOWN) {
            p_face = SPR_FACE_K81_DOWN;
            if (stride == 0)      { p_frame = K81_FR_DOWN_W0; p_fdy = 1; }
            else if (stride == 2) { p_frame = K81_FR_DOWN_W2; p_fdy = 1; }
            else                  { p_frame = K81_FR_DOWN_IDLE; }
        } else if (g_state.player_dir == DIR_UP) {
            if (stride == 0)      p_frame = K81_FR_UP_W0;
            else if (stride == 2) p_frame = K81_FR_UP_W2;
            else                  p_frame = K81_FR_UP_IDLE;
        } else {
            p_face = SPR_FACE_K81_SIDE;
            if (stride == 0)      { p_frame = K81_FR_SIDE_W0; p_fdy = 1; }
            else if (stride == 1) { p_frame = K81_FR_SIDE_W1; }
            else if (stride == 2) { p_frame = K81_FR_SIDE_W2; p_fdy = 1; }
            else                  { p_frame = K81_FR_SIDE_W3; }
        }
    } else {
        uint8_t blink = ((s_tick & 0x7Fu) >= 122u) ? 1u : 0u;
        if (g_state.player_dir == DIR_DOWN) {
            p_frame = blink ? K81_FR_DOWN_BLINK : K81_FR_DOWN_IDLE;
            p_face  = blink ? 0xFFu : SPR_FACE_K81_DOWN;
        } else if (g_state.player_dir == DIR_UP) {
            p_frame = K81_FR_UP_IDLE;
        } else {
            p_frame = blink ? K81_FR_SIDE_BLINK : K81_FR_SIDE_IDLE;
            p_face  = blink ? 0xFFu : SPR_FACE_K81_SIDE;
        }
    }

    if (!g_state.inside_pod && (s_invuln_timer == 0 || ((s_tick >> 2) & 1u) != 0)) {
        s_next_p_frame = p_frame;
        s_next_p_suit  = g_state.has_uniform;
        uint8_t body_pal = g_state.has_uniform ? 1u : 0u;
        place_face_overlay(OAM_PLAYER_FACE, p_face, s_px, s_py, p_fdy, p_flip);
        place_sprite_16x24(OAM_PLAYER, SPR_PLAYER_BASE, s_px, s_py, p_flip, 7u, body_pal);
    } else {
        move_sprite(OAM_PLAYER_FACE, 0, 0);
        for (uint8_t i = 0; i < 6; i++) move_sprite((uint8_t)(OAM_PLAYER + i), 0, 0);
    }

    /* 2. Pegasus Dash Afterimage Ghost (reuses K-81's active leaning silhouette!) */
    if (s_ghost_timer > 0) {
        s_ghost_timer--;
        place_sprite_16x24(OAM_GHOST, SPR_PLAYER_BASE, s_ghost_x, s_ghost_y, p_flip, 4u, 4u);
    } else {
        for (uint8_t i = 0; i < 6; i++) move_sprite((uint8_t)(OAM_GHOST + i), 0, 0);
    }

    /* 3. Elara NPC (visibly curly hair, anime eyes + red mouth dot, knee-bending pacing & welder!) */
    if (g_room.has_elara) {
        int16_t base_ex = (int16_t)g_room.elara_tx * META_PX;
        int16_t ey      = (int16_t)g_room.elara_ty * META_PX;
        int16_t ex      = base_ex + s_elara_ox;
        int16_t dx      = s_px - ex;
        int16_t dy      = s_py - ey;
        uint8_t near_p  = (dx > -34 && dx < 34 && dy > -34 && dy < 34) ? 1u : 0u;

        uint8_t e_frame = ELARA_FR_DOWN_IDLE0;
        uint8_t e_face  = 0xFFu;
        uint8_t e_hair  = 0xFFu;
        int8_t  e_fdy   = 0;
        uint8_t e_flip  = 0;
        uint8_t pacing  = 0;

        /* Gentle in-place patrol (within +/-6px of her station) when not welding & player isn't close */
        if (!g_room.elara_welder && !near_p) {
            if (s_elara_pace_dir == 0) {
                if (s_elara_pace_cd > 0) {
                    s_elara_pace_cd--;
                } else {
                    s_elara_pace_dir = (s_elara_ox >= 0) ? -1 : 1;
                }
            } else {
                pacing = 1;
                if ((s_tick & 3u) == 0u) {
                    s_elara_ox += s_elara_pace_dir;
                    if (s_elara_ox >= 6 || s_elara_ox <= -6) {
                        s_elara_pace_dir = 0;
                        s_elara_pace_cd  = 75;
                    }
                }
            }
        } else {
            s_elara_pace_dir = 0;
            s_elara_pace_cd  = 45;
        }

        ex = base_ex + s_elara_ox;

        if (pacing) {
            uint8_t stride = (uint8_t)((s_tick >> 3) & 3u);
            e_flip = (s_elara_pace_dir > 0) ? 1u : 0u;
            e_face = SPR_FACE_ELARA_SIDE;
            e_hair = (stride == 1 || stride == 2) ? SPR_HAIR_ELARA_1 : SPR_HAIR_ELARA_0;
            if (stride == 0)      { e_frame = ELARA_FR_SIDE_W0; e_fdy = 1; }
            else if (stride == 1) { e_frame = ELARA_FR_SIDE_W1; }
            else if (stride == 2) { e_frame = ELARA_FR_SIDE_W2; e_fdy = 1; }
            else                  { e_frame = ELARA_FR_SIDE_W3; }
        } else {
            uint8_t dir = g_room.elara_dir;
            if (near_p) {
                int16_t adx = (dx < 0) ? -dx : dx;
                int16_t ady = (dy < 0) ? -dy : dy;
                if (adx > ady) dir = (dx > 0) ? DIR_RIGHT : DIR_LEFT;
                else           dir = (dy > 0) ? DIR_DOWN  : DIR_UP;
            }
            uint8_t phase = (uint8_t)((s_tick >> 4) & 15u);

            if (g_room.elara_welder && (dir == DIR_LEFT || dir == DIR_RIGHT)) {
                uint8_t wf = (uint8_t)((s_tick >> 3) & 1u);
                e_frame = wf ? ELARA_FR_SIDE_WELDER1 : ELARA_FR_SIDE_WELDER0;
                e_flip  = (dir == DIR_RIGHT) ? 1u : 0u;
                e_face  = SPR_FACE_ELARA_SIDE;
                e_hair  = wf ? SPR_HAIR_ELARA_1 : SPR_HAIR_ELARA_0;
            } else if (dir == DIR_LEFT || dir == DIR_RIGHT) {
                e_frame = (phase >= 13) ? ELARA_FR_SIDE_IDLE1 : ELARA_FR_SIDE_IDLE0;
                e_flip  = (dir == DIR_RIGHT) ? 1u : 0u;
                e_face  = SPR_FACE_ELARA_SIDE;
                e_hair  = (phase >= 13) ? SPR_HAIR_ELARA_1 : SPR_HAIR_ELARA_0;
            } else if (dir == DIR_UP) {
                e_frame = (phase >= 12) ? ELARA_FR_UP_IDLE1 : ELARA_FR_UP_IDLE0;
            } else {
                if (phase == 6 || phase == 14) {
                    e_frame = ELARA_FR_DOWN_BLINK;
                    e_face  = SPR_FACE_ELARA_DBLNK;
                } else if (phase == 15) {
                    e_frame = ELARA_FR_DOWN_GESTURE;
                    e_face  = SPR_FACE_ELARA_DOWN;
                } else if (phase & 2u) {
                    e_frame = ELARA_FR_DOWN_IDLE1;
                    e_face  = SPR_FACE_ELARA_DOWN;
                } else {
                    e_frame = ELARA_FR_DOWN_IDLE0;
                    e_face  = SPR_FACE_ELARA_DOWN;
                }
            }
        }

        s_next_e_frame = e_frame;
        place_face_overlay(OAM_ELARA_FACE, e_face, ex, ey, e_fdy, e_flip);
        place_elara_side_hair(e_hair, ex, ey, e_fdy, e_flip);
        place_sprite_16x24(OAM_ELARA, SPR_ELARA_BASE, ex, ey, e_flip, 6u, 2u);
    } else {
        move_sprite(OAM_ELARA_FACE, 0, 0);
        move_sprite(OAM_ELARA_HAIR, 0, 0);
        for (uint8_t i = 0; i < 6; i++) move_sprite((uint8_t)(OAM_ELARA + i), 0, 0);
    }

    /* 4. Bouncing Objective Beacon Arrow (sits neatly above tall 16x24 NPCs!) */
    if (g_room.beacon_active) {
        static const int8_t BOUNCE[8] = { 0, -1, -2, -3, -3, -2, -1, 0 };
        int16_t bx = (int16_t)g_room.beacon_tx * META_PX + 4;
        uint8_t over_elara = (g_room.has_elara &&
                              g_room.beacon_tx == g_room.elara_tx &&
                              g_room.beacon_ty == g_room.elara_ty) ? 1u : 0u;
        int16_t by = (int16_t)g_room.beacon_ty * META_PX - (over_elara ? 14 : 6) + BOUNCE[(s_tick >> 2) & 7u];
        if (by < 2) by = 2;
        place_sprite_8x8(OAM_BEACON, SPR_BEACON_TILE, bx, by, 3u);
    } else {
        move_sprite(OAM_BEACON, 0, 0);
    }

    /* 5. Action Tool-Swing Spark */
    if (s_action_timer > 0) {
        s_action_timer--;
        int8_t rx = 0, ry = 0;
        if (g_state.player_dir == DIR_UP)         ry = -10;
        else if (g_state.player_dir == DIR_DOWN)  ry = 12;
        else if (g_state.player_dir == DIR_LEFT)  rx = -10;
        else                                      rx = 12;
        uint8_t st = (s_action_timer > 6) ? SPR_SPARK_0 : SPR_SPARK_1;
        place_sprite_8x8(OAM_SPARK, st, s_px + 4 + rx, s_py + 4 + ry, 3u);
    } else {
        move_sprite(OAM_SPARK, 0, 0);
    }

    /* 6. Timed Dungeon Hazards (Steam Vents & Electric Floor Arc) */
    for (uint8_t i = 0; i < 2; i++) {
        uint8_t oam = (uint8_t)(OAM_HAZARD0 + i * 2);
        if (i >= g_room.hazard_count) {
            move_sprite(oam, 0, 0);
            move_sprite((uint8_t)(oam + 1), 0, 0);
            continue;
        }
        const RoomHazard* hz = &g_room.hazards[i];
        uint8_t phase = (uint8_t)((s_tick + hz->offset) % hz->period);
        uint8_t warn_start = (uint8_t)(hz->period - 85);
        uint8_t act_start  = (uint8_t)(hz->period - 52);

        int16_t hx = (int16_t)hz->tx * META_PX;
        int16_t hy = (int16_t)hz->ty * META_PX;

        if (phase >= act_start) {
            /* Active hazard! Animated rising steam or crackling electric arc! */
            uint8_t anim = (uint8_t)((s_tick >> 2) & 1u);
            uint8_t tile = (hz->type == 1) ? (uint8_t)(SPR_ARC_0 + anim) : (uint8_t)(SPR_STEAM_0 + anim);
            uint8_t pal  = (hz->type == 1) ? 5u : 4u;
            int8_t rise = (int8_t)((s_tick & 7u));
            place_sprite_8x8(oam,     tile, hx + 2, hy + 4 - rise, pal);
            place_sprite_8x8(oam + 1, tile, hx + 7, hy + 8 - (rise >> 1), pal);

            /* Hitbox check — B Pegasus Dash gives full invulnerability! */
            if (s_dash_timer == 0 && s_invuln_timer == 0) {
                int16_t dpx = (s_px + 8) - (hx + 8);
                int16_t dpy = (s_py + 10) - (hy + 8);
                if (dpx > -11 && dpx < 11 && dpy > -11 && dpy < 11) {
                    if (g_state.hearts > 1) g_state.hearts--;
                    s_invuln_timer = 65;
                    s_shake_timer = 14;
                    s_flash_timer = 10;
                    gfx_flash_alert_palette(1);
                    s_knock_vx = (dpx < 0) ? -3 : 3;
                    s_knock_vy = (dpy < 0) ? -2 : 2;
                    s_knock_timer = 10;
                    sfx_play(SFX_HURT);
                    set_toast_ram(hz->type == 1 ? "ARC! USE B TO DASH!" : "STEAM! B TO DASH!", 120);
                    s_hud_dirty = 1;
                }
            }
        } else if (phase >= warn_start && ((s_tick >> 2) & 1u)) {
            /* Telegraph warning pulse before eruption! */
            place_sprite_8x8(oam, SPR_SPARK_1, hx + 4, hy + 4, 3u);
            move_sprite((uint8_t)(oam + 1), 0, 0);
        } else {
            move_sprite(oam, 0, 0);
            move_sprite((uint8_t)(oam + 1), 0, 0);
        }
    }
}

/* --------------------------------------------------------------------------
 * Main Action Exploration Loop
 * Runs at 60fps until a pending story script, circuit, gameover, ending, or
 * restart hands control back to main_gb.c!
 * -------------------------------------------------------------------------- */
void action_run_loop(void) BANKED {
    sync_player_to_tile();
    s_prev_keys = joypad();
    s_last_facing_target = TARGET_NONE;
    s_hud_dirty = 1;
    enter_action_video_mode();

    while (1) {
        wait_vbl_done();
        /* Commit scroll, dynamic sprite VRAM tiles, and HUD strictly in VBlank (zero scanline tearing!) */
        SCX_REG = s_next_scx;
        SCY_REG = s_next_scy;
        sprites_upload_player(s_next_p_frame, s_next_p_suit);
        if (g_room.has_elara) {
            sprites_upload_elara(s_next_e_frame);
        }
        if (s_hud_dirty) {
            hud_render();
        }
        s_tick++;

        if ((s_tick % 60u) == 0u) {
            g_state.play_seconds++;
        }

        if (s_dash_cd > 0) s_dash_cd--;
        if (s_invuln_timer > 0) s_invuln_timer--;
        if (s_shake_timer > 0) s_shake_timer--;
        if (s_flash_timer > 0) {
            s_flash_timer--;
            if (s_flash_timer == 0) gfx_flash_alert_palette(0);
        }
        if (g_toast_timer > 0) {
            g_toast_timer--;
            if (g_toast_timer == 0) s_hud_dirty = 1;
        }

        /* Handle pending handoffs from story/map/menus immediately */
        if (g_state.pending_restart || g_state.pending_gameover || g_state.pending_ending) {
            hide_all_sprites();
            return;
        }
        if (g_state.pending_room != 0xFFu) {
            uint8_t tr = g_state.pending_room;
            uint8_t sx = g_state.pending_spawn_tx;
            uint8_t sy = g_state.pending_spawn_ty;
            uint8_t sd = g_state.pending_spawn_dir;
            g_state.pending_room = 0xFFu;
            fade_room_transition(tr, sx, sy, sd);
            on_room_entered(tr);
        }
        if (g_state.pending_script != 0 || g_state.pending_circuit != 0) {
            hide_all_sprites();
            return;
        }

        uint8_t keys = joypad();
        uint8_t pressed = (uint8_t)(keys & ~s_prev_keys);
        s_prev_keys = keys;

        /* START: Pause / Fast-Travel Map / Gear & Logs Menu */
        if (pressed & J_START) {
            sfx_play(SFX_CURSOR);
            open_pause_menu();
            if (g_state.pending_restart) {
                hide_all_sprites();
                return;
            }
            if (g_state.pending_room != 0xFFu) {
                continue;
            }
            enter_action_video_mode();
            s_prev_keys = joypad();
            continue;
        }

        /* B: Pegasus Dash Burst! */
        if ((pressed & J_B) && s_dash_cd == 0 && s_dash_timer == 0) {
            int8_t dx = 0, dy = 0;
            if (keys & J_LEFT)       dx = -1;
            else if (keys & J_RIGHT) dx = 1;
            if (keys & J_UP)         dy = -1;
            else if (keys & J_DOWN)  dy = 1;

            if (dx == 0 && dy == 0) {
                if (g_state.player_dir == DIR_LEFT)       dx = -1;
                else if (g_state.player_dir == DIR_RIGHT) dx = 1;
                else if (g_state.player_dir == DIR_UP)    dy = -1;
                else                                      dy = 1;
            }
            s_dash_dx = dx;
            s_dash_dy = dy;
            s_dash_timer = 11;
            s_dash_cd = 28;
            s_ghost_x = s_px;
            s_ghost_y = s_py;
            s_ghost_timer = 9;
            sfx_play(SFX_DASH);
        }

        /* A: Action / Interact / Tool Swing! */
        if (pressed & J_A) {
            s_action_timer = 12;
            uint8_t door_idx = 0;
            uint8_t target = get_facing_target(&door_idx);
            if (target == TARGET_NONE) {
                sfx_play(SFX_BLIP);
            } else if (target >= TARGET_DOOR_0 && target <= TARGET_DOOR_3) {
                const RoomDoor* d = &g_room.doors[door_idx];
                if (d->locked) {
                    sfx_play(SFX_DENY);
                    s_shake_timer = 6;
                    rooms_show_lock_message(d->lock_msg_id);
                    enter_action_video_mode();
                } else {
                    uint8_t tr = d->target_room;
                    uint8_t sx = d->spawn_tx;
                    uint8_t sy = d->spawn_ty;
                    uint8_t sd = d->spawn_dir;
                    fade_room_transition(tr, sx, sy, sd);
                    on_room_entered(tr);
                }
                s_prev_keys = joypad();
                continue;
            } else {
                s_shake_timer = 4;
                sfx_play(SFX_CONFIRM);
                story_handle_interaction(target);
                if (g_state.pending_script != 0 || g_state.pending_circuit != 0 ||
                    g_state.pending_gameover != 0 || g_state.pending_ending != 0 ||
                    g_state.pending_room != 0xFFu) {
                    continue;
                }
                enter_action_video_mode();
                s_prev_keys = joypad();
                continue;
            }
        }

        /* Compute movement delta */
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
            /* Uniform gives snappy 1.5 px/frame speed; cryo suit is 1 px/frame */
            int8_t spd = (g_state.has_uniform && (s_tick & 1u)) ? 2 : 1;
            if (keys & J_LEFT)       { mx = (int8_t)-spd; g_state.player_dir = DIR_LEFT; }
            else if (keys & J_RIGHT) { mx = spd;          g_state.player_dir = DIR_RIGHT; }
            if (keys & J_UP)         { my = (int8_t)-spd; g_state.player_dir = DIR_UP; }
            else if (keys & J_DOWN)  { my = spd;          g_state.player_dir = DIR_DOWN; }

            if (mx != 0 || my != 0) {
                s_walk_timer++;
                if ((s_walk_timer & 15u) == 1u) sfx_play(SFX_STEP);
            } else {
                s_walk_timer = 0;
                s_push_timer = 0;
            }
        }

        /* Axis-separated collision with Link's Awakening corner-nudge! */
        if (mx != 0 || my != 0) {
            uint8_t blocked = 0;
            if (mx != 0) {
                if (can_stand_at(s_px + mx, s_py)) {
                    s_px += mx;
                } else if (can_stand_at(s_px + mx, s_py + 4)) {
                    s_py += 1;
                } else if (can_stand_at(s_px + mx, s_py - 4)) {
                    s_py -= 1;
                } else {
                    blocked = 1;
                }
            }
            if (my != 0) {
                if (can_stand_at(s_px, s_py + my)) {
                    s_py += my;
                } else if (can_stand_at(s_px + 4, s_py + my)) {
                    s_px += 1;
                } else if (can_stand_at(s_px - 4, s_py + my)) {
                    s_px -= 1;
                } else {
                    blocked = 1;
                }
            }

            if (blocked && s_dash_timer == 0 && s_knock_timer == 0) {
                try_push_crate(g_state.player_dir);
            }

            g_state.player_tx = (uint8_t)((s_px + 8) >> 4);
            g_state.player_ty = (uint8_t)((s_py + 11) >> 4);

            /* Check doorways */
            if (check_door_walk(mx, my)) {
                s_prev_keys = joypad();
                continue;
            }

            /* Elevator shaft: stepping onto top powered hatch enters Maintenance Bay! */
            if (g_room.id == ROOM_ELEVATOR_SHAFT && g_state.shaft_breaker &&
                g_state.player_tx == 7 && g_state.player_ty <= 2) {
                fade_room_transition(ROOM_MAINTENANCE_BAY, 2, 6, DIR_RIGHT);
                on_room_entered(ROOM_MAINTENANCE_BAY);
                s_prev_keys = joypad();
                continue;
            }

            /* Auto-pickup Datapads & Medkit when walked over */
            for (uint8_t i = 0; i < g_room.prop_count; i++) {
                const RoomProp* p = &g_room.props[i];
                if (!(p->flags & PROP_PICKUP)) continue;
                if (g_state.player_tx == p->tx && g_state.player_ty == p->ty) {
                    story_handle_interaction(p->target_id);
                    enter_action_video_mode();
                    s_prev_keys = joypad();
                    break;
                }
            }
        }

        /* Smooth camera follow */
        int16_t target_cx = s_px + 8 - (ACTION_VIEW_W / 2);
        int16_t target_cy = s_py + 8 - (ACTION_VIEW_H / 2);
        if (target_cx < 0) target_cx = 0;
        if (target_cx > CAM_MAX_X) target_cx = CAM_MAX_X;
        if (target_cy < 0) target_cy = 0;
        if (target_cy > CAM_MAX_Y) target_cy = CAM_MAX_Y;

        if (s_cam_x < target_cx) s_cam_x += ((target_cx - s_cam_x + 3) >> 2);
        else if (s_cam_x > target_cx) s_cam_x -= ((s_cam_x - target_cx + 3) >> 2);

        if (s_cam_y < target_cy) s_cam_y += ((target_cy - s_cam_y + 3) >> 2);
        else if (s_cam_y > target_cy) s_cam_y -= ((s_cam_y - target_cy + 3) >> 2);

        int8_t shx = 0, shy = 0;
        if (s_shake_timer > 0) {
            shx = (s_shake_timer & 1u) ? 2 : -2;
            shy = (s_shake_timer & 2u) ? 1 : -1;
        }
        s_next_scx = (uint8_t)(s_cam_x + shx);
        s_next_scy = (uint8_t)(s_cam_y + shy);

        /* Render sprites & hazards into OAM shadow buffer (DMA'd cleanly next VBlank) */
        update_and_render_sprites();

        /* Mark HUD dirty when facing target changes (flushed in VBlank) */
        uint8_t cur_face = get_facing_target(NULL);
        if (cur_face != s_last_facing_target) {
            s_last_facing_target = cur_face;
            s_hud_dirty = 1;
        }
    }
}
