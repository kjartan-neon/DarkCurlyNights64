/* ==========================================================================
 * DarkCurlyNights64 — Game Boy Port
 * game_state_gb.h
 *
 * Shared state, enums, tile/sprite constants, and cross-bank interfaces for
 * the Link's Awakening–style action-adventure engine + 30-scene visual novel.
 * ========================================================================== */
#ifndef GAME_STATE_GB_H
#define GAME_STATE_GB_H

#include <gb/gb.h>
#include <stdint.h>

/* --------------------------------------------------------------------------
 * Screen / VRAM Layout Constants
 * -------------------------------------------------------------------------- */
#define SCREEN_TILES_X   20
#define SCREEN_TILES_Y   18
#define IMAGE_TILE_ROWS  9
#define IMAGE_TILE_COUNT (SCREEN_TILES_X * IMAGE_TILE_ROWS)

#define ROW_IMAGE_START   0
#define ROW_IMAGE_END     8
#define ROW_TITLE         9
#define ROW_BOTTOM_START  9
#define ROW_BOTTOM_END   17
#define ROW_OPTIONS_END  17

#define TILE_BASE_FONT    0
#define TILE_BASE_SCENE  76
#define TILE_BLANK        0

/* Action VRAM partition (uses tiles 76..255 while not displaying a scene CG) */
#define TILE_BASE_ACT_BG  76   /* 76..203 = 128 BG tiles (124 map + 4 HUD) */
#define TILE_BASE_ACT_OBJ 204  /* 204..255 = 52 OBJ sprite tiles */

/* Window HUD occupies bottom 3 tile rows (24px) during action mode */
#define ACTION_WIN_Y     120   /* WY_REG = 120 -> rows 0..2 of window map */
#define ACTION_VIEW_W    160
#define ACTION_VIEW_H    120

/* Room logical dimensions (matches dark-curly-web rooms.js 15x12 grid!) */
#define ROOM_COLS        15
#define ROOM_ROWS        12
#define META_PX          16    /* 16x16 px per logical tile (2x2 HW tiles) */
#define ROOM_PX_W        (ROOM_COLS * META_PX)  /* 240 px */
#define ROOM_PX_H        (ROOM_ROWS * META_PX)  /* 192 px */
#define CAM_MAX_X        (ROOM_PX_W - ACTION_VIEW_W) /* 80 */
#define CAM_MAX_Y        (ROOM_PX_H - ACTION_VIEW_H) /* 72 */

/* --------------------------------------------------------------------------
 * Rooms (9 interconnected Aethelred oil-platform chambers)
 * -------------------------------------------------------------------------- */
typedef enum {
    ROOM_STASIS_BAY = 0,
    ROOM_SUBMERGED_CORRIDOR = 1,
    ROOM_ELEVATOR_SHAFT = 2,
    ROOM_MAINTENANCE_BAY = 3,
    ROOM_MAIN_CORRIDOR = 4,
    ROOM_OBSERVATION_DECK = 5,
    ROOM_AI_CORE = 6,
    ROOM_SECTOR_7 = 7,
    ROOM_HIDDEN_TUNNEL = 8,
    ROOM_COUNT = 9
} RoomId;

/* --------------------------------------------------------------------------
 * Directions
 * -------------------------------------------------------------------------- */
typedef enum {
    DIR_DOWN = 0,
    DIR_UP = 1,
    DIR_LEFT = 2,
    DIR_RIGHT = 3
} Dir;

/* --------------------------------------------------------------------------
 * Sound Effects
 * -------------------------------------------------------------------------- */
typedef enum {
    SFX_CURSOR = 0,
    SFX_CONFIRM = 1,
    SFX_BLIP = 2,
    SFX_STEP = 3,
    SFX_DOOR = 4,
    SFX_ITEM = 5,
    SFX_HURT = 6,
    SFX_ALARM = 7,
    SFX_DENY = 8,
    SFX_DASH = 9
} SfxId;

/* --------------------------------------------------------------------------
 * Metatile IDs (each maps to a 2x2 HW BG tile block + CGB palette)
 * -------------------------------------------------------------------------- */
typedef enum {
    MT_GRATE = 0,
    MT_GRATE_ALT,
    MT_GRATE_WET,
    MT_DRY_FLOOR,
    MT_DRY_FLOOR_ALT,
    MT_CORRIDOR_STRIPE,
    MT_REACTOR_FLOOR,
    MT_TUNNEL_FLOOR,
    MT_LADDER,
    MT_BROKEN_LIFT,
    MT_STEAM_VENT,
    MT_PAD_OFF,
    MT_PAD_ON,

    /* Walls */
    MT_WALL_TOP,
    MT_WALL_FACE,
    MT_WALL_AMBER,
    MT_WALL_LED,
    MT_WALL_PLAQUE,
    MT_WALL_W,
    MT_WALL_E,
    MT_WALL_S,
    MT_WALL_NW,
    MT_WALL_NE,
    MT_WALL_SW,
    MT_WALL_SE,
    MT_SHAFT_WALL,
    MT_VIEWPORT,
    MT_OBS_SHUTTER,
    MT_OBS_WINDOW,

    /* Doors */
    MT_DOOR_N,
    MT_DOOR_N_LOCKED,
    MT_DOOR_S,
    MT_DOOR_W,
    MT_DOOR_W_LOCKED,
    MT_DOOR_E,
    MT_DOOR_E_LOCKED,
    MT_HATCH_OPEN,
    MT_HATCH_LOCKED,

    /* Props */
    MT_POD_CLOSED,
    MT_POD_OPEN,
    MT_CRT_CONSOLE,
    MT_VALVE_OFF,
    MT_VALVE_ON,
    MT_BREAKER_OFF,
    MT_BREAKER_ON,
    MT_LOCKER_LEADER,
    MT_LOCKER_COFFEE,
    MT_LOCKER_OPEN,
    MT_CRATE,
    MT_CRATE_PUSH,
    MT_BENCH,
    MT_KEYPAD_LOCKED,
    MT_KEYPAD_OPEN,
    MT_MAINFRAME,
    MT_RELAY_BROKEN,
    MT_RELAY_FIXED,
    MT_FUSION_TL,
    MT_FUSION_TR,
    MT_FUSION_BL,
    MT_FUSION_BR,
    MT_PYLON_OFF,
    MT_PYLON_ON,
    MT_LAMP_POST,
    MT_DATAPAD,
    MT_MEDKIT,

    /* Conduit overlay floor variants */
    MT_CONDUIT_OFF,
    MT_CONDUIT_ON,

    MT_COUNT
} MetaTileId;

/* --------------------------------------------------------------------------
 * Interaction Target IDs (unique across all 9 rooms)
 * -------------------------------------------------------------------------- */
typedef enum {
    TARGET_NONE = 0,
    TARGET_POD_PLAYER,
    TARGET_POD_L12,
    TARGET_POD_DORMANT,
    TARGET_CRT_STASIS,
    TARGET_PLAQUE_STASIS,
    TARGET_PAD_1,
    TARGET_PAD_2,
    TARGET_PAD_3,
    TARGET_PAD_4,
    TARGET_PAD_5,
    TARGET_PAD_6,
    TARGET_MEDKIT_SUB,
    TARGET_VALVE_1,
    TARGET_VALVE_2,
    TARGET_VALVE_3,
    TARGET_BYPASS_WHEEL,
    TARGET_VIEWPORT,
    TARGET_SHAFT_BREAKER,
    TARGET_LOCKER_UNIFORM,
    TARGET_LOCKER_COFFEE,
    TARGET_CRATE_PUSH,
    TARGET_AI_KEYPAD,
    TARGET_SHUTTER_CONSOLE,
    TARGET_PLAQUE_2028,
    TARGET_RELAY_PANEL,
    TARGET_CRT_AI,
    TARGET_CRT_STABILIZER,
    TARGET_FUSION_CORE,
    TARGET_PYLON_1,
    TARGET_PYLON_2,
    TARGET_PYLON_3,
    TARGET_ELARA,
    TARGET_PROP_GENERIC,
    TARGET_DOOR_0,
    TARGET_DOOR_1,
    TARGET_DOOR_2,
    TARGET_DOOR_3
} TargetId;

/* --------------------------------------------------------------------------
 * Room Runtime Structures (built dynamically into WRAM for the active room)
 * -------------------------------------------------------------------------- */
#define MAX_ROOM_PROPS   14
#define MAX_ROOM_DOORS    4
#define MAX_ROOM_HAZARDS  2
#define MAX_ROOM_INTERS   4

typedef struct {
    uint8_t target_id;
    uint8_t meta_tile;
    uint8_t tx;
    uint8_t ty;
    uint8_t w;
    uint8_t h;
    uint8_t flags; /* bit0=solid, bit1=pickup, bit2=pushable */
} RoomProp;

#define PROP_SOLID    0x01
#define PROP_PICKUP   0x02
#define PROP_PUSHABLE 0x04

typedef struct {
    uint8_t tx;
    uint8_t ty;
    uint8_t trigger_tx;
    uint8_t trigger_ty;
    uint8_t dir;
    uint8_t target_room;
    uint8_t spawn_tx;
    uint8_t spawn_ty;
    uint8_t spawn_dir;
    uint8_t locked;
    uint8_t lock_msg_id;
} RoomDoor;

typedef struct {
    uint8_t tx;
    uint8_t ty;
    uint8_t type;   /* 0=steam, 1=arc */
    uint8_t period; /* frames */
    uint8_t offset; /* frames */
} RoomHazard;

typedef struct {
    uint8_t target_id;
    uint8_t tx;
    uint8_t ty;
} RoomInter;

typedef struct {
    uint8_t    id;
    uint8_t    grid[ROOM_ROWS * ROOM_COLS]; /* MetaTileId base floor/wall */
    RoomProp   props[MAX_ROOM_PROPS];
    uint8_t    prop_count;
    RoomDoor   doors[MAX_ROOM_DOORS];
    uint8_t    door_count;
    RoomHazard hazards[MAX_ROOM_HAZARDS];
    uint8_t    hazard_count;
    RoomInter  inters[MAX_ROOM_INTERS];
    uint8_t    inter_count;
    uint8_t    has_elara;
    uint8_t    elara_tx;
    uint8_t    elara_ty;
    uint8_t    elara_dir;
    uint8_t    elara_welder;
    uint8_t    beacon_active;
    uint8_t    beacon_tx;
    uint8_t    beacon_ty;
} ActiveRoom;

/* --------------------------------------------------------------------------
 * Persistent Playthrough GameState (lives in WRAM)
 * -------------------------------------------------------------------------- */
typedef struct {
    uint8_t  scene;
    uint8_t  room;
    uint8_t  player_tx;
    uint8_t  player_ty;
    uint8_t  player_dir;
    uint8_t  hearts;
    uint8_t  max_hearts;
    uint8_t  inside_pod;

    /* Inventory */
    uint8_t  has_uniform;
    uint8_t  has_multitool;
    uint8_t  has_coffee;
    uint8_t  has_map;

    /* Progression */
    uint8_t  elevator_unlocked;
    uint8_t  bulkhead_opened;
    uint8_t  bulkhead_leaking;
    uint8_t  climbed_prompt_shown;
    uint8_t  weak_from_rest;
    uint8_t  shutters_open;
    uint8_t  ai_core_unlocked;
    uint8_t  ai_core_fixed;
    uint8_t  shared_coffee;
    uint8_t  reactor_stabilized;

    /* Puzzles */
    uint8_t  valve_bits;       /* 0x01, 0x02, 0x04 */
    uint8_t  shaft_breaker;
    uint8_t  maint_crate_tx;
    uint8_t  maint_crate_ty;
    uint8_t  pylon_bits;       /* 0x01, 0x02, 0x04 */
    uint8_t  sub_medkit_taken;

    /* Collectibles & map */
    uint8_t  datapad_bits;     /* bits 0..5 = pad_1..pad_6 */
    uint16_t entered_rooms;    /* bitmask of RoomId */

    /* Stats */
    uint8_t  elara_bond;
    uint8_t  elara_suspicious;
    uint8_t  wrong_answers;
    uint8_t  choices_made;
    uint8_t  completed;
    uint8_t  sound_muted;
    uint16_t play_seconds;

    /* Pending action-to-story / story-to-action handoff */
    uint8_t  pending_room;       /* 0xFF = none */
    uint8_t  pending_spawn_tx;
    uint8_t  pending_spawn_ty;
    uint8_t  pending_spawn_dir;
    uint8_t  pending_script;     /* 0 = none, 1..30 = scene, 75 = scene 7.5 */
    uint8_t  pending_circuit;
    uint8_t  pending_gameover;
    uint8_t  pending_ending;
    uint8_t  pending_restart;
} GameState;

/* Global state & active room in WRAM (defined in main_gb.c) */
extern GameState  g_state;
extern ActiveRoom g_room;
extern char       g_toast_buf[21];
extern uint8_t    g_toast_timer;

/* --------------------------------------------------------------------------
 * HOME-segment UI & hardware helpers (defined in main_gb.c)
 * Safe to call from ANY banked module!
 * -------------------------------------------------------------------------- */
void    clear_rows(uint8_t from_row, uint8_t to_row);
void    wait_for_release(uint8_t keys);
void    wait_for_page_advance_arrow(void);
void    draw_char_xy(uint8_t x, uint8_t y, char ch);
void    draw_text_line(uint8_t x, uint8_t y, const char* text);
uint8_t ui_tile_for_char(char ch);
uint8_t draw_wrapped_lines(uint8_t x, uint8_t start_row, uint8_t end_row, uint8_t width, const char* text);
void    draw_scene_bitmap(uint8_t scene_id);
void    draw_intro_bitmap(void);
void    enter_story_video_mode(void);
void    set_toast_ram(const char* text, uint8_t frames);
void    show_dialog_box(const char* title, const char* body);
void    state_init_new_game(void);
void    state_retry_scene28(void);
uint8_t count_bits8(uint8_t v);

/* --------------------------------------------------------------------------
 * Banked Module Entry Points
 * -------------------------------------------------------------------------- */

/* sfx_gb.c */
void sfx_init(void) BANKED;
void sfx_play(uint8_t sfx_id) BANKED;

/* gfx_action_gb.c */
#define HUD_TILE_HEART_FULL   ((uint8_t)(TILE_BASE_ACT_BG + 124u))
#define HUD_TILE_HEART_HALF   ((uint8_t)(TILE_BASE_ACT_BG + 125u))
#define HUD_TILE_HEART_EMPTY  ((uint8_t)(TILE_BASE_ACT_BG + 126u))
#define HUD_TILE_BAR          ((uint8_t)(TILE_BASE_ACT_BG + 127u))

#define SPR_PLAYER_BASE       ((uint8_t)(TILE_BASE_ACT_OBJ + 0u))   /* 6 dynamic tiles (16x24) */
#define SPR_ELARA_BASE        ((uint8_t)(TILE_BASE_ACT_OBJ + 6u))   /* 6 dynamic tiles (16x24) */
#define SPR_BEACON_TILE       ((uint8_t)(TILE_BASE_ACT_OBJ + 12u))  /* 1 tile */
#define SPR_SPARK_0           ((uint8_t)(TILE_BASE_ACT_OBJ + 13u))  /* 2 tiles */
#define SPR_SPARK_1           ((uint8_t)(TILE_BASE_ACT_OBJ + 14u))
#define SPR_STEAM_0           ((uint8_t)(TILE_BASE_ACT_OBJ + 15u))  /* 2 tiles */
#define SPR_ARC_0             ((uint8_t)(TILE_BASE_ACT_OBJ + 17u))  /* 2 tiles */
#define SPR_FACE_BASE         ((uint8_t)(TILE_BASE_ACT_OBJ + 19u))  /* 8 anime face & hair overlay tiles */
#define SPR_FACE_K81_DOWN     ((uint8_t)(SPR_FACE_BASE + 0u))
#define SPR_FACE_K81_SIDE     ((uint8_t)(SPR_FACE_BASE + 1u))
#define SPR_FACE_ELARA_DOWN   ((uint8_t)(SPR_FACE_BASE + 2u))
#define SPR_FACE_ELARA_DBLNK  ((uint8_t)(SPR_FACE_BASE + 3u))
#define SPR_FACE_ELARA_SIDE   ((uint8_t)(SPR_FACE_BASE + 4u))
#define SPR_FACE_ELARA_SBLNK  ((uint8_t)(SPR_FACE_BASE + 5u))
#define SPR_HAIR_ELARA_0      ((uint8_t)(SPR_FACE_BASE + 6u))
#define SPR_HAIR_ELARA_1      ((uint8_t)(SPR_FACE_BASE + 7u))

/* K-81 16x24 Manga Animation Frame IDs (sprites_gb.c) */
#define K81_FR_DOWN_IDLE   0u
#define K81_FR_DOWN_BLINK  1u
#define K81_FR_DOWN_W0     2u
#define K81_FR_DOWN_W2     3u
#define K81_FR_DOWN_ACT    4u
#define K81_FR_UP_IDLE     5u
#define K81_FR_UP_W0       6u
#define K81_FR_UP_W2       7u
#define K81_FR_UP_ACT      8u
#define K81_FR_SIDE_IDLE   9u
#define K81_FR_SIDE_BLINK 10u
#define K81_FR_SIDE_W0    11u
#define K81_FR_SIDE_W1    12u
#define K81_FR_SIDE_W2    13u
#define K81_FR_SIDE_W3    14u
#define K81_FR_SIDE_ACT   15u
#define K81_FR_SIDE_DASH  16u
#define K81_FR_COUNT      17u

/* Elara 16x24 Manga Animation Frame IDs (sprites_gb.c) */
#define ELARA_FR_DOWN_IDLE0    0u
#define ELARA_FR_DOWN_IDLE1    1u
#define ELARA_FR_DOWN_BLINK    2u
#define ELARA_FR_DOWN_GESTURE  3u
#define ELARA_FR_DOWN_W0       4u
#define ELARA_FR_DOWN_W2       5u
#define ELARA_FR_UP_IDLE0      6u
#define ELARA_FR_UP_IDLE1      7u
#define ELARA_FR_SIDE_IDLE0    8u
#define ELARA_FR_SIDE_IDLE1    9u
#define ELARA_FR_SIDE_W0      10u
#define ELARA_FR_SIDE_W1      11u
#define ELARA_FR_SIDE_W2      12u
#define ELARA_FR_SIDE_W3      13u
#define ELARA_FR_SIDE_WELDER0 14u
#define ELARA_FR_SIDE_WELDER1 15u
#define ELARA_FR_COUNT        16u

/* sprites_gb.c */
void sprites_reset_cache(void) BANKED;
void sprites_upload_player(uint8_t frame_id, uint8_t has_uniform) BANKED;
void sprites_upload_elara(uint8_t frame_id) BANKED;

void gfx_load_action_assets(void) BANKED;
void gfx_draw_metatile(uint8_t gx, uint8_t gy, uint8_t meta_id) BANKED;
void gfx_load_circuit_tiles(void) BANKED;
void gfx_restore_story_palettes(void) BANKED;
void gfx_flash_alert_palette(uint8_t on) BANKED;

/* rooms_gb.c */
void    rooms_build_active(void) BANKED;
void    rooms_render_active(void) BANKED;
uint8_t rooms_is_tile_walkable(uint8_t tx, uint8_t ty) BANKED;
void    rooms_get_name(uint8_t room_id, char* out_buf) BANKED;
void    rooms_get_objective(char* out_buf) BANKED;
void    rooms_get_spawn(uint8_t room_id, uint8_t* tx, uint8_t* ty, uint8_t* dir) BANKED;
void    rooms_show_lock_message(uint8_t lock_msg_id) BANKED;
void    rooms_get_target_prompt(uint8_t target_id, char* out_buf) BANKED;

/* story_gb.c */
void story_run_scene(uint8_t scene_id) BANKED;
void story_handle_interaction(uint8_t target_id) BANKED;
void story_show_datapad(uint8_t pad_idx) BANKED;
void story_show_gameover(void) BANKED;
void story_show_ending(void) BANKED;

/* action_gb.c */
void    action_run_loop(void) BANKED;
uint8_t action_run_circuit_puzzle(void) BANKED;
void    action_open_debug_menu(void) BANKED;

#endif /* GAME_STATE_GB_H */
