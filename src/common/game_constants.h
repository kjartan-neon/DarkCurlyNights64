/* ==========================================================================
 * DarkCurlyNights64 — Common Platform-Independent Definitions
 * src/common/game_constants.h
 *
 * ARCHITECTURE OVERVIEW FOR NEW DEVELOPERS:
 * -----------------------------------------
 * This project supports two retro 8-bit targets from one shared game design:
 *   1. Commodore 64 (src/c64/) — MOS 6510 CPU, VIC-II graphics, SID audio
 *   2. Game Boy     (src/gb/)  — SM83 CPU, DMG/CGB PPU tiles, 4-ch APU audio
 *
 * Anything in src/common/ has ZERO hardware dependencies and is included by
 * BOTH platforms:
 *   - game_constants.h  : Shared world dimensions, room IDs, directions,
 *                         sound effect IDs, interactive target IDs, and
 *                         room prop/door record formats.
 *   - generated_story.h : The 30-scene branching narrative and choices.
 * ========================================================================== */
#ifndef GAME_CONSTANTS_H
#define GAME_CONSTANTS_H

#include <stdint.h>

/* --------------------------------------------------------------------------
 * Logical Room Grid Dimensions
 *
 * Every station chamber is modeled on a 15-column by 12-row metatile grid
 * (matching the original web prototype). Each metatile represents a 16x16
 * logical pixel square (2x2 hardware 8x8 tiles on both C64 and Game Boy):
 *   - On C64      : 15x12 metatiles = 30x24 character cells, so the ENTIRE
 *                   room fits on screen at once beside a 10-column HUD!
 *   - On Game Boy : The 160x120 action viewport smoothly scrolls over the
 *                   240x192 pixel room with a 3-row Window HUD at the bottom.
 * -------------------------------------------------------------------------- */
#define ROOM_COLS        15
#define ROOM_ROWS        12
#define META_PX          16
#define ROOM_PX_W        (ROOM_COLS * META_PX) /* 240 logical pixels wide */
#define ROOM_PX_H        (ROOM_ROWS * META_PX) /* 192 logical pixels tall */

/* --------------------------------------------------------------------------
 * Station Rooms (9 Interconnected Chambers of Project Aethelred)
 *
 * Used as array indices, bit positions in `entered_rooms` (fast-travel map),
 * and `target_room` values inside RoomDoor definitions.
 * -------------------------------------------------------------------------- */
typedef enum {
    ROOM_STASIS_BAY = 0,          /* Act 1 start: cryo pods, CRT, finale pod */
    ROOM_SUBMERGED_CORRIDOR = 1,  /* Flooded walkway: 3 valves + steam vents */
    ROOM_ELEVATOR_SHAFT = 2,      /* Vertical ladder climb + ledge breaker */
    ROOM_MAINTENANCE_BAY = 3,     /* Crate-push pressure pad, Leader suit, coffee */
    ROOM_MAIN_CORRIDOR = 4,       /* Sector 4 Hub: meet Elara + AI keypad (2028) */
    ROOM_OBSERVATION_DECK = 5,    /* Blast shutters over frozen North Sea */
    ROOM_AI_CORE = 6,             /* Electric arc hazard + 3x3 Circuit Bypass */
    ROOM_SECTOR_7 = 7,            /* Fusion core + 3 reactor balance pylons */
    ROOM_HIDDEN_TUNNEL = 8,       /* Climax conduit hideout with Elara */
    ROOM_COUNT = 9
} RoomId;

/* --------------------------------------------------------------------------
 * Facing Directions
 *
 * Shared by player movement, door traversal, crate pushing, and Elara NPC
 * facing animations.
 * -------------------------------------------------------------------------- */
typedef enum {
    DIR_DOWN = 0,
    DIR_UP = 1,
    DIR_LEFT = 2,
    DIR_RIGHT = 3
} Dir;

/* --------------------------------------------------------------------------
 * Sound Effect Identifiers
 *
 * Gameplay code calls `sfx_play(SFX_...)` using these platform-neutral IDs.
 * Each platform maps them to its native synthesizer:
 *   - C64      : src/c64/c64_sfx.c (MOS 6581/8580 SID registers at $D400)
 *   - Game Boy : src/gb/sfx_gb.c   (DMG/CGB APU pulse & noise channels)
 * -------------------------------------------------------------------------- */
typedef enum {
    SFX_CURSOR = 0,   /* UI highlight move / page turn */
    SFX_CONFIRM = 1,  /* Positive selection / dialog confirm */
    SFX_BLIP = 2,     /* Generic inspection / pipe rotation */
    SFX_STEP = 3,     /* Footstep click while walking */
    SFX_DOOR = 4,     /* Bulkhead door transition / shutters opening */
    SFX_ITEM = 5,     /* Pickup collected / puzzle milestone solved */
    SFX_HURT = 6,     /* Player hit by steam vent or electric arc */
    SFX_ALARM = 7,    /* Game Over / lockdown klaxon */
    SFX_DENY = 8,     /* Locked door / prerequisite not yet met */
    SFX_DASH = 9      /* Pegasus Dash burst whoosh */
} SfxId;

/* --------------------------------------------------------------------------
 * Interactive Target IDs
 *
 * Every inspectable prop, pickup, NPC, puzzle console, and door slot across
 * all 9 rooms has a unique TargetId. When the player presses Action (SPACE
 * on C64 / A on Game Boy), the engine looks up the tile in front of K-81,
 * obtains its TargetId, and dispatches it to `interact_handle()`.
 * -------------------------------------------------------------------------- */
typedef enum {
    TARGET_NONE = 0,
    TARGET_POD_PLAYER,      /* K-81's own cryo pod (also triggers Scene 30 finale) */
    TARGET_POD_L12,         /* Dormant Leader L-12 pod */
    TARGET_POD_DORMANT,     /* Background sleeper cryo pod */
    TARGET_CRT_STASIS,      /* Stasis Bay diagnostic terminal (Scene 3) */
    TARGET_PLAQUE_STASIS,   /* Project Aethelred history plaque */
    TARGET_PAD_1,           /* Collectible Lore Datapad #1 (Stasis Bay) */
    TARGET_PAD_2,           /* Collectible Lore Datapad #2 (Submerged Corridor) */
    TARGET_PAD_3,           /* Collectible Lore Datapad #3 (Maintenance Bay) */
    TARGET_PAD_4,           /* Collectible Lore Datapad #4 (Sector 4 Hub) */
    TARGET_PAD_5,           /* Collectible Lore Datapad #5 (AI Core) */
    TARGET_PAD_6,           /* Collectible Lore Datapad #6 (Sector 7) */
    TARGET_MEDKIT_SUB,      /* Emergency medkit in Submerged Corridor */
    TARGET_VALVE_1,         /* Steam pressure valve #1 */
    TARGET_VALVE_2,         /* Steam pressure valve #2 */
    TARGET_VALVE_3,         /* Steam pressure valve #3 */
    TARGET_BYPASS_WHEEL,    /* East bulkhead manual bypass wheel (requires 3 valves) */
    TARGET_VIEWPORT,        /* Underwater viewport */
    TARGET_SHAFT_BREAKER,   /* Elevator shaft hatch power breaker */
    TARGET_LOCKER_UNIFORM,  /* Grey Leader Uniform + Multitool locker (Scene 9) */
    TARGET_LOCKER_COFFEE,   /* Contraband Real Coffee locker (requires crate pad) */
    TARGET_CRATE_PUSH,      /* Pushable heavy cargo crate in Maintenance Bay */
    TARGET_AI_KEYPAD,       /* AI Core door keypad (override code 2028) */
    TARGET_SHUTTER_CONSOLE, /* Observation Deck blast shutter switch (Scene 12) */
    TARGET_PLAQUE_2028,     /* Foundation plaque hinting override code 2028 */
    TARGET_RELAY_PANEL,     /* Launches the 3x3 Rotating Pipe Circuit Bypass */
    TARGET_CRT_AI,          /* AI Core mainframe terminal (Scene 19) */
    TARGET_CRT_STABILIZER,  /* Sector 7 Fusion Stabilizer CRT (requires 3 pylons) */
    TARGET_FUSION_CORE,     /* Central Sector 7 fusion reactor core */
    TARGET_PYLON_1,         /* Reactor balance pylon #1 */
    TARGET_PYLON_2,         /* Reactor balance pylon #2 */
    TARGET_PYLON_3,         /* Reactor balance pylon #3 */
    TARGET_ELARA,           /* Elara NPC (context-sensitive per room & scene!) */
    TARGET_PROP_GENERIC,    /* Decorative solid prop (crates, mainframes, etc.) */
    TARGET_DOOR_0,          /* Door slot 0 in active room */
    TARGET_DOOR_1,          /* Door slot 1 in active room */
    TARGET_DOOR_2,          /* Door slot 2 in active room */
    TARGET_DOOR_3           /* Door slot 3 in active room */
} TargetId;

/* --------------------------------------------------------------------------
 * Shared Room Prop & Door Data Structures
 *
 * Each active room dynamically populates fixed-size arrays of props and doors
 * so no heap allocation (malloc/free) is ever needed on 8-bit RAM!
 * -------------------------------------------------------------------------- */
#define MAX_ROOM_PROPS   14
#define MAX_ROOM_DOORS    4
#define MAX_ROOM_HAZARDS  2

/* Bit flags for RoomProp.flags */
#define PROP_SOLID    0x01  /* Blocks player & crate movement */
#define PROP_PICKUP   0x02  /* Auto-collected when K-81 walks onto its tile */
#define PROP_PUSHABLE 0x04  /* Can be pushed 1 tile when K-81 walks into it */

typedef struct {
    uint8_t target_id;  /* TargetId triggered when inspected/collected */
    uint8_t meta_tile;  /* Platform-specific MetaTileId used to draw this prop */
    uint8_t tx;         /* Top-left metatile X coordinate (0..14) */
    uint8_t ty;         /* Top-left metatile Y coordinate (0..11) */
    uint8_t w;          /* Width in metatiles (usually 1, Fusion Core is 2x2) */
    uint8_t h;          /* Height in metatiles */
    uint8_t flags;      /* Combination of PROP_SOLID / PROP_PICKUP / PROP_PUSHABLE */
} RoomProp;

typedef struct {
    uint8_t tx;          /* Wall tile X where the door graphic sits */
    uint8_t ty;          /* Wall tile Y where the door graphic sits */
    uint8_t trigger_tx;  /* Adjacent floor tile X K-81 stands on to enter */
    uint8_t trigger_ty;  /* Adjacent floor tile Y K-81 stands on to enter */
    uint8_t dir;         /* Direction K-81 must push/face to walk through */
    uint8_t target_room; /* Destination RoomId */
    uint8_t spawn_tx;    /* Landing metatile X inside destination room */
    uint8_t spawn_ty;    /* Landing metatile Y inside destination room */
    uint8_t spawn_dir;   /* Facing Dir after entering destination room */
    uint8_t locked;      /* 1 = sealed bulkhead (shows lock_msg_id dialog) */
    uint8_t lock_msg_id; /* Index into rooms_show_lock_message() table */
} RoomDoor;

#endif /* GAME_CONSTANTS_H */
