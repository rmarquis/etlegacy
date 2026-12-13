/*
 * sotabot_abi.h — SOTA bot library C ABI for ET:Legacy.
 *
 * Source of truth: this repository. The etlegacy fork vendors a full copy of
 * this single file (see docs/design/integration.md §1/§2); the version
 * handshake catches drift at init.
 *
 * Scope (docs/design/integration.md §4): two function tables exchanged at
 * init; the game→library table (sota_engine_vtable_t) is pinned here in full.
 * The library→game export table (sota_library_api_t) is pinned, with its one
 * export sotabot_get_api (round 18, G66). The push-only event feed (integration.md §6) is defined here;
 * its glue-side emit points are the choke points + triggers recorded in
 * integration.md §6 (G_AddEvent, the temp-entity path, ClientEvents pmove
 * consumption, and the script-trigger path — the Omni-Bot Bot_Event_* sites
 * are the coverage checklist).
 */

#ifndef SOTABOT_ABI_H
#define SOTABOT_ABI_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * NFR-M1: the ABI grows only by version bump.
 * v2: round_info + objective_inventory capabilities, notify_client sota_bot
 *     flag, documented cmd.angles encoding of the facing.
 * v3: bot_self_state + team_markers capabilities; sota_entity_t gains health,
 *     life state and held weapon; SOTA_OBJ_SPAWN inventory kind.
 * v4: every weapon field carries a SOTA_WEAPON_* id, never a raw game id (the
 *     glue translates both ways); weapons.json keys on these ids.
 * v5: sota_objective_t gains carrier_num, the client carrying a CARRY
 *     objective (escort and intercept of carriers, G44).
 * v6: sota_self_state_t gains stamina (the sprint bar), touching_objective
 *     (the objective trigger the bot touches this frame) and ammo_max (the held
 *     weapon's full load, G58); sota_entity_t gains max_health (G54); the
 *     library exports sotabot_get_api (G66).
 * v7: the inputs of the plan's context checks (round 20, G72), each one a
 *     thing the player at that seat sees: sota_self_state_t gains the weapon
 *     bank, stance, fire-support flags and restricted weapons; the round info
 *     gains each team's landmines left, sudden death and friendly fire;
 *     sota_entity_t gains view_yaw; traces report SOTA_SURF_* bits; the
 *     voice event; three hint families; the own_explosives query; the use,
 *     alternate-attack, zoom and prone buttons (G70).
 * v8: the limbo choice is typed (round 21, G73): set_loadout replaces the
 *     console text the library sent through bot_command, which now carries
 *     only the voice macros; sota_objective_t gains armed and armed_by (G74).
 * v9: the library prints (round 23, G76): the engine vtable gains print,
 *     one console line per call of at most SOTA_PRINT_MAX bytes.
 * v10: what the HUD shows of the water (round 27, G85): sota_self_state_t
 *     gains water_level and air_left (the breath bar).
 * v11: the contents at a point (round 28, G87): the engine vtable gains
 *     point_contents; SOTA_CONTENT_WATER joins the content bits.
 * v12: a locked door (round 29, G89): SOTA_HINT_DOOR_LOCKED joins the
 *     cursor-hint families; the vtable is unchanged.
 * v13: carry objectives that give out several items (round 47, G119): a carry
 *     entry's stages is the item count, at_home / home_origin the items at
 *     home, out_n / out[] every item out; SOTA_OBJSTATUS_SECURED once every
 *     item is delivered.
 */
#define SOTA_ABI_VERSION 13u

/*
 * v9: the longest text one print call carries, its newline included; the
 * library splits longer text at newlines and hard-wraps a longer line, so the
 * glue passes each call straight to the console (G_Printf's buffer is 1024).
 */
#define SOTA_PRINT_MAX 1000u

/*
 * ABI-defined content-mask bits (requirements Constraints; integration.md §4):
 * the library composes these; the glue translates them into game MASK_*
 * constants — no game-side value is ever hardcoded library-side.
 */
#define SOTA_CONTENT_SOLID (1u << 0)
#define SOTA_CONTENT_BODY  (1u << 1)
#define SOTA_CONTENT_WATER (1u << 2) /* v11: point_contents only; never a trace mask */

/*
 * Standard ET usercmd button bits the library may set (FR-A4: encoding
 * identical to human clients). Channeled mechanics hold a button by
 * re-asserting it in every per-frame input (level semantics, no latching).
 */
#define SOTA_BUTTON_FIRE        0x0001u
#define SOTA_BUTTON_CROUCH      0x0004u
#define SOTA_BUTTON_SPRINT      0x0008u
#define SOTA_BUTTON_LEAN_LEFT   0x0010u
#define SOTA_BUTTON_LEAN_RIGHT  0x0020u
#define SOTA_BUTTON_RELOAD      0x0040u
#define SOTA_BUTTON_JUMP        0x0080u
/* v7 (G70): every bit is a level. The game's prone key is a toggle, so the
 * glue presses it when the bot's stance and SOTA_BUTTON_PRONE disagree. */
#define SOTA_BUTTON_USE         0x0100u  /* BUTTON_ACTIVATE */
#define SOTA_BUTTON_ALT_FIRE    0x0200u  /* WBUTTON_ATTACK2 */
#define SOTA_BUTTON_ZOOM        0x0400u  /* WBUTTON_ZOOM */
#define SOTA_BUTTON_PRONE       0x0800u  /* be prone (WBUTTON_PRONE, toggled) */
#define SOTA_BUTTON_MASK_ALL    0x0fffu

typedef struct { float x, y, z; } sota_vec3_t;

/*
 * v4 stable weapon identity (docs/design/overview.md §6.5; integration.md §4).
 * One id per game weapon, team variants included; values never change across
 * versions (append only). The glue translates game weapon numbers to and from
 * these ids; the library and weapons.json never see game numbers.
 */
enum {
    SOTA_WEAPON_NONE = -1,
    SOTA_WEAPON_KNIFE = 0,
    SOTA_WEAPON_LUGER,
    SOTA_WEAPON_COLT,
    SOTA_WEAPON_LUGER_SILENCED,
    SOTA_WEAPON_COLT_SILENCED,
    SOTA_WEAPON_AKIMBO_LUGER,
    SOTA_WEAPON_AKIMBO_COLT,
    SOTA_WEAPON_AKIMBO_LUGER_SILENCED,
    SOTA_WEAPON_AKIMBO_COLT_SILENCED,
    SOTA_WEAPON_MP40,
    SOTA_WEAPON_THOMPSON,
    SOTA_WEAPON_STEN,
    SOTA_WEAPON_FG42,
    SOTA_WEAPON_FG42_SCOPE,
    SOTA_WEAPON_KAR98,
    SOTA_WEAPON_GARAND,
    SOTA_WEAPON_K43,
    SOTA_WEAPON_GARAND_SCOPE,
    SOTA_WEAPON_K43_SCOPE,
    SOTA_WEAPON_GPG40,          /* Axis rifle grenade */
    SOTA_WEAPON_M7,             /* Allied rifle grenade */
    SOTA_WEAPON_PANZERFAUST,
    SOTA_WEAPON_BAZOOKA,
    SOTA_WEAPON_FLAMETHROWER,
    SOTA_WEAPON_MOBILE_MG42,
    SOTA_WEAPON_MOBILE_BROWNING,
    SOTA_WEAPON_MORTAR,         /* Axis granatwerfer */
    SOTA_WEAPON_MORTAR2,        /* Allied mortar */
    SOTA_WEAPON_GRENADE_AXIS,
    SOTA_WEAPON_GRENADE_ALLIES,
    SOTA_WEAPON_DYNAMITE,
    SOTA_WEAPON_LANDMINE,
    SOTA_WEAPON_SATCHEL,
    SOTA_WEAPON_SATCHEL_DETONATOR,
    SOTA_WEAPON_SMOKE_MARKER,   /* Field Ops airstrike canister */
    SOTA_WEAPON_SMOKE_BOMB,     /* Covert Ops smoke */
    SOTA_WEAPON_BINOCULARS,
    SOTA_WEAPON_SYRINGE,
    SOTA_WEAPON_MEDKIT,
    SOTA_WEAPON_ADRENALINE,
    SOTA_WEAPON_AMMO_PACK,
    SOTA_WEAPON_PLIERS,
    SOTA_WEAPON_MOUNTED_MG,     /* emplaced or vehicle MG while mounted */
    SOTA_WEAPON_COUNT
};

/*
 * Trace result (integration.md §4 "rich result"): fraction, end position,
 * surface normal (wall sliding), surface flags (ladder detection on contact),
 * hit entity.
 */
typedef struct {
    bool hit;
    float fraction;            /* 0.0 = at start, 1.0 = full ray (miss) */
    sota_vec3_t endpos;
    sota_vec3_t normal;        /* surface normal at the hit (wall sliding) */
    unsigned int surface_flags; /* v7: SOTA_SURF_* bits, translated by the glue
                                   from the game's SURF_* flags (raw before v7) */
    int entity_num;            /* -1 when no entity hit */
} sota_trace_result_t;

/* v7 trace surface bits (G72): sky_visible and ladder contact. */
#define SOTA_SURF_SKY     (1u << 0)  /* SURF_SKY or SURF_NOIMPACT: open sky */
#define SOTA_SURF_LADDER  (1u << 1)  /* SURF_LADDER */

/*
 * Entity snapshot. The ABI carries true values for every player; fairness is
 * the library's (docs/design/overview.md §6.4): Perception admits teammates'
 * health and life state, an enemy's life state only while in sight, and never
 * reads anyone's ammo or power bar. Velocity is deliberately absent; the
 * library estimates it from successive positions.
 */
enum {
    SOTA_LIFE_ALIVE = 0,
    SOTA_LIFE_DOWN,            /* wounded, revivable (dead, not in limbo) */
    SOTA_LIFE_GIBBED,          /* dead, not revivable, body still present */
    SOTA_LIFE_LIMBO            /* no body: in limbo or spectating */
};
typedef struct {
    int num;
    int team;                  /* 0 free, 1 Axis, 2 Allies */
    int cls;                   /* 0..4, -1 if none */
    sota_vec3_t origin;
    /* v3 */
    int health;                /* current health; <= 0 when not alive */
    int life_state;            /* SOTA_LIFE_* */
    int weapon;                /* held weapon, SOTA_WEAPON_* (v4) */
    /* v6 */
    int max_health;            /* current max health (class, Medics, skills) */
    /* v7 */
    float view_yaw;            /* body facing, degrees (ps.viewangles[YAW]); Perception
                                  admits an enemy's only while in sight */
} sota_entity_t;

/*
 * v3 per-bot self-state: what the player's own HUD shows, copied glue-side from
 * the bot's playerState each frame. The cursor hint mirrors
 * ps.serverCursorHint / serverCursorHintVal (G_CheckForCursorHints), translated
 * to SOTA_HINT_* families so no game HINT_* value is hardcoded library-side.
 */
enum {
    SOTA_HINT_NONE = 0,
    SOTA_HINT_REVIVE,
    SOTA_HINT_CONSTRUCT,       /* build / repair (pliers) */
    SOTA_HINT_DISARM,          /* defuse dynamite, satchel, mine */
    SOTA_HINT_BREAKABLE,       /* any-damage breakable */
    SOTA_HINT_BREAKABLE_DYNAMITE, /* dynamite-only breakable */
    SOTA_HINT_UNIFORM,
    SOTA_HINT_MOUNT,           /* mounted MG / emplaced gun */
    SOTA_HINT_PICKUP_HEALTH,
    SOTA_HINT_PICKUP_AMMO,
    SOTA_HINT_PICKUP_WEAPON,
    SOTA_HINT_PICKUP_OBJECTIVE,
    SOTA_HINT_DOOR,
    SOTA_HINT_BUTTON,
    SOTA_HINT_ACTIVATE,
    /* v7 */
    SOTA_HINT_PICKUP_RESTRICTED, /* HINT_RESTRICTED: a weapon pickup the server refuses */
    SOTA_HINT_MINE_SPOTTING,     /* HINT_LANDMINE: spotting in progress, value 0..250 */
    SOTA_HINT_DISARM_BLOCKED,    /* HINT_NO_DARM_FIRST_REVIVE: plier work on dynamite blocked */
    /* v12 */
    SOTA_HINT_DOOR_LOCKED        /* HINT_DOOR_LOCKED, HINT_DOOR_ROTATING_LOCKED: the bot's team
                                    cannot open it (SOTA_HINT_DOOR is now unlocked doors only) */
};

/* v7 stance (G72) and fire-support flags (the charge bar's colours). */
enum {
    SOTA_STANCE_STAND = 0,
    SOTA_STANCE_CROUCH,        /* PMF_DUCKED */
    SOTA_STANCE_PRONE          /* EF_PRONE */
};
#define SOTA_FS_NO_AIRSTRIKE  (1u << 0)  /* !G_AvailableAirstrike: NO_AIRSTRIKE in ps.ammo[WP_ARTY] */
#define SOTA_FS_NO_ARTILLERY  (1u << 1)  /* !G_AvailableArtillery: NO_ARTILLERY */
#define SOTA_MAX_WEAPON_BANK  16

/* One carried weapon, as the weapon HUD shows it; alternate modes (scoped
 * rifles, rifle-grenade launchers, the set MG) are their own entries. */
typedef struct {
    int weapon;                /* SOTA_WEAPON_* */
    int clip;                  /* ps.ammoclip[BG_FindClipForWeapon] */
    int reserve;               /* ps.ammo[BG_FindAmmoForWeapon] */
    int clip_max;              /* the weapon's clip size; 0 if it uses no clip */
} sota_weapon_slot_t;
typedef struct {
    int         health;
    int         max_health;
    float       power_charge;     /* power bar, 0.0 empty .. 1.0 full */
    int         weapon;           /* held weapon, SOTA_WEAPON_* (v4) */
    int         ammo_clip;        /* rounds in the held weapon's clip */
    int         ammo_reserve;     /* reserve rounds for the held weapon */
    int         grenades;         /* class grenades left */
    int         syringes;         /* medic syringes left; 0 for other classes */
    int         cursor_hint;      /* SOTA_HINT_* */
    int         cursor_hint_val;  /* hint value (e.g. build progress), -1 if none */
    int         cursor_hint_entity; /* entity the hint refers to, -1 if none */
    bool        carrying_objective;
    bool        disguised;
    sota_vec3_t view_angles;      /* pitch, yaw, roll in degrees */
    float       spread;           /* current spread scale (ps.aimSpreadScale), 0.0 .. 1.0 */
    /* v6 */
    float       stamina;          /* sprint bar, STAT_SPRINTTIME / SPRINTTIME, 0.0 .. 1.0 */
    int         touching_objective; /* entity_num of the objective trigger (an
                                       inventory entry) the bot touches this frame,
                                       from the game's own trigger touches; -1 if none */
    int         ammo_max;         /* held weapon's full load: its clip capacity if it uses a
                                     clip, plus BG_MaxAmmoForWeapon (class, skills); 0 if none */
    /* v7 */
    int         stance;           /* SOTA_STANCE_* */
    unsigned int fire_support;    /* SOTA_FS_* (the bot's team's budgets, as its HUD shows) */
    unsigned long long restricted_weapons; /* bit (1 << SOTA_WEAPON_*): weapons G_IsWeaponDisabled
                                     refuses the bot's team (the limbo panel greys them) */
    int         weapon_count;     /* entries of weapons used */
    sota_weapon_slot_t weapons[SOTA_MAX_WEAPON_BANK]; /* ps->weapons, alternate modes included */
    /* v10 */
    int         water_level;      /* the entity's waterlevel: 0 dry, 1 feet, 2 waist, 3 head under */
    float       air_left;         /* breath bar, STAT_AIRLEFT / HOLDBREATHTIME, 0.0 .. 1.0 */
} sota_self_state_t;

/*
 * v3 team markers: the game's own team-shared state (overview.md §6.4), read
 * per team. Every entry is something a human on that team sees on the HUD or
 * the command map.
 */
enum {
    SOTA_MARKER_MINE = 0,        /* landmine spotted by a Covert Ops */
    SOTA_MARKER_ARTILLERY,       /* pending artillery target */
    SOTA_MARKER_AIRSTRIKE,       /* pending airstrike marker */
    SOTA_MARKER_REVEALED_COVERT  /* disguised enemy Covert Ops revealed */
};
typedef struct {
    int         kind;            /* SOTA_MARKER_* */
    int         entity_num;      /* marked entity, -1 if none */
    sota_vec3_t origin;
    unsigned int time_ms;        /* server time the marker was set */
} sota_marker_t;

/*
 * Per-frame bot output the library pushes through the sink (FR-A4), sent every
 * server frame for every bot. facing is the absolute view (pitch, yaw, roll) in
 * degrees; the glue encodes it as usercmd angles relative to the client's
 * delta_angles — exactly how a human client's input arrives — and never sets
 * the view directly, so the server's turn-induced spread and recoil apply to
 * bots unchanged (FR-B22).
 */
typedef struct {
    sota_vec3_t facing;        /* absolute view angles, degrees */
    sota_vec3_t move;          /* world-space move direction */
    unsigned int buttons;      /* SOTA_BUTTON_* bitfield */
    int weapon;                /* selected weapon, SOTA_WEAPON_* (v4) */
} sota_bot_input_t;

/*
 * Push-only event feed (integration.md §6): the game calls notify_event at
 * emit points; the library copies synchronously and defers processing to
 * update(). Game-side EV_* codes are translated to ABI-stable SOTA_EVENT_*
 * values by the glue at the hook site — no game constant is ever hardcoded
 * library-side. Events the glue does not map are not forwarded.
 *
 * Payload field semantics are per group:
 *  - OBITUARY: other_entity = victim, other_entity2 = killer, weapon, parm = means-of-death
 *  - PAIN: parm = health;  PLAYER_REVIVE: other_entity = revived client
 *  - FIRE_*: entity = shooter, weapon = fired weapon
 *  - MISSILE_* / EXPLOSION: origin = impact point, other_entity = hit entity
 *    (-1 on world miss), weapon = projectile class
 *  - BULLET_IMPACT: origin = impact point, other_entity = shooter, parm = surface
 *  - FOOTSTEP / FOOTSPLASH / STEP: parm = surface material;  FALL: parm = fall class
 *  - SOUND / SOUND_GLOBAL: parm = sound index, aux = volume when the emit point has it
 *  - FLAG_INDICATOR: parm = team state;  MOUNTED_MG_STATE: parm = repaired/built
 * Fields not meaningful for an event are set to -1 / zero.
 */
enum {
    /* combat */
    SOTA_EVENT_OBITUARY = 0,
    SOTA_EVENT_PAIN,
    SOTA_EVENT_PLAYER_HIT,
    SOTA_EVENT_PLAYER_REVIVE,
    SOTA_EVENT_GIB,
    SOTA_EVENT_MEDIC_CALL,
    /* weapon fire */
    SOTA_EVENT_FIRE_WEAPON,
    SOTA_EVENT_FIRE_WEAPON_ALT,
    SOTA_EVENT_FIRE_WEAPON_LASTSHOT,
    SOTA_EVENT_FIRE_WEAPON_MG42,
    SOTA_EVENT_FIRE_WEAPON_MOUNTED_MG,
    SOTA_EVENT_FIRE_WEAPON_AA,
    SOTA_EVENT_SPINUP,
    SOTA_EVENT_WEAPON_OVERHEAT,
    SOTA_EVENT_NO_AMMO,
    SOTA_EVENT_CHANGE_WEAPON,
    /* impacts & explosions */
    SOTA_EVENT_MISSILE_HIT,
    SOTA_EVENT_MISSILE_MISS,
    SOTA_EVENT_MISSILE_MISS_SMALL,
    SOTA_EVENT_MISSILE_MISS_LARGE,
    SOTA_EVENT_MORTAR_IMPACT,
    SOTA_EVENT_MORTAR_MISS,
    SOTA_EVENT_SHELL_FALLING,
    SOTA_EVENT_BULLET_IMPACT,
    SOTA_EVENT_GRENADE_BOUNCE,
    SOTA_EVENT_SHAKE,
    SOTA_EVENT_FLAMETHROWER,
    SOTA_EVENT_EXPLOSION,
    /* movement (audio-bearing) */
    SOTA_EVENT_FOOTSTEP,
    SOTA_EVENT_FOOTSPLASH,
    SOTA_EVENT_SWIM,
    SOTA_EVENT_FALL,
    SOTA_EVENT_STEP,
    SOTA_EVENT_WATER,
    /* sounds */
    SOTA_EVENT_SOUND,          /* positional one-shot */
    SOTA_EVENT_SOUND_GLOBAL,   /* non-positional (plane flyover, match sounds) */
    /* items & objectives */
    SOTA_EVENT_ITEM_PICKUP,
    SOTA_EVENT_FLAG_INDICATOR,
    SOTA_EVENT_MOUNTED_MG_STATE,
    SOTA_EVENT_DISGUISE,
    /* v7: voice chat (G_Voice); entity_num = speaker, parm = SOTA_VOICE_* */
    SOTA_EVENT_VOICE
};
enum {
    SOTA_VOICE_OTHER = 0,
    SOTA_VOICE_NEED_AMMO,
    SOTA_VOICE_NEED_MEDIC,
    SOTA_VOICE_NEED_ENGINEER,
    SOTA_VOICE_NEED_BACKUP
};

typedef struct {
    int          event;         /* SOTA_EVENT_* */
    int          parm;          /* eventParm: weapon/surface/mod/sound index per event */
    int          aux;           /* event-specific auxiliary (sound volume, ...) */
    int          entity_num;    /* emitting entity (-1 if none) */
    int          other_entity;  /* per-event: victim / hit entity / shooter */
    int          other_entity2; /* per-event: killer */
    int          weapon;        /* SOTA_WEAPON_* when relevant, else SOTA_WEAPON_NONE */
    sota_vec3_t  origin;        /* event position */
    sota_vec3_t  origin2;       /* secondary point (impact direction) */
    unsigned int time_ms;
} sota_event_t;

/*
 * Round facts (FR-B23, FR-B13), assembled glue-side from configstrings and
 * cvars so the library never knows CS_* indices or cvar names. Re-read each
 * strategic tick; any field may change mid-round. Team-indexed arrays use
 * index 0 = Axis, 1 = Allies.
 */
enum {
    SOTA_GAMETYPE_OBJECTIVE = 0,
    SOTA_GAMETYPE_STOPWATCH,
    SOTA_GAMETYPE_CAMPAIGN,
    SOTA_GAMETYPE_LMS,
    SOTA_GAMETYPE_MAPVOTE,
    SOTA_GAMETYPE_OTHER
};
enum {
    SOTA_GAMESTATE_WARMUP = 0,
    SOTA_GAMESTATE_WARMUP_COUNTDOWN,
    SOTA_GAMESTATE_PLAYING,
    SOTA_GAMESTATE_INTERMISSION
};
typedef struct {
    int gametype;               /* SOTA_GAMETYPE_* */
    int game_state;             /* SOTA_GAMESTATE_* */
    int defending_team;         /* 1 Axis, 2 Allies, 0 unknown */
    int time_remaining_ms;      /* pause-adjusted; -1 = no timelimit */
    int wave_interval_ms[2];    /* per team, current (script may change it) */
    int next_wave_ms[2];        /* per team, time until the next wave */
    int stopwatch_round;        /* 1 or 2; 0 when not stopwatch */
    int time_to_beat_ms;        /* stopwatch round 2; -1 otherwise */
    int max_lives[2];           /* per team; 0 = unlimited */
    /* v7 */
    int landmines_left[2];      /* per team: team_maxLandmines minus armed mines (the HUD
                                   counter, the game manager's otherEntityNum / otherEntityNum2) */
    bool sudden_death;          /* level.suddenDeath (the scoreboard banner) */
    bool friendly_fire;         /* g_friendlyFire (serverinfo) */
} sota_round_info_t;

/*
 * Objective inventory (FR-B13, overview.md §5.6), assembled glue-side from the
 * objective configstrings and an entity scan, so the library never knows
 * entity class names or spawnflags bits.
 */
enum {
    SOTA_OBJ_CONSTRUCTIBLE = 0,  /* buildable (bridge, wall, command post build) */
    SOTA_OBJ_DESTRUCTIBLE,       /* destroy target (func_explosive / enemy constructible) */
    SOTA_OBJ_CARRY,              /* stealable objective (documents, gold) */
    SOTA_OBJ_DELIVERY,           /* delivery volume for a carry objective */
    SOTA_OBJ_CHECKPOINT,         /* capturable spawn flag */
    SOTA_OBJ_COMMAND_POST,
    SOTA_OBJ_VEHICLE,            /* escort vehicle (tank, truck) */
    SOTA_OBJ_MG_NEST,
    SOTA_OBJ_CABINET_HEALTH,
    SOTA_OBJ_CABINET_AMMO,
    SOTA_OBJ_SPAWN               /* v3: spawn point; owner_team = team that spawns there */
};
enum {
    SOTA_DESTROY_NONE = 0,       /* not destructible */
    SOTA_DESTROY_ANY,            /* any explosive */
    SOTA_DESTROY_SATCHEL,        /* satchel or dynamite */
    SOTA_DESTROY_DYNAMITE        /* dynamite only */
};
enum {
    SOTA_OBJSTATUS_INACTIVE = 0, /* not yet enabled by the map script */
    SOTA_OBJSTATUS_INTACT,       /* present, untouched */
    SOTA_OBJSTATUS_BUILT,
    SOTA_OBJSTATUS_DESTROYED,
    SOTA_OBJSTATUS_CARRIED,
    SOTA_OBJSTATUS_DROPPED,
    SOTA_OBJSTATUS_IMMOBILIZED,  /* vehicle disabled, repairable */
    SOTA_OBJSTATUS_SECURED       /* v13: a carry objective whose every item is delivered */
};

/* v13 (G119): the most items out a carry entry lists. */
#define SOTA_MAX_CARRY_OUT 4

/* v13 (G119): one item of a carry objective that is out of its home. */
typedef struct {
    int         carrier_num;     /* the carrying client; -1 when dropped */
    sota_vec3_t origin;          /* the carrier's position, or where it lies */
} sota_carry_item_t;
typedef struct {
    int         entity_num;
    int         kind;            /* SOTA_OBJ_* */
    int         owner_team;      /* 0 none, 1 Axis, 2 Allies */
    int         build_team;      /* team allowed to build/repair; 0 none */
    int         destroy_class;   /* SOTA_DESTROY_* */
    int         status;          /* SOTA_OBJSTATUS_* */
    int         stages;          /* staged constructibles; a carry objective's item count (v13); 1 otherwise */
    float       build_cost_bars; /* power bars for a full build (e.g. 1.0, 1.5) */
    int         build_time_ms;
    sota_vec3_t origin;
    char        name[32];        /* inventory name: display label and the exact-match key the per-map overlay binds to (overview.md §5.4); never parsed for meaning */
    /* v5 */
    int         carrier_num;     /* SOTA_OBJ_CARRY with status CARRIED: the carrying client; -1 otherwise. origin is then the carrier's */
    /* v8 (G74) */
    bool        armed;           /* an armed charge binds to this objective (the glue's side-effect-free
                                    copy of G_CheckDynamitableObjective): the "dynamite planted" popup */
    int         armed_by;        /* the team that armed it, 1 Axis / 2 Allies; 0 when not armed */
    /* v13 (G119): SOTA_OBJ_CARRY only; 0 elsewhere. The status is CARRIED if an item is
       carried, else DROPPED if one is dropped, else INTACT if one is at home, else SECURED;
       carrier_num and origin are the first carried (else dropped) item's, as in v5. */
    int         at_home;         /* items at home now */
    sota_vec3_t home_origin;     /* where the items at home stand */
    int         out_n;           /* items out (carried or dropped), at most SOTA_MAX_CARRY_OUT */
    sota_carry_item_t out[SOTA_MAX_CARRY_OUT];
} sota_objective_t;

/*
 * v7 own charges (G72): what the bot sees of its own dynamite and satchels.
 * bound_objective and friendly_block come from a side-effect-free copy of
 * G_CheckDynamitableObjective (dynamite: an enabled enemy objective trigger in
 * the stick's hitbox, or a constructible within its splash; a friendly trigger
 * or partly built friendly constructible frees the stick); for a satchel,
 * the nearest destructible admitting satchels within its 250 u splash.
 */
typedef struct {
    int         entity_num;
    int         weapon;          /* SOTA_WEAPON_DYNAMITE or SOTA_WEAPON_SATCHEL */
    sota_vec3_t origin;
    bool        armed;           /* dynamite armed; satchels are always false */
    int         bound_objective; /* inventory entity_num the charge would destroy, -1 if none */
    bool        friendly_block;  /* dynamite: a friendly construction frees the stick */
} sota_explosive_t;

/*
 * Game → library engine capability vtable, handed over at init.
 *
 * trace is the local-navigation primitive (requirements Constraints):
 * a bounds-parameterized sweep — zero mins/maxs is a point sweep (LOS/cover),
 * a player-sized box is a movement-feasibility sweep.
 * Audio is push-only: there is deliberately no sound-query entry here.
 */
typedef struct {
    int (*time_milliseconds)(void);
    sota_trace_result_t (*trace)(sota_vec3_t start, sota_vec3_t end,
                                 sota_vec3_t mins, sota_vec3_t maxs,
                                 int content_mask);
    int (*entity_query)(sota_entity_t *out, int max_out, int team_filter);
    const char *(*cvar_get)(const char *name);
    void (*cvar_set)(const char *name, const char *value);
    /* add_bot: the glue gives the bot the slot-derived guid SOTABOT<NN> (FR-B23) and joins
     * it to team and class; bot_command (v8) carries only the voice macros. */
    int (*add_bot)(int team, int cls, const char *name);
    void (*remove_bot)(int bot);
    void (*set_bot_input)(int bot, const sota_bot_input_t *input);
    void (*bot_command)(int bot, const char *text);
    /* v2: fills *out; returns 0 on success, -1 when round facts are unavailable. */
    int (*round_info)(sota_round_info_t *out);
    /* v2: writes up to max_out entries; returns the total count (may exceed max_out). */
    int (*objective_inventory)(sota_objective_t *out, int max_out);
    /* v3: fills *out for a bot client; returns 0 on success, -1 if bot is not a live SOTA bot. */
    int (*bot_self_state)(int bot, sota_self_state_t *out);
    /* v3: team 1 Axis / 2 Allies; writes up to max_out entries; returns the total count. */
    int (*team_markers)(int team, sota_marker_t *out, int max_out);
    /* v7: the bot's own dynamite and satchels; writes up to max_out entries,
     * returns the total count, -1 if bot is not a live SOTA bot. */
    int (*own_explosives)(int bot, sota_explosive_t *out, int max_out);
    /* v8 (G73): the limbo choice, typed — team 1 Axis / 2 Allies, class 0..4,
     * primary and secondary SOTA_WEAPON_* ids (the glue maps them to the team's
     * game weapons), spawn the entity_num of a SOTA_OBJ_SPAWN inventory entry
     * (-1 to leave it). The glue latches them as the limbo panel does (its team
     * and setspawnpt commands, with game numbers): they apply at the bot's next spawn. */
    void (*set_loadout)(int bot, int team, int cls, int primary, int secondary, int spawn);
    /* v9 (G76): one console line, newline-terminated, at most SOTA_PRINT_MAX
     * bytes with the newline; valid only for the duration of the call. The
     * glue prints it as is (trap_Printf), so the server log and an rcon reply
     * carry it. Command replies, status, inspect and the library's warnings
     * all arrive here. */
    void (*print)(const char *text);
    /* v11 (G87): the contents at a point as SOTA_CONTENT_* bits — SOLID for the
     * world's solids, WATER for water (the glue: trap_PointContents, then
     * CONTENTS_WATER -> WATER); slime, lava and the rest are not reported.
     * Nav's check of the .way water-blockable edges reads it. */
    unsigned int (*point_contents)(sota_vec3_t point);
} sota_engine_vtable_t;

/*
 * Library → game export table (pinned, round 18 G66).
 *
 * The glue resolves the single extern "C" export, sotabot_get_api, at dlopen
 * time and performs the version handshake by calling the table's init with
 * its SOTA_ABI_VERSION (FR-A2; NFR-R2: init returns nonzero on a mismatch →
 * single clear console error, game continues without bots).
 *
 * console_command gets every `sotabot` subcommand but load, unload and reload
 * (status after the glue's own line, v9); the library prints the reply of
 * each through print, an unknown subcommand's error included, and returns 0
 * (done) or -1 (refused or unknown). The glue prints no reply of its own.
 *
 * notify_event and notify_trigger only copy into a bounded queue (oldest
 * dropped when full, counted in `sotabot status`); the library processes it
 * in the next update()'s events step (FR-B14).
 *
 * notify_event / notify_trigger / notify_client are called by the glue at
 * emit points (integration.md §6) on the game thread, any time between init
 * and shutdown; the library must copy what it keeps synchronously and defer
 * processing to update(). notify_trigger carries a script-trigger id string
 * that is only valid for the duration of the call (library copies); its team
 * is the activator's team (0 when the change has no activator) and
 * entity_num the activator's entity, -1 if none.
 * notify_client's sota_bot is true when the client carries the SOTABOT<NN>
 * guid the glue assigns in add_bot: after a qagame reload (every map_restart
 * and map change) this is how the library re-adopts its own bots without
 * ever parsing guids (FR-B23).
 */
typedef struct {
    int (*init)(const sota_engine_vtable_t *engine, unsigned int abi_version);
    void (*shutdown)(void);
    void (*update)(int now_ms);
    int (*console_command)(int argc, const char *const *argv);
    void (*notify_event)(const sota_event_t *event);
    void (*notify_trigger)(const char *trigger_id, int team, int entity_num);
    void (*notify_client)(int client_num, bool connected, bool sota_bot);
} sota_library_api_t;

#if defined(_WIN32)
#define SOTA_EXPORT __declspec(dllexport)
#else
#define SOTA_EXPORT __attribute__((visibility("default")))
#endif

/* The library's one export: a static table, valid until the library unloads. */
SOTA_EXPORT const sota_library_api_t *sotabot_get_api(void);

#ifdef __cplusplus
}
#endif

#endif /* SOTABOT_ABI_H */
