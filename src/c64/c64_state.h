/* ==========================================================================
 * DarkCurlyNights64 — Commodore 64 Platform State & Hardware Definitions
 * src/c64/c64_state.h
 *
 * FOR JUNIOR DEVELOPERS — HOW C64 MEMORY IS ORGANIZED HERE:
 * ---------------------------------------------------------
 * The Commodore 64 has 64 KB of RAM ($0000-$FFFF). Our compiled program
 * (`dark64`) occupies $0801..~$B700 (LLVM-MOS automatically banks out the
 * BASIC ROM at $A000-$BFFF so we can use that RAM). The C soft stack grows
 * downward from $BF80 (set in Makefile_c64 via --defsym=__stack=0xBF80) so
 * it NEVER collides with VIC-II video memory starting at $C000.
 *
 * The VIC-II video chip can only address one 16 KB bank at a time. We select
 * VIC Bank 3 ($C000-$FFFF) and share it cleanly between Story & Action modes:
 *
 *   $C000-$C3E7 (1000 B) : 40x25 Screen RAM
 *                          - Story Mode : foreground/background color pairs
 *                          - Action Mode: character/tile indices (0..255)
 *   $C3F8-$C3FF (   8 B) : 8 Hardware Sprite Pointers (value = offset / 64)
 *   $C400-$C7FF (1024 B) : 16 Hardware Sprite Slots (64 B each, ptrs 16..31)
 *   $C800-$CBFF (1024 B) : Copied C64 ROM Font (screen codes 0..127)
 *   $CC00-$CFFF (1024 B) : Custom 1bpp Action & Circuit Tiles (codes 128..255)
 *   $D800-$DBE7 (1000 B) : Dedicated Color RAM (4-bit color 0..15 per cell)
 *   $E000-$FFFF (8000 B) : Hires Story Bitmap (streamed from D64 files 01..30)
 * ========================================================================== */
#ifndef C64_STATE_H
#define C64_STATE_H

#include <stdint.h>
#include "game_constants.h" /* Shared RoomId, Dir, SfxId, TargetId, RoomProp, RoomDoor */

/* VIC Bank 3 ($C000-$FFFF) Layout — shared cleanly between Story & Action modes:
 *   $C000-$C3E7 : 40x25 Screen RAM (Story color cells OR Action tile map)
 *   $C3F8-$C3FF : 8 VIC-II Hardware Sprite Pointers
 *   $C400-$C7FF : 16 Hardware Sprite Slots (64 bytes each, ptrs 16..31)
 *   $C800-$CBFF : Copied C64 ROM Font (chars 0..127, 1024 bytes)
 *   $CC00-$CFFF : Custom Action Tileset (chars 128..255, 1024 bytes)
 *   $D800-$DBE7 : 40x25 Color RAM (16 C64 colors per 8x8 tile)
 *   $E000-$FFFF : Story Mode Hires Bitmap RAM (8000 bytes, disk scenes 01..30)
 */
#define C64_SCREEN_RAM  ((uint8_t*)0xC000)
#define C64_SPR_PTRS    ((uint8_t*)0xC3F8)
#define C64_SPR_RAM     ((uint8_t*)0xC400)
#define C64_FONT_RAM    ((uint8_t*)0xC800)
#define C64_TILES_RAM   ((uint8_t*)0xCC00)
#define C64_COLOR_RAM   ((uint8_t*)0xD800)

/* Sprite slot pointer indices in VIC Bank 3: ptr = (addr - 0xC000) / 64 */
#define SPR_PTR_BASE        16u /* $C400 */
#define SPR_PTR_K81_OUT     16u /* $C400: K-81 hires outline (flipped dynamically) */
#define SPR_PTR_K81_MC      17u /* $C440: K-81 multicolor fill */
#define SPR_PTR_ELARA_OUT   18u /* $C480: Elara hires outline */
#define SPR_PTR_ELARA_MC    19u /* $C4C0: Elara multicolor fill */
#define SPR_PTR_ELARA_HAIR  20u /* $C500: Elara golden-chestnut curly hair */
#define SPR_PTR_ELARA_MOUTH 21u /* $C540: Elara crisp red mouth dot */
#define SPR_PTR_BEACON      22u /* $C580: Bouncing yellow objective arrow */
#define SPR_PTR_SPARK       23u /* $C5C0: Tool-swing spark */
#define SPR_PTR_STEAM0      24u /* $C600: Steam plume 0 */
#define SPR_PTR_STEAM1      25u /* $C640: Steam plume 1 */
#define SPR_PTR_ARC         26u /* $C680: Electric floor arc */

/* HUD Side Panel sits on cols 30..39, rows 0..23; bottom toast/prompt on row 24! */
#define HUD_COL     30

/* C64-specific metatile IDs (each maps to a 2x2 char block + 16-color Color RAM value) */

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

    MT_WALL_TOP,
    MT_WALL_FACE,
    MT_WALL_AMBER,
    MT_WALL_LED,
    MT_VOID,

    MT_DOOR_OPEN_N,
    MT_DOOR_LOCK_N,
    MT_DOOR_OPEN_E,
    MT_DOOR_LOCK_E,
    MT_DOOR_OPEN_W,
    MT_DOOR_LOCK_W,
    MT_DOOR_OPEN_S,

    MT_POD_OPEN,
    MT_POD_CLOSED,
    MT_POD_BROKEN,
    MT_CRT,
    MT_CRT_AMBER,
    MT_VALVE_OFF,
    MT_VALVE_ON,
    MT_BREAKER_OFF,
    MT_BREAKER_ON,
    MT_LOCKER_CLOSED,
    MT_LOCKER_OPEN,
    MT_CRATE,
    MT_CRATE_LIT,
    MT_DATAPAD,
    MT_MEDKIT,
    MT_PLAQUE,
    MT_VIEWPORT_SHUT,
    MT_VIEWPORT_OPEN,
    MT_KEYPAD_LOCK,
    MT_KEYPAD_OPEN,
    MT_AI_MAINFRAME,
    MT_FUSION_CORE,
    MT_PYLON_OFF,
    MT_PYLON_ON,
    MT_CONDUIT_OFF,
    MT_CONDUIT_ON,
    MT_COUNT
} MetaTileId;

/* --------------------------------------------------------------------------
 * C64 Timed Room Hazards (Submerged Corridor Steam Jets & AI Core Arc)
 * Active whenever ((s_tick + phase) % period) < on_ticks.
 * -------------------------------------------------------------------------- */
typedef struct {
    uint8_t type;     /* 1 = steam plume (cyan), 2 = electric arc (light red) */
    uint8_t tx;       /* Hazard metatile X (0..14) */
    uint8_t ty;       /* Hazard metatile Y (0..11) */
    uint8_t period;   /* Full cycle length in frames */
    uint8_t on_ticks; /* Frames per cycle where hazard is lethal */
    uint8_t phase;    /* Frame phase offset so vents alternate */
} RoomHazard;

/* Active room buffer rebuilt on demand by `rooms_build_active()` to save RAM. */
typedef struct {
    uint8_t    id;                        /* Active RoomId (0..8) */
    uint8_t    grid[ROOM_ROWS][ROOM_COLS];/* 12x15 background metatile grid */
    RoomProp   props[MAX_ROOM_PROPS];     /* Interactive/solid props */
    uint8_t    prop_count;
    RoomDoor   doors[MAX_ROOM_DOORS];     /* Exits to neighboring rooms */
    uint8_t    door_count;
    RoomHazard hazards[MAX_ROOM_HAZARDS]; /* Timed steam/arc hazards */
    uint8_t    hazard_count;
    uint8_t    has_elara;                 /* 1 if Elara is present in room */
    uint8_t    elara_tx;                  /* Elara anchor tile X */
    uint8_t    elara_ty;                  /* Elara anchor tile Y */
    uint8_t    elara_dir;                 /* Elara default facing Dir */
    uint8_t    elara_welder;              /* 1 = Sector 4 plasma welder pose */
    uint8_t    beacon_tx;                 /* Yellow objective arrow tile X */
    uint8_t    beacon_ty;                 /* Yellow objective arrow tile Y */
    uint8_t    beacon_active;             /* 1 = show bouncing yellow arrow */
} RoomState;

/* Persistent cross-room state (`g_state`). Notice the `pending_*` flags at the
 * bottom: subsystems set a flag and return to `main()`'s flat loop instead of
 * nesting Story/Action calls, preventing 6502 stack overflow! */
typedef struct {
    uint8_t  scene;              /* Highest story scene reached (1..30) */
    uint8_t  room;               /* Current RoomId (0..8) */
    uint8_t  player_tx;          /* K-81 metatile X (0..14) */
    uint8_t  player_ty;          /* K-81 metatile Y (0..11) */
    uint8_t  player_dir;         /* K-81 facing Dir */
    uint8_t  inside_pod;         /* 1 if sealed inside cryo pod */
    uint8_t  hp;                 /* Health in half-hearts (6 = 3 full hearts) */
    uint8_t  max_hp;
    uint8_t  has_uniform;        /* 1 = Leader Grey uniform + faster speed */
    uint8_t  has_multitool;      /* 1 = Digital multi-tool collected */
    uint8_t  has_coffee;         /* 1 = Contraband real coffee collected */
    uint8_t  shared_coffee;      /* 1 = Shared coffee with Elara */
    uint8_t  valves_mask;        /* Bits 0..2 = Submerged Corridor valves 1..3 */
    uint8_t  elevator_unlocked;  /* 1 = Bypass wheel turned, East door open */
    uint8_t  shaft_breaker;      /* 1 = Elevator shaft hatch powered */
    uint8_t  crate_tx;           /* Pushable cargo crate X (Maintenance Bay) */
    uint8_t  crate_ty;           /* Pushable cargo crate Y (Maintenance Bay) */
    uint8_t  crate_solved;       /* 1 = Cargo crate rests on sensor pad (6,5) */
    uint8_t  shutters_open;      /* 1 = Observation Deck blast shutters open */
    uint8_t  ai_core_unlocked;   /* 1 = Code 2028 entered on AI Core keypad */
    uint8_t  ai_core_fixed;      /* 1 = 3x3 Circuit Relay Bypass completed */
    uint8_t  pylons_mask;        /* Bits 0..2 = Sector 7 reactor pylons 1..3 */
    uint8_t  reactor_stabilized; /* 1 = Sector 7 Fusion Stabilizer committed */
    uint8_t  datapads_mask;      /* Bits 0..5 = Lore datapads 1..6 */
    uint8_t  medkit_taken;       /* 1 = Submerged Corridor medkit used */
    uint8_t  elara_bond;         /* Relationship score (sets Epilogue rank) */
    uint8_t  elara_suspicious;   /* Tracks cautious dialogue branches */
    uint8_t  sound_enabled;      /* 1 = SID audio ON, 0 = muted */
    uint16_t entered_rooms;      /* Bits 0..8 = visited rooms (Fast-Travel Map) */
    uint16_t play_seconds;       /* Elapsed play time counter */
    uint8_t  pending_script;     /* 0 = none; 1..30 = launch Story Scene ID */
    uint8_t  pending_circuit;    /* 1 = launch 3x3 Rotating Pipe puzzle */
    uint8_t  pending_gameover;   /* 1 = show Signal Lost screen */
    uint8_t  pending_ending;     /* 1 = show Part 1 Epilogue summary */
    uint8_t  pending_restart;    /* 1 = return to Title Screen & reset game */
    uint8_t  pending_room;       /* 0xFF = none; 0..8 = fast-travel target */
    uint8_t  pending_spawn_tx;
    uint8_t  pending_spawn_ty;
    uint8_t  pending_spawn_dir;
} GameState;

typedef struct {
    uint8_t tl, tr, bl, br;
    uint8_t color;
} C64MetaTile;

/* K-81 C64 Sprite Frame IDs (12 frames) */
#define K81_FR_DOWN_IDLE  0u
#define K81_FR_DOWN_W0    1u
#define K81_FR_DOWN_W2    2u
#define K81_FR_UP_IDLE    3u
#define K81_FR_UP_W0      4u
#define K81_FR_UP_W2      5u
#define K81_FR_SIDE_IDLE  6u
#define K81_FR_SIDE_W0    7u
#define K81_FR_SIDE_W1    8u
#define K81_FR_SIDE_W2    9u
#define K81_FR_SIDE_W3   10u
#define K81_FR_SIDE_DASH 11u
#define K81_FR_COUNT     12u

/* Elara C64 Sprite Frame IDs (10 frames) */
#define ELARA_FR_DOWN_IDLE    0u
#define ELARA_FR_DOWN_BLINK   1u
#define ELARA_FR_UP_IDLE      2u
#define ELARA_FR_SIDE_IDLE    3u
#define ELARA_FR_SIDE_W0      4u
#define ELARA_FR_SIDE_W1      5u
#define ELARA_FR_SIDE_W2      6u
#define ELARA_FR_SIDE_W3      7u
#define ELARA_FR_SIDE_WELDER0 8u
#define ELARA_FR_SIDE_WELDER1 9u
#define ELARA_FR_COUNT       10u

/* Input bitmask (unified Joystick Port 2 + Keyboard WASD/Arrows) */
#define INP_UP     0x01u
#define INP_DOWN   0x02u
#define INP_LEFT   0x04u
#define INP_RIGHT  0x08u
#define INP_ACT    0x10u
#define INP_DASH   0x20u
#define INP_MENU   0x40u
#define INP_QUIT   0x80u

extern GameState g_state;
extern RoomState g_room;
extern char      g_toast[41];
extern uint8_t   g_toast_timer;

/* c64_gfx.c assets */
extern const uint8_t     C64_ACTION_TILES_COUNT;
extern const uint8_t     C64_CIRCUIT_TILE_BASE;
extern const uint8_t     C64_ACTION_CHARSET[];
extern const C64MetaTile C64_METATILES[];
extern const uint8_t     C64_K81_OUTLINE[];
extern const uint8_t     C64_K81_MCFILL[];
extern const uint8_t     C64_ELARA_OUTLINE[];
extern const uint8_t     C64_ELARA_MCFILL[];
extern const uint8_t     C64_ELARA_HAIR[];
extern const uint8_t     C64_FX_SPRITES[];

/* main.c story bridge helpers (callable from action/interact modules!) */
void    c64_state_init_new_game(void);
void    c64_state_retry_scene28(void);
void    c64_set_toast(const char* text, uint8_t frames);
uint8_t c64_count_bits8(uint8_t v);
void    c64_run_story_scene(uint8_t scene_id);
void    c64_show_dialog_box(const char* title, const char* body);
void    c64_draw_char_textmode(uint8_t col, uint8_t row, char ch, uint8_t color);
void    c64_draw_str_textmode(uint8_t col, uint8_t row, const char* s, uint8_t color);
void    c64_clear_textmode(uint8_t color);
void    c64_enter_action_video_mode(void);
void    c64_enter_story_video_mode(void);
uint8_t c64_poll_input(void);
void    c64_wait_release(void);
void    c64_wait_vblank(void);

/* c64_sfx.c */
void sfx_init(void);
void sfx_play(uint8_t sfx_id);
void sfx_tick(void);

/* c64_rooms.c */
void    rooms_build_active(void);
void    rooms_render_active(void);
uint8_t rooms_is_tile_walkable(uint8_t tx, uint8_t ty);
void    rooms_draw_metatile(uint8_t gx, uint8_t gy, uint8_t meta_id);
const char* rooms_get_name(uint8_t room_id);
const char* rooms_get_objective(void);
void    rooms_get_spawn(uint8_t room_id, uint8_t* tx, uint8_t* ty, uint8_t* dir);
void    rooms_show_lock_message(uint8_t lock_msg_id);
const char* rooms_get_target_prompt(uint8_t target_id);

/* c64_interact.c */
void interact_handle(uint8_t target_id);
void interact_show_datapad(uint8_t pad_idx);
void interact_show_gameover(void);
void interact_show_ending(void);

/* c64_action.c */
void    action_run_loop(void);
uint8_t action_run_circuit_puzzle(void);
void    action_open_chapter_jump(void);

#endif /* C64_STATE_H */
