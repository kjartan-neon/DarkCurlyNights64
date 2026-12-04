/* ==========================================================================
 * DarkCurlyNights64 — Game Boy Room Builder, Collision & Objectives
 * src/gb/rooms_gb.c
 *
 * FOR JUNIOR DEVELOPERS — HOW ROOMS ARE BUILT ON GAME BOY:
 * --------------------------------------------------------
 * Just like `src/c64/c64_rooms.c`, this module dynamically constructs ONLY
 * the currently active room (`g_room`) into WRAM whenever K-81 enters a room
 * or flips a puzzle state.
 *   1. `make_base_grid()` lays down the 15x12 wall border & floor checkerboard.
 *   2. `draw_conduit_path()` paints glowing floor wires connecting valves/pylons
 *      to doors so players can visually trace what each switch powers!
 *   3. `add_prop()` / `add_door()` populate interactive objects & exits based
 *      on live progression flags in `g_state`.
 *   4. `gfx_render_active_room()` (in `gfx_action_gb.c`) then stamps every
 *      metatile into the 32x32 Game Boy BG tilemap + CGB palette attributes.
 * ========================================================================== */
#pragma bank 255

#include <gb/gb.h>
#include <stdint.h>
#include <string.h>
#include "game_state_gb.h"

/* Helper to set a base grid cell */
static void grid_set(uint8_t tx, uint8_t ty, uint8_t mt) {
    if (tx < ROOM_COLS && ty < ROOM_ROWS) {
        g_room.grid[(uint8_t)(ty * ROOM_COLS + tx)] = mt;
    }
}

static uint8_t grid_get(uint8_t tx, uint8_t ty) {
    if (tx >= ROOM_COLS || ty >= ROOM_ROWS) return MT_WALL_TOP;
    return g_room.grid[(uint8_t)(ty * ROOM_COLS + tx)];
}

static void make_base_grid(uint8_t floor_a, uint8_t floor_b, uint8_t wall_north) {
    for (uint8_t r = 0; r < ROOM_ROWS; r++) {
        for (uint8_t c = 0; c < ROOM_COLS; c++) {
            uint8_t mt;
            if (r == 0 && c == 0) mt = MT_WALL_NW;
            else if (r == 0 && c == ROOM_COLS - 1) mt = MT_WALL_NE;
            else if (r == ROOM_ROWS - 1 && c == 0) mt = MT_WALL_SW;
            else if (r == ROOM_ROWS - 1 && c == ROOM_COLS - 1) mt = MT_WALL_SE;
            else if (r == 0) mt = MT_WALL_TOP;
            else if (r == 1 && c == 0) mt = MT_WALL_W;
            else if (r == 1 && c == ROOM_COLS - 1) mt = MT_WALL_E;
            else if (r == 1) mt = wall_north;
            else if (r == ROOM_ROWS - 1) mt = MT_WALL_S;
            else if (c == 0) mt = MT_WALL_W;
            else if (c == ROOM_COLS - 1) mt = MT_WALL_E;
            else mt = (((r + c) & 1u) == 0u) ? floor_a : floor_b;
            grid_set(c, r, mt);
        }
    }
}

/* Draw a recessed L-shaped floor conduit on empty floor tiles only */
static void draw_conduit_path(uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2, uint8_t active) {
    uint8_t mt = active ? MT_CONDUIT_ON : MT_CONDUIT_OFF;
    uint8_t y = y1;
    while (y != y2) {
        uint8_t cur = grid_get(x1, y);
        if (cur == MT_GRATE || cur == MT_GRATE_ALT || cur == MT_DRY_FLOOR ||
            cur == MT_DRY_FLOOR_ALT || cur == MT_REACTOR_FLOOR || cur == MT_CONDUIT_OFF) {
            grid_set(x1, y, mt);
        }
        if (y < y2) y++;
        else y--;
    }
    uint8_t x = x1;
    while (x != x2) {
        uint8_t cur = grid_get(x, y2);
        if (cur == MT_GRATE || cur == MT_GRATE_ALT || cur == MT_DRY_FLOOR ||
            cur == MT_DRY_FLOOR_ALT || cur == MT_REACTOR_FLOOR || cur == MT_CONDUIT_OFF) {
            grid_set(x, y2, mt);
        }
        if (x < x2) x++;
        else x--;
    }
}

static void add_prop(uint8_t target_id, uint8_t mt, uint8_t tx, uint8_t ty, uint8_t w, uint8_t h, uint8_t flags) {
    if (g_room.prop_count >= MAX_ROOM_PROPS) return;
    RoomProp* p = &g_room.props[g_room.prop_count++];
    p->target_id = target_id;
    p->meta_tile = mt;
    p->tx = tx;
    p->ty = ty;
    p->w = w;
    p->h = h;
    p->flags = flags;
}

static void add_door(uint8_t tx, uint8_t ty, uint8_t trig_tx, uint8_t trig_ty, uint8_t dir,
                     uint8_t target_room, uint8_t sx, uint8_t sy, uint8_t sdir,
                     uint8_t locked, uint8_t lock_msg_id) {
    if (g_room.door_count >= MAX_ROOM_DOORS) return;
    RoomDoor* d = &g_room.doors[g_room.door_count++];
    d->tx = tx;
    d->ty = ty;
    d->trigger_tx = trig_tx;
    d->trigger_ty = trig_ty;
    d->dir = dir;
    d->target_room = target_room;
    d->spawn_tx = sx;
    d->spawn_ty = sy;
    d->spawn_dir = sdir;
    d->locked = locked;
    d->lock_msg_id = lock_msg_id;
}

static void add_hazard(uint8_t tx, uint8_t ty, uint8_t type, uint8_t period, uint8_t offset) {
    if (g_room.hazard_count >= MAX_ROOM_HAZARDS) return;
    RoomHazard* hz = &g_room.hazards[g_room.hazard_count++];
    hz->tx = tx;
    hz->ty = ty;
    hz->type = type;
    hz->period = period;
    hz->offset = offset;
}

static void add_inter(uint8_t target_id, uint8_t tx, uint8_t ty) {
    if (g_room.inter_count >= MAX_ROOM_INTERS) return;
    RoomInter* it = &g_room.inters[g_room.inter_count++];
    it->target_id = target_id;
    it->tx = tx;
    it->ty = ty;
}

static void set_elara(uint8_t tx, uint8_t ty, uint8_t dir, uint8_t welder) {
    g_room.has_elara = 1;
    g_room.elara_tx = tx;
    g_room.elara_ty = ty;
    g_room.elara_dir = dir;
    g_room.elara_welder = welder;
}

static void set_beacon(uint8_t tx, uint8_t ty) {
    g_room.beacon_active = 1;
    g_room.beacon_tx = tx;
    g_room.beacon_ty = ty;
}

static void compute_beacon(void) {
    uint8_t s = g_state.scene;
    uint8_t r = g_room.id;
    g_room.beacon_active = 0;

    switch (r) {
        case ROOM_STASIS_BAY:
            if (s <= 3) set_beacon(6, 4);
            else if (s == 5) set_beacon(7, 1);
            else if (s == 30) set_beacon(4, 4);
            break;

        case ROOM_SUBMERGED_CORRIDOR:
            if (!(g_state.valve_bits & 0x01u)) set_beacon(3, 4);
            else if (!(g_state.valve_bits & 0x02u)) set_beacon(7, 8);
            else if (!(g_state.valve_bits & 0x04u)) set_beacon(10, 4);
            else if (!g_state.bulkhead_opened) set_beacon(13, 5);
            else set_beacon(14, 6);
            break;

        case ROOM_ELEVATOR_SHAFT:
            if (s == 30) set_beacon(4, 9);
            else if (!g_state.shaft_breaker) set_beacon(10, 5);
            else set_beacon(7, 2);
            break;

        case ROOM_MAINTENANCE_BAY:
            if (!g_state.has_uniform) set_beacon(4, 3);
            else if (!g_state.has_coffee && !(g_state.maint_crate_tx == 6 && g_state.maint_crate_ty == 5)) {
                set_beacon(g_state.maint_crate_tx, g_state.maint_crate_ty);
            } else if (!g_state.has_coffee) set_beacon(6, 3);
            else if (s == 30) set_beacon(0, 6);
            else set_beacon(14, 6);
            break;

        case ROOM_MAIN_CORRIDOR:
            if (s <= 11) set_beacon(9, 6);
            else if (s >= 12 && s <= 14) set_beacon(7, 1);
            else if (s == 15 && !g_state.ai_core_unlocked) set_beacon(13, 4);
            else if (s >= 15 && s <= 19 && g_state.ai_core_unlocked) set_beacon(14, 6);
            else if (s == 20) set_beacon(7, 11);
            else if (s >= 21 && s <= 24) set_beacon(7, 1);
            else if (s >= 25 && s <= 29) set_beacon(7, 11);
            else if (s == 30) set_beacon(0, 6);
            break;

        case ROOM_OBSERVATION_DECK:
            if (s == 12 && !g_state.shutters_open) set_beacon(7, 4);
            else if ((s >= 12 && s <= 14) || (s >= 21 && s <= 24)) set_beacon(8, 3);
            else set_beacon(7, 11);
            break;

        case ROOM_AI_CORE:
            if (s >= 16 && s <= 18) set_beacon(10, 6);
            else if (s == 19) set_beacon(7, 4);
            else set_beacon(0, 6);
            break;

        case ROOM_SECTOR_7:
            if (s == 20) set_beacon(9, 6);
            else if (s >= 21 && s <= 24) set_beacon(7, 1);
            else if (s == 25) set_beacon(14, 8);
            else if (s == 26) {
                if (!(g_state.pylon_bits & 0x01u)) set_beacon(3, 7);
                else if (!(g_state.pylon_bits & 0x02u)) set_beacon(7, 9);
                else if (!(g_state.pylon_bits & 0x04u)) set_beacon(11, 4);
                else set_beacon(4, 4);
            } else if (s == 27) set_beacon(4, 4);
            else if (s == 28 || s == 29) set_beacon(14, 8);
            else if (s == 30) set_beacon(7, 1);
            break;

        case ROOM_HIDDEN_TUNNEL:
            if (s == 25 || s == 28 || s == 29) set_beacon(8, 5);
            else set_beacon(0, 6);
            break;
    }
}

void rooms_build_active(void) BANKED {
    g_room.id = g_state.room;
    g_room.prop_count = 0;
    g_room.door_count = 0;
    g_room.hazard_count = 0;
    g_room.inter_count = 0;
    g_room.has_elara = 0;
    g_room.beacon_active = 0;

    switch (g_room.id) {
        case ROOM_STASIS_BAY: {
            uint8_t elev_open = (g_state.elevator_unlocked || g_state.scene >= 7) ? 1 : 0;
            make_base_grid(MT_GRATE, MT_GRATE_ALT, MT_WALL_FACE);
            grid_set(3, 1, MT_WALL_AMBER);
            grid_set(11, 1, MT_WALL_AMBER);
            grid_set(9, 1, MT_WALL_PLAQUE);
            grid_set(4, 5, MT_GRATE_WET);
            grid_set(7, 1, elev_open ? MT_DOOR_N : MT_DOOR_N_LOCKED);
            grid_set(14, 6, MT_DOOR_E);
            draw_conduit_path(6, 4, 7, 2, elev_open);

            add_prop(TARGET_POD_L12,     MT_POD_CLOSED,  2, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_POD_PLAYER,  g_state.inside_pod ? MT_POD_CLOSED : MT_POD_OPEN, 4, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_CRT_STASIS,  MT_CRT_CONSOLE, 6, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_POD_DORMANT, MT_POD_CLOSED, 10, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_POD_DORMANT, MT_POD_CLOSED, 12, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_POD_DORMANT, MT_POD_CLOSED,  2, 8, 1, 1, PROP_SOLID);
            add_prop(TARGET_POD_DORMANT, MT_POD_CLOSED, 12, 8, 1, 1, PROP_SOLID);
            if (!(g_state.datapad_bits & 0x01u)) {
                add_prop(TARGET_PAD_1, MT_DATAPAD, 10, 9, 1, 1, PROP_PICKUP);
            }

            add_door(7, 1, 7, 2, DIR_UP,    ROOM_ELEVATOR_SHAFT,     7, 8, DIR_UP,    !elev_open, 1);
            add_door(14, 6, 13, 6, DIR_RIGHT, ROOM_SUBMERGED_CORRIDOR, 1, 6, DIR_RIGHT, 0, 0);
            add_inter(TARGET_PLAQUE_STASIS, 9, 1);

            if (g_state.scene == 30) {
                set_elara(5, 6, DIR_LEFT, 0);
            }
            break;
        }

        case ROOM_SUBMERGED_CORRIDOR: {
            uint8_t east_open = g_state.bulkhead_opened ? 1 : 0;
            uint8_t v1 = (g_state.valve_bits & 0x01u) ? 1 : 0;
            uint8_t v2 = (g_state.valve_bits & 0x02u) ? 1 : 0;
            uint8_t v3 = (g_state.valve_bits & 0x04u) ? 1 : 0;

            make_base_grid(MT_GRATE, MT_GRATE_ALT, MT_WALL_FACE);
            for (uint8_t c = 3; c <= 11; c += 2) grid_set(c, 1, MT_VIEWPORT);
            grid_set(2, 1, MT_WALL_AMBER);
            grid_set(12, 1, MT_WALL_AMBER);
            grid_set(0, 6, MT_DOOR_W);
            grid_set(14, 6, east_open ? MT_DOOR_E : MT_DOOR_E_LOCKED);
            if (g_state.bulkhead_leaking) {
                grid_set(12, 6, MT_GRATE_WET);
                grid_set(13, 7, MT_GRATE_WET);
            }
            draw_conduit_path(3, 4, 13, 5, v1);
            draw_conduit_path(7, 8, 13, 5, v2);
            draw_conduit_path(10, 4, 13, 5, v3);
            grid_set(5, 6, MT_STEAM_VENT);
            grid_set(9, 6, MT_STEAM_VENT);

            add_prop(TARGET_VALVE_1,      v1 ? MT_VALVE_ON : MT_VALVE_OFF, 3, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_VALVE_2,      v2 ? MT_VALVE_ON : MT_VALVE_OFF, 7, 8, 1, 1, PROP_SOLID);
            add_prop(TARGET_VALVE_3,      v3 ? MT_VALVE_ON : MT_VALVE_OFF, 10, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_BYPASS_WHEEL, east_open ? MT_VALVE_ON : MT_VALVE_OFF, 13, 5, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_CRATE, 4, 9, 1, 1, PROP_SOLID);

            if (!(g_state.datapad_bits & 0x02u)) {
                add_prop(TARGET_PAD_2, MT_DATAPAD, 11, 9, 1, 1, PROP_PICKUP);
            }
            if (!g_state.sub_medkit_taken && g_state.hearts < g_state.max_hearts) {
                add_prop(TARGET_MEDKIT_SUB, MT_MEDKIT, 2, 9, 1, 1, PROP_PICKUP);
            }

            add_door(0, 6, 1, 6, DIR_LEFT,  ROOM_STASIS_BAY,     13, 6, DIR_LEFT, 0, 0);
            add_door(14, 6, 13, 6, DIR_RIGHT, ROOM_ELEVATOR_SHAFT, 7, 8, DIR_UP,  !east_open, 2);

            add_hazard(5, 6, 0, 170, 0);
            add_hazard(9, 6, 0, 170, 85);

            add_inter(TARGET_VIEWPORT, 5, 1);
            add_inter(TARGET_VIEWPORT, 7, 1);
            add_inter(TARGET_VIEWPORT, 9, 1);
            break;
        }

        case ROOM_ELEVATOR_SHAFT: {
            uint8_t brk = g_state.shaft_breaker ? 1 : 0;
            for (uint8_t r = 0; r < ROOM_ROWS; r++) {
                for (uint8_t c = 0; c < ROOM_COLS; c++) {
                    uint8_t mt;
                    if (r == 0 && c == 0) mt = MT_WALL_NW;
                    else if (r == 0 && c == ROOM_COLS - 1) mt = MT_WALL_NE;
                    else if (r == ROOM_ROWS - 1 && c == 0) mt = MT_WALL_SW;
                    else if (r == ROOM_ROWS - 1 && c == ROOM_COLS - 1) mt = MT_WALL_SE;
                    else if (r == 0) mt = MT_WALL_TOP;
                    else if (r == 1 && c == 0) mt = MT_WALL_W;
                    else if (r == 1 && c == ROOM_COLS - 1) mt = MT_WALL_E;
                    else if (r == 1) mt = (c == 7) ? MT_WALL_LED : MT_WALL_FACE;
                    else if (r == ROOM_ROWS - 1) mt = MT_WALL_S;
                    else if (c == 3) mt = MT_WALL_W;
                    else if (c == 11) mt = MT_WALL_E;
                    else mt = MT_SHAFT_WALL;
                    grid_set(c, r, mt);
                }
            }
            for (uint8_t r = 2; r <= 9; r++) grid_set(7, r, MT_LADDER);
            grid_set(7, 2, brk ? MT_HATCH_OPEN : MT_HATCH_LOCKED);
            grid_set(8, 5, MT_GRATE);     grid_set(9, 5, MT_GRATE_ALT); grid_set(10, 5, MT_GRATE);
            grid_set(8, 6, MT_GRATE_ALT); grid_set(9, 6, MT_GRATE);     grid_set(10, 6, MT_GRATE_ALT);
            grid_set(5, 9, MT_GRATE);     grid_set(6, 9, MT_GRATE_ALT);
            grid_set(8, 9, MT_BROKEN_LIFT); grid_set(9, 9, MT_BROKEN_LIFT);
            grid_set(5, 10, MT_GRATE_ALT); grid_set(6, 10, MT_GRATE);   grid_set(7, 10, MT_GRATE_ALT);
            grid_set(8, 10, MT_BROKEN_LIFT); grid_set(9, 10, MT_BROKEN_LIFT);
            grid_set(4, 9, MT_DOOR_W);

            add_prop(TARGET_SHAFT_BREAKER, brk ? MT_BREAKER_ON : MT_BREAKER_OFF, 10, 5, 1, 1, PROP_SOLID);

            add_door(7, 2, 7, 3, DIR_UP,   ROOM_MAINTENANCE_BAY, 2, 6, DIR_RIGHT, !brk, 3);
            add_door(4, 9, 5, 9, DIR_LEFT, ROOM_STASIS_BAY,      7, 2, DIR_DOWN,  0, 0);
            break;
        }

        case ROOM_MAINTENANCE_BAY: {
            uint8_t pad_ok = (g_state.maint_crate_tx == 6 && g_state.maint_crate_ty == 5) ? 1 : 0;
            make_base_grid(MT_DRY_FLOOR, MT_DRY_FLOOR_ALT, MT_WALL_LED);
            grid_set(0, 6, MT_DOOR_W);
            grid_set(14, 6, MT_DOOR_E);
            for (uint8_t c = 2; c <= 12; c++) grid_set(c, 6, MT_CORRIDOR_STRIPE);
            draw_conduit_path(6, 5, 6, 3, pad_ok);
            grid_set(6, 5, pad_ok ? MT_PAD_ON : MT_PAD_OFF);

            add_prop(TARGET_LOCKER_UNIFORM, g_state.has_uniform ? MT_LOCKER_OPEN : MT_LOCKER_LEADER, 4, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_LOCKER_COFFEE,  g_state.has_coffee  ? MT_LOCKER_OPEN : MT_LOCKER_COFFEE, 6, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_CRATE_PUSH,     MT_CRATE_PUSH, g_state.maint_crate_tx, g_state.maint_crate_ty, 1, 1, PROP_SOLID | PROP_PUSHABLE);
            add_prop(TARGET_PROP_GENERIC,   MT_BENCH, 10, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC,   MT_BENCH, 11, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC,   MT_CRATE, 3, 9, 1, 1, PROP_SOLID);

            if (!(g_state.datapad_bits & 0x04u)) {
                add_prop(TARGET_PAD_3, MT_DATAPAD, 12, 9, 1, 1, PROP_PICKUP);
            }

            add_door(0, 6, 1, 6, DIR_LEFT,  ROOM_ELEVATOR_SHAFT, 7, 3, DIR_DOWN,  0, 0);
            add_door(14, 6, 13, 6, DIR_RIGHT, ROOM_MAIN_CORRIDOR, 1, 6, DIR_RIGHT, 0, 0);
            break;
        }

        case ROOM_MAIN_CORRIDOR: {
            uint8_t obs_open = (g_state.scene >= 12) ? 1 : 0;
            uint8_t ai_open  = g_state.ai_core_unlocked ? 1 : 0;
            uint8_t s7_open  = (g_state.scene >= 20) ? 1 : 0;

            make_base_grid(MT_DRY_FLOOR, MT_DRY_FLOOR_ALT, MT_WALL_LED);
            for (uint8_t c = 1; c <= 13; c++) grid_set(c, 6, MT_CORRIDOR_STRIPE);
            for (uint8_t r = 2; r <= 10; r++) grid_set(7, r, MT_DRY_FLOOR);

            grid_set(0, 6, MT_DOOR_W);
            grid_set(7, 1, obs_open ? MT_DOOR_N : MT_DOOR_N_LOCKED);
            grid_set(14, 6, ai_open ? MT_DOOR_E : MT_DOOR_E_LOCKED);
            grid_set(7, 11, s7_open ? MT_DOOR_S : MT_WALL_S);
            draw_conduit_path(13, 4, 13, 6, ai_open);

            add_prop(TARGET_AI_KEYPAD,    ai_open ? MT_KEYPAD_OPEN : MT_KEYPAD_LOCKED, 13, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_BENCH, 3, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_CRATE, 11, 9, 1, 1, PROP_SOLID);
            if (!(g_state.datapad_bits & 0x08u)) {
                add_prop(TARGET_PAD_4, MT_DATAPAD, 3, 9, 1, 1, PROP_PICKUP);
            }

            add_door(0, 6, 1, 6, DIR_LEFT,   ROOM_MAINTENANCE_BAY,  13, 6, DIR_LEFT,  0, 0);
            add_door(7, 1, 7, 2, DIR_UP,     ROOM_OBSERVATION_DECK,  7, 9, DIR_UP,   !obs_open, 4);
            add_door(14, 6, 13, 6, DIR_RIGHT, ROOM_AI_CORE,           1, 6, DIR_RIGHT, !ai_open, 5);
            add_door(7, 11, 7, 10, DIR_DOWN,  ROOM_SECTOR_7,          7, 2, DIR_DOWN,  !s7_open, 6);

            if (g_state.scene <= 11) {
                set_elara(9, 6, DIR_LEFT, (g_state.scene <= 10) ? 1 : 0);
            } else if (g_state.scene == 15 && !g_state.ai_core_unlocked) {
                set_elara(12, 5, DIR_RIGHT, 0);
            }
            break;
        }

        case ROOM_OBSERVATION_DECK: {
            uint8_t win = g_state.shutters_open ? MT_OBS_WINDOW : MT_OBS_SHUTTER;
            make_base_grid(MT_DRY_FLOOR, MT_DRY_FLOOR_ALT, MT_WALL_FACE);
            for (uint8_t c = 2; c <= 12; c++) grid_set(c, 1, win);
            grid_set(13, 1, MT_WALL_PLAQUE);
            grid_set(7, 11, MT_DOOR_S);

            add_prop(TARGET_SHUTTER_CONSOLE, MT_CRT_CONSOLE, 7, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC,    MT_BENCH, 3, 8, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC,    MT_BENCH, 11, 8, 1, 1, PROP_SOLID);

            add_door(7, 11, 7, 10, DIR_DOWN, ROOM_MAIN_CORRIDOR, 7, 2, DIR_DOWN, 0, 0);
            add_inter(TARGET_PLAQUE_2028, 13, 1);

            if ((g_state.scene >= 12 && g_state.scene <= 14) ||
                (g_state.scene >= 21 && g_state.scene <= 24)) {
                set_elara(8, 3, DIR_UP, 0);
            }
            break;
        }

        case ROOM_AI_CORE: {
            make_base_grid(MT_GRATE, MT_GRATE_ALT, MT_WALL_AMBER);
            grid_set(0, 6, MT_DOOR_W);
            draw_conduit_path(10, 6, 7, 4, g_state.ai_core_fixed);
            if (!g_state.ai_core_fixed) {
                grid_set(8, 6, MT_STEAM_VENT);
            }

            add_prop(TARGET_PROP_GENERIC, MT_MAINFRAME, 3, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_MAINFRAME, 5, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_CRT_AI,       MT_CRT_CONSOLE, 7, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_MAINFRAME, 9, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_MAINFRAME, 11, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_RELAY_PANEL,  g_state.ai_core_fixed ? MT_RELAY_FIXED : MT_RELAY_BROKEN, 10, 6, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_MAINFRAME, 3, 9, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_MAINFRAME, 11, 9, 1, 1, PROP_SOLID);

            if (!(g_state.datapad_bits & 0x10u)) {
                add_prop(TARGET_PAD_5, MT_DATAPAD, 7, 9, 1, 1, PROP_PICKUP);
            }

            add_door(0, 6, 1, 6, DIR_LEFT, ROOM_MAIN_CORRIDOR, 13, 6, DIR_LEFT, 0, 0);
            if (!g_state.ai_core_fixed) {
                add_hazard(8, 6, 1, 140, 20);
            }
            if (g_state.scene >= 16 && g_state.scene <= 19) {
                set_elara(7, 5, DIR_UP, 0);
            }
            break;
        }

        case ROOM_SECTOR_7: {
            uint8_t tun_open = (g_state.scene >= 25) ? 1 : 0;
            uint8_t p1 = (g_state.pylon_bits & 0x01u) ? 1 : 0;
            uint8_t p2 = (g_state.pylon_bits & 0x02u) ? 1 : 0;
            uint8_t p3 = (g_state.pylon_bits & 0x04u) ? 1 : 0;

            make_base_grid(MT_GRATE, MT_GRATE_ALT, MT_WALL_AMBER);
            grid_set(7, 1, MT_DOOR_N);
            grid_set(14, 8, tun_open ? MT_DOOR_E : MT_WALL_E);

            for (uint8_t r = 4; r <= 7; r++) {
                for (uint8_t c = 5; c <= 8; c++) grid_set(c, r, MT_REACTOR_FLOOR);
            }
            draw_conduit_path(3, 7, 6, 6, p1);
            draw_conduit_path(7, 9, 7, 6, p2);
            draw_conduit_path(11, 4, 7, 5, p3);

            add_prop(TARGET_FUSION_CORE,    MT_FUSION_TL, 6, 5, 2, 2, PROP_SOLID);
            add_prop(TARGET_CRT_STABILIZER, MT_CRT_CONSOLE, 4, 4, 1, 1, PROP_SOLID);
            add_prop(TARGET_PYLON_1,        p1 ? MT_PYLON_ON : MT_PYLON_OFF, 3, 7, 1, 1, PROP_SOLID);
            add_prop(TARGET_PYLON_2,        p2 ? MT_PYLON_ON : MT_PYLON_OFF, 7, 9, 1, 1, PROP_SOLID);
            add_prop(TARGET_PYLON_3,        p3 ? MT_PYLON_ON : MT_PYLON_OFF, 11, 4, 1, 1, PROP_SOLID);

            if (!(g_state.datapad_bits & 0x20u)) {
                add_prop(TARGET_PAD_6, MT_DATAPAD, 11, 9, 1, 1, PROP_PICKUP);
            }

            add_door(7, 1, 7, 2, DIR_UP,     ROOM_MAIN_CORRIDOR, 7, 10, DIR_UP,    0, 0);
            add_door(14, 8, 13, 8, DIR_RIGHT, ROOM_HIDDEN_TUNNEL, 1, 6, DIR_RIGHT, !tun_open, 7);

            if (g_state.scene == 20) {
                set_elara(9, 6, DIR_LEFT, 0);
            }
            break;
        }

        case ROOM_HIDDEN_TUNNEL: {
            make_base_grid(MT_TUNNEL_FLOOR, MT_TUNNEL_FLOOR, MT_WALL_FACE);
            grid_set(0, 6, MT_DOOR_W);
            grid_set(4, 1, MT_WALL_AMBER);
            grid_set(10, 1, MT_WALL_AMBER);

            add_prop(TARGET_PROP_GENERIC, MT_LAMP_POST, 4, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_LAMP_POST, 10, 3, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_CRATE, 7, 7, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_CRATE, 9, 7, 1, 1, PROP_SOLID);
            add_prop(TARGET_PROP_GENERIC, MT_CRT_CONSOLE, 12, 4, 1, 1, PROP_SOLID);

            add_door(0, 6, 1, 6, DIR_LEFT, ROOM_SECTOR_7, 13, 8, DIR_LEFT, 0, 0);

            if (g_state.scene == 25 || g_state.scene == 28 || g_state.scene == 29) {
                set_elara(8, 5, DIR_LEFT, 0);
            }
            break;
        }
    }

    compute_beacon();
}

void rooms_render_active(void) BANKED {
    for (uint8_t r = 0; r < ROOM_ROWS; r++) {
        for (uint8_t c = 0; c < ROOM_COLS; c++) {
            gfx_draw_metatile(c, r, grid_get(c, r));
        }
    }

    for (uint8_t i = 0; i < g_room.prop_count; i++) {
        const RoomProp* p = &g_room.props[i];
        if (p->w == 2 && p->h == 2 && p->meta_tile == MT_FUSION_TL) {
            gfx_draw_metatile(p->tx,     p->ty,     MT_FUSION_TL);
            gfx_draw_metatile(p->tx + 1, p->ty,     MT_FUSION_TR);
            gfx_draw_metatile(p->tx,     p->ty + 1, MT_FUSION_BL);
            gfx_draw_metatile(p->tx + 1, p->ty + 1, MT_FUSION_BR);
        } else {
            gfx_draw_metatile(p->tx, p->ty, p->meta_tile);
        }
    }
}

static uint8_t is_solid_base_tile(uint8_t mt) {
    if (mt >= MT_WALL_TOP && mt <= MT_DOOR_E_LOCKED) return 1;
    if (mt == MT_BROKEN_LIFT || mt == MT_HATCH_LOCKED) return 1;
    return 0;
}

uint8_t rooms_is_tile_walkable(uint8_t tx, uint8_t ty) BANKED {
    if (tx >= ROOM_COLS || ty >= ROOM_ROWS) return 0;
    if (is_solid_base_tile(grid_get(tx, ty))) return 0;

    for (uint8_t i = 0; i < g_room.prop_count; i++) {
        const RoomProp* p = &g_room.props[i];
        if (!(p->flags & PROP_SOLID)) continue;
        if (tx >= p->tx && tx < (uint8_t)(p->tx + p->w) &&
            ty >= p->ty && ty < (uint8_t)(p->ty + p->h)) {
            return 0;
        }
    }

    if (g_room.has_elara && tx == g_room.elara_tx && ty == g_room.elara_ty) {
        return 0;
    }

    return 1;
}

void rooms_get_name(uint8_t room_id, char* out_buf) BANKED {
    static const char* const NAMES[ROOM_COUNT] = {
        "STASIS BAY",
        "SUBMERGED",
        "ELEV SHAFT",
        "MAINT BAY",
        "SEC-4 HUB",
        "OBS DECK",
        "AI CORE",
        "SECTOR 7",
        "CONDUIT"
    };
    const char* src = (room_id < ROOM_COUNT) ? NAMES[room_id] : "AETHELRED";
    strcpy(out_buf, src);
}

void rooms_get_spawn(uint8_t room_id, uint8_t* tx, uint8_t* ty, uint8_t* dir) BANKED {
    static const uint8_t SPAWNS[ROOM_COUNT][3] = {
        { 4, 6, DIR_DOWN  }, /* STASIS_BAY */
        { 2, 6, DIR_RIGHT }, /* SUBMERGED_CORRIDOR */
        { 7, 8, DIR_UP    }, /* ELEVATOR_SHAFT */
        { 7, 6, DIR_RIGHT }, /* MAINTENANCE_BAY */
        { 7, 6, DIR_UP    }, /* MAIN_CORRIDOR */
        { 7, 9, DIR_UP    }, /* OBSERVATION_DECK */
        { 2, 6, DIR_RIGHT }, /* AI_CORE */
        { 7, 3, DIR_DOWN  }, /* SECTOR_7 */
        { 2, 6, DIR_RIGHT }, /* HIDDEN_TUNNEL */
    };
    if (room_id >= ROOM_COUNT) room_id = 0;
    *tx = SPAWNS[room_id][0];
    *ty = SPAWNS[room_id][1];
    *dir = SPAWNS[room_id][2];
}

void rooms_get_objective(char* out_buf) BANKED {
    uint8_t s = g_state.scene;
    if (s <= 3) { strcpy(out_buf, "BOOT POD CRT OR EAST"); return; }
    if (s == 4 || s == 6) {
        uint8_t v = count_bits8(g_state.valve_bits);
        if (v < 3) {
            strcpy(out_buf, "TURN 3 VALVES (0/3)");
            out_buf[15] = (char)('0' + v);
        } else {
            strcpy(out_buf, "TURN BYPASS WHEEL");
        }
        return;
    }
    if (s == 5) { strcpy(out_buf, "GO NORTH ELEVATOR"); return; }
    if (s == 7) {
        strcpy(out_buf, g_state.shaft_breaker ? "CLIMB TO TOP HATCH" : "FLIP LEDGE BREAKER");
        return;
    }
    if (s == 8) {
        strcpy(out_buf, !g_state.has_uniform ? "CHECK LOCKERS/CRATE" : "GO EAST TO SEC-4");
        return;
    }
    if (s == 9) { strcpy(out_buf, "GO EAST TO SEC-4"); return; }
    if (s == 10 || s == 11) { strcpy(out_buf, "TALK TO ELARA"); return; }
    if (s == 12) { strcpy(out_buf, "OPEN OBS SHUTTERS"); return; }
    if (s == 13 || s == 14) { strcpy(out_buf, "TALK TO ELARA (OBS)"); return; }
    if (s == 15) {
        strcpy(out_buf, g_state.ai_core_unlocked ? "ENTER AI CORE EAST" : "UNLOCK AI KEYPAD");
        return;
    }
    if (s >= 16 && s <= 18) { strcpy(out_buf, "FIX AI RELAY PANEL"); return; }
    if (s == 19) { strcpy(out_buf, "LOG IN AT AI CRT"); return; }
    if (s == 20) { strcpy(out_buf, "MEET ELARA SEC-7 S"); return; }
    if (s >= 21 && s <= 24) { strcpy(out_buf, "MEET ELARA OBS DECK"); return; }
    if (s == 25) { strcpy(out_buf, "CONDUIT EAST SEC-7"); return; }
    if (s == 26) {
        uint8_t p = count_bits8(g_state.pylon_bits);
        if (p < 3) {
            strcpy(out_buf, "CHARGE PYLONS (0/3)");
            out_buf[15] = (char)('0' + p);
        } else {
            strcpy(out_buf, "USE FUSION TERMINAL");
        }
        return;
    }
    if (s == 27) { strcpy(out_buf, "CHECK FUSION CRT"); return; }
    if (s == 28 || s == 29) { strcpy(out_buf, "FIND ELARA CONDUIT"); return; }
    if (s == 30) { strcpy(out_buf, "RETURN TO POD K-81"); return; }
    strcpy(out_buf, "EXPLORE AETHELRED");
}

void rooms_show_lock_message(uint8_t lock_msg_id) BANKED {
    switch (lock_msg_id) {
        case 1:
            show_dialog_box("ELEVATOR LOCKED",
                "Confirm identity at the Pod Console or take the EAST corridor.");
            break;
        case 2:
            show_dialog_box("BULKHEAD SEALED",
                "Equalize all 3 corridor valves (use B to DASH past steam!), then turn Bypass Wheel.");
            break;
        case 3:
            show_dialog_box("HATCH UNPOWERED",
                "Climb to the right ledge and flip the Hatch Power Breaker.");
            break;
        case 4:
            show_dialog_box("OBS DECK LOCKED",
                "Speak with Elara in Sector 4 first.");
            break;
        case 5:
            show_dialog_box("AI CORE SEALED",
                "Enter the secret initiation year on the Security Keypad. Check the Obs Deck plaque!");
            break;
        case 6:
            show_dialog_box("SECTOR 7 LOCKED",
                "Log your awakening inside the AI Core first.");
            break;
        case 7:
            show_dialog_box("CONDUIT SEALED",
                "Hidden maintenance conduit is currently locked.");
            break;
        default:
            show_dialog_box("SEALED", "This bulkhead is locked.");
            break;
    }
}

void rooms_get_target_prompt(uint8_t target_id, char* out_buf) BANKED {
    switch (target_id) {
        case TARGET_ELARA:          strcpy(out_buf, "A:TALK ELARA"); break;
        case TARGET_CRT_STASIS:
        case TARGET_CRT_AI:
        case TARGET_CRT_STABILIZER:
        case TARGET_SHUTTER_CONSOLE:strcpy(out_buf, "A:USE CONSOLE"); break;
        case TARGET_AI_KEYPAD:      strcpy(out_buf, "A:USE KEYPAD"); break;
        case TARGET_VALVE_1:
        case TARGET_VALVE_2:
        case TARGET_VALVE_3:        strcpy(out_buf, "A:TURN VALVE"); break;
        case TARGET_BYPASS_WHEEL:   strcpy(out_buf, "A:TURN WHEEL"); break;
        case TARGET_SHAFT_BREAKER:  strcpy(out_buf, "A:FLIP BREAKER"); break;
        case TARGET_LOCKER_UNIFORM:
        case TARGET_LOCKER_COFFEE:  strcpy(out_buf, "A:OPEN LOCKER"); break;
        case TARGET_CRATE_PUSH:     strcpy(out_buf, "WALK INTO CRATE!"); break;
        case TARGET_RELAY_PANEL:    strcpy(out_buf, "A:FIX RELAY"); break;
        case TARGET_PYLON_1:
        case TARGET_PYLON_2:
        case TARGET_PYLON_3:        strcpy(out_buf, "A:SYNC PYLON"); break;
        case TARGET_POD_PLAYER:     strcpy(out_buf, "A:STASIS POD"); break;
        case TARGET_POD_L12:
        case TARGET_POD_DORMANT:    strcpy(out_buf, "A:CHECK POD"); break;
        case TARGET_PLAQUE_STASIS:
        case TARGET_PLAQUE_2028:    strcpy(out_buf, "A:READ PLAQUE"); break;
        case TARGET_VIEWPORT:       strcpy(out_buf, "A:LOOK OUTSIDE"); break;
        case TARGET_FUSION_CORE:    strcpy(out_buf, "A:SCAN CORE"); break;
        case TARGET_PAD_1:
        case TARGET_PAD_2:
        case TARGET_PAD_3:
        case TARGET_PAD_4:
        case TARGET_PAD_5:
        case TARGET_PAD_6:          strcpy(out_buf, "A:GET DATAPAD"); break;
        case TARGET_MEDKIT_SUB:     strcpy(out_buf, "A:USE MEDKIT"); break;
        case TARGET_DOOR_0:
        case TARGET_DOOR_1:
        case TARGET_DOOR_2:
        case TARGET_DOOR_3:         strcpy(out_buf, "A:OPEN DOOR"); break;
        default:                    strcpy(out_buf, "A:INSPECT"); break;
    }
}
