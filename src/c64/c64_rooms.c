/* ==========================================================================
 * DarkCurlyNights64 — Commodore 64 Room Builder, Collision & Objectives
 * src/c64/c64_rooms.c
 *
 * FOR JUNIOR DEVELOPERS — HOW ALL 9 ROOMS FIT IN TINY 6502 MEMORY:
 * ----------------------------------------------------------------
 * Instead of storing nine full 15x12 tile arrays in RAM (which would waste
 * kilobytes), each room is built on demand inside `rooms_build_active()` from:
 *   1. A procedural base floor + wall border (`make_base_grid()`),
 *   2. Compact `static const` prop & door templates (`R0_PROPS`..`R8_DOORS`),
 *   3. Live state overrides from `g_state` (e.g., turning red valves green,
 *      unlocking bulkhead doors, placing Elara in her current story chamber,
 *      and hiding already-collected Datapads).
 *
 * Rendering (`rooms_draw_metatile()`) stamps each 16x16 logical metatile as
 * a 2x2 block of 8x8 hardware characters into Screen RAM ($C000) and Color
 * RAM ($D800), displaying the entire 15x12 room on screen at once!
 * ========================================================================== */
#include <c64.h>
#include <stdint.h>
#include <string.h>
#include "c64_state.h"

/* Compact static prop & door templates to keep 6502 code tiny! */
static const RoomProp R0_PROPS[] = {
    { TARGET_POD_L12,     MT_POD_CLOSED, 2, 4, 1, 1, PROP_SOLID },
    { TARGET_POD_PLAYER,  MT_POD_OPEN,   4, 4, 1, 1, PROP_SOLID },
    { TARGET_CRT_STASIS,  MT_CRT,        6, 4, 1, 1, PROP_SOLID },
    { TARGET_POD_DORMANT, MT_POD_CLOSED,10, 4, 1, 1, PROP_SOLID },
    { TARGET_POD_DORMANT, MT_POD_CLOSED,12, 4, 1, 1, PROP_SOLID },
    { TARGET_POD_DORMANT, MT_POD_CLOSED, 2, 8, 1, 1, PROP_SOLID },
    { TARGET_POD_DORMANT, MT_POD_CLOSED,12, 8, 1, 1, PROP_SOLID },
    { TARGET_PLAQUE_STASIS, MT_PLAQUE,   9, 1, 1, 1, PROP_SOLID },
};
static const RoomDoor R0_DOORS[] = {
    {  7, 1,  7, 2, DIR_UP,    ROOM_ELEVATOR_SHAFT,     7, 8, DIR_UP,    1, 1 },
    { 14, 6, 13, 6, DIR_RIGHT, ROOM_SUBMERGED_CORRIDOR, 1, 6, DIR_RIGHT, 0, 0 },
};

static const RoomProp R1_PROPS[] = {
    { TARGET_VALVE_1,      MT_VALVE_OFF,  3, 4, 1, 1, PROP_SOLID },
    { TARGET_VALVE_2,      MT_VALVE_OFF,  7, 8, 1, 1, PROP_SOLID },
    { TARGET_VALVE_3,      MT_VALVE_OFF, 10, 4, 1, 1, PROP_SOLID },
    { TARGET_BYPASS_WHEEL, MT_VALVE_OFF, 13, 5, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_CRATE,      4, 9, 1, 1, PROP_SOLID },
};
static const RoomDoor R1_DOORS[] = {
    {  0, 6,  1, 6, DIR_LEFT,  ROOM_STASIS_BAY,     13, 6, DIR_LEFT, 0, 0 },
    { 14, 6, 13, 6, DIR_RIGHT, ROOM_ELEVATOR_SHAFT,  7, 8, DIR_UP,   1, 2 },
};

static const RoomDoor R2_DOORS[] = {
    { 7, 2, 7, 3, DIR_UP,   ROOM_MAINTENANCE_BAY, 2, 6, DIR_RIGHT, 1, 3 },
    { 4, 9, 5, 9, DIR_LEFT, ROOM_STASIS_BAY,      7, 2, DIR_DOWN,  0, 0 },
};

static const RoomProp R3_PROPS[] = {
    { TARGET_LOCKER_UNIFORM, MT_LOCKER_CLOSED, 4, 3, 1, 1, PROP_SOLID },
    { TARGET_LOCKER_COFFEE,  MT_LOCKER_CLOSED, 6, 3, 1, 1, PROP_SOLID },
    { TARGET_CRATE_PUSH,     MT_CRATE,         8, 8, 1, 1, PROP_SOLID | PROP_PUSHABLE },
    { TARGET_PROP_GENERIC,   MT_CRT_AMBER,    10, 3, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC,   MT_CRATE,         3, 9, 1, 1, PROP_SOLID },
};
static const RoomDoor R3_DOORS[] = {
    {  0, 6,  1, 6, DIR_LEFT,  ROOM_ELEVATOR_SHAFT, 7, 3, DIR_DOWN,  0, 0 },
    { 14, 6, 13, 6, DIR_RIGHT, ROOM_MAIN_CORRIDOR,  1, 6, DIR_RIGHT, 0, 0 },
};

static const RoomProp R4_PROPS[] = {
    { TARGET_AI_KEYPAD,    MT_KEYPAD_LOCK, 13, 4, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_CRATE,       11, 9, 1, 1, PROP_SOLID },
};
static const RoomDoor R4_DOORS[] = {
    {  0, 6,  1, 6, DIR_LEFT,  ROOM_MAINTENANCE_BAY, 13, 6, DIR_LEFT,  0, 0 },
    {  7, 1,  7, 2, DIR_UP,    ROOM_OBSERVATION_DECK, 7, 9, DIR_UP,    1, 4 },
    { 14, 6, 13, 6, DIR_RIGHT, ROOM_AI_CORE,          1, 6, DIR_RIGHT, 1, 5 },
    {  7,11,  7,10, DIR_DOWN,  ROOM_SECTOR_7,         7, 2, DIR_DOWN,  1, 6 },
};

static const RoomProp R5_PROPS[] = {
    { TARGET_SHUTTER_CONSOLE, MT_CRT,     7, 4, 1, 1, PROP_SOLID },
    { TARGET_PLAQUE_2028,     MT_PLAQUE, 13, 1, 1, 1, PROP_SOLID },
};
static const RoomDoor R5_DOORS[] = {
    { 7, 11, 7, 10, DIR_DOWN, ROOM_MAIN_CORRIDOR, 7, 2, DIR_DOWN, 0, 0 },
};

static const RoomProp R6_PROPS[] = {
    { TARGET_PROP_GENERIC, MT_AI_MAINFRAME,  3, 3, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_AI_MAINFRAME,  5, 3, 1, 1, PROP_SOLID },
    { TARGET_CRT_AI,       MT_CRT,           7, 4, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_AI_MAINFRAME,  9, 3, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_AI_MAINFRAME, 11, 3, 1, 1, PROP_SOLID },
    { TARGET_RELAY_PANEL,  MT_BREAKER_OFF,  10, 6, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_AI_MAINFRAME,  3, 9, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_AI_MAINFRAME, 11, 9, 1, 1, PROP_SOLID },
};
static const RoomDoor R6_DOORS[] = {
    { 0, 6, 1, 6, DIR_LEFT, ROOM_MAIN_CORRIDOR, 13, 6, DIR_LEFT, 0, 0 },
};

static const RoomProp R7_PROPS[] = {
    { TARGET_FUSION_CORE,    MT_FUSION_CORE, 6, 5, 2, 2, PROP_SOLID },
    { TARGET_CRT_STABILIZER, MT_CRT,         4, 4, 1, 1, PROP_SOLID },
    { TARGET_PYLON_1,        MT_PYLON_OFF,   3, 7, 1, 1, PROP_SOLID },
    { TARGET_PYLON_2,        MT_PYLON_OFF,   7, 9, 1, 1, PROP_SOLID },
    { TARGET_PYLON_3,        MT_PYLON_OFF,  11, 4, 1, 1, PROP_SOLID },
};
static const RoomDoor R7_DOORS[] = {
    {  7, 1,  7, 2, DIR_UP,    ROOM_MAIN_CORRIDOR,  7, 10, DIR_UP,    0, 0 },
    { 14, 8, 13, 8, DIR_RIGHT, ROOM_HIDDEN_TUNNEL,  1,  6, DIR_RIGHT, 1, 7 },
};

static const RoomProp R8_PROPS[] = {
    { TARGET_PROP_GENERIC, MT_PYLON_ON,  4, 3, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_PYLON_ON, 10, 3, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_CRATE,     7, 7, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_CRATE,     9, 7, 1, 1, PROP_SOLID },
    { TARGET_PROP_GENERIC, MT_CRT,      12, 4, 1, 1, PROP_SOLID },
};
static const RoomDoor R8_DOORS[] = {
    { 0, 6, 1, 6, DIR_LEFT, ROOM_SECTOR_7, 13, 8, DIR_LEFT, 0, 0 },
};

static void load_props(const RoomProp* src, uint8_t n) {
    memcpy(g_room.props, src, (uint16_t)n * sizeof(RoomProp));
    g_room.prop_count = n;
}

static void load_doors(const RoomDoor* src, uint8_t n) {
    memcpy(g_room.doors, src, (uint16_t)n * sizeof(RoomDoor));
    g_room.door_count = n;
}

static void add_pickup(uint8_t tid, uint8_t mt, uint8_t tx, uint8_t ty) {
    RoomProp* p = &g_room.props[g_room.prop_count++];
    p->target_id = tid; p->meta_tile = mt;
    p->tx = tx; p->ty = ty; p->w = 1; p->h = 1; p->flags = PROP_PICKUP;
}

/* Fill the 15x12 grid with outer top-wall border, inner wall face on row 1,
 * and a subtle checkerboard of two floor metatiles (`fl` / `fl_alt`). */
static void make_base_grid(uint8_t fl, uint8_t fl_alt, uint8_t wf) {
    for (uint8_t r = 0; r < ROOM_ROWS; r++) {
        for (uint8_t c = 0; c < ROOM_COLS; c++) {
            uint8_t mt;
            if (r == 0 || r == ROOM_ROWS - 1 || c == 0 || c == ROOM_COLS - 1) mt = MT_WALL_TOP;
            else if (r == 1) mt = wf;
            else mt = ((r + c) & 1u) ? fl_alt : fl;
            g_room.grid[r][c] = mt;
        }
    }
}

static void set_elara(uint8_t tx, uint8_t ty, uint8_t dir, uint8_t welder) {
    g_room.has_elara = 1;
    g_room.elara_tx = tx; g_room.elara_ty = ty;
    g_room.elara_dir = dir; g_room.elara_welder = welder;
}

static void set_beacon(uint8_t tx, uint8_t ty) {
    g_room.beacon_active = 1;
    g_room.beacon_tx = tx; g_room.beacon_ty = ty;
}

/* Choose which tile gets the bouncing yellow objective arrow in the active
 * room, guiding the player naturally toward the next puzzle step or exit. */
static void compute_beacon(void) {
    uint8_t sc = g_state.scene;
    switch (g_room.id) {
        case ROOM_STASIS_BAY:
            if (sc <= 2) set_beacon(6, 4);
            else if (sc <= 6) set_beacon(14, 6);
            else if (sc == 30) set_beacon(5, 6);
            else if (g_state.elevator_unlocked) set_beacon(7, 1);
            break;
        case ROOM_SUBMERGED_CORRIDOR:
            if (!g_state.elevator_unlocked) {
                if (!(g_state.valves_mask & 1u)) set_beacon(3, 4);
                else if (!(g_state.valves_mask & 2u)) set_beacon(7, 8);
                else if (!(g_state.valves_mask & 4u)) set_beacon(10, 4);
                else set_beacon(13, 5);
            } else set_beacon(14, 6);
            break;
        case ROOM_ELEVATOR_SHAFT:
            if (!g_state.shaft_breaker) set_beacon(10, 5); else set_beacon(7, 2);
            break;
        case ROOM_MAINTENANCE_BAY:
            if (!g_state.has_uniform) set_beacon(4, 3);
            else if (!g_state.crate_solved) set_beacon(g_state.crate_tx, g_state.crate_ty);
            else if (!g_state.has_coffee) set_beacon(6, 3);
            else set_beacon(14, 6);
            break;
        case ROOM_MAIN_CORRIDOR:
            if (sc <= 11) set_beacon(9, 6);
            else if (sc <= 14) set_beacon(7, 1);
            else if (sc == 15 && !g_state.ai_core_unlocked) set_beacon(13, 4);
            else if (sc <= 19) set_beacon(14, 6);
            else if (sc <= 24 && !g_state.shared_coffee) set_beacon(7, 1);
            else set_beacon(7, 11);
            break;
        case ROOM_OBSERVATION_DECK:
            if (!g_state.shutters_open) set_beacon(7, 4);
            else if (g_room.has_elara) set_beacon(8, 3);
            else set_beacon(7, 11);
            break;
        case ROOM_AI_CORE:
            if (!g_state.ai_core_fixed) set_beacon(10, 6);
            else if (g_room.has_elara) set_beacon(7, 5);
            else set_beacon(0, 6);
            break;
        case ROOM_SECTOR_7:
            if (sc == 20 && g_room.has_elara) set_beacon(9, 6);
            else if (!g_state.reactor_stabilized) {
                if (!(g_state.pylons_mask & 1u)) set_beacon(3, 7);
                else if (!(g_state.pylons_mask & 2u)) set_beacon(7, 9);
                else if (!(g_state.pylons_mask & 4u)) set_beacon(11, 4);
                else set_beacon(4, 4);
            } else set_beacon(14, 8);
            break;
        case ROOM_HIDDEN_TUNNEL:
            if (g_room.has_elara) set_beacon(8, 5); else set_beacon(0, 6);
            break;
    }
}

void rooms_build_active(void) {
    memset(&g_room, 0, sizeof(g_room));
    g_room.id = g_state.room;

    switch (g_room.id) {
        case ROOM_STASIS_BAY: {
            uint8_t eo = (g_state.elevator_unlocked || g_state.scene >= 7) ? 1u : 0u;
            make_base_grid(MT_GRATE, MT_GRATE_ALT, MT_WALL_FACE);
            g_room.grid[1][3] = MT_WALL_AMBER; g_room.grid[1][11] = MT_WALL_AMBER;
            g_room.grid[1][9] = MT_PLAQUE;     g_room.grid[5][4]  = MT_GRATE_WET;
            g_room.grid[1][7] = eo ? MT_DOOR_OPEN_N : MT_DOOR_LOCK_N;
            g_room.grid[6][14] = MT_DOOR_OPEN_E;
            load_props(R0_PROPS, 8);
            if (g_state.inside_pod) g_room.props[1].meta_tile = MT_POD_CLOSED;
            if (!(g_state.datapads_mask & 0x01u)) add_pickup(TARGET_PAD_1, MT_DATAPAD, 10, 9);
            load_doors(R0_DOORS, 2);
            g_room.doors[0].locked = !eo;
            if (g_state.scene == 30) set_elara(5, 6, DIR_LEFT, 0);
            break;
        }
        case ROOM_SUBMERGED_CORRIDOR: {
            uint8_t eo = g_state.elevator_unlocked ? 1u : 0u;
            make_base_grid(MT_GRATE, MT_GRATE_WET, MT_WALL_FACE);
            for (uint8_t c = 3; c <= 11; c += 2) g_room.grid[1][c] = MT_VIEWPORT_OPEN;
            g_room.grid[1][2] = MT_WALL_AMBER; g_room.grid[1][12] = MT_WALL_AMBER;
            g_room.grid[6][0] = MT_DOOR_OPEN_W;
            g_room.grid[6][14] = eo ? MT_DOOR_OPEN_E : MT_DOOR_LOCK_E;
            g_room.grid[6][5] = MT_STEAM_VENT; g_room.grid[6][9] = MT_STEAM_VENT;
            load_props(R1_PROPS, 5);
            if (g_state.valves_mask & 1u) g_room.props[0].meta_tile = MT_VALVE_ON;
            if (g_state.valves_mask & 2u) g_room.props[1].meta_tile = MT_VALVE_ON;
            if (g_state.valves_mask & 4u) g_room.props[2].meta_tile = MT_VALVE_ON;
            if (eo) g_room.props[3].meta_tile = MT_VALVE_ON;
            if (!(g_state.datapads_mask & 0x02u)) add_pickup(TARGET_PAD_2, MT_DATAPAD, 11, 9);
            if (!g_state.medkit_taken && g_state.hp < g_state.max_hp) add_pickup(TARGET_MEDKIT_SUB, MT_MEDKIT, 2, 9);
            load_doors(R1_DOORS, 2);
            g_room.doors[1].locked = !eo;
            g_room.hazard_count = 2;
            g_room.hazards[0] = (RoomHazard){ 1, 5, 6, 150, 50, 0 };
            g_room.hazards[1] = (RoomHazard){ 1, 9, 6, 150, 50, 75 };
            break;
        }
        case ROOM_ELEVATOR_SHAFT: {
            uint8_t brk = g_state.shaft_breaker ? 1u : 0u;
            make_base_grid(MT_VOID, MT_VOID, MT_WALL_FACE);
            for (uint8_t r = 2; r <= 10; r++) { g_room.grid[r][3] = MT_WALL_TOP; g_room.grid[r][11] = MT_WALL_TOP; }
            for (uint8_t r = 2; r <= 9; r++) g_room.grid[r][7] = MT_LADDER;
            g_room.grid[2][7] = brk ? MT_DOOR_OPEN_N : MT_DOOR_LOCK_N;
            for (uint8_t c = 8; c <= 10; c++) { g_room.grid[5][c] = MT_GRATE; g_room.grid[6][c] = MT_GRATE_ALT; }
            g_room.grid[9][5] = MT_GRATE; g_room.grid[9][6] = MT_GRATE_ALT;
            g_room.grid[10][5] = MT_GRATE_ALT; g_room.grid[10][6] = MT_GRATE; g_room.grid[10][7] = MT_GRATE_ALT;
            g_room.grid[9][8] = MT_BROKEN_LIFT; g_room.grid[9][9] = MT_BROKEN_LIFT;
            g_room.grid[10][8] = MT_BROKEN_LIFT; g_room.grid[10][9] = MT_BROKEN_LIFT;
            g_room.grid[9][4] = MT_DOOR_OPEN_W;
            g_room.props[0] = (RoomProp){ TARGET_SHAFT_BREAKER, brk ? MT_BREAKER_ON : MT_BREAKER_OFF, 10, 5, 1, 1, PROP_SOLID };
            g_room.prop_count = 1;
            load_doors(R2_DOORS, 2);
            g_room.doors[0].locked = !brk;
            break;
        }
        case ROOM_MAINTENANCE_BAY: {
            uint8_t ok = (g_state.crate_tx == 6 && g_state.crate_ty == 5) ? 1u : 0u;
            g_state.crate_solved = ok;
            make_base_grid(MT_DRY_FLOOR, MT_DRY_FLOOR_ALT, MT_WALL_LED);
            g_room.grid[6][0] = MT_DOOR_OPEN_W; g_room.grid[6][14] = MT_DOOR_OPEN_E;
            for (uint8_t c = 2; c <= 12; c++) g_room.grid[6][c] = MT_CORRIDOR_STRIPE;
            g_room.grid[5][6] = ok ? MT_PAD_ON : MT_PAD_OFF;
            load_props(R3_PROPS, 5);
            if (g_state.has_uniform) g_room.props[0].meta_tile = MT_LOCKER_OPEN;
            if (g_state.has_coffee)  g_room.props[1].meta_tile = MT_LOCKER_OPEN;
            g_room.props[2].tx = g_state.crate_tx;
            g_room.props[2].ty = g_state.crate_ty;
            g_room.props[2].meta_tile = ok ? MT_CRATE_LIT : MT_CRATE;
            if (!(g_state.datapads_mask & 0x04u)) add_pickup(TARGET_PAD_3, MT_DATAPAD, 12, 9);
            load_doors(R3_DOORS, 2);
            break;
        }
        case ROOM_MAIN_CORRIDOR: {
            uint8_t oo = (g_state.scene >= 12) ? 1u : 0u;
            uint8_t ao = g_state.ai_core_unlocked ? 1u : 0u;
            uint8_t so = (g_state.scene >= 20) ? 1u : 0u;
            make_base_grid(MT_DRY_FLOOR, MT_DRY_FLOOR_ALT, MT_WALL_LED);
            for (uint8_t c = 1; c <= 13; c++) g_room.grid[6][c] = MT_CORRIDOR_STRIPE;
            g_room.grid[6][0] = MT_DOOR_OPEN_W;
            g_room.grid[1][7] = oo ? MT_DOOR_OPEN_N : MT_DOOR_LOCK_N;
            g_room.grid[6][14] = ao ? MT_DOOR_OPEN_E : MT_DOOR_LOCK_E;
            g_room.grid[11][7] = so ? MT_DOOR_OPEN_S : MT_WALL_TOP;
            load_props(R4_PROPS, 2);
            if (ao) g_room.props[0].meta_tile = MT_KEYPAD_OPEN;
            if (!(g_state.datapads_mask & 0x08u)) add_pickup(TARGET_PAD_4, MT_DATAPAD, 3, 9);
            load_doors(R4_DOORS, 4);
            g_room.doors[1].locked = !oo;
            g_room.doors[2].locked = !ao;
            g_room.doors[3].locked = !so;
            if (g_state.scene <= 11) set_elara(9, 6, DIR_LEFT, (g_state.scene <= 10) ? 1u : 0u);
            else if (g_state.scene == 15 && !ao) set_elara(12, 5, DIR_RIGHT, 0);
            break;
        }
        case ROOM_OBSERVATION_DECK: {
            uint8_t w = g_state.shutters_open ? MT_VIEWPORT_OPEN : MT_VIEWPORT_SHUT;
            make_base_grid(MT_DRY_FLOOR, MT_DRY_FLOOR_ALT, MT_WALL_FACE);
            for (uint8_t c = 2; c <= 12; c++) g_room.grid[1][c] = w;
            g_room.grid[1][13] = MT_PLAQUE; g_room.grid[11][7] = MT_DOOR_OPEN_S;
            load_props(R5_PROPS, 2);
            load_doors(R5_DOORS, 1);
            if ((g_state.scene >= 12 && g_state.scene <= 14) ||
                (g_state.scene >= 21 && g_state.scene <= 24)) {
                set_elara(8, 3, DIR_UP, 0);
            }
            break;
        }
        case ROOM_AI_CORE: {
            make_base_grid(MT_GRATE, MT_GRATE_ALT, MT_WALL_AMBER);
            g_room.grid[6][0] = MT_DOOR_OPEN_W;
            if (!g_state.ai_core_fixed) g_room.grid[6][8] = MT_STEAM_VENT;
            load_props(R6_PROPS, 8);
            if (g_state.ai_core_fixed) g_room.props[5].meta_tile = MT_BREAKER_ON;
            if (!(g_state.datapads_mask & 0x10u)) add_pickup(TARGET_PAD_5, MT_DATAPAD, 7, 9);
            load_doors(R6_DOORS, 1);
            if (!g_state.ai_core_fixed) {
                g_room.hazard_count = 1;
                g_room.hazards[0] = (RoomHazard){ 2, 8, 6, 130, 50, 20 };
            }
            if (g_state.scene >= 16 && g_state.scene <= 19) set_elara(7, 5, DIR_UP, 0);
            break;
        }
        case ROOM_SECTOR_7: {
            uint8_t to = (g_state.scene >= 25 || g_state.reactor_stabilized) ? 1u : 0u;
            make_base_grid(MT_GRATE, MT_GRATE_ALT, MT_WALL_AMBER);
            g_room.grid[1][7] = MT_DOOR_OPEN_N;
            g_room.grid[8][14] = to ? MT_DOOR_OPEN_E : MT_WALL_TOP;
            for (uint8_t r = 4; r <= 7; r++)
                for (uint8_t c = 5; c <= 8; c++) g_room.grid[r][c] = MT_REACTOR_FLOOR;
            load_props(R7_PROPS, 5);
            if (g_state.pylons_mask & 1u) g_room.props[2].meta_tile = MT_PYLON_ON;
            if (g_state.pylons_mask & 2u) g_room.props[3].meta_tile = MT_PYLON_ON;
            if (g_state.pylons_mask & 4u) g_room.props[4].meta_tile = MT_PYLON_ON;
            if (!(g_state.datapads_mask & 0x20u)) add_pickup(TARGET_PAD_6, MT_DATAPAD, 11, 9);
            load_doors(R7_DOORS, 2);
            g_room.doors[1].locked = !to;
            if (g_state.scene == 20) set_elara(9, 6, DIR_LEFT, 0);
            break;
        }
        case ROOM_HIDDEN_TUNNEL: {
            make_base_grid(MT_TUNNEL_FLOOR, MT_TUNNEL_FLOOR, MT_WALL_FACE);
            g_room.grid[6][0] = MT_DOOR_OPEN_W;
            g_room.grid[1][4] = MT_WALL_AMBER; g_room.grid[1][10] = MT_WALL_AMBER;
            load_props(R8_PROPS, 5);
            load_doors(R8_DOORS, 1);
            if (g_state.scene == 25 || g_state.scene == 28 || g_state.scene == 29) {
                set_elara(8, 5, DIR_LEFT, 0);
            }
            break;
        }
    }
    compute_beacon();
}

/* Stamp one logical 16x16 metatile (gx: 0..14, gy: 0..11) into VIC-II
 * Screen RAM ($C000) and Color RAM ($D800) as a 2x2 block of 8x8 chars.
 * Because the C64 screen is 40 columns wide, row `gy*2` starts at offset
 * `(gy*2) * 40 + (gx*2)`, and the bottom half is exactly `+40` bytes later. */
void rooms_draw_metatile(uint8_t gx, uint8_t gy, uint8_t meta_id) {
    if (gx >= ROOM_COLS || gy >= ROOM_ROWS) return;
    if (meta_id >= MT_COUNT) meta_id = MT_GRATE;
    const C64MetaTile* m = &C64_METATILES[meta_id];
    uint16_t off0 = (uint16_t)(gy * 2u) * 40u + (uint16_t)(gx * 2u);
    uint16_t off1 = off0 + 40u;

    C64_SCREEN_RAM[off0]     = m->tl; C64_SCREEN_RAM[off0 + 1] = m->tr;
    C64_SCREEN_RAM[off1]     = m->bl; C64_SCREEN_RAM[off1 + 1] = m->br;
    C64_COLOR_RAM[off0]      = m->color; C64_COLOR_RAM[off0 + 1] = m->color;
    C64_COLOR_RAM[off1]      = m->color; C64_COLOR_RAM[off1 + 1] = m->color;
}

void rooms_render_active(void) {
    for (uint8_t r = 0; r < ROOM_ROWS; r++)
        for (uint8_t c = 0; c < ROOM_COLS; c++)
            rooms_draw_metatile(c, r, g_room.grid[r][c]);
    for (uint8_t i = 0; i < g_room.prop_count; i++) {
        const RoomProp* p = &g_room.props[i];
        for (uint8_t dy = 0; dy < p->h; dy++)
            for (uint8_t dx = 0; dx < p->w; dx++)
                rooms_draw_metatile((uint8_t)(p->tx + dx), (uint8_t)(p->ty + dy), p->meta_tile);
    }
}

/* Check whether K-81 (or a pushed crate) may occupy metatile `(tx, ty)`.
 * Rejects out-of-bounds coords, wall/door/viewport tiles, any solid prop
 * bounding box, and Elara's current tile. */
uint8_t rooms_is_tile_walkable(uint8_t tx, uint8_t ty) {
    if (tx >= ROOM_COLS || ty >= ROOM_ROWS) return 0;
    uint8_t mt = g_room.grid[ty][tx];
    if (mt >= MT_WALL_TOP && mt <= MT_DOOR_OPEN_S) return 0;
    if (mt == MT_BROKEN_LIFT || mt == MT_PLAQUE || mt == MT_VIEWPORT_SHUT || mt == MT_VIEWPORT_OPEN) return 0;

    for (uint8_t i = 0; i < g_room.prop_count; i++) {
        const RoomProp* p = &g_room.props[i];
        if (!(p->flags & PROP_SOLID)) continue;
        if (tx >= p->tx && tx < (uint8_t)(p->tx + p->w) &&
            ty >= p->ty && ty < (uint8_t)(p->ty + p->h)) return 0;
    }
    if (g_room.has_elara && tx == g_room.elara_tx && ty == g_room.elara_ty) return 0;
    return 1;
}

const char* rooms_get_name(uint8_t room_id) {
    static const char* const NAMES[ROOM_COUNT] = {
        "STASIS BAY", "SUB CORRID", "ELEV SHAFT", "MAINT BAY",
        "SEC-4 HUB",  "OBS DECK",   "AI CORE",    "SECTOR 7", "CONDUIT"
    };
    return (room_id < ROOM_COUNT) ? NAMES[room_id] : "AETHELRED";
}

/* Return a short <=10-char objective string for the right-side HUD panel.
 * Guarded by both puzzle flags and `g_state.scene` so Chapter Jump and
 * normal progression always show the exact next milestone. */
const char* rooms_get_objective(void) {
    if (g_state.scene <= 2)                            return "BOOT CRT";
    if (!g_state.elevator_unlocked && g_state.scene<7) return "3 VALVES";
    if (!g_state.shaft_breaker && g_state.scene < 8)   return "CLIMB UP";
    if (!g_state.has_uniform && g_state.scene < 10)    return "GET SUIT";
    if (g_state.scene <= 11)                           return "TALK ELARA";
    if (!g_state.shutters_open && g_state.scene < 16)  return "OBS DECK";
    if (!g_state.ai_core_unlocked && g_state.scene<16) return "AI KEYPAD";
    if (!g_state.ai_core_fixed)                        return "FIX RELAY";
    if (!g_state.reactor_stabilized)                   return "3 PYLONS";
    if (g_state.scene <= 29)                           return "CONDUIT";
    return "STASIS BAY";
}

void rooms_get_spawn(uint8_t room_id, uint8_t* tx, uint8_t* ty, uint8_t* dir) {
    static const uint8_t SP[ROOM_COUNT][3] = {
        {4,6,DIR_DOWN},{2,6,DIR_RIGHT},{7,8,DIR_UP},{2,6,DIR_RIGHT},{2,6,DIR_RIGHT},
        {7,9,DIR_UP},{2,6,DIR_RIGHT},{7,3,DIR_DOWN},{2,6,DIR_RIGHT}
    };
    if (room_id >= ROOM_COUNT) room_id = 0;
    *tx = SP[room_id][0]; *ty = SP[room_id][1]; *dir = SP[room_id][2];
}

void rooms_show_lock_message(uint8_t id) {
    static const char* const MSGS[8] = {
        "BULKHEAD SEALED.",
        "CLOSE ALL 3 VALVES IN SUBMERGED CORRIDOR FIRST.",
        "CLOSE VALVES 1-3, THEN TURN EAST BYPASS WHEEL.",
        "HATCH UNPOWERED. FLIP SHAFT BREAKER ON LEDGE.",
        "OBS DECK SEALED. TALK TO ELARA IN SEC-4 FIRST.",
        "AI CORE LOCKED. USE KEYPAD BY EAST DOOR (2028).",
        "SECTOR 7 SEALED UNTIL AI CORE RELAY IS FIXED.",
        "CONDUIT SEALED UNTIL ALL 3 PYLONS ARE BALANCED."
    };
    c64_show_dialog_box("SEALED BULKHEAD", MSGS[id < 8 ? id : 0]);
}

const char* rooms_get_target_prompt(uint8_t t) {
    static const char* const PROMPTS[] = {
        "INSPECT", "POD K-81", "POD L-12", "CRYO POD", "BOOT CRT", "PLAQUE",
        "PAD","PAD","PAD","PAD","PAD","PAD","MEDKIT",
        "VALVE 1", "VALVE 2", "VALVE 3", "BYPASS WHEEL", "VIEWPORT",
        "BREAKER", "SUIT LOCKER", "SUPPLY LOCKER", "PUSH CRATE",
        "AI KEYPAD", "SHUTTERS", "2028 PLAQUE", "RELAY PANEL",
        "AI CRT", "STABILIZER", "FUSION CORE", "PYLON 1", "PYLON 2", "PYLON 3",
        "TALK ELARA", "INSPECT", "OPEN DOOR", "OPEN DOOR", "OPEN DOOR", "OPEN DOOR"
    };
    return (t < sizeof(PROMPTS)/sizeof(PROMPTS[0])) ? PROMPTS[t] : "INSPECT";
}
