/* DCoTE multiplayer: what happens in the game, the same on every system.
 *
 * The same file is in DCotE-Launcher (src/multiplayer, for the Windows game hook) and in DCotE-Recomp (CoC-Recomp, for
 * macOS and Linux). tests/shared_sources_test.ps1 checks that the two copies match. Change both together.
 *
 * The launcher writes a session file and starts the game as usual, with the player's settings, fixes and mods. When
 * the game has read the file:
 *   1. Once the main menu has been on the screen for a second, the game starts the session's level (mpg_frame). The
 *      menu manager's current menu (MPG_MENU_SHOWN) says when; no hook in the menu code is needed. The host waits
 *      there until another player has joined, so both start the level, its cutscenes and its scripts together. A
 *      joining player waits there until the host has let it in; with no answer in MPG_GIVE_UP_MS, or a refusal, the
 *      game says why and closes (mpg_give_up), so nobody plays alone thinking they joined.
 *   2. Each frame (mpg_frame), this player's position goes to the others, and theirs come back.
 *   3. Each other player is a character of the game's own, made the way a level's script makes one: CreateModel,
 *      AddCharacter and ActivateCharacter. It walks or runs to where that player is with the same call as the script
 *      function MoveToPositionWithoutSuspend, so the game animates it. Far away, it is teleported.
 *   4. A new level clears the characters (mpg_new_level); they are made again once the player is in the level. Which
 *      level it is comes from the level file the game opened (mpg_level_file): a level the code doesn't know gets no
 *      characters for the other players (#201).
 *
 * The runtime gives the game's functions and memory through MpGameOps. Addresses are of the GOG 1.0(A) exe, also
 * after Steam has unlocked its copy. */
#ifndef DCOTE_MP_GAME_H
#define DCOTE_MP_GAME_H

#include "mp_net.h"
#include "mp_coop_save.h"
#include "mp_overlay.h"
#include <stdlib.h>
#include <time.h>

/* the game's character registry: 50 characters of 0x1CC bytes. +0 is 1 while in use, +0x48 the character's id */
#define MPG_CHARS 0x008AAE58u
#define MPG_CHAR_SIZE 0x1CCu
#define MPG_CHAR_COUNT 50
#define MPG_PLAYER_SLOT 0x008B09C8u   /* the player's place in the registry */
#define MPG_CHAR_NAME 1u              /* the character's name, as AddCharacter gave it (BodyFade looks it up by this) */
#define MPG_CHAR_DEATH 0x1A0u         /* its CoCCharacterDeath: byte 0 is set once it is dead (0x59B240 does nothing then) */
#define MPG_WORLD_MS 100u             /* how often the shared world is compared with the game */
#define MPG_KILL_RETRY_MS 5000u
#define MPG_DOBS 0x007A4E98u          /* the level's named objects (0x4FD170 returns it): +0xC a map of name to number, +4
                                         of number to object, both MSVC std::map (the head at +4, its root at head+4) */
#define MPG_DOOR_VTABLE 0x006908B0u   /* a door that opens (not a fake one): +0xA4 is 0 closed, 1 open, other values moving */
#define MPG_DOOR_STATE 0xA4u
#define MPG_DOOR_LOCK_OBJECT 0x24u
#define MPG_DOOR_LOCK_BYTE 8u
#define MPG_INPUT_PAUSED 0x0079CDA0u  /* timer 8's paused byte */
#define MPG_SCENE_ANIMATION 0x0A
#define MPG_SCENE_STATIC 0x0C
#define MPG_SCENE_PLANAR 0x25
#define MPG_DOOR_MAX 64
#define MPG_PICKUP 0x12               /* the type of a pickup among the level's objects */
#define MPG_PICKUP_SHOWN 0x5Cu        /* a pickup's +0x5C: not 0 while it can be picked up (0x51A890 with 0 clears it) */
#define MPG_PICKUP_MAX 192
#define MPG_DOOR_SCAN_MS 10000u       /* how often the level's doors are listed again */
#define MPG_CHAR_ID 0x48u
#define MPG_CHAR_BODY 0x16Cu          /* its position is at +0xC (GetPositionOfCharacter) */
#define MPG_CHAR_MOVER 0x170u         /* what TeleportToPosition and MoveToPosition work on */
/* its CoCCharacterVariables (SetStatus) are at +0x50. A hit (0x595560) does nothing while Hittable is under 0.5, takes
   the damage off Health, and kills the character when that comes to 0 or less */
#define MPG_CHAR_HEALTH 0x70u         /* Health (+0x20 there) */
#define MPG_CHAR_AI_TARGET 0x90u      /* CanBeAITarget (+0x40 there): 0, enemies don't go for it */
#define MPG_CHAR_HITTABLE 0xC4u       /* Hittable (+0x74 there) */
#define MPG_CHAR_FULL_HEALTH 0xD0u    /* full Health (+0x80 there), which the wounded look compares with */
#define MPG_STANDIN_HEALTH 100000.0f  /* another player's character keeps this much Health, so no hit kills it (#204) */
#define MPG_HURT_SCALE 1000.0f        /* MP_W_HURT counts thousandths of a player's health */
#define MPG_CHAR_ACTOR 0x168u         /* [[character+0x168]]: its actor, which keeps the facing (GetCharacterOrientation) */
#define MPG_ACTOR_MESH 4u             /* the actor's navigation mesh, an index into MPG_NAV_MESHES; -1 for none */
#define MPG_NAV_MESHES 0x0078E124u    /* [0x78E108+0x1C]: the level's navigation meshes, data at +0 and count at +0xC.
                                         The AI (0x4A6FA0) reads [mesh+0x10] with no check, so a character whose mesh is
                                         -1 or gone (null) crashes the game at 0x4A6FD4 (#226) */
#define MPG_ACTOR_POS 0x0Cu           /* actor's feet position (x,y,z), read by 0x597D10 to update body */
#define MPG_ACTOR_PREV 0x1Cu
#define MPG_ACTOR_DEST 0x28u
#define MPG_ACTOR_RENDER 0x34u        /* actor's render feet position (x,y,z), read by 0x597520 -> 0x4797F0 */
#define MPG_ACTOR_TURN_TO 0x40u       /* the actor's facing to turn to, in radians; the AI sets it to the way it walks */
#define MPG_ACTOR_TURN 0x44u          /* the same, on its way: the game turns the facing towards these two */
#define MPG_ACTOR_YAW 0x48u           /* the facing in radians: the direction is (sin, cos), as 0x590DD0 makes it */
#define MPG_ACTOR_RENDER_YAW 0x4Cu    /* the facing read by 0x597520 -> 0x4797F0 */
#define MPG_BODY_HEIGHT 90.0f         /* body + 0x14 is feet.z + 90.0f (0x597D10 / 0x597BC0) */
#define MPG_OFFNAV_PROBE_MS 1500u     /* how often an off-mesh character tries to return to a navigation mesh */
#define MPG_FACE_STEP 0.05f          /* about 3 degrees: a smaller change of where another player looks isn't a turn */
#define MPG_FACE_SPEED 60.0f          /* slower than this, in units a second: the character turns where its player looks */
#define MPG_JACK_TYPE 50              /* "Jack - Mirror Image" in 01_HOUSE's art: the host is shown as Jack */
#define MPG_JACK_VARIANT 1
#define MPG_POLICE_TYPE 18            /* the police of 01_HOUSE, for the other players */
#define MPG_MENU_SHOWN 0x006C8590u    /* the menu manager (0x6C8560) +0x30: the menu on the screen, 0 for none */
#define MPG_MENU_WAIT_MS 1000u        /* the main menu this long on the screen before the level starts */
#define MPG_GIVE_UP_MS 30000u         /* a joining player with no answer from the host this long after the menu: give up */
#define MPG_FLASH_MS 6000u            /* a line that a player joined or left stays on the screen this long */
#define MPG_APP_ACTIVE 0x006C8074u    /* the game's application (0x6C8040) +0x34: it has the focus; without, it doesn't run */
#define MPG_MODEL_COUNT 0x008AAE08u   /* models made with CreateModel in this level, at most 50 */
#define MPG_MODEL_MAX 50u
#define MPG_MODELS 0x008B09D0u        /* the level's models (registry +0x5BC0): a name of 32 bytes, its type, its variant */
#define MPG_MODEL_SIZE 40u
#define MPG_MODEL_NAME 32u
#define MPG_ACTIVE_LIST 0x008B0830u   /* the registry's +0x5A20: the places of its active characters ... */
#define MPG_ACTIVE_COUNT 0x008B08F8u  /* ... and how many */
#define MPG_CHAR_FRIENDLY 0x88u       /* Friendly (+0x38 of its CoCCharacterVariables) */
#define MPG_ADDED_MAX 64              /* characters a level adds that co-op enemies can make a second of (#203) */
#define MPG_ADDED_NAME 64
#define MPG_DONOR_MAX 8               /* distinct non-player character donors captured per level (#209) */
#define MPG_TWIN_WAIT_MS 1500u        /* a character's startup script has set whether it is an enemy by then */
#define MPG_TWIN_GIVE_UP_MS 30000u
#define MPG_TWIN_APART 60.0f          /* a second enemy is put this far from the first */

#define MPG_LEVEL 48                  /* the longest level name, with its end: MISC03_ASYLUM_CUTSCENE_FEDS is 27 */
#define MPG_SPAWN_MS 1500u            /* in the level this long before the others appear */
#define MPG_FOLLOW_MS 15000u          /* another player has gone on to a level, and this player has been in this one, this
                                         long: this game goes there too (#201) */
#define MPG_VISITED 24                /* levels kept that this player has been in */
#define MPG_SETTLE_MS 1500u           /* after a level went away: the player in the next one this long before it counts */
#define MPG_UNLOAD_MS 20000u          /* after a level went away: at most this long before the next one counts anyway */
#define MPG_FILE_GRACE_MS 3000u       /* a level file opened this soon after the player appeared is that level's own */
#define MPG_MASS_CHANGES 4            /* doors and pickups changed at once, not by the world: the level is being freed */
#define MPG_ORDER_MS 100u             /* a new walking order at most this often */
#define MPG_CLOSE 30.0f               /* nearer than this: no new order */
#define MPG_FAR 600.0f                /* further than this: teleport */
#define MPG_RUN 260.0f                /* faster than this, in units a second: run */
#define MPG_CATCH_UP 120.0f           /* further behind than this: run to catch up */
#define MPG_FLOOR 400.0f              /* higher or lower than this: another floor, teleport */
#define MPG_REORDER_MS 1000u          /* the same order again this often, in case the game dropped it */
#define MPG_REORDER_DIST 120.0f       /* a new order when the player has gone this far from the last one */
#define MPG_LEAD 0.6f                 /* seconds ahead of the player that an order aims */
#define MPG_HOLD_MS 300u              /* this long after a teleport: did the character stay where it was put? (#199) */
#define MPG_UNDONE_NEAR 100.0f        /* back within this of where it was before the teleport: the game undid it */
#define MPG_REMAKE_MS 10000u          /* a character the game keeps putting back is made again at most this often */
#define MPG_REMAKES 4                 /* and at most this many times in a level */
#define MPG_RETRY_TELEPORT_MS 2000u   /* after a teleport the game undid: the next try this much later */
#define MPG_UNDONE_REMAKE 3           /* this many undone teleports in a row before the character is made again: two came
                                         in 2 seconds while the other player walked in a cutscene, and the remake crashed
                                         this game */
#define MPG_GONE_WAIT_MS 2000u        /* a character taken out: the new one at least this much later, once the old one is
                                         gone from the game's list */
#define MPG_GONE_MAX_MS 10000u        /* and at most this much later if the old one stays on the list */
#define MPG_STUCK_MS 3000u            /* no nearer in this long, and further than MPG_STUCK: teleport */
#define MPG_STUCK 150.0f
#define MPG_CLOSE_STILL 60.0f         /* the player stands: nearer than this, the character stays where it is */
#define MPG_STOP_MS 300u              /* the player has stood this long near its character: the last walk is ended */
#define MPG_STILL_MOVE 2.0f           /* this player moved less than this ... */
#define MPG_STILL_MS 150u             /* ... in this long: standing, and its speed is sent as 0 */
#define MPG_POOL_SPARE 16u            /* a level's animation pools get this many more places in a session ... */
#define MPG_POOL_PER_PLAYER 8u        /* ... and this many for each other player's character (about 2 are used) */
#define MPG_SESSION_AGE 600           /* a session file older than this many seconds is left */
#define MPG_BUILD 0x43F60CACu         /* the 1.0(A) exe's link time: GOG, Steam and DCoTE Recomp, which is made from it */

typedef struct {
    uint32_t (*rd32)(uint32_t at);
    float (*rdf)(uint32_t at);
    void (*wrf)(uint32_t at, float value);
    uint32_t point;   /* 12 bytes of game memory for a position */
    void (*create_model)(const char *name, int type, int variant);
    int32_t (*add_character)(const char *name, const char *script, const char *model);   /* the id, or -1 */
    void (*activate)(int32_t id);
    void (*deactivate)(int32_t id);
    void (*move_to)(uint32_t mover, uint32_t point, int run);
    void (*teleport)(uint32_t mover, uint32_t point);
    void (*start_level)(const char *level);
    void (*log)(const char *text);
    void (*wake)(void);   /* WM_ACTIVATEAPP (active) to the game's window procedure (0x406910) */
    void (*fail)(const char *text);   /* shows the text to the player and closes the game; NULL: multiplayer stops */
    int (*view)(MpVec *dir);  /* where the camera looks (0x53E030 on the camera 0x7AB310), a unit vector; 0 if unknown */
    void (*kill)(uint32_t character);   /* as the script function Kill: CoCCharacterDeath (0x59B240) on its death state */
    void (*door)(uint32_t door, int open);   /* as SetDoorOpen (0x5F5D30): the door's +0x50 (open) or +0x54 (close),
                                                at once, with no script to wake */
    void (*lock)(uint32_t door, int locked);
    int (*inventory)(const char *name, int change);   /* query with 0; grant one with 1; remove all with -1 */
    int (*hide_pickup)(const char *name);
    int (*run_script)(const char *path);
    int (*catchup_pressed)(void);
    void (*scene_object)(int type, const char *name);
    int (*teleport_player)(uint32_t point); /* player/camera movement, separate from the AI mover */
    uint32_t (*find_object)(int type, const char *name);   /* the level's object of this type and name (0x4FA810 on
                                                              0x4FD170), or 0 */
    void (*notice)(const char *text);   /* a line shown on the screen every frame until the next call; NULL clears it.
                                           Called only when the text changes. NULL op: nothing is shown */
    int (*global_int)(const char *name, int32_t *value);   /* a script global (D_GetGlobalInt, on the scripts
                                                              0x78CF00 by 0x488F00): 1 and its value when the level's
                                                              scripts have set it, else 0. NULL op: no shared events */
    void (*set_difficulty)(int level);   /* 1 easy to 4 mythos, as the main menu's difficulty screen sets it
                                            (0x4B1B80's +0x668), before a level starts. NULL op: as the game has it */
    void (*hurt_player)(float part);   /* this game's player takes a hit of this part of full health, as PlayerApplyDamage
                                          gives it (0x580C90 on the wound manager 0x580730), a bullet in the torso.
                                          NULL op: other players' shots don't hurt this player */
    int (*vm_call)(uint32_t id, const char *name, int count, const int32_t *numbers);
                                       /* calls the game's script function of this number (the dispatcher 0x608BC0)
                                          as a level script would, with the name and then the numbers as its
                                          arguments (NULL name: the numbers only): 1 if it was called. NULL op: what level scripts set to objects
                                          isn't shared (#230) */
} MpGameOps;

/* The game's script functions that set an object of the level to a state its last call decides (#230), shared in
 * every player's game: a level script in one game lifts a barrier or turns off a trigger, and the others see it too.
 * The numbers are the game's own (the dispatcher 0x608BC0 and its handlers' names), not the script compiler's.
 * Left out: doors' open, closed and locked (shared already: mpg_doors), the player's sanity (Sm*), and the ones that
 * act on the whole level (EnableTriggers, EnablePhysics) or once (ForceDoorOpen, SetDoorNextBreakStage).
 * MPG_WC_NAME_NUMBER: (name, number). MPG_WC_NAME_TWO: (name, number, number). MPG_WC_NUMBERS: (number, number) with no
 * name, kept as a set: "<a>.<b>" is 1 once any game called it (journal entries, #232).
 * The last rows are the scripts' world globals (#232): what one game's scripts decided ("Cultist1_Dead") the others'
 * scripts read too. MPG_WC_GLOBAL: a global, kept to this game when its name is a player's own (mpg_global_mine).
 * MPG_WC_ENTRY: (array, index, number), shared per entry. MPG_WC_EVERY_LEVEL: kept across levels (persistent). */
enum { MPG_WC_NAME_NUMBER = 1, MPG_WC_NAME_TWO = 2, MPG_WC_NUMBERS = 3 };
enum { MPG_WC_GLOBAL = 1, MPG_WC_ENTRY = 2, MPG_WC_EVERY_LEVEL = 4 };
static const struct { uint16_t id; uint8_t shape; const char *name; uint8_t flags; } mpg_world_commands[] = {
    { 240, MPG_WC_NAME_NUMBER, "SetDoorAutoClose", 0 },        { 315, MPG_WC_NAME_NUMBER, "RigidBodyShow", 0 },
    { 316, MPG_WC_NAME_NUMBER, "SetDoorBreakStage", 0 },       { 317, MPG_WC_NAME_NUMBER, "SetDoorBoltLock", 0 },
    { 318, MPG_WC_NAME_NUMBER, "SetDoorBoltEnable", 0 },       { 319, MPG_WC_NAME_NUMBER, "SetLadderEnable", 0 },
    { 324, MPG_WC_NAME_NUMBER, "CullGeometry", 0 },            { 334, MPG_WC_NAME_NUMBER, "EnablePlanarTrigger", 0 },
    { 335, MPG_WC_NAME_NUMBER, "EnableCylinderTrigger", 0 },   { 339, MPG_WC_NAME_NUMBER, "LockRigidBody", 0 },
    { 349, MPG_WC_NAME_NUMBER, "EnableVisibilityTrigger", 0 }, { 356, MPG_WC_NAME_NUMBER, "SetStaticPhysicsVisible", 0 },
    { 357, MPG_WC_NAME_TWO, "SetStaticPhysicsCollidable", 0 }, { 373, MPG_WC_NAME_NUMBER, "DobPickUpEnable", 0 },
    { 392, MPG_WC_NAME_NUMBER, "DOBParticleSystemEnable", 0 }, { 395, MPG_WC_NAME_NUMBER, "DOBCoronaEnable", 0 },
    { 404, MPG_WC_NAME_NUMBER, "AnimatedPhysicsEnableCollision", 0 }, { 425, MPG_WC_NAME_NUMBER, "AnimatedUVEnable", 0 },
    { 450, MPG_WC_NAME_NUMBER, "SceneryMorphEnable", 0 },      { 470, MPG_WC_NAME_NUMBER, "SetDoorReachTargetsEnabled", 0 },
    { 474, MPG_WC_NAME_NUMBER, "RainEnable", 0 },              { 478, MPG_WC_NAME_NUMBER, "EnableActionNode", 0 },
    { 488, MPG_WC_NAME_NUMBER, "LitterEnable", 0 },            { 494, MPG_WC_NAME_NUMBER, "AnimatedPhysicsEnableScript", 0 },
    { 497, MPG_WC_NAME_NUMBER, "SetLightOn", 0 },              { 500, MPG_WC_NAME_NUMBER, "EnableAnimatedReachTarget", 0 },
    { 501, MPG_WC_NAME_NUMBER, "EnableAnimatedReachTargetMulti", 0 }, { 508, MPG_WC_NAME_NUMBER, "EnableShootTrigger", 0 },
    { 548, MPG_WC_NAME_NUMBER, "TaggedGeomCull", 0 },          { 603, MPG_WC_NAME_NUMBER, "PsSetActive", 0 },
    { 617, MPG_WC_NAME_NUMBER, "SetStarfishActive", 0 },       { 619, MPG_WC_NAME_NUMBER, "EnableLaserBeam", 0 },
    { 621, MPG_WC_NAME_NUMBER, "EnableSafeDOB", 0 },           { 626, MPG_WC_NAME_NUMBER, "EnableBonusPickup", 0 },
    { 636, MPG_WC_NAME_NUMBER, "SetWaterPatchEnabled", 0 },    { 686, MPG_WC_NAME_NUMBER, "EnableLightCone", 0 },
    { 688, MPG_WC_NAME_NUMBER, "EnableElderSign", 0 },         { 693, MPG_WC_NAME_NUMBER, "SetShadowCastingNode", 0 },
    { 702, MPG_WC_NAME_NUMBER, "EnableActionNodePlayerAction", 0 }, { 711, MPG_WC_NAME_NUMBER, "EnableMovingObjectForce", 0 },
    { 713, MPG_WC_NAME_NUMBER, "PsSetVisibility", 0 },         { 720, MPG_WC_NAME_NUMBER, "SetDoorPhysicsEnabled", 0 },
    { 733, MPG_WC_NAME_NUMBER, "EnableClingTarget", 0 },
    { 247, MPG_WC_NAME_NUMBER, "AddToInventory", 0 },          { 554, MPG_WC_NAME_TWO, "AddPlayerWeaponItem", 0 },
    { 625, MPG_WC_NUMBERS, "JournalAddEntry", MPG_WC_EVERY_LEVEL },
    { 210, MPG_WC_NAME_NUMBER, "SetGlobalInt", MPG_WC_GLOBAL },
    { 414, MPG_WC_NAME_TWO, "SetGlobalIntArrayEntry", MPG_WC_GLOBAL | MPG_WC_ENTRY },
    { 660, MPG_WC_NAME_NUMBER, "SetGlobalIntPersistent", MPG_WC_GLOBAL | MPG_WC_EVERY_LEVEL },
};
#define MPG_WC_COUNT (sizeof mpg_world_commands / sizeof *mpg_world_commands)
#define MPG_WC_MAX 768                /* objects and globals a level's scripts set in one game, kept to compare */
#define MPG_WC_SETUP_MS 8000u         /* in a level this long before what its scripts set is shared: its own start */
#define MPG_WC_NOISY 6                /* an object set to a new state more often than this ... */
#define MPG_WC_NOISY_MS 10000u        /* ... in this long is a level's own flicker: kept to this game */
#define MPG_WC_APPLY 16               /* objects set from the world in one turn, at most */
#define MPG_RAN_MAX 16                /* the scripts this code started in a level, kept: what they set isn't shared */

static const struct { const char *key, *script; } mpg_gates[] = {
    { "01_HOUSE/HOUSE_BACKDOOR_01", "01_HOUSE/MultipleLaunch/SlamShoot.hfs" },
    { "01_HOUSE/HOUSE_INTERIOR_TRAPDOOR_01", "01_HOUSE/MultipleLaunch/ClockScreamLock.hfs" },
};
static const struct { const char *name, *pickup; } mpg_story_items[] = {
    { "HOUSESTUDYKEY", "COPPER_STUDY_KEY" },
    { "HOUSELIBRARYKEY", "BRONZE_LIBRARY_KEY" },
    { "CULTISTS_MEETING_NOTES", NULL },
    { "YITHIANCRYSTAL", "AUTOPSY_CRYSTAL" },
};
#define MPG_GATE_COUNT (sizeof mpg_gates / sizeof *mpg_gates)

/* Events of a level that every player's game plays (#200). Each sets a script global as it starts, which is how a
 * game sees that it happened here: the global goes from 0 to set. The others then run the same stock script, which
 * sets it there too. once: shared the first time, and played once in each game; the world's value is the slot + 1 of
 * the player whose game played it first. Otherwise a switch (the Yith door): the world holds its last value, and a
 * game whose value differs runs the script, which turns it over. bring: the player is brought to the one who set it off
 * first (the end of 01 House, whose cutscene is the player's own arms at the panel). In order: an event waits for the
 * ones before it that the world has and this game hasn't played yet (the crystal goes in before the gate opens).
 * lift: in place of a script, the static physics barrier of this name is turned off (not collidable, as
 * D_SetStaticPhysicsCollidable(name, 0, 0)), at least MPG_EVENT_SETTLE_MS after this game last ran an event's script:
 * the event's own script is a cutscene the other players shouldn't be put in. */
static const struct { const char *level, *global, *script; int once, bring; const char *lift; } mpg_events[] = {
    /* the yard: the cultist runs round the corner, the police fire, a policeman is shot and time slows (HorrorSequence) */
    { "01_HOUSE", "Gun_Battle_Started", "01_HOUSE/Corner_Cultist_Run.hfs", 1, 0, NULL },
    /* the policeman's instructions after the fight (Police1InstructPlayer): they lift the barrier at the top of the
     * front steps that the fight put up (#227). The global is 1 while they play, 0 again after */
    { "01_HOUSE", "Disable_Police1Action", NULL, 1, 0, "SP_TOP_STEPS_01" },
    /* the autopsy room's button: the cultist on the table is electrocuted, and the crystal can be taken */
    { "01_HOUSE", "nElectrocuting", "01_HOUSE/ActionNodeScripts/AutopsyRoom/Play_Autopsy_Cultist.hfs", 1, 0, NULL },
    /* the button of the door to the Yithian machine: opens and closes it */
    { "01_HOUSE", "Yith_Door_Status", "01_HOUSE/ActionNodeScripts/AnimationControl/Yith_Door_Open.hfs", 0, 0, NULL },
    /* the crystal goes into the machine's slot */
    { "01_HOUSE", "Crystal_Inserted", "01_HOUSE/ActionNodeScripts/Teleporter/UseCrystal.hfs", 1, 0, NULL },
    /* the machine's last button: the gate opens, its cutscene plays, and the next level loads */
    { "01_HOUSE", "Yithian_Cutscene_Skip", "01_HOUSE/ActionNodeScripts/Teleporter/ActivateGate.hfs", 1, 1, NULL },
    /* Instruct_Player.hfs sets Instruct_Counter permanently to 1 when the officer briefing begins, even if
     * Disable_Police1Action toggles back to 0 before the next poll */
    { "01_HOUSE", "Instruct_Counter", NULL, 1, 0, "SP_TOP_STEPS_01" },
};
#define MPG_EVENT_COUNT (sizeof mpg_events / sizeof *mpg_events)
#define MPG_EVENT_SETTLE_MS 3000u     /* after a switch's script was run here: this long before its value is compared */
#define MPG_ITEM_COUNT (sizeof mpg_story_items / sizeof *mpg_story_items)

/* Level scripts that a level object starts in one player's game (a trigger walked into), played in every game (#231):
 * what they do to the level (the stairs fall, a cultist is shot at a window, a guard global is set) happens for all.
 * Played here, their steps that act on this game's own player (the player-only functions in mpg_muted: the camera,
 * input, moves, screen effects, damage, sanity) do nothing: the player who walked into the trigger gets those.
 * Shared as MP_W_RAN "<level>/<script>": how many times the script has run, counted in each game. A game that has run
 * it fewer times than the world says runs it once more. Two games that set it off at once both count 1: it plays once
 * in each. Only scripts started by a level object (0x504F50, the hook entries of every level object) are counted; the
 * scripts they start in turn aren't followed yet. script: as RunGameScript takes it. */
static const struct { const char *level, *script; } mpg_mirrored[] = {
    /* the guard at the front: the policeman follows the player (Follow_Counter keeps it to once) */
    { "01_HOUSE", "01_HOUSE/GenerateFollowEvent.hfs" },
    /* the bedroom window: Cultist2 is shot in the head (sets Cultist2_Dead; Jack's walk to the window is muted) */
    { "01_HOUSE", "01_HOUSE/Internal/Speed_Timer.hfs" },
    /* under the house: the steps collapse, and a beam falls */
    { "01_HOUSE", "01_HOUSE/Under/Collapse_Stairs.hfs" },
    { "01_HOUSE", "01_HOUSE/Under/Collapse_Beam.hfs" },
};
#define MPG_MIRROR_COUNT (sizeof mpg_mirrored / sizeof *mpg_mirrored)
#define MPG_MIRROR_HOLD_MS 1500u      /* after a mirrored script started: the world's globals wait this long, so the
                                         script reads them as its own game did (GenerateFollowEvent's Follow_Counter) */
#define MPG_MIRROR_GAP_MS 500u        /* the same mirrored script again at most this often */
#define MPG_HOOK_RETURN 0x00504F7Au   /* 0x504F50 (a level object's hook runs its script) calls 0x4895A0 from here */

/* The player-only script functions (the project's script survey, commands.md): the game's number, how many
 * arguments it takes, and 1 for a float result (D_PlayerMoveExt and D_PlayerRotateExt give how long the move takes,
 * which the script waits for), sorted by number. The numbers are the dispatcher's, as Scripts/FunctionTable.bin maps
 * the compiled scripts' numbers to them. Left out: the ones that only read (D_SmGetSanity, D_PlayerHealthGet), and
 * PlayerSay, which isn't one of the dispatcher's (both players are Jack: the line is heard in each game). */
static const struct { uint16_t id; uint8_t args, real; } mpg_muted[] = {
    { 215, 5, 0 }, { 217, 0, 0 }, { 218, 0, 0 }, { 219, 0, 0 }, { 220, 0, 0 }, { 221, 0, 0 }, { 223, 2, 0 },
    { 224, 3, 0 }, { 249, 3, 0 }, { 250, 3, 0 }, { 251, 0, 0 }, { 254, 1, 0 }, { 263, 2, 0 }, { 321, 5, 0 },
    { 322, 4, 0 }, { 342, 2, 0 }, { 348, 1, 0 }, { 350, 1, 0 }, { 360, 1, 0 }, { 366, 3, 0 }, { 367, 1, 0 },
    { 368, 3, 0 }, { 370, 2, 0 }, { 371, 1, 0 }, { 396, 1, 0 }, { 397, 1, 0 }, { 398, 2, 0 }, { 406, 1, 0 },
    { 423, 1, 0 }, { 434, 3, 1 }, { 435, 4, 1 }, { 438, 2, 0 }, { 441, 0, 0 }, { 469, 1, 0 }, { 482, 2, 0 },
    { 487, 2, 0 }, { 489, 2, 0 }, { 496, 2, 0 }, { 498, 1, 0 }, { 506, 1, 0 }, { 507, 3, 0 }, { 544, 1, 0 },
    { 549, 5, 0 }, { 550, 6, 0 }, { 557, 2, 0 }, { 560, 1, 0 }, { 561, 1, 0 }, { 562, 2, 0 }, { 575, 0, 0 },
    { 580, 4, 0 }, { 581, 3, 0 }, { 582, 1, 0 }, { 583, 1, 0 }, { 584, 1, 0 }, { 585, 4, 0 }, { 595, 1, 0 },
    { 597, 1, 0 }, { 598, 1, 0 }, { 602, 3, 0 }, { 607, 2, 0 }, { 611, 1, 0 }, { 618, 1, 0 }, { 620, 2, 0 },
    { 628, 1, 0 }, { 632, 1, 0 }, { 635, 1, 0 }, { 643, 5, 0 }, { 644, 0, 0 }, { 645, 2, 0 }, { 646, 1, 0 },
    { 655, 2, 0 }, { 656, 2, 0 }, { 658, 1, 0 }, { 667, 2, 0 }, { 672, 1, 0 }, { 673, 1, 0 }, { 675, 1, 0 },
    { 678, 2, 0 }, { 679, 2, 0 }, { 680, 0, 0 }, { 682, 0, 0 }, { 683, 1, 0 }, { 685, 2, 0 }, { 687, 1, 0 },
    { 690, 1, 0 }, { 691, 1, 0 }, { 692, 1, 0 }, { 695, 2, 0 }, { 696, 0, 0 }, { 697, 3, 0 }, { 698, 2, 0 },
    { 706, 2, 0 }, { 712, 3, 0 }, { 719, 6, 0 }, { 723, 1, 0 }, { 728, 2, 0 }, { 729, 2, 0 }, { 731, 0, 0 },
    { 732, 1, 0 }, { 741, 2, 0 }, { 742, 2, 0 }, { 746, 1, 0 }, { 748, 1, 0 }, { 749, 1, 0 }, { 753, 2, 0 },
    { 758, 1, 0 }, { 759, 1, 0 }, { 760, 0, 0 }, { 765, 2, 0 }, { 766, 2, 0 }, { 768, 0, 0 }, { 769, 1, 0 },
    { 770, 1, 0 }, { 771, 1, 0 }, { 772, 0, 0 }, { 774, 1, 0 }, { 775, 1, 0 }, { 776, 1, 0 }, { 777, 0, 0 },
    { 778, 0, 0 }, { 779, 1, 0 }, { 780, 0, 0 }, { 781, 1, 0 }, { 783, 1, 0 },
};
#define MPG_MUTED_COUNT (sizeof mpg_muted / sizeof *mpg_muted)

typedef struct {
    int32_t id;         /* -1: none */
    int model_made;
    uint32_t model_count;   /* the game's model count after this model was made: less means the models were cleared */
    MpVec still;            /* where the character was at still_at, and hasn't gone far from since */
    uint32_t still_at;
    uint32_t retry;     /* no new character before this time */
    uint32_t last_order;
    MpVec ordered;
    int ordered_run;
    int walking;        /* its last order was a walk that may still be going: stopped once its player stands near it */
    int stops;          /* for the log: stop orders since the last report */
    /* for the log: how much the character moved and turned while its player stood, since the last report */
    MpVec last_here;
    float last_facing, drift, turned;
    int have_last;
    /* the last teleport, to tell whether the game undid it (#199) */
    uint32_t tp_at;     /* 0: nothing to check */
    MpVec tp_from, tp_to;
    int tp_undone;      /* teleports in a row that the game undid */
    uint32_t tp_next;   /* no teleport before this time */
    uint32_t remade_at;
    int remakes;
    /* a character taken out to be made again: the new one waits until the game has let go of it (MPG_GONE_WAIT_MS) */
    int32_t gone_id;
    uint32_t gone_at;   /* 0: nothing to wait for */
    int32_t ff_id;      /* the character whose Health was raised (MPG_STANDIN_HEALTH), -1 for none (#204) */
    int off_nav;        /* target has no AI navigation mesh (e.g. underground in 01 House): placed directly */
    float last_aim;     /* last yaw sent to TURN_TO while standing (#185) */
    int aim_set;
} MpRemote;

typedef struct {
    int on;
    MpGameOps ops;
    MpNet net;
    int started;
    uint32_t menu_since;        /* when a menu was first seen on the screen; 0 not yet */
    uint32_t woken;             /* when the game was last told it has the focus */
    uint32_t level_since;       /* when the player was first seen in this level; 0 not yet */
    int level_count;            /* new levels so far, for unique model names */
    char level_now[MPG_LEVEL];   /* the level this game plays: the session's at first, then the one of the last level
                                   file the game opened; "" when that isn't known (#201) */
    int level_changed;          /* a new level has begun since the session's first one */
    char level_next[MPG_LEVEL]; /* the level of the last level file the game opened (mpg_level_file), "" for one with
                                   a name too long */
    volatile int level_files;   /* level files opened in this session, perhaps on another thread */
    int level_files_seen;       /* level_files when the level was last taken from level_next */
    int objects_seen;           /* this level's named objects have been seen (MPG_DOBS), in objects_map and its head */
    uint32_t objects_map, objects_head;
    uint32_t unloading;         /* when the level began to go away with the player still in it (mpg_level_gone); 0 not */
    uint32_t unload_here;       /* while unloading: since when the player has been in a level, 0 while not */
    int unload_had_objects;     /* while unloading: the level that went away had named objects */
    int unload_changed;         /* while unloading: its named objects have been removed or changed since */
    uint32_t unload_root;       /* the name map's root when it began to go away */
    int32_t unload_ids[MP_MAX_PLAYERS];   /* the other players' characters when it began to go away */
    MpRemote remote[MP_MAX_PLAYERS];
    char visited[MPG_VISITED][MPG_LEVEL];   /* the levels this player has been in this session (#201) */
    int visited_count;
    char follow_level[MPG_LEVEL];   /* a level another player went on to, that this game will go to; "" none */
    uint32_t follow_seen;           /* when that was first seen */
    MpVec last_pos;
    uint32_t last_pos_time;
    MpVec vel;
    MpVec still_from;           /* this player hasn't gone further than MPG_STILL_MOVE from here since moved_at */
    uint32_t moved_at;
    float yaw, pitch;           /* where this player last looked */
    uint32_t waiting_said;      /* the host: when it last said it waits for another player */
    char notice[200];           /* the text on the screen (ops.notice), "" for none */
    char roster[MP_MAX_PLAYERS][MP_NAME];   /* the other players last seen, "" for none: to say who joins and leaves */
    int had_slot;               /* a joining player: the host has let this player in */
    int host_lost;              /* a joining player: the host stopped answering after the level started */
    uint32_t slot_lost_at;      /* a joining player: when the host last stopped answering; 0 while it answers */
    char flash[200];            /* who joined or left, on the screen until flash_until */
    uint32_t flash_until;
    uint32_t last_log;
    uint32_t last_world;                     /* when the shared world was last compared with the game */
    uint32_t kill_tried[MPG_CHAR_COUNT];     /* when a character the world says is dead was last killed here */
    struct MpAdded { char name[MPG_ADDED_NAME], script[260], model[MPG_MODEL_NAME]; uint32_t at, made; int32_t twin;
                     uint8_t placed, skip; } added[MPG_ADDED_MAX];   /* characters the level added (#203) */
    int added_count;
    int adding;                 /* this code is adding a character: the game's AddCharacter isn't the level's */
    struct MpDoor { uint32_t at; char name[MP_KEY]; uint32_t moved; int32_t last, locked; int seen_open; } doors[MPG_DOOR_MAX];
    uint8_t gate_done[MPG_GATE_COUNT], gate_script_started[MPG_GATE_COUNT];
    uint8_t item_held[MPG_ITEM_COUNT], pickup_hidden[MPG_ITEM_COUNT];
    uint8_t event_done[MPG_EVENT_COUNT];        /* a once event: shared from here or played here, in this level */
    int32_t event_last[MPG_EVENT_COUNT];        /* a switch: its value when last read here ... */
    uint8_t event_read[MPG_EVENT_COUNT];        /* ... once it has been read in this level */
    uint32_t event_settle[MPG_EVENT_COUNT];     /* a switch: its script was run here, and its value is left until then */
    uint32_t last_events;
    uint32_t event_script_at;                   /* when this game last ran an event's script, 0 for not in this level */
    int steps_barrier_open;                     /* 01 House: officer cleared SP_TOP_STEPS_01; keep Corner_Cultist_Run from re-blocking */
    uint32_t steps_lift_at;                     /* non-zero: lift SP_TOP_STEPS_01 again once this time arrives */
    /* what this level's scripts last set each object to here, with the shared script functions (#230) */
    struct MpWc { char key[MP_KEY]; int32_t value; uint32_t changed_at; uint8_t changes, noisy; } wc[MPG_WC_MAX];
    int wc_count;
    int wc_full;                /* the table was full: said once a level */
    int wc_applying;            /* this code calls a script function: the call is the world's, not the level's */
    uint32_t last_wc;
    char ran[MPG_RAN_MAX][128]; /* the scripts this code started in this level (event scripts, gates), as the game names
                                   them: lower case, back slashes */
    int ran_count;
    int32_t mirror_runs[MPG_MIRROR_COUNT];      /* how many times each mirrored script ran in this game, in this level */
    uint8_t mirror_muted[MPG_MIRROR_COUNT];     /* it was last started by this code: its player-only steps do nothing */
    uint32_t mirror_at[MPG_MIRROR_COUNT];       /* when this code last started it */
    uint32_t mirror_hold;                       /* the world's globals wait until then (0: they don't) */
    int mirror_starting;                        /* this code starts a mirrored script */
    int hurt_ready;                             /* the hits on this player were counted when this level began ... */
    int32_t hurt_taken[MP_MAX_PLAYERS];         /* ... and, from each other player, how many of them it has taken */
    int catchup_down;
    int catchup_next;           /* the slot that a catch-up tries first: the one after the player last caught up to */
    time_t started_at;
    uint32_t last_catchup_poll;
    int door_count;
    uint32_t door_scan;
    struct MpPickup { uint32_t at; char key[MP_KEY], name[MP_KEY]; int32_t last; } pickups[MPG_PICKUP_MAX];
    int pickup_count;
    uint32_t last_seen;         /* when the player was last in a level */
    char status_path[512];      /* where the launcher reads how the session is going */
    uint32_t last_status;
    const char *last_state;     /* the state last written, to log changes */
    /* multi-map character donors captured from level's AddCharacter (#209) */
    char level_char_script[260], level_char_model[MPG_MODEL_NAME];
    struct MpDonor { char script[260], model[MPG_MODEL_NAME]; } donors[MPG_DONOR_MAX];
    int donor_count;
    /* match mode state (protocol 11) */
    int last_attacker;
    uint32_t last_hit_at;
    int local_dead;
    int local_deaths;
    int host_deaths_seen[MP_MAX_PLAYERS];
    uint32_t match_start, match_tick, round_over_at, blood_tick, blood_heal_until;
    uint32_t extract_since, wave_wait_until;
    int match_origin_set;
    MpVec match_origin;
    int horde_wave_spawned;
    int horde_spawn_count;
    int raid_hold_ms;
    int escape_pickups_base;
    int escape_extracted;
    int weapons_granted_round;
    int coop_weapons_published;
    char hud[200];
    int coop_slot;              /* host co-op save slot (0=off, 1..3) */
    int coop_loaded;            /* 1 once startup co-op save load has been attempted */
    char coop_save_dir[512];    /* directory for coop_slot_<N>.save */
    uint32_t now_ms;            /* last frame timestamp from mpg_frame */
    MpOverlayState overlay;     /* structured overlay state synced from notices */
} MpSession;

static MpSession mpg;
static int mpg_run_script(const char *path);

/* Engine/multiplayer.log (DCotE Recomp: in the game's folder): every start with a session writes a new one, whether
 * or not the game's own log is on, so a player can send it. */
static FILE *mpg_log_file;
static time_t mpg_log_start;

static void mpg_open_log(const char *path)
{
    if (mpg_log_file)
        fclose(mpg_log_file);
    mpg_log_file = fopen(path, "w");
    mpg_log_start = time(NULL);
}

static void mpg_log_line(const char *text)
{
    if (mpg_log_file) {
        fprintf(mpg_log_file, "[%4ld s] %s\n", (long)(time(NULL) - mpg_log_start), text);
        fflush(mpg_log_file);
    }
    if (mpg.ops.log)
        mpg.ops.log(text);
}

static void mpg_say(const char *format, ...)
{
    char text[256];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof text, format, list);
    va_end(list);
    text[sizeof text - 1] = 0;
    mpg_log_line(text);
}

/* ---- the session file ------------------------------------------------------------------------ */

/* The launcher writes it just before it starts the game, as lines of key=value:
 *   role=host or join, address=<the host's address, to join>, port=39741, name=<player name>, level=01_HOUSE,
 *   created=<seconds since 1970>
 * It is deleted here, so the next start is a normal game again. 1 with cfg filled, 0 for no session, -1 for a file
 * that can't be used (why). */
static int mpg_session_coop_slot;

static int mpg_read_session(const char *path, MpConfig *cfg, char *why, size_t why_size)
{
    mpg_session_coop_slot = 0;
    FILE *f = fopen(path, "rb");
    char line[256];
    long long created = 0;
    time_t now = time(NULL);
    int i;
    if (!f)
        return 0;
    memset(cfg, 0, sizeof *cfg);
    cfg->port = MP_PORT;
    cfg->build = MPG_BUILD;
    snprintf(cfg->level, sizeof cfg->level, "01_HOUSE");
    snprintf(cfg->name, sizeof cfg->name, "Player");
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '='), *v, *end;
        if (!eq)
            continue;
        *eq = 0;
        v = eq + 1;
        end = v + strlen(v);
        while (end > v && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' '))
            *--end = 0;
        if (!strcmp(line, "role"))
            cfg->role = !strcmp(v, "host") ? MP_HOST : !strcmp(v, "join") ? MP_JOIN : 0;
        else if (!strcmp(line, "address"))
            snprintf(cfg->address, sizeof cfg->address, "%s", v);
        else if (!strcmp(line, "port"))
            cfg->port = atoi(v);
        else if (!strcmp(line, "name") && *v)
            snprintf(cfg->name, sizeof cfg->name, "%s", v);
        else if (!strcmp(line, "level") && *v)
            snprintf(cfg->level, sizeof cfg->level, "%s", v);
        else if (!strcmp(line, "created"))
            created = atoll(v);
        else if (!strcmp(line, "difficulty"))
            cfg->difficulty = atoi(v) >= 1 && atoi(v) <= 4 ? atoi(v) : 0;
        else if (!strcmp(line, "friendly_fire"))
            cfg->friendly_fire = atoi(v) == 1;
        else if (!strcmp(line, "coop_enemies"))
            cfg->coop_enemies = atoi(v) == 1;
        else if (!strcmp(line, "coop_slot")) {
            int slot = atoi(v);
            mpg_session_coop_slot = mp_coop_valid_slot(slot) ? slot : 0;
        }
        else if (!strcmp(line, "allow_mods"))
            cfg->allow_mods = atoi(v) == 1;
        else if (!strcmp(line, "mods_active"))
            cfg->mods_active = atoi(v) == 1;
        else if (!strcmp(line, "mode"))
            cfg->mode = mp_mode_from_id(v);
        else if (!strcmp(line, "score_limit"))
            cfg->score_limit = atoi(v) > 0 ? atoi(v) : 0;
        else if (!strcmp(line, "time_limit"))
            cfg->time_limit = atoi(v) > 0 ? atoi(v) : 0;
        else if (!strcmp(line, "lives"))
            cfg->lives = atoi(v) > 0 ? atoi(v) : 0;
        else if (!strcmp(line, "weapon_set"))
            cfg->weapon_set = mp_weapons_from_id(v);
        else if (!strcmp(line, "relay"))
            snprintf(cfg->relay, sizeof cfg->relay, "%s", v);
        else if (!strcmp(line, "room"))
            snprintf(cfg->room, sizeof cfg->room, "%s", v);
        else if (!strcmp(line, "listed"))
            cfg->listed = atoi(v) == 1;
        else if (!strcmp(line, "server_name"))
            snprintf(cfg->server_name, sizeof cfg->server_name, "%s", v);
    }
    fclose(f);
    remove(path);
    for (i = 0; cfg->level[i]; i++)
        if (!((cfg->level[i] >= 'A' && cfg->level[i] <= 'Z') || (cfg->level[i] >= '0' && cfg->level[i] <= '9') || cfg->level[i] == '_'))
            cfg->level[0] = 0;
    if (created < (long long)now - MPG_SESSION_AGE || created > (long long)now + 60)
        snprintf(why, why_size, "the session file is from an earlier start");
    else if (!cfg->role)
        snprintf(why, why_size, "the session file has no role");
    else if (cfg->role == MP_JOIN && !cfg->address[0] && !(cfg->room[0] && cfg->relay[0]))
        snprintf(why, why_size, "the session file has no address or room code to join");
    else if (cfg->room[0] && !cfg->relay[0])
        snprintf(why, why_size, "the session file has a room code but no PsyNet server");
    else if (cfg->port < 1024 || cfg->port > 65535)
        snprintf(why, why_size, "the session file has a port outside 1024 to 65535");
    else if (!cfg->level[0])
        snprintf(why, why_size, "the session file has a level name with other characters than A to Z, 0 to 9 and _");
    else
        return 1;
    return -1;
}

/* ---- start ----------------------------------------------------------------------------------- */

/* With a session: opens the network. 1 when multiplayer is on. */
static void mpg_coop_save_dir_from_status(const char *status_path, char *out, size_t out_cap)
{
    const char *slash, *bslash, *sep;
    if (!out || out_cap == 0)
        return;
    if (!status_path || !status_path[0]) {
        snprintf(out, out_cap, ".");
        return;
    }
    slash = strrchr(status_path, '/');
    bslash = strrchr(status_path, '\\');
    sep = (slash && bslash) ? (slash > bslash ? slash : bslash) : (slash ? slash : bslash);
    if (!sep) {
        snprintf(out, out_cap, ".");
    } else if (sep == status_path) {
        snprintf(out, out_cap, "/");
    } else {
        size_t len = (size_t)(sep - status_path);
        if (len >= out_cap)
            len = out_cap - 1;
        memcpy(out, status_path, len);
        out[len] = 0;
    }
}

static int mpg_coop_save_now(void)
{
    MpCoopSaveData data;
    char path[600];
    const char *dir;
    int i, dropped = 0;
    if (!mpg.on || !mpg.started || !mpg.coop_loaded || mpg.net.cfg.role != MP_HOST || mpg.net.cfg.mode != MP_MODE_COOP ||
        !mp_coop_valid_slot(mpg.coop_slot))
        return 0;
    if (!mpg.coop_save_dir[0] && mpg.status_path[0])
        mpg_coop_save_dir_from_status(mpg.status_path, mpg.coop_save_dir, sizeof mpg.coop_save_dir);
    dir = mpg.coop_save_dir[0] ? mpg.coop_save_dir : ".";
    if (!mp_coop_slot_path(dir, mpg.coop_slot, path, sizeof path))
        return 0;
    mp_coop_save_init(&data, mpg.coop_slot, mpg.level_now[0] ? mpg.level_now : mpg.net.cfg.level);
    data.saved_at = (int64_t)time(NULL);
    data.difficulty = mpg.net.cfg.difficulty;
    data.friendly_fire = mpg.net.cfg.friendly_fire;
    data.coop_enemies = mpg.net.cfg.coop_enemies;
    mp_coop_save_add_player(&data, mpg.net.cfg.name);
    for (i = 0; i < MP_MAX_PLAYERS; i++)
        if (mpg.net.peers[i].used && mpg.net.peers[i].name[0])
            mp_coop_save_add_player(&data, mpg.net.peers[i].name);
    for (i = 0; i < mpg.net.world.count; i++) {
        const MpWorldEntry *e = &mpg.net.world.e[i];
        if (!mp_coop_fact_is_transient((int)e->type)) {
            if (!mp_coop_save_set_fact(&data, (int)e->type, e->key, e->value))
                dropped++;
        }
    }
    if (!mp_coop_save_write(&data, path)) {
        mpg_say("co-op save: failed writing slot %d to %s", mpg.coop_slot, path);
        return 0;
    }
    if (dropped > 0)
        mpg_say("co-op save: warning: dropped %d facts (limit %d)", dropped, MP_COOP_MAX_FACTS);
    mpg_say("co-op save: saved slot %d (%d facts, level %s)", mpg.coop_slot, data.fact_count, data.level);
    return 1;
}

static int mpg_level_name_ok(const char *name);

static int mpg_coop_fact_valid(int type, const char *key, int32_t value)
{
    if (type < MP_W_DEAD || type > MP_W_LAST || !key || !key[0])
        return 0;
    if ((type == MP_W_LOCK && value != 0 && value != 1) ||
        ((type == MP_W_ITEM || type == MP_W_SPENT || type == MP_W_TAKEN) && value != 1) ||
        ((type == MP_W_GATE || type == MP_W_LEVEL) && (value < 1 || value > MP_MAX_PLAYERS)) ||
        (type == MP_W_HURT && value < 0))
        return 0;
    return 1;
}

static int mpg_coop_load_on_start(void)
{
    MpCoopSaveData data;
    char path[600];
    const char *dir;
    int i, loaded = 0, skipped = 0;
    if (!mpg.on || mpg.coop_loaded || mpg.net.cfg.role != MP_HOST || mpg.net.cfg.mode != MP_MODE_COOP ||
        !mp_coop_valid_slot(mpg.coop_slot))
        return 0;
    mpg.coop_loaded = 1;
    if (!mpg.coop_save_dir[0] && mpg.status_path[0])
        mpg_coop_save_dir_from_status(mpg.status_path, mpg.coop_save_dir, sizeof mpg.coop_save_dir);
    dir = mpg.coop_save_dir[0] ? mpg.coop_save_dir : ".";
    if (!mp_coop_slot_path(dir, mpg.coop_slot, path, sizeof path))
        return 0;
    if (!mp_coop_save_load(&data, path))
        return 0;
    if (data.level[0] && mpg_level_name_ok(data.level)) {
        size_t len = strlen(data.level);
        if (len < sizeof mpg.net.cfg.level)
            memcpy(mpg.net.cfg.level, data.level, len + 1);
    }
    if (data.difficulty >= 1 && data.difficulty <= 4)
        mpg.net.cfg.difficulty = data.difficulty;
    mpg.net.cfg.friendly_fire = data.friendly_fire ? 1 : 0;
    mpg.net.cfg.coop_enemies = data.coop_enemies ? 1 : 0;
    for (i = 0; i < data.fact_count; i++) {
        if (mp_coop_fact_is_transient(data.facts[i].type))
            continue;
        if (!mpg_coop_fact_valid(data.facts[i].type, data.facts[i].key, data.facts[i].value)) {
            skipped++;
            continue;
        }
        mp_world_set(&mpg.net, data.facts[i].type, data.facts[i].key, data.facts[i].value);
        loaded++;
    }
    if (skipped > 0)
        mpg_say("co-op save: skipped %d invalid facts in slot %d", skipped, mpg.coop_slot);
    mpg_say("co-op save: loaded slot %d (%d facts, level %s)", mpg.coop_slot, loaded, data.level);
    return loaded;
}

static int mpg_begin(const MpGameOps *ops, const MpConfig *cfg)
{
    int i;
    memset(&mpg, 0, sizeof mpg);
    mpg.ops = *ops;
    mpg.started_at = time(NULL);
    mpg.last_attacker = -1;
    for (i = 0; i < MP_MAX_PLAYERS; i++)
        mpg.remote[i].id = mpg.remote[i].ff_id = -1;
    snprintf(mpg.level_now, sizeof mpg.level_now, "%s", cfg->level);
    mpg_say("multiplayer, protocol version %d: %s as %s, level %s, mode %s", MP_VERSION,
            cfg->role == MP_HOST ? "hosting" : "joining", cfg->name, cfg->level, mp_mode_name(cfg->mode));
    if (cfg->role == MP_HOST) {
        mpg_say("mods %s", cfg->allow_mods ? "allowed" : "off (enforced on every player)");
        mpg_say("friendly fire %s", cfg->friendly_fire ? "on: players' shots hurt each other" : "off");
        mpg_say("co-op enemies %s", cfg->coop_enemies ? "on: each enemy comes twice" : "off");
        if (cfg->weapon_set != MP_WEAPONS_DEFAULT)
            mpg_say("weapon set: %s", mp_weapons_name(cfg->weapon_set));
    }
    if (!mp_open(&mpg.net, cfg, mpg_log_line)) {
        mpg_say("multiplayer is off: %s", mpg.net.error);
        return 0;
    }
    mpg.coop_slot = mpg_session_coop_slot;
    mpg_session_coop_slot = 0;
    mp_ovl_init(&mpg.overlay);
    mp_ovl_build_menu(&mpg.overlay, cfg->role == MP_HOST);
    mpg.on = 1;
    return 1;
}

/* The text on the screen, while the main menu waits (#190). Only a change goes to the game. */
static void mpg_notice(const char *text)
{
    if (!text)
        text = "";
    if (!strcmp(mpg.notice, text))
        return;
    snprintf(mpg.notice, sizeof mpg.notice, "%s", text);
    if (mpg.notice[0]) {
        mp_ovl_set_hud(&mpg.overlay, 0, mpg.notice);
        mp_ovl_push_feed(&mpg.overlay, mpg.notice, 0, mpg.now_ms, MP_OVL_FEED_MS);
    } else {
        mp_ovl_set_hud(&mpg.overlay, 0, "");
    }
    if (mpg.ops.notice)
        mpg.ops.notice(mpg.notice[0] ? mpg.notice : NULL);
}

static void mpg_end(void)
{
    mpg_coop_save_now();
    mpg_notice(NULL);
    if (mpg.on)
        mp_close(&mpg.net);
    mpg.on = 0;
}

/* A joining player can't play together: say why, in the status file, the log and to the player, and stop. */
static void mpg_give_up(const char *why)
{
    char text[512];
    FILE *f;
    mpg.started = 1;
    mpg_notice(NULL);
    mpg_say("giving up: %s", why);
    if (mpg.status_path[0] && (f = fopen(mpg.status_path, "w")) != NULL) {
        fprintf(f, "state=failed\nrole=join\nreason=%s\n", why);
        fclose(f);
    }
    mpg.status_path[0] = 0;
    mpg_end();
    snprintf(text, sizeof text, "Multiplayer: %s.\n\nThe game closes now. Start it again from the launcher's Multiplayer page.", why);
    if (mpg.ops.fail)
        mpg.ops.fail(text);
}

/* the host as the player knows it: "at <address>", or "in room <code>" through PsyNet (#244) */
static const char *mpg_host_text(void)
{
    static char text[MP_ROOM + 80];
    if (mpg.net.psynet)
        snprintf(text, sizeof text, "in room %s", mpg.net.cfg.room);
    else
        snprintf(text, sizeof text, "at %s", mpg.net.cfg.address);
    return text;
}

/* The main menu is set up: go to the level instead of waiting there. */
static void mpg_menu_ready(void)
{
    if (!mpg.on || mpg.started)
        return;
    mpg.started = 1;
    mpg_notice(NULL);
    mpg_coop_load_on_start();
    {
        /* the host's difficulty, for everyone: GeneralPreLevelSetup and AISetup read it as each level starts */
        static const char *names[] = { "", "easy", "normal", "hard", "mythos" };
        int d = mpg.net.cfg.role == MP_HOST ? mpg.net.cfg.difficulty : mpg.net.host_difficulty;
        if (d >= 1 && d <= 4 && mpg.ops.set_difficulty) {
            mpg.ops.set_difficulty(d);
            mpg_say("difficulty %s, as the host chose", names[d]);
        }
        if (mpg.net.cfg.role != MP_HOST) {
            mpg_say("mode %s, mods %s, as the host chose", mp_mode_name(mpg.net.host_mode),
                    mpg.net.host_allow_mods ? "allowed" : "off");
            mpg_say("friendly fire %s, as the host chose", mpg.net.host_friendly_fire ? "on" : "off");
            mpg_say("co-op enemies %s, as the host chose", mpg.net.host_coop_enemies ? "on" : "off");
        }
    }
    snprintf(mpg.level_now, sizeof mpg.level_now, "%s", mpg.net.cfg.level);
    mpg_say("starting %s", mpg.net.cfg.level);
    mpg.ops.start_level(mpg.net.cfg.level);
}

/* A new level: the game has removed every character. */
static void mpg_new_level(void)
{
    int i;
    if (!mpg.on)
        return;
    for (i = 0; i < MP_MAX_PLAYERS; i++) {
        mpg.remote[i].id = -1;
        mpg.remote[i].model_made = 0;
        mpg.remote[i].retry = 0;
        mpg.remote[i].tp_at = 0;
        mpg.remote[i].tp_undone = 0;
        mpg.remote[i].tp_next = 0;
        mpg.remote[i].remade_at = 0;
        mpg.remote[i].remakes = 0;
        mpg.remote[i].gone_at = 0;
        mpg.remote[i].ff_id = -1;
        mpg.remote[i].off_nav = 0;
        mpg.remote[i].aim_set = 0;
    }
    mpg.hurt_ready = 0;
    mpg.added_count = 0;
    mpg.level_since = 0;
    mpg.level_count++;
    mpg.level_changed = 1;
    mpg_coop_save_now();
    memset(mpg.kill_tried, 0, sizeof mpg.kill_tried);
    mpg.door_count = 0;
    mpg.door_scan = 0;
    mpg.pickup_count = 0;
    memset(mpg.gate_done, 0, sizeof mpg.gate_done);
    memset(mpg.gate_script_started, 0, sizeof mpg.gate_script_started);
    memset(mpg.item_held, 0, sizeof mpg.item_held);
    memset(mpg.pickup_hidden, 0, sizeof mpg.pickup_hidden);
    memset(mpg.event_done, 0, sizeof mpg.event_done);
    mpg.event_script_at = 0;
    mpg.steps_barrier_open = 0;
    mpg.steps_lift_at = 0;
    mpg.wc_count = 0;
    mpg.wc_full = 0;
    mpg.ran_count = 0;
    memset(mpg.mirror_runs, 0, sizeof mpg.mirror_runs);
    memset(mpg.mirror_muted, 0, sizeof mpg.mirror_muted);
    memset(mpg.mirror_at, 0, sizeof mpg.mirror_at);
    mpg.mirror_hold = 0;
    memset(mpg.event_settle, 0, sizeof mpg.event_settle);
    memset(mpg.event_read, 0, sizeof mpg.event_read);
    mpg.objects_seen = 0;
    mpg.level_char_script[0] = 0;
    mpg.level_char_model[0] = 0;
    mpg.donor_count = 0;
    mpg.match_origin_set = 0;
    mpg.horde_wave_spawned = 0;
    mpg.horde_spawn_count = 0;
    mpg.extract_since = 0;
    mpg.escape_extracted = 0;
    mpg.weapons_granted_round = 0;
    mpg.coop_weapons_published = 0;
    mpg.last_attacker = -1;
}

static int mpg_lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

/* The name of a level, as the session file has it: 01_HOUSE, MISC02_JACKS_OFFICE_CUTSCENE */
static int mpg_level_name_ok(const char *name)
{
    size_t i;
    if (!(name[0] >= '0' && name[0] <= '9') && strncmp(name, "MISC", 4))
        return 0;
    for (i = 0; name[i]; i++)
        if (!((name[i] >= 'A' && name[i] <= 'Z') || (name[i] >= '0' && name[i] <= '9') || name[i] == '_'))
            return 0;
    return i > 0 && i < MPG_LEVEL;
}

/* The game opened a file. A level's file in the Scripts folder ("..\Scripts\02_streets_one.bat") is the level that
 * loads next (#201). Called from the game's file opens, perhaps on another thread: only level_next and level_files
 * change here, and mpg_level_begins takes them on the game's thread. */
static void mpg_level_file(const char *path)
{
    static const char folder[] = "scripts";
    const char *base;
    char name[MPG_LEVEL];
    size_t n, i, at;
    int long_name;
    if (!mpg.on || !path)
        return;
    at = strlen(path);
    while (at > 0 && path[at - 1] != '/' && path[at - 1] != '\\')
        at--;
    base = path + at;
    /* the folder before it: "scripts" and a separator, at the start or after another separator */
    if (at < sizeof folder || (at > sizeof folder && path[at - sizeof folder - 1] != '/' &&
                               path[at - sizeof folder - 1] != '\\'))
        return;
    for (i = 0; i < sizeof folder - 1; i++)
        if (mpg_lower((unsigned char)path[at - sizeof folder + i]) != folder[i])
            return;
    n = strlen(base);
    if (n < 5 || base[n - 4] != '.' || mpg_lower((unsigned char)base[n - 3]) != 'b' ||
        mpg_lower((unsigned char)base[n - 2]) != 'a' || mpg_lower((unsigned char)base[n - 1]) != 't')
        return;
    long_name = n - 4 >= sizeof name;   /* a level all the same, whose name doesn't fit: a level not known */
    for (i = 0; i < n - 4 && i < sizeof name - 1; i++)
        name[i] = (char)(base[i] >= 'a' && base[i] <= 'z' ? base[i] - 'a' + 'A' : base[i]);
    name[i] = 0;
    if (long_name ? !((name[0] >= '0' && name[0] <= '9') || !strncmp(name, "MISC", 4)) : !mpg_level_name_ok(name))
        return;
    if (long_name)
        name[0] = 0;
    memcpy(mpg.level_next, name, sizeof name);
    mpg.level_files++;
}

/* The player is in a level: which one it is. The last level file the game opened, or, when a new level began and the
 * game never said which level it opened, none: a level isn't the session's just because the session began there. */
static void mpg_level_begins(void)
{
    int files = mpg.level_files;
    if (files != mpg.level_files_seen) {
        char next[MPG_LEVEL];
        mpg.level_files_seen = files;
        memcpy(next, (const char *)mpg.level_next, sizeof next);
        next[sizeof next - 1] = 0;
        if (!mpg_level_name_ok(next))
            next[0] = 0;
        {
            int changed = strcmp(next, mpg.level_now) != 0;
            if (changed)
                mpg_say(next[0] ? "in level %s" : "in a level with a name this code doesn't take%s", next);
            snprintf(mpg.level_now, sizeof mpg.level_now, "%s", next);
            if (changed && next[0])
                mpg_coop_save_now();
        }
        return;
    }
    if (mpg.level_changed && !files && mpg.level_now[0]) {
        mpg_say("in a new level, and the game didn't say which: the other players have no characters here");
        mpg.level_now[0] = 0;
    }
}

/* The size the game gives a pool of animation objects for this level (the level's StaticPools: 96 HfSkeletonAnimPlayer
 * in 01 House). Each other player's character uses some, and a busy scene of the level used up the rest: the game then
 * wrote its error past the end of its message and crashed. In a session these pools get more places. */
static uint32_t mpg_pool_size(uint32_t count, int lasting)
{
    if (!mpg.on || lasting || !count)
        return count;
    return count + MPG_POOL_SPARE + MPG_POOL_PER_PLAYER * (MP_MAX_PLAYERS - 1);
}

/* ---- characters ------------------------------------------------------------------------------ */

static uint32_t mpg_char(int index)
{
    return MPG_CHARS + (uint32_t)index * MPG_CHAR_SIZE;
}

/* the character with this id, or 0 */
static uint32_t mpg_find(int32_t id)
{
    int i;
    if (id < 0)
        return 0;
    for (i = 0; i < MPG_CHAR_COUNT; i++) {
        uint32_t c = mpg_char(i);
        if ((mpg.ops.rd32(c) & 0xFF) && (int32_t)mpg.ops.rd32(c + MPG_CHAR_ID) == id)
            return c;
    }
    return 0;
}

static int mpg_position(uint32_t character, MpVec *out)
{
    uint32_t body = character ? mpg.ops.rd32(character + MPG_CHAR_BODY) : 0;
    if (!body)
        return 0;
    out->x = mpg.ops.rdf(body + 0xC);
    out->y = mpg.ops.rdf(body + 0x10);
    out->z = mpg.ops.rdf(body + 0x14);
    return isfinite(out->x) && isfinite(out->y) && isfinite(out->z);
}

/* A place in a level: in its first frames a character is still at 0 0 0, and a character put there crashes the game. */
static int mpg_placed(MpVec v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z) && fabsf(v.x) + fabsf(v.y) + fabsf(v.z) > 1.0f;
}

static void mpg_point(MpVec v)
{
    mpg.ops.wrf(mpg.ops.point, v.x);
    mpg.ops.wrf(mpg.ops.point + 4, v.y);
    mpg.ops.wrf(mpg.ops.point + 8, v.z);
}

/* On the ground: a character's position is about 130 units above the player's, and stairs don't count. */
static float mpg_distance(MpVec a, MpVec b)
{
    float x = a.x - b.x, y = a.y - b.y;
    return sqrtf(x * x + y * y);
}

/* The startup script of a character that stands for another player: 01 House uses its stats-only script; other levels
 * reuse the first non-player character script the level loaded. */
static const char *mpg_startup_script(const char *level)
{
    if (!level[0])
        return NULL;
    if (!strcmp(level, "01_HOUSE"))
        return "scripts\\01_HOUSE\\Stage1Hybrids.hfs";
    if (mpg.level_char_script[0])
        return mpg.level_char_script;
    return NULL;
}

static int mpg_model_kind(const char *model, int *type, int *variant);
static int mpg_mode(void);
static int mpg_team_of(int slot);

static int mpg_nav_ok(uint32_t c);
static int mpg_actor_on_nav(uint32_t c);
static void mpg_place_offnav(uint32_t c, MpVec target, float yaw);

/* Picks a captured non-player character donor for this player slot on non-01_HOUSE maps (#209).
 * Team modes separate teams across distinct donors when 2+ donors exist. */
static int mpg_pick_donor(int slot, const char **script_out, int *type_out, int *variant_out)
{
    int k, start, team;
    if (mpg.donor_count > 0) {
        team = mpg_team_of(slot);
        if ((team == 1 || team == 2) && mpg.donor_count >= 2)
            start = ((team == 2 ? mpg.donor_count / 2 : 0) + (slot / 2)) % mpg.donor_count;
        else
            start = (slot >= 0 ? slot : 0) % mpg.donor_count;
        for (k = 0; k < mpg.donor_count; k++) {
            int idx = (start + k) % mpg.donor_count;
            if (mpg_model_kind(mpg.donors[idx].model, type_out, variant_out)) {
                if (script_out)
                    *script_out = mpg.donors[idx].script;
                return 1;
            }
        }
    }
    if (mpg.level_char_model[0] && mpg_model_kind(mpg.level_char_model, type_out, variant_out)) {
        if (script_out)
            *script_out = mpg.level_char_script;
        return 1;
    }
    return 0;
}

static void mpg_spawn(int slot, MpVec at, uint32_t now)
{
    MpRemote *r = &mpg.remote[slot];
    char model[32], name[32];
    const char *script = mpg_startup_script(mpg.level_now);
    int donor_type = MPG_POLICE_TYPE, donor_variant = 0, have_donor = 0;
    uint32_t c;
    r->retry = now + 3000;
    if (strcmp(mpg.level_now, "01_HOUSE"))
        have_donor = mpg_pick_donor(slot, &script, &donor_type, &donor_variant);
    if (!script) {
        if (!r->model_made)
            mpg_say("player %d can't be shown: %s has no character for other players yet", slot,
                    mpg.level_now[0] ? mpg.level_now : "this level");
        r->model_made = 1;
        return;
    }
    /* a model name per level and player: the game adds a model for every CreateModel */
    snprintf(model, sizeof model, "MpModel%d_%d", slot, mpg.level_count);
    snprintf(name, sizeof name, "MpPlayer%d_%d", slot, mpg.level_count);
    if (r->remakes) {   /* names of its own: the one taken out may still be on the game's list under the old one */
        snprintf(model, sizeof model, "MpModel%d_%d_%d", slot, mpg.level_count, r->remakes);
        snprintf(name, sizeof name, "MpPlayer%d_%d_%d", slot, mpg.level_count, r->remakes);
    }
    if (r->model_made && mpg.ops.rd32(MPG_MODEL_COUNT) < r->model_count) {
        mpg_say("player %d: the level's models were cleared, making the model again", slot);
        r->model_made = 0;
        mpg.level_count++;
        snprintf(model, sizeof model, "MpModel%d_%d", slot, mpg.level_count);
        snprintf(name, sizeof name, "MpPlayer%d_%d", slot, mpg.level_count);
    }
    if (!r->model_made) {
        if (mpg.ops.rd32(MPG_MODEL_COUNT) >= MPG_MODEL_MAX) {
            mpg_say("player %d can't be shown: this level has %u models already", slot, MPG_MODEL_MAX);
            r->retry = now + 30000;
            return;
        }
        if (!strcmp(mpg.level_now, "01_HOUSE")) {
            int team = mpg_team_of(slot);
            if (slot == 0 && team != 2)
                mpg.ops.create_model(model, MPG_JACK_TYPE, MPG_JACK_VARIANT);
            else
                mpg.ops.create_model(model, MPG_POLICE_TYPE, (team == 2 ? 2 : 0) + (slot % 2));
        } else {
            if (!have_donor) {
                mpg_say("player %d can't be shown: %s has no usable character model yet", slot, mpg.level_now);
                r->retry = now + 3000;
                return;
            }
            mpg.ops.create_model(model, donor_type, donor_variant);
        }
        r->model_made = 1;
        r->model_count = mpg.ops.rd32(MPG_MODEL_COUNT);
    }
    mpg.adding = 1;
    r->id = mpg.ops.add_character(name, script, model);
    mpg.adding = 0;
    if (r->id < 0) {
        mpg_say("player %d: no room for another character in this level", slot);
        return;
    }
    mpg.ops.activate(r->id);
    c = mpg_find(r->id);
    r->tp_at = 0;
    r->off_nav = 0;
    r->aim_set = 0;
    if (c && mpg.ops.rd32(c + MPG_CHAR_MOVER)) {
        MpVec from;
        int have_from = mpg_position(c, &from);
        mpg_point(at);
        mpg.ops.teleport(mpg.ops.rd32(c + MPG_CHAR_MOVER), mpg.ops.point);
        if (!mpg_actor_on_nav(c)) {
            r->off_nav = 1;
            r->tp_next = now + MPG_OFFNAV_PROBE_MS;
            mpg_place_offnav(c, at, 0.0f);
            mpg_say("player %d: spawned off navigation mesh, placing directly", slot);
        } else if (have_from && mpg_distance(from, at) > MPG_FAR / 2) {   /* checked as any other teleport */
            r->tp_at = now ? now : 1;
            r->tp_from = from;
            r->tp_to = at;
        }
    }
    r->ordered = at;
    r->last_order = 0;
    r->walking = 0;
    r->still = at;
    r->still_at = now;
    mpg_say("player %d (%s) appears as %s at %.0f %.0f %.0f", slot, mpg.net.peers[slot].name, name, at.x, at.y, at.z);
}

/* Standing, or nearly: the character is told to turn to where its player looks, and the game turns it there as it
 * turns its own characters (the facing written straight away is turned back). Walking, the game turns it the way it
 * walks. Suppresses redundant TURN_TO writes while standing so the character stays still without jitter (#185). */
static void mpg_face(MpRemote *r, uint32_t c, const MpState *s)
{
    uint32_t actor = mpg.ops.rd32(c + MPG_CHAR_ACTOR);
    float speed = sqrtf(s->vel.x * s->vel.x + s->vel.y * s->vel.y), have, to;
    if (actor)
        actor = mpg.ops.rd32(actor);
    if (!actor || !isfinite(s->yaw))
        return;
    if (speed > MPG_FACE_SPEED) {
        r->aim_set = 0;
        return;
    }
    have = mpg.ops.rdf(actor + MPG_ACTOR_YAW);
    if (!isfinite(have) || have > 100.0f || have < -100.0f)
        return;
    to = mp_turn(have, s->yaw, 1.0f);   /* near the facing it has, so it turns the short way */
    if (fabsf(to - have) < MPG_FACE_STEP) {
        r->last_aim = s->yaw;
        r->aim_set = 1;
        return;
    }
    if (r->aim_set && fabsf(mp_turn(r->last_aim, s->yaw, 1.0f) - r->last_aim) < MPG_FACE_STEP)
        return;
    {
        /* a turn of less than MPG_FACE_STEP isn't worth a new one: the player's view moves a little all the time */
        float aimed = mpg.ops.rdf(actor + MPG_ACTOR_TURN_TO);
        if (isfinite(aimed) && fabsf(mp_turn(aimed, s->yaw, 1.0f) - aimed) < MPG_FACE_STEP) {
            r->last_aim = s->yaw;
            r->aim_set = 1;
            return;
        }
    }
    mpg.ops.wrf(actor + MPG_ACTOR_TURN_TO, to);
    mpg.ops.wrf(actor + MPG_ACTOR_TURN, to);
    r->last_aim = s->yaw;
    r->aim_set = 1;
}

/* 0 when the character's navigation mesh is none or gone (#226): the game's AI would crash on it. 1 when it is there,
 * or when there is nothing to check (no actor yet, no mesh list) */
static int mpg_nav_ok(uint32_t c)
{
    uint32_t actor = mpg.ops.rd32(c + MPG_CHAR_ACTOR), mesh, list, data;
    if (!actor || !(actor = mpg.ops.rd32(actor)))
        return 1;
    mesh = mpg.ops.rd32(actor + MPG_ACTOR_MESH);
    list = mpg.ops.rd32(MPG_NAV_MESHES);
    if (!list)
        return 1;
    if (mesh == 0xFFFFFFFFu)
        return 0;
    data = mpg.ops.rd32(list);
    return data && mesh < mpg.ops.rd32(list + 0xC) && mpg.ops.rd32(data + 4u * mesh) != 0;
}

/* 1 when the actor is standing on a valid navigation mesh (actor[0] != 0 and its mesh exists), or when the runtime
 * doesn't expose navigation meshes. 0 when MoveAI::SetPosition failed because the target has no navigation mesh. */
static int mpg_actor_on_nav(uint32_t c)
{
    uint32_t actor = mpg.ops.rd32(c + MPG_CHAR_ACTOR);
    if (!actor || !(actor = mpg.ops.rd32(actor)))
        return 1;
    if (!mpg.ops.rd32(MPG_NAV_MESHES))
        return 1;
    return (mpg.ops.rd32(actor) & 0xFFu) != 0 && mpg_nav_ok(c);
}

/* Places a stand-in character directly when its target has no AI navigation mesh (such as underground in 01 House
 * after the stairs collapse). MoveAI::Update (0x4A7160) returns early while actor[0] == 0, while 0x597520 renders
 * the skeleton from actor+0x34 / actor+0x4C and 0x597D10 updates body from actor+0x0C. */
static void mpg_place_offnav(uint32_t c, MpVec target, float yaw)
{
    uint32_t actor = mpg.ops.rd32(c + MPG_CHAR_ACTOR), body = mpg.ops.rd32(c + MPG_CHAR_BODY);
    float z = target.z - MPG_BODY_HEIGHT;
    if (actor)
        actor = mpg.ops.rd32(actor);
    if (actor) {
        mpg.ops.wrf(actor + MPG_ACTOR_POS, target.x);
        mpg.ops.wrf(actor + MPG_ACTOR_POS + 4, target.y);
        mpg.ops.wrf(actor + MPG_ACTOR_POS + 8, z);
        mpg.ops.wrf(actor + MPG_ACTOR_PREV, target.x);
        mpg.ops.wrf(actor + MPG_ACTOR_PREV + 4, target.y);
        mpg.ops.wrf(actor + MPG_ACTOR_PREV + 8, z);
        mpg.ops.wrf(actor + MPG_ACTOR_DEST, target.x);
        mpg.ops.wrf(actor + MPG_ACTOR_DEST + 4, target.y);
        mpg.ops.wrf(actor + MPG_ACTOR_DEST + 8, z);
        mpg.ops.wrf(actor + MPG_ACTOR_RENDER, target.x);
        mpg.ops.wrf(actor + MPG_ACTOR_RENDER + 4, target.y);
        mpg.ops.wrf(actor + MPG_ACTOR_RENDER + 8, z);
        if (isfinite(yaw)) {
            mpg.ops.wrf(actor + MPG_ACTOR_TURN_TO, yaw);
            mpg.ops.wrf(actor + MPG_ACTOR_TURN, yaw);
            mpg.ops.wrf(actor + MPG_ACTOR_YAW, yaw);
            mpg.ops.wrf(actor + MPG_ACTOR_RENDER_YAW, yaw);
        }
    }
    if (body) {
        mpg.ops.wrf(body + 0xC, target.x);
        mpg.ops.wrf(body + 0x10, target.y);
        mpg.ops.wrf(body + 0x14, target.z);
    }
}

static void mpg_drive(int slot, const MpState *s, uint32_t now)
{
    MpRemote *r = &mpg.remote[slot];
    uint32_t c = mpg_find(r->id), mover;
    MpVec here, target = s->pos;
    float away, speed;
    int run;
    if (!c || !(mover = mpg.ops.rd32(c + MPG_CHAR_MOVER)) || !mpg_position(c, &here)) {
        /* it was removed: killed, or by a script */
        mpg_say("player %d: the character is gone, making a new one", slot);
        r->id = -1;
        r->off_nav = 0;
        r->retry = now + 3000;
        return;
    }
    if (!r->off_nav && !mpg_actor_on_nav(c)) {
        /* the ground under it was taken away (01 House's stairs fall) or it is in an area with no navigation mesh:
         * switch to direct placement instead of deleting and remaking it every 10 seconds */
        if (r->walking) {
            mpg_point(here);
            mpg.ops.move_to(mover, mpg.ops.point, 0);
            r->walking = 0;
        }
        r->off_nav = 1;
        r->tp_at = 0;
        r->tp_undone = 0;
        r->tp_next = now + MPG_OFFNAV_PROBE_MS;
        mpg_say("player %d: off navigation mesh, placing directly", slot);
    }
    if (r->off_nav) {
        if (mpg_placed(target) && !(s->flags & MP_DEAD)) {
            if ((int32_t)(now - r->tp_next) >= 0) {
                r->tp_next = now + MPG_OFFNAV_PROBE_MS;
                mpg_point(target);
                mpg.ops.teleport(mover, mpg.ops.point);
                if (mpg_actor_on_nav(c)) {
                    r->off_nav = 0;
                    r->aim_set = 0;
                    r->still = target;
                    r->still_at = now;
                    mpg_say("player %d: back on navigation mesh", slot);
                    return;
                }
            }
            mpg_place_offnav(c, target, s->yaw);
        }
        return;
    }
    mpg_face(r, c, s);
    speed = sqrtf(s->vel.x * s->vel.x + s->vel.y * s->vel.y);
    {
        uint32_t actor = mpg.ops.rd32(c + MPG_CHAR_ACTOR);
        float facing = actor && (actor = mpg.ops.rd32(actor)) != 0 ? mpg.ops.rdf(actor + MPG_ACTOR_YAW) : 0.0f;
        if (r->have_last && speed < MP_STILL_SPEED && isfinite(facing)) {
            r->drift += mpg_distance(here, r->last_here);
            r->turned += fabsf(mp_turn(r->last_facing, facing, 1.0f) - r->last_facing);
        }
        r->last_here = here;
        r->last_facing = isfinite(facing) ? facing : 0.0f;
        r->have_last = 1;
    }
    /* A teleport the game undid: the character is back where it was before it, far from where it was put. After the
     * stairs under 01 House's hatch fall, the game puts the character back upstairs every time (#199), so instead of a
     * teleport ten times a second the character is made again where its player is, a few times at most. */
    if (r->tp_at && now - r->tp_at >= MPG_HOLD_MS) {
        int undone = mpg_distance(here, r->tp_to) > MPG_FAR / 2 && mpg_distance(here, r->tp_from) < MPG_UNDONE_NEAR;
        r->tp_at = 0;
        if (undone) {
            r->tp_undone++;
            r->tp_next = now + MPG_RETRY_TELEPORT_MS;
            if (r->tp_undone <= 3 || r->tp_undone % 10 == 0)
                mpg_say("player %d: the game put the character back at %.0f %.0f %.0f after a teleport to %.0f %.0f %.0f "
                        "(%d in a row)", slot, here.x, here.y, here.z, r->tp_to.x, r->tp_to.y, r->tp_to.z, r->tp_undone);
            if (r->tp_undone >= MPG_UNDONE_REMAKE && r->remakes < MPG_REMAKES &&
                (!r->remade_at || now - r->remade_at >= MPG_REMAKE_MS)) {
                mpg_say("player %d: making the character again where that player is", slot);
                r->remakes++;
                r->remade_at = now;
                r->tp_undone = 0;
                if (r->walking) {   /* no walk left running on a character that is taken out */
                    mpg_point(here);
                    mpg.ops.move_to(mover, mpg.ops.point, 0);
                    r->walking = 0;
                }
                mpg.ops.deactivate(r->id);
                r->model_made = 0;   /* the model went with it: the new character on the old one crashed (#219) */
                r->gone_id = r->id;
                r->gone_at = now ? now : 1;
                r->id = -1;
                r->retry = now + MPG_GONE_WAIT_MS;
                return;
            }
        } else if (r->tp_undone) {
            mpg_say("player %d: the teleport held this time", slot);
            r->tp_undone = 0;
        }
    }
    if (now - r->last_order < MPG_ORDER_MS || !mpg_placed(target))
        return;
    if (s->flags & MP_DEAD) {
        if (r->walking) {
            mpg_point(here);
            mpg.ops.move_to(mover, mpg.ops.point, 0);
            r->walking = 0;
        }
        return;
    }
    away = mpg_distance(here, target);
    run = (s->flags & MP_RUNNING) || speed > MPG_RUN || away > MPG_CATCH_UP;
    /* stuck: the character stays where it is while the player is away from it (a door, or no path there) */
    if (mpg_distance(here, r->still) > 40.0f || away <= MPG_STUCK) {
        r->still = here;
        r->still_at = now;
    }
    if (away > MPG_FAR || (!(s->flags & MP_JUMPING) && fabsf(here.z - target.z) > MPG_FLOOR) ||
        now - r->still_at > MPG_STUCK_MS) {
        if (r->tp_at || (int32_t)(now - r->tp_next) < 0)
            return;   /* the last teleport isn't checked yet, or the game undid it a moment ago */
        mpg_point(target);
        mpg.ops.teleport(mover, mpg.ops.point);
        if (!mpg_actor_on_nav(c)) {
            r->off_nav = 1;
            r->tp_at = 0;
            r->tp_undone = 0;
            r->tp_next = now + MPG_OFFNAV_PROBE_MS;
            r->walking = 0;
            mpg_place_offnav(c, target, s->yaw);
            mpg_say("player %d: off navigation mesh after teleport, placing directly", slot);
            return;
        }
        r->tp_at = now ? now : 1;
        r->tp_from = here;
        r->tp_to = target;
        r->still = target;
        r->still_at = now;
        r->walking = 0;
    } else if (r->walking && speed < MP_STILL_SPEED && away <= MPG_CLOSE_STILL && now - r->last_order >= MPG_STOP_MS) {
        /* its player stands, and it is close enough: a walk still going would play in place against the exact point
         * (#185), so it is told to walk to where it already is, which ends the walk and leaves it at rest */
        mpg_point(here);
        mpg.ops.move_to(mover, mpg.ops.point, 0);
        r->walking = 0;
        r->stops++;
        r->last_order = now;
        return;
    } else if (away > (speed < MP_STILL_SPEED ? MPG_CLOSE_STILL : MPG_CLOSE) &&
               (mpg_distance(target, r->ordered) > MPG_REORDER_DIST || run != r->ordered_run ||
                now - r->last_order >= MPG_REORDER_MS)) {
        /* aim ahead, so it doesn't stop between two orders: each new order starts its walk again */
        if (speed > 1) {
            target.x += s->vel.x * MPG_LEAD;
            target.y += s->vel.y * MPG_LEAD;
        }
        mpg_point(target);
        mpg.ops.move_to(mover, mpg.ops.point, run);
        r->walking = 1;
    } else {
        return;
    }
    r->last_order = now;
    r->ordered = s->pos;
    r->ordered_run = run;
}

/* ---- the shared world ------------------------------------------------------------------------ */

/* a character's name, up to the first byte that can't be in one; "" for none */
static void mpg_char_name(uint32_t c, char *out, size_t size)
{
    size_t i;
    for (i = 0; i + 1 < size; i++) {
        uint32_t v = mpg.ops.rd32(c + MPG_CHAR_NAME + (uint32_t)i) & 0xFF;
        if (v < 33 || v > 126)
            break;
        out[i] = (char)v;
    }
    out[i] = 0;
}

/* The key of a character in the shared world: its level and its name, as every computer's level script names it. 0 for
 * the player and the characters that stand for other players, which aren't shared. */
static int mpg_char_key(int index, char *key, size_t size)
{
    uint32_t c = mpg_char(index);
    char name[MP_KEY];
    if (index == (int)mpg.ops.rd32(MPG_PLAYER_SLOT) || !(mpg.ops.rd32(c) & 0xFF))
        return 0;
    mpg_char_name(c, name, sizeof name);
    if (!name[0] || !strcmp(name, "Player") || !strncmp(name, "MpPlayer", 8))
        return 0;
    return mpg.level_now[0] && snprintf(key, size, "%s/%s", mpg.level_now, name) < (int)size;
}

/* a std::string of MSVC 8 at 'at': its text, up to size - 1 */
static void mpg_string(uint32_t at, char *out, size_t size)
{
    uint32_t length = mpg.ops.rd32(at + 0x14), room = mpg.ops.rd32(at + 0x18), text, i;
    text = room >= 16 ? mpg.ops.rd32(at + 4) : at + 4;
    for (i = 0; i < length && i + 1 < size && text; i++) {
        uint32_t v = mpg.ops.rd32(text + i) & 0xFF;
        if (v < 32 || v > 126)
            break;
        out[i] = (char)v;
    }
    out[i] = 0;
}

/* the object with this number in the level's objects, or 0 */
static uint32_t mpg_dob(uint32_t number)
{
    uint32_t map = mpg.ops.rd32(MPG_DOBS + 4), head = map ? mpg.ops.rd32(map + 4) : 0, node;
    int steps;
    if (!head)
        return 0;
    node = mpg.ops.rd32(head + 4);
    for (steps = 0; steps < 64 && node && node != head && !(mpg.ops.rd32(node + 0x15) & 0xFF); steps++) {
        uint32_t key = mpg.ops.rd32(node + 0xC);
        if (key == number)
            return mpg.ops.rd32(node + 0x10);
        node = mpg.ops.rd32(node + (number < key ? 0 : 8));
    }
    return 0;
}

/* Lists the level's doors by name: the name map's nodes hold the name at +0xC and the number at +0x28 */
static void mpg_scan_doors(void)
{
    uint32_t map = mpg.ops.rd32(MPG_DOBS + 0xC), head = map ? mpg.ops.rd32(map + 4) : 0, stack[96];
    int top = 0, visited = 0, before = mpg.door_count, pickups_before = mpg.pickup_count;
    static struct MpDoor old[MPG_DOOR_MAX];
    static struct MpPickup old_pickups[MPG_PICKUP_MAX];
    memcpy(old, mpg.doors, (size_t)before * sizeof *old);
    memcpy(old_pickups, mpg.pickups, (size_t)pickups_before * sizeof *old_pickups);
    mpg.door_count = 0;
    mpg.pickup_count = 0;
    if (!head)
        return;
    stack[top++] = mpg.ops.rd32(head + 4);
    while (top && visited < 4096) {
        uint32_t node = stack[--top], dob;
        if (!node || node == head || (mpg.ops.rd32(node + 0x2D) & 0xFF))
            continue;
        visited++;
        if (top + 2 <= (int)(sizeof stack / sizeof stack[0])) {
            stack[top++] = mpg.ops.rd32(node);
            stack[top++] = mpg.ops.rd32(node + 8);
        }
        dob = mpg_dob(mpg.ops.rd32(node + 0x28));
        if (dob && mpg.ops.rd32(dob) == MPG_DOOR_VTABLE && mpg.door_count < MPG_DOOR_MAX) {
            char name[MP_KEY];
            mpg_string(node + 0xC, name, sizeof name);
            if (name[0] && snprintf(mpg.doors[mpg.door_count].name, MP_KEY, "%s/%s", mpg.level_now, name) < MP_KEY) {
                int k;
                mpg.doors[mpg.door_count].at = dob;
                mpg.doors[mpg.door_count].moved = 0;
                mpg.doors[mpg.door_count].last = -1;
                mpg.doors[mpg.door_count].locked = -1;
                mpg.doors[mpg.door_count].seen_open = 0;
                for (k = 0; k < before; k++)   /* a door listed before keeps what was seen of it */
                    if (old[k].at == dob) {
                        mpg.doors[mpg.door_count].moved = old[k].moved;
                        mpg.doors[mpg.door_count].last = old[k].last;
                        mpg.doors[mpg.door_count].locked = old[k].locked;
                        mpg.doors[mpg.door_count].seen_open = old[k].seen_open;
                    }
                mpg.door_count++;
            }
        } else if (dob && mpg.ops.find_object && mpg.pickup_count < MPG_PICKUP_MAX) {
            /* a pickup: the game finds it by its name as one */
            struct MpPickup *p = &mpg.pickups[mpg.pickup_count];
            char name[MP_KEY];
            uint32_t at;
            mpg_string(node + 0xC, name, sizeof name);
            if (name[0] && (at = mpg.ops.find_object(MPG_PICKUP, name)) != 0 &&
                snprintf(p->key, MP_KEY, "%s/%s", mpg.level_now, name) < MP_KEY) {
                int k;
                memcpy(p->name, name, sizeof name);
                p->at = at;
                p->last = -1;
                for (k = 0; k < pickups_before; k++)   /* a pickup listed before keeps what was seen of it */
                    if (old_pickups[k].at == at)
                        p->last = old_pickups[k].last;
                mpg.pickup_count++;
            }
        }
    }
}

/* Pickups: one that is taken here (it could be picked up and can't any more) is taken in the world, and one the world
 * says was taken is taken away here, so it is gone in every game. Whoever picked it up has it: ammunition, healing and
 * other supplies aren't copied (the story items in mpg_story_items are given to everyone). A pickup that a script shows
 * later, or that was never there, is left as it is. */
static void mpg_world_pickups(void)
{
    int i;
    for (i = 0; i < mpg.pickup_count; i++) {
        struct MpPickup *p = &mpg.pickups[i];
        int32_t taken;
        int32_t shown = mpg.ops.rd32(p->at + MPG_PICKUP_SHOWN) != 0;
        if (mp_world_value(&mpg.net, MP_W_TAKEN, p->key, &taken) && taken == 1) {
            if (shown && mpg.ops.hide_pickup) {
                mpg_say("%s was taken in another player's game: gone here", p->key);
                mpg.ops.hide_pickup(p->name);
                shown = mpg.ops.rd32(p->at + MPG_PICKUP_SHOWN) != 0;
            }
        } else if (p->last == 1 && !shown) {
            mpg_say("%s taken here: shared", p->key);
            mp_world_set(&mpg.net, MP_W_TAKEN, p->key, 1);
        }
        p->last = shown;
    }
}

static void mpg_world_lock(struct MpDoor *door)
{
    uint32_t lock = mpg.ops.rd32(door->at + MPG_DOOR_LOCK_OBJECT);
    int32_t want, locked;
    int known;
    size_t i;
    if (!lock || !mpg.ops.lock)
        return;
    locked = (mpg.ops.rd32(lock + MPG_DOOR_LOCK_BYTE) & 0xff) != 0;
    known = mp_world_value(&mpg.net, MP_W_LOCK, door->name, &want);
    if (door->locked >= 0 && door->locked != locked) {
        if (!known || want != locked)
            mp_world_set(&mpg.net, MP_W_LOCK, door->name, locked);
        if (locked && door->seen_open && mpg.net.slot >= 0)
            for (i = 0; i < MPG_GATE_COUNT; i++)
                if (!mpg.gate_done[i] && !strcmp(door->name, mpg_gates[i].key)) {
                    int32_t source;
                    if (!mp_world_value(&mpg.net, MP_W_GATE, door->name, &source))
                        mp_world_set(&mpg.net, MP_W_GATE, door->name, mpg.net.slot + 1);
                    mpg.gate_done[i] = 1;
                }
    } else if (known && want != locked) {
        mpg.ops.lock(door->at, want);
        locked = want;
    } else if (!known && mpg.net.cfg.role == MP_HOST) {
        mp_world_set(&mpg.net, MP_W_LOCK, door->name, locked);
    }
    door->locked = locked;
}

static void mpg_world_items(void)
{
    size_t i;
    if (!mpg.ops.inventory || strcmp(mpg.level_now, "01_HOUSE"))
        return;
    for (i = 0; i < MPG_ITEM_COUNT; i++) {
        const char *name = mpg_story_items[i].name;
        char key[MP_KEY];
        int32_t value;
        int held = mpg.ops.inventory(name, 0);
        if (held < 0)
            continue;
        snprintf(key, sizeof key, "01_HOUSE/%s", name);
        if (mp_world_value(&mpg.net, MP_W_SPENT, key, &value)) {
            if (held)
                mpg.ops.inventory(name, -1);
        } else if (held) {
            mpg.item_held[i] = 1;
            mp_world_set(&mpg.net, MP_W_ITEM, key, 1);
        } else if (mpg.item_held[i]) {
            mp_world_set(&mpg.net, MP_W_SPENT, key, 1);
        } else if (mp_world_value(&mpg.net, MP_W_ITEM, key, &value)) {
            if (mpg.ops.inventory(name, 1) > 0) {
                mpg.item_held[i] = 1;
                mpg_say("shared story item: %s", name);
            }
        }
        if (mpg_story_items[i].pickup && !mpg.pickup_hidden[i] && mpg.ops.hide_pickup &&
            (mp_world_value(&mpg.net, MP_W_ITEM, key, &value) || mp_world_value(&mpg.net, MP_W_SPENT, key, &value)))
            mpg.pickup_hidden[i] = (uint8_t)mpg.ops.hide_pickup(mpg_story_items[i].pickup);
    }
}

/* Doors: one that opens or closes here (its state isn't the one last seen) is shared, and one the world says is open
 * (or closed) is opened (or closed) here. A door on its way (neither 0 nor 1) waits, and so does one this code moved
 * less than a second ago. */
static void mpg_world_doors(uint32_t now)
{
    int i;
    if (!mpg.door_scan || now - mpg.door_scan >= MPG_DOOR_SCAN_MS) {
        int before = mpg.door_count, pickups_before = mpg.pickup_count;
        mpg.door_scan = now ? now : 1;
        mpg_scan_doors();
        if (mpg.door_count != before)
            mpg_say("%d doors in the shared world", mpg.door_count);
        if (mpg.pickup_count && mpg.pickup_count != pickups_before)
            mpg_say("%d pickups in the shared world", mpg.pickup_count);
    }
    for (i = 0; i < mpg.door_count; i++) {
        uint32_t state = mpg.ops.rd32(mpg.doors[i].at + MPG_DOOR_STATE);
        int32_t want;
        int known = mp_world_value(&mpg.net, MP_W_DOOR, mpg.doors[i].name, &want);
        if (state == 1)
            mpg.doors[i].seen_open = 1;
        mpg_world_lock(&mpg.doors[i]);
        if (state > 1 || (mpg.doors[i].moved && now - mpg.doors[i].moved < 1000))
            continue;
        if (mpg.doors[i].last >= 0 && (int32_t)state != mpg.doors[i].last) {
            /* moved here: by this player, a script or this code */
            if (!known || want != (int32_t)state)
                mpg_say("%s %s here: shared", mpg.doors[i].name, state ? "opened" : "closed");
            mp_world_set(&mpg.net, MP_W_DOOR, mpg.doors[i].name, (int32_t)state);
        } else if (known && want != (int32_t)state && mpg.ops.door) {
            mpg_say("%s %s in another player's game: %s here", mpg.doors[i].name, want ? "opened" : "closed",
                    want ? "opening it" : "closing it");
            mpg.ops.door(mpg.doors[i].at, want != 0);
            mpg.doors[i].moved = now ? now : 1;
        } else if (!known && state == 1) {
            /* open from the start: the world learns it, so a player who closes it later is a change */
            mp_world_set(&mpg.net, MP_W_DOOR, mpg.doors[i].name, 1);
        }
        mpg.doors[i].last = (int32_t)state;
    }
}

/* ---- a level that goes away with the player still in it (#201) --------------------------------- */

/* The root of the level's name map (MPG_DOBS), 0 while it is empty or not there; with the map and its head. */
static uint32_t mpg_objects_root(uint32_t *map_out, uint32_t *head_out)
{
    uint32_t map = mpg.ops.rd32(MPG_DOBS + 0xC), head = map ? mpg.ops.rd32(map + 4) : 0,
             root = head ? mpg.ops.rd32(head + 4) : 0;
    if (map_out)
        *map_out = map;
    if (head_out)
        *head_out = head;
    return root && root != head ? root : 0;
}

/* The level goes away while the game still has the player in it: at the end of 01 House, the player's character
 * stays while the game opens the next level's file and frees this level. Its doors then read closed and its pickups
 * taken, and the other players' characters are gone. None of that may be shared, and those characters may not be
 * made again with this level's script, which crashes the next level. So this is a new level now (mpg_new_level), and
 * the player isn't in one until the next level is there (mpg_unloaded). */
static void mpg_level_gone(uint32_t now, const char *why)
{
    uint32_t root = mpg_objects_root(NULL, NULL);
    int i;
    mpg_say("the level is going away (%s): none of it is shared, and the other players appear again in the next level",
            why);
    mpg.unload_had_objects = mpg.objects_seen;
    for (i = 0; i < MP_MAX_PLAYERS; i++)
        mpg.unload_ids[i] = mpg.remote[i].id;
    mpg_new_level();
    mpg.unloading = now ? now : 1;
    mpg.unload_here = 0;
    mpg.unload_changed = 0;
    mpg.unload_root = root;
}

/* While a level goes away: is the next one there? The player has been in a level for MPG_SETTLE_MS and, when the old
 * level had named objects, they were removed or changed and the next level has its own. Or MPG_UNLOAD_MS passed. */
static int mpg_unloaded(uint32_t now)
{
    uint32_t root = mpg_objects_root(NULL, NULL);
    if (root != mpg.unload_root)
        mpg.unload_changed = 1;
    if (!mpg.unload_here)
        mpg.unload_here = now ? now : 1;
    if (now - mpg.unloading >= MPG_UNLOAD_MS) {
        int i;
        if (mpg.unload_changed) {
            mpg_say("no sign of the next level's objects in %u seconds: going on", MPG_UNLOAD_MS / 1000u);
            return 1;
        }
        /* nothing of the level changed in all that time: it didn't go away, and its characters are still there */
        mpg_say("the level didn't go away after all: going on in it");
        for (i = 0; i < MP_MAX_PLAYERS; i++)
            if (mpg.unload_ids[i] >= 0 && mpg_find(mpg.unload_ids[i])) {
                mpg.remote[i].id = mpg.unload_ids[i];
                mpg.remote[i].model_made = 1;
            }
        return 1;
    }
    return now - mpg.unload_here >= MPG_SETTLE_MS && (!mpg.unload_had_objects || (mpg.unload_changed && root));
}

/* Each frame the player is in a level: is the level still there? A level file the game opens is the next level's,
 * unless nothing of this level was seen yet, or the player appeared only just now: then it is this level's own. And
 * this level's named objects going away is this level going away. */
static void mpg_check_level(uint32_t now)
{
    uint32_t map, head, root = mpg_objects_root(&map, &head);
    if (mpg.level_files != mpg.level_files_seen) {
        if (mpg.objects_seen && now - mpg.level_since >= MPG_FILE_GRACE_MS) {
            mpg_level_gone(now, "the game opened the next level's file");
            return;
        }
        mpg_level_begins();
    }
    if (root && !mpg.objects_seen) {
        mpg.objects_seen = 1;
        mpg.objects_map = map;
        mpg.objects_head = head;
    } else if (mpg.objects_seen && (!root || map != mpg.objects_map || head != mpg.objects_head)) {
        mpg_level_gone(now, "its objects were removed");
    }
}

/* The level's doors and pickups as they read now, before any of it is shared: a door that isn't a door any more, or
 * MPG_MASS_CHANGES of them changed at once, and not to what the shared world has, is the level being freed. Players
 * open a door or take a pickup at a time; in #201 every door read closed and every pickup taken at once. */
static const char *mpg_objects_changed(uint32_t now)
{
    int i, changes = 0;
    int32_t want;
    for (i = 0; i < mpg.door_count; i++) {
        struct MpDoor *d = &mpg.doors[i];
        uint32_t state;
        if (mpg.ops.rd32(d->at) != MPG_DOOR_VTABLE)
            return "a door of it is gone";
        state = mpg.ops.rd32(d->at + MPG_DOOR_STATE);
        if (state <= 1 && d->last >= 0 && (int32_t)state != d->last && !(d->moved && now - d->moved < 1000) &&
            !(mp_world_value(&mpg.net, MP_W_DOOR, d->name, &want) && want == (int32_t)state))
            changes++;
    }
    for (i = 0; i < mpg.pickup_count; i++) {
        struct MpPickup *p = &mpg.pickups[i];
        if (p->last == 1 && !mpg.ops.rd32(p->at + MPG_PICKUP_SHOWN) &&
            !(mp_world_value(&mpg.net, MP_W_TAKEN, p->key, &want) && want == 1))
            changes++;
    }
    return changes >= MPG_MASS_CHANGES ? "many of its doors and pickups changed at once" : NULL;
}

/* Compares the game with the shared world: what happened here goes to the others, and what happened there is made to
 * happen here. Deaths so far: a character that died here is dead in the world, and one the world says is dead is
 * killed here (a death can't be undone, so the world's "alive" is never made true here). */
static void mpg_world(uint32_t now)
{
    int i;
    const char *gone;
    if (now - mpg.last_world < MPG_WORLD_MS || !mpg.level_now[0])   /* a level not known: its names could be another's */
        return;
    mpg.last_world = now;
    if ((gone = mpg_objects_changed(now)) != NULL) {
        mpg_level_gone(now, gone);
        return;
    }
    mpg_world_doors(now);
    mpg_world_pickups();
    mpg_world_items();
    for (i = 0; i < MPG_CHAR_COUNT; i++) {
        char key[MP_KEY];
        uint32_t c = mpg_char(i), death;
        int32_t dead;
        if (!mpg_char_key(i, key, sizeof key) || !(death = mpg.ops.rd32(c + MPG_CHAR_DEATH)))
            continue;
        if (mpg.ops.rd32(death) & 0xFF) {
            if (!mp_world_value(&mpg.net, MP_W_DEAD, key, &dead) || dead != 1) {
                mpg_say("%s died here: shared", key);
                mp_world_set(&mpg.net, MP_W_DEAD, key, 1);
            }
        } else if (mpg.ops.kill && mp_world_value(&mpg.net, MP_W_DEAD, key, &dead) && dead == 1 &&
                   (!mpg.kill_tried[i] || now - mpg.kill_tried[i] >= MPG_KILL_RETRY_MS)) {
            mpg.kill_tried[i] = now ? now : 1;
            mpg_say("%s died in another player's game: killed here", key);
            mpg.ops.kill(c);
        }
    }
}

/* ---- the status file ------------------------------------------------------------------------ */

/* Written about once a second, for the launcher to show: state=starting, waiting (for the host), playing, refused or
 * lost; players=<number>; then a line per player, player<slot>=<name>. */
static void mpg_write_status(uint32_t now, int in_level)
{
    FILE *f;
    int i;
    const char *state;
    if (!mpg.status_path[0] || (now - mpg.last_status < 1000 && mpg.last_status))
        return;
    mpg.last_status = now;
    if (mpg.net.refused)
        state = "refused";
    else if (mpg.net.slot < 0)
        state = "waiting";
    else if (!in_level)
        state = "starting";
    else
        state = "playing";
    if (state != mpg.last_state) {
        mpg_say("now %s, %d players", state, mp_players(&mpg.net));
        mpg.last_state = state;
    }
    f = fopen(mpg.status_path, "w");
    if (!f)
        return;
    fprintf(f, "state=%s\nrole=%s\nslot=%d\nplayers=%d\nmode=%s\n", state, mpg.net.cfg.role == MP_HOST ? "host" : "join",
            mpg.net.slot, mp_players(&mpg.net), mp_mode_id(mpg_mode()));
    if (mpg.net.psynet) {
        /* the room code can change when the directory had it already; the launcher shows this one */
        fprintf(f, "room=%s\n", mpg.net.cfg.room);
        if (mpg.net.cfg.role == MP_HOST)
            fprintf(f, "directory=%s\n", mpg.net.registered ? "registered" :
                    !strcmp(mpg.net.error, "PsyNet: UNSUPPORTED_GAME") ? "unsupported" : mpg.net.error[0] ? "refused" :
                    mpg.net.registers_sent >= 3 ? "no answer" : "registering");
        else if (!strcmp(mpg.net.error, "PsyNet: UNSUPPORTED_GAME"))
            fprintf(f, "directory=unsupported\n");
        else if (mpg.net.room_other_game)
            fprintf(f, "directory=other game\n");
        else if (mpg.net.room_missing)
            fprintf(f, "directory=no room\n");
    }
    if (mpg.net.refused)
        fprintf(f, "reason=%s\n", mpg.net.refused == REFUSE_FULL ? "full" :
                mpg.net.refused == REFUSE_BUILD ? "version" :
                mpg.net.refused == REFUSE_MODS ? "mods" : "level");
    for (i = 0; i < MP_MAX_PLAYERS; i++)
        if (i == mpg.net.slot)
            fprintf(f, "player%d=%s\n", i, mpg.net.cfg.name);
        else if (mpg.net.peers[i].used)
            fprintf(f, "player%d=%s\n", i, mpg.net.peers[i].name);
    fclose(f);
}

/* Use a recently occupied position. Prefer a footprint just behind the other player over an offset
 * that could land inside a wall. Avoid sending someone after a player in mid-fall. */
static int mpg_follow_position(int slot, uint32_t now, int use_footprint, MpVec *target)
{
    MpPeer *peer;
    const MpState *last;
    int i;
    if (slot < 0 || slot >= MP_MAX_PLAYERS || slot == mpg.net.slot)
        return 0;
    peer = &mpg.net.peers[slot];
    if (!peer->used || !peer->states || now - peer->came > 1250)
        return 0;
    last = &peer->s[peer->states - 1];
    if (!mpg_placed(last->pos) || fabsf(last->vel.z) > 90.0f)
        return 0;
    *target = last->pos;
    if (!use_footprint)
        return 1;
    for (i = peer->states - 2; i >= 0; i--) {
        const MpState *sample = &peer->s[i];
        float d = mpg_distance(last->pos, sample->pos);
        if (last->time - sample->time > 800)
            break;
        if (d >= 65.0f && d <= 150.0f && fabsf(last->pos.z - sample->pos.z) < 40.0f &&
            fabsf(sample->vel.z) <= 90.0f && mpg_placed(sample->pos)) {
            *target = sample->pos;
            break;
        }
    }
    return 1;
}

/* The stock collapse also pushes Jack down the stairs. Replay the lasting effects
 * on the other copy without reissuing that force to a player being teleported. */
static void mpg_collapse_stairs(void)
{
    int i;
    char name[40];
    if (!mpg.ops.scene_object)
        return;
    mpg.ops.scene_object(MPG_SCENE_PLANAR, "COLLAPSE_STAIRS");
    mpg.ops.scene_object(MPG_SCENE_ANIMATION, "STEPS_COLLAPSING");
    for (i = 1; i <= 10; i++) {
        snprintf(name, sizeof name, "STATIC_PHYSICS_NON_BROKEN_STAIR_%02d", i);
        mpg.ops.scene_object(MPG_SCENE_STATIC, name);
    }
}

static int mpg_launcher_catchup(uint32_t now)
{
    char path[sizeof mpg.status_path];
    const char *suffix = "multiplayer-status.txt";
    size_t length = strlen(mpg.status_path), suffix_length = strlen(suffix);
    FILE *f;
    long long requested = 0;
    time_t seconds;
    if (now - mpg.last_catchup_poll < 200 || length < suffix_length ||
        strcmp(mpg.status_path + length - suffix_length, suffix))
        return 0;
    mpg.last_catchup_poll = now;
    if (snprintf(path, sizeof path, "%.*smultiplayer-catchup.txt",
                 (int)(length - suffix_length), mpg.status_path) >= (int)sizeof path)
        return 0;
    f = fopen(path, "r");
    if (!f)
        return 0;
    if (fscanf(f, "%lld", &requested) != 1)
        requested = 0;
    fclose(f);
    remove(path);
    seconds = time(NULL);
    return requested >= (long long)mpg.started_at && requested <= (long long)seconds &&
           (long long)seconds - requested <= 30;
}

static int mpg_move_player(MpVec target)
{
    if (!mpg.ops.teleport_player)
        return 0;
    mpg_point(target);
    return mpg.ops.teleport_player(mpg.ops.point);
}

/* The player to catch up to: from catchup_next on, in slot order, the first other player whose position is fresh and
 * usable. So the first catch-up of a guest goes to the host, the host's goes to the first guest, and with more players
 * each catch-up goes on to the next. -1 for nobody. */
static int mpg_catchup_target(uint32_t now, MpVec *target)
{
    int k;
    for (k = 0; k < MP_MAX_PLAYERS; k++) {
        int slot = (mpg.catchup_next + k) % MP_MAX_PLAYERS;
        if (slot != mpg.net.slot && mpg_follow_position(slot, now, 1, target)) {
            mpg.catchup_next = (slot + 1) % MP_MAX_PLAYERS;
            return slot;
        }
    }
    return -1;
}

static void mpg_progress(uint32_t player, MpVec here, uint32_t now)
{
    int pressed = mpg.ops.catchup_pressed && mpg.ops.catchup_pressed();
    int request = pressed && !mpg.catchup_down && mpg.net.slot >= 0;
    uint32_t death = player ? mpg.ops.rd32(player + MPG_CHAR_DEATH) : 0;
    MpVec target;
    size_t i;
    mpg.catchup_down = pressed;
    if (!player || !mpg.level_since || now - mpg.level_since < MPG_SPAWN_MS ||
        mpg.ops.rd32(MPG_MENU_SHOWN) || (mpg.ops.rd32(MPG_INPUT_PAUSED) & 0xff) ||
        (death && (mpg.ops.rd32(death) & 0xff)) || strcmp(mpg.level_now, "01_HOUSE"))
        return;
    for (i = 0; i < MPG_GATE_COUNT; i++) {
        int32_t source;
        int behind;
        if (mpg.gate_done[i] || !mpg.ops.run_script ||
            !mp_world_value(&mpg.net, MP_W_GATE, mpg_gates[i].key, &source) ||
            !mpg_follow_position(source - 1, now, 0, &target))
            continue;
        /* The hatch passage is a floor change. Outside the first door and inside its corridor are on the same floor. */
        if (i == 1 && target.z >= -400.0f)
            continue;
        behind = i == 1 ? here.z > -400.0f : mpg_distance(here, target) > 1.0f;
        if (!mpg.gate_script_started[i]) {
            if (!mpg_run_script(mpg_gates[i].script))
                continue;
            mpg.gate_script_started[i] = 1;
            if (i == 1)
                mpg_collapse_stairs();
        }
        if (behind && !mpg_move_player(target))
            continue;
        mpg.gate_done[i] = 1;
        mpg_say("applied shared barrier %s%s", mpg_gates[i].key, behind ? " and brought the player through" : "");
        return;
    }
    /* Catch up: any player, host or guest, can go to where another player is, past a door that closed behind them */
    if (mpg_launcher_catchup(now))
        request = 1;
    if (request && mpg.net.slot >= 0) {
        int to = mpg_catchup_target(now, &target);
        if (to < 0)
            mpg_say("catch-up: no other player is in the level and standing on the ground just now");
        else if (mpg_move_player(target))
            mpg_say("caught up to player %d (%s) at %.0f %.0f %.0f", to, mpg.net.peers[to].name, target.x, target.y, target.z);
        else
            mpg_say("catch-up to player %d: the game can't move the player just now", to);
    }
}

/* ---- what level scripts set to objects (#230) ------------------------------------------------------------------
 * A level script in one game lifts a barrier, turns off a trigger or culls a shape with one of the game's script
 * functions (mpg_world_commands); the Windows hook and DCotE Recomp catch each call at the dispatcher (0x608BC0) and
 * tell mpg_world_command. Once the level's own start is over (MPG_WC_SETUP_MS), a change is shared as
 * "<level>/<function>/<object>" (MP_W_CMD), and every other game whose object isn't so calls the same function
 * (ops.vm_call). Not shared: what this code set (wc_applying), what the scripts this code started set (an event's
 * script played here: the game that played it first shared it), a change made while this game hadn't caught up with
 * the world's value yet, and an object a level keeps turning over (MPG_WC_NOISY: a flicker). */

/* the shape of a shared script function's arguments, 0 for one that isn't shared */
static int mpg_world_command_shape(uint32_t id)
{
    size_t i;
    for (i = 0; i < MPG_WC_COUNT; i++)
        if (mpg_world_commands[i].id == id)
            return mpg_world_commands[i].shape;
    return 0;
}

static int mpg_world_command_flags(uint32_t id)
{
    size_t i;
    for (i = 0; i < MPG_WC_COUNT; i++)
        if (mpg_world_commands[i].id == id)
            return mpg_world_commands[i].flags;
    return 0;
}

/* A global that belongs to the player whose game set it, not to the world: what is being said or played there, its
 * sound handles, the skip and camera state, sanity, hints (the names the project's script survey marks). */
static int mpg_global_mine(const char *name)
{
    static const char *const mine[] = {
        "speech", "sound", "snd", "handle", "phrase", "music", "sanity", "insan", "skip", "camera", "input",
        "instruction", "playing", "subtitle", "whisper", "debug", "hint", "volume", "fade", "breath",
        "wheezing", "gargling", "sample",
    };
    char low[MP_KEY];
    size_t i;
    for (i = 0; i + 1 < sizeof low && name[i]; i++)
        low[i] = (char)mpg_lower((unsigned char)name[i]);
    low[i] = 0;
    for (i = 0; i < sizeof mine / sizeof *mine; i++)
        if (strstr(low, mine[i]))
            return 1;
    return 0;
}

static const char *mpg_world_command_name(uint32_t id)
{
    size_t i;
    for (i = 0; i < MPG_WC_COUNT; i++)
        if (mpg_world_commands[i].id == id)
            return mpg_world_commands[i].name;
    return "?";
}

/* a script name as the game keeps it: lower case, back slashes */
static void mpg_script_name(const char *from, char *out, size_t size)
{
    size_t i;
    for (i = 0; i + 1 < size && from[i]; i++)
        out[i] = from[i] == '/' ? '\\' : (char)mpg_lower((unsigned char)from[i]);
    out[i] = 0;
}

/* starts a level script, and keeps its name: what it sets is this code's, not the level's own */
static int mpg_run_script(const char *path)
{
    char name[128];
    int i;
    mpg_script_name(path, name, sizeof name);
    for (i = 0; i < mpg.ran_count && strcmp(mpg.ran[i], name); i++)
        ;
    if (i == mpg.ran_count && mpg.ran_count < MPG_RAN_MAX)
        snprintf(mpg.ran[mpg.ran_count++], sizeof mpg.ran[0], "%s", name);
    return mpg.ops.run_script(path);
}

/* the script that made a call is one this code started: its name ends with one of theirs */
static int mpg_script_ran_here(const char *script)
{
    char name[300];
    size_t len, k;
    int i;
    if (!script || !script[0])
        return 0;
    mpg_script_name(script, name, sizeof name);
    len = strlen(name);
    for (i = 0; i < mpg.ran_count; i++) {
        k = strlen(mpg.ran[i]);
        if (k && k <= len && !strcmp(name + len - k, mpg.ran[i]) && (k == len || name[len - k - 1] == '\\'))
            return 1;
    }
    return 0;
}

/* "<level>/<function>/<object>"; a persistent global's level is "*", an array entry's object "<array>[<index>]" */
static int mpg_world_command_key(uint32_t id, const char *name, int32_t index, char *key, size_t size)
{
    int got, flags = mpg_world_command_flags(id);
    if (!mpg.level_now[0] || !name || !name[0])
        return 0;
    if (flags & MPG_WC_ENTRY)
        got = snprintf(key, size, "%s/%u/%s[%ld]", flags & MPG_WC_EVERY_LEVEL ? "*" : mpg.level_now, (unsigned)id,
                       name, (long)index);
    else
        got = snprintf(key, size, "%s/%u/%s", flags & MPG_WC_EVERY_LEVEL ? "*" : mpg.level_now, (unsigned)id, name);
    return got > 0 && (size_t)got < size;
}

static struct MpWc *mpg_wc_find(const char *key, int add)
{
    int i;
    for (i = 0; i < mpg.wc_count; i++)
        if (!strcmp(mpg.wc[i].key, key))
            return &mpg.wc[i];
    if (!add)
        return NULL;
    if (mpg.wc_count >= MPG_WC_MAX) {
        if (!mpg.wc_full)
            mpg_say("this level's scripts set more than %d objects: %s isn't compared with the world", MPG_WC_MAX, key);
        mpg.wc_full = 1;
        return NULL;
    }
    memset(&mpg.wc[mpg.wc_count], 0, sizeof mpg.wc[0]);
    snprintf(mpg.wc[mpg.wc_count].key, MP_KEY, "%s", key);
    return &mpg.wc[mpg.wc_count++];
}

static int32_t mpg_world_command_value(uint32_t id, int shape, int32_t a, int32_t b)
{
    if (mpg_world_command_flags(id) & MPG_WC_ENTRY)
        return b;
    return shape == MPG_WC_NAME_TWO ? (int32_t)(((uint32_t)a & 0xFFFFu) | ((uint32_t)b << 16)) : a;
}

/* A level script called a shared script function (the Windows hook and DCotE Recomp, at the dispatcher): id is the
 * function's number, script the calling script's name (may be NULL), name the object, a and b its numbers (b only for
 * MPG_WC_NAME_TWO). The hook calls this before the function runs. */
static void mpg_world_command(uint32_t id, const char *script, const char *name, int32_t a, int32_t b, uint32_t now)
{
    char key[MP_KEY], pair[24];
    struct MpWc *w;
    int shape = mpg_world_command_shape(id), known, had, share;
    int32_t value, world = 0, before;
    if (shape == MPG_WC_NUMBERS) {
        /* a journal entry (#232): (section, entry) is the key, shared in co-op */
        if (mpg_mode() != MP_MODE_COOP || a < 0 || b < 0)
            return;
        snprintf(pair, sizeof pair, "%ld.%ld", (long)a, (long)b);
        name = pair;
        a = 1;
    }
    if (!mpg.on || !shape || mpg.wc_applying || !name ||
        ((mpg_world_command_flags(id) & MPG_WC_GLOBAL) && mpg_global_mine(name)) ||
        !mpg_world_command_key(id, name, a, key, sizeof key))
        return;
    /* Story inventory grants (247) and weapon grants (554) are shared across all levels in Co-op only (#232). */
    if (id == 247 && (mpg_mode() != MP_MODE_COOP || a <= 0))
        return;
    if (id == 554 && (mpg_mode() != MP_MODE_COOP || a < 0))
        return;
    /* In 01 House, Corner_Cultist_Run.hfs re-enables SP_TOP_STEPS_01 behind the first player after the officer
     * cleared it, trapping slower players on the steps. Never share that re-block once the barrier has been opened. */
    if (mpg.steps_barrier_open && id == 357 && !strcmp(mpg.level_now, "01_HOUSE") && !strcmp(name, "SP_TOP_STEPS_01") && a != 0) {
        mpg.steps_lift_at = now + 100u;
        return;
    }
    value = mpg_world_command_value(id, shape, a, b);
    w = mpg_wc_find(key, 1);
    if (!w)
        return;
    had = w->changed_at != 0;
    before = w->value;
    if (had && before == value)
        return;
    w->value = value;
    if (had && now - w->changed_at < MPG_WC_NOISY_MS) {
        if (w->changes < 255)
            w->changes++;
        if (w->changes > MPG_WC_NOISY && !w->noisy) {
            w->noisy = 1;
            mpg_say("%s keeps changing in this game: kept to this game", key);
        }
    } else
        w->changes = 1;
    w->changed_at = now ? now : 1;
    if (w->noisy || !mpg.level_since || now - mpg.level_since < MPG_WC_SETUP_MS || mpg.unloading || mpg.net.slot < 0 ||
        mpg_script_ran_here(script))
        return;
    known = mp_world_value(&mpg.net, MP_W_CMD, key, &world);
    /* a change from what the world has: this game had caught up with it, or the world doesn't have the object */
    share = !known || (had && before == world);
    if (!share || (known && world == value))
        return;
    mp_world_set(&mpg.net, MP_W_CMD, key, value);
    mpg_say("%s(%s) set to %ld here: shared", mpg_world_command_name(id), name, (long)value);
}

/* the objects another game's scripts set that aren't so here: set the same way here */
static void mpg_world_commands_frame(uint32_t now)
{
    char level[MPG_LEVEL + 1], array[MP_KEY];
    size_t len;
    int i, applied = 0;
    if (!mpg.ops.vm_call || !mpg.level_now[0] || !mpg.level_since || now - mpg.level_since < MPG_WC_SETUP_MS ||
        mpg.unloading || now - mpg.last_wc < MPG_WORLD_MS || (mpg.mirror_hold && (int32_t)(mpg.mirror_hold - now) > 0))
        return;
    mpg.mirror_hold = 0;
    mpg.last_wc = now;
    len = (size_t)snprintf(level, sizeof level, "%s/", mpg.level_now);
    for (i = 0; i < mpg.net.world.count && applied < MPG_WC_APPLY; i++) {
        const MpWorldEntry *e = &mpg.net.world.e[i];
        struct MpWc *w;
        char *end, *open;
        const char *name;
        unsigned long id;
        size_t skip;
        int shape, flags;
        int32_t value = e->value, numbers[2];
        if (e->type != MP_W_CMD)
            continue;
        if (!strncmp(e->key, level, len))
            skip = len;
        else if (!strncmp(e->key, "*/", 2))
            skip = 2;   /* a persistent global: every level */
        else
            continue;
        mp_world_value(&mpg.net, MP_W_CMD, e->key, &value);   /* this game's own change, if the host has it yet */
        id = strtoul(e->key + skip, &end, 10);
        if (end == e->key + skip || *end != '/' || !end[1] || !(shape = mpg_world_command_shape((uint32_t)id)))
            continue;
        flags = mpg_world_command_flags((uint32_t)id);
        if (((flags & MPG_WC_EVERY_LEVEL) != 0) != (skip == 2))
            continue;
        name = end + 1;
        if ((flags & MPG_WC_GLOBAL) && mpg_global_mine(name))
            continue;
        if ((id == 247 || id == 554 || shape == MPG_WC_NUMBERS) && mpg_mode() != MP_MODE_COOP)
            continue;
        if (shape == MPG_WC_NUMBERS && value != 1)
            continue;
        w = mpg_wc_find(e->key, 1);
        if (!w || w->noisy || (w->changed_at && w->value == value))
            continue;
        if (flags & MPG_WC_ENTRY) {
            /* "<array>[<index>]": the array's name and the index go to the function */
            snprintf(array, sizeof array, "%s", name);
            open = strrchr(array, '[');
            if (!open || open == array)
                continue;
            *open = 0;
            numbers[0] = (int32_t)strtol(open + 1, NULL, 10);
            numbers[1] = value;
            name = array;
        } else if (shape == MPG_WC_NUMBERS) {
            /* "<a>.<b>": both numbers go to the function, and no name */
            char *dot;
            numbers[0] = (int32_t)strtol(name, &dot, 10);
            if (*dot != '.')
                continue;
            numbers[1] = (int32_t)strtol(dot + 1, NULL, 10);
        } else {
            numbers[0] = shape == MPG_WC_NAME_TWO ? (int32_t)(int16_t)(value & 0xFFFF) : value;
            numbers[1] = (int32_t)value >> 16;
        }
        mpg.wc_applying = 1;
        if (mpg.ops.vm_call((uint32_t)id, shape == MPG_WC_NUMBERS ? NULL : name, shape == MPG_WC_NAME_NUMBER ? 1 : 2, numbers)) {
            w->value = value;
            w->changed_at = now ? now : 1;
            mpg_say("%s(%s) is %ld in another game: set here", mpg_world_command_name((uint32_t)id), name, (long)value);
        } else {
            w->noisy = 1;   /* not callable here: not tried again in this level */
            mpg_say("%s(%s) is %ld in another game, and couldn't be set here", mpg_world_command_name((uint32_t)id),
                    name, (long)value);
        }
        mpg.wc_applying = 0;
        applied++;
    }
}

/* ---- level scripts that run in every game (#231) --------------------------------------------------------------- */

/* the mirrored script of this level that a script name is (the game's name, any case and slashes), -1 for none */
static int mpg_mirror_index(const char *script)
{
    char name[300], want[128];
    size_t len, k, i;
    if (!script || !script[0] || !mpg.level_now[0])
        return -1;
    mpg_script_name(script, name, sizeof name);
    len = strlen(name);
    for (i = 0; i < MPG_MIRROR_COUNT; i++) {
        if (strcmp(mpg_mirrored[i].level, mpg.level_now))
            continue;
        mpg_script_name(mpg_mirrored[i].script, want, sizeof want);
        k = strlen(want);
        if (k <= len && !strcmp(name + len - k, want) && (k == len || name[len - k - 1] == '\\'))
            return (int)i;
    }
    return -1;
}

static int mpg_mirror_key(size_t i, char *key, size_t size)
{
    int got = snprintf(key, size, "%s/%s", mpg_mirrored[i].level, mpg_mirrored[i].script);
    return got > 0 && (size_t)got < size;
}

/* A level object started a script in this game (the Windows hook and DCotE Recomp, at 0x4895A0 when it is called
 * from MPG_HOOK_RETURN): a mirrored one is counted, and shared when this game has now run it more than the world says */
static void mpg_hook_script(const char *script, uint32_t now)
{
    char key[MP_KEY];
    int32_t world = 0;
    int i;
    if (!mpg.on || mpg.mirror_starting || mpg.unloading || !mpg.level_since || now - mpg.level_since < MPG_WC_SETUP_MS ||
        (i = mpg_mirror_index(script)) < 0)
        return;
    mpg.mirror_runs[i]++;
    mpg.mirror_muted[i] = 0;
    if (mpg.net.slot < 0 || !mpg_mirror_key((size_t)i, key, sizeof key))
        return;
    if (!mp_world_value(&mpg.net, MP_W_RAN, key, &world) || world < mpg.mirror_runs[i]) {
        mp_world_set(&mpg.net, MP_W_RAN, key, mpg.mirror_runs[i]);
        mpg_say("%s set off here (%ld times): played in every game", mpg_mirrored[i].script, (long)mpg.mirror_runs[i]);
    }
}

/* the mirrored scripts that another game ran more often than this one: run here, player-only steps muted. player is 0
 * while no script can be run here */
static void mpg_mirror_frame(uint32_t player, uint32_t now)
{
    char key[MP_KEY];
    size_t i;
    if (!player || !mpg.level_now[0] || !mpg.level_since || now - mpg.level_since < MPG_WC_SETUP_MS || mpg.unloading)
        return;
    for (i = 0; i < MPG_MIRROR_COUNT; i++) {
        int32_t world = 0;
        if (strcmp(mpg_mirrored[i].level, mpg.level_now) || !mpg_mirror_key(i, key, sizeof key) ||
            !mp_world_value(&mpg.net, MP_W_RAN, key, &world) || world <= mpg.mirror_runs[i] ||
            (mpg.mirror_at[i] && now - mpg.mirror_at[i] < MPG_MIRROR_GAP_MS))
            continue;
        mpg.mirror_runs[i]++;
        mpg.mirror_muted[i] = 1;
        mpg.mirror_at[i] = now ? now : 1;
        mpg.mirror_starting = 1;
        if (mpg_run_script(mpg_mirrored[i].script)) {
            mpg.mirror_hold = now + MPG_MIRROR_HOLD_MS;
            if (!mpg.mirror_hold)
                mpg.mirror_hold = 1;
            mpg_say("%s was set off in another game: played here", mpg_mirrored[i].script);
        } else
            mpg_say("%s was set off in another game, and couldn't be started here", mpg_mirrored[i].script);
        mpg.mirror_starting = 0;
    }
}

/* A script function is called (the dispatcher hooks): the place of its row in mpg_muted when it is player-only and the
 * calling script is a mirrored one this code started, -1 otherwise. The hook then takes its arguments off the stack and
 * gives 0 (or 1.0 for a float) in place of the call. */
static int mpg_vm_muted(uint32_t id, const char *script)
{
    size_t lo = 0, hi = MPG_MUTED_COUNT, i;
    int any = 0, m;
    for (i = 0; i < MPG_MIRROR_COUNT; i++)
        any |= mpg.mirror_muted[i];
    if (!mpg.on || !any || id < mpg_muted[0].id || id > mpg_muted[MPG_MUTED_COUNT - 1].id)
        return -1;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (mpg_muted[mid].id < id)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo == MPG_MUTED_COUNT || mpg_muted[lo].id != id)
        return -1;
    m = mpg_mirror_index(script);
    return m >= 0 && mpg.mirror_muted[m] ? (int)lo : -1;
}

static void mpg_lift_static(const char *name)
{
    int32_t off[2] = { 0, 0 };
    if (mpg.ops.scene_object)
        mpg.ops.scene_object(MPG_SCENE_STATIC, name);
    if (mpg.ops.vm_call) {
        mpg.wc_applying = 1;
        mpg.ops.vm_call(357, name, 2, off);
        mpg.wc_applying = 0;
    }
}

/* A level's shared events (mpg_events, #200): what this game played goes to the others, and what another game played
 * is played here. player is 0 while the player can't be moved or a script run here (no player, a menu, the game
 * paused, dead): then only what happened here is shared. */
static void mpg_events_frame(uint32_t player, uint32_t now)
{
    size_t i;
    int ready, waiting = 0;
    uint32_t death = player ? mpg.ops.rd32(player + MPG_CHAR_DEATH) : 0;
    if (!mpg.ops.global_int || !mpg.ops.run_script || !mpg.level_now[0] || !mpg.level_since ||
        now - mpg.level_since < MPG_SPAWN_MS || now - mpg.last_events < MPG_WORLD_MS || mpg.unloading)
        return;
    mpg.last_events = now;
    ready = player && !mpg.ops.rd32(MPG_MENU_SHOWN) && !(mpg.ops.rd32(MPG_INPUT_PAUSED) & 0xff) &&
            !(death && (mpg.ops.rd32(death) & 0xff));
    if (ready && mpg.steps_barrier_open && mpg.steps_lift_at && (int32_t)(now - mpg.steps_lift_at) >= 0 &&
        !strcmp(mpg.level_now, "01_HOUSE")) {
        mpg_lift_static("SP_TOP_STEPS_01");
        mpg.steps_lift_at = 0;
    }
    for (i = 0; i < MPG_EVENT_COUNT; i++) {
        char key[MP_KEY];
        int32_t here = 0, world = 0;
        int known;
        if (strcmp(mpg.level_now, mpg_events[i].level))
            continue;
        snprintf(key, sizeof key, "%s/%s", mpg_events[i].level, mpg_events[i].global);
        if (!mpg.ops.global_int(mpg_events[i].global, &here))
            continue;   /* the level's scripts haven't set it up yet */
        known = mp_world_value(&mpg.net, MP_W_INT, key, &world);
        if (mpg_events[i].once) {
            if (mpg.event_done[i])
                continue;
            if (here) {
                mpg.event_done[i] = 1;
                if (mpg_events[i].lift && !strcmp(mpg_events[i].lift, "SP_TOP_STEPS_01"))
                    mpg.steps_barrier_open = 1;
                if (!strcmp(mpg_events[i].global, "Gun_Battle_Started") && mpg.steps_barrier_open)
                    mpg.steps_lift_at = now + 500u;
                if (!known && mpg.net.slot >= 0) {
                    mp_world_set(&mpg.net, MP_W_INT, key, mpg.net.slot + 1);
                    mpg_say("event %s happened here: shared", key);
                }
                continue;
            }
            if (!known || world < 1 || world > MP_MAX_PLAYERS)
                continue;
            if (!ready || waiting) {
                waiting = 1;
                continue;
            }
            if (mpg_events[i].lift) {
                if (mpg.event_script_at && now - mpg.event_script_at < MPG_EVENT_SETTLE_MS) {
                    waiting = 1;   /* the script before it may not have put the barrier up yet */
                    continue;
                }
                if (!strcmp(mpg_events[i].lift, "SP_TOP_STEPS_01")) {
                    if (!mpg.steps_barrier_open)
                        mpg_lift_static(mpg_events[i].lift);
                    mpg.steps_barrier_open = 1;
                } else {
                    mpg_lift_static(mpg_events[i].lift);
                }
                mpg.event_done[i] = 1;
                mpg_say("event %s happened in player %d's game: lifted %s here", key, world - 1, mpg_events[i].lift);
                return;
            }
            if (mpg_events[i].bring) {
                MpVec target;
                if (mpg_follow_position(world - 1, now, 1, &target) && mpg_move_player(target))
                    mpg_say("brought the player to player %d for %s", world - 1, key);
            }
            if (!mpg_run_script(mpg_events[i].script)) {
                waiting = 1;
                continue;
            }
            mpg.event_done[i] = 1;
            mpg.event_script_at = now ? now : 1;
            if (!strcmp(mpg_events[i].global, "Gun_Battle_Started") && mpg.steps_barrier_open)
                mpg.steps_lift_at = now + 500u;
            mpg_say("event %s happened in player %d's game: played here", key, world - 1);
            return;   /* one script a turn: the next waits for the game to take this one up */
        }
        /* a switch */
        if (mpg.event_settle[i] && (int32_t)(now - mpg.event_settle[i]) < 0) {
            mpg.event_last[i] = here;
            mpg.event_read[i] = 1;
            continue;
        }
        mpg.event_settle[i] = 0;
        if (mpg.event_read[i] && here != mpg.event_last[i]) {
            mpg.event_last[i] = here;
            if (!known || world != here) {
                mp_world_set(&mpg.net, MP_W_INT, key, here);
                mpg_say("event %s turned to %ld here: shared", key, (long)here);
            }
            continue;
        }
        mpg.event_last[i] = here;
        mpg.event_read[i] = 1;
        if (!known || world == here)
            continue;
        if (!ready || waiting) {
            waiting = 1;
            continue;
        }
        if (!mpg_run_script(mpg_events[i].script)) {
            waiting = 1;
            continue;
        }
        mpg.event_settle[i] = (now + MPG_EVENT_SETTLE_MS) ? now + MPG_EVENT_SETTLE_MS : 1;
        mpg.event_script_at = now ? now : 1;
        mpg_say("event %s is %ld in another game and %ld here: turned here", key, (long)world, (long)here);
        return;
    }
}

/* Friendly fire (#204). Another player's character here is a stand-in: it keeps so much Health that no hit kills it,
 * and enemies leave it alone. With the host's friendly fire on, what this game's player takes off it is shared
 * (MP_W_HURT, added up for the level) and that player's own game takes it as a hit. Off, it can't be hit. */
/* ---- co-op enemies (#203) -------------------------------------------------------------------- */

/* The host's choice: each enemy a level adds comes twice. Every game makes the same second one, named after the first
 * with a "+" (so a death of it is shared like any other), from the same model type and startup script. It is active
 * while the first is, and is put beside the first once both are. */
static int mpg_coop_on(void)
{
    return mpg.net.cfg.role == MP_HOST ? mpg.net.cfg.coop_enemies : mpg.net.host_coop_enemies;
}

static int mpg_mode(void)
{
    return mpg.net.cfg.role == MP_HOST ? mpg.net.cfg.mode : mpg.net.host_mode;
}

static int mpg_allow_mods(void)
{
    return mpg.net.cfg.role == MP_HOST ? mpg.net.cfg.allow_mods : mpg.net.host_allow_mods;
}

static int mpg_score_limit(void)
{
    int v = mpg.net.cfg.role == MP_HOST ? mpg.net.cfg.score_limit : mpg.net.host_score_limit;
    if (v > 0)
        return v;
    switch (mpg_mode()) {
    case MP_MODE_DEATHMATCH:
    case MP_MODE_TRIBUTE:
    case MP_MODE_BLOODTHIRST: return 10;
    case MP_MODE_TDM: return 20;
    case MP_MODE_RELIC_HUNT: return 3;
    case MP_MODE_RELIC_KEEPER:
    case MP_MODE_HUNTED: return 60;
    case MP_MODE_ZONES: return 100;
    case MP_MODE_RAID: return 3;
    default: return 0;
    }
}

static int mpg_time_limit(void)
{
    int v = mpg.net.cfg.role == MP_HOST ? mpg.net.cfg.time_limit : mpg.net.host_time_limit;
    if (v > 0)
        return v;
    switch (mpg_mode()) {
    case MP_MODE_COOP:
    case MP_MODE_LAST_STAND: return 0;
    case MP_MODE_CONTAGION: return 180;
    case MP_MODE_ESCAPE: return 900;
    default: return 600;
    }
}

static int mpg_lives_limit(void)
{
    int v = mpg.net.cfg.role == MP_HOST ? mpg.net.cfg.lives : mpg.net.host_lives;
    int m = mpg_mode();
    if (m == MP_MODE_ESCAPE)
        return 1;
    if (m == MP_MODE_ELIMINATION)
        return v > 0 ? v : 3;
    return 0;
}

static int mpg_match_get(const char *key, int32_t def)
{
    int32_t v = def;
    return mp_world_value(&mpg.net, MP_W_MATCH, key, &v) ? v : def;
}

static void mpg_match_set(const char *key, int32_t value)
{
    mp_world_set(&mpg.net, MP_W_MATCH, key, value);
}

static int mpg_rule_set_difficulty(int d)
{
    if (!mpg.on || mpg.net.cfg.role != MP_HOST || d < 1 || d > 4)
        return 0;
    mpg.net.cfg.difficulty = d;
    if (mpg.ops.set_difficulty)
        mpg.ops.set_difficulty(d);
    mpg_match_set("rule/diff", d);
    return 1;
}

static int mpg_rule_set_ff(int on)
{
    on = on ? 1 : 0;
    if (!mpg.on || mpg.net.cfg.role != MP_HOST)
        return 0;
    mpg.net.cfg.friendly_fire = on;
    mpg_match_set("rule/ff", on);
    return 1;
}

static int mpg_rule_set_enemies(int on)
{
    on = on ? 1 : 0;
    if (!mpg.on || mpg.net.cfg.role != MP_HOST)
        return 0;
    mpg.net.cfg.coop_enemies = on;
    mpg_match_set("rule/enemies", on);
    return 1;
}

static void mpg_sync_rules_from_world(uint32_t now)
{
    int32_t v;
    if (!mpg.on || mpg.net.cfg.role == MP_HOST)
        return;
    if (mp_world_value(&mpg.net, MP_W_MATCH, "rule/diff", &v) && v >= 1 && v <= 4 &&
        v != mpg.net.host_difficulty) {
        static const char *const names[5] = { "", "Easy", "Normal", "Hard", "Mythos" };
        char msg[MP_OVL_LINE_MAX];
        mpg.net.host_difficulty = (int)v;
        if (mpg.ops.set_difficulty)
            mpg.ops.set_difficulty((int)v);
        snprintf(msg, sizeof msg, "Host set difficulty to %s (applies next load).", names[v]);
        mp_ovl_push_feed(&mpg.overlay, msg, 0, now, MP_OVL_FEED_MS);
    }
    if (mp_world_value(&mpg.net, MP_W_MATCH, "rule/ff", &v) && (v == 0 || v == 1) &&
        v != mpg.net.host_friendly_fire) {
        mpg.net.host_friendly_fire = (int)v;
        mp_ovl_push_feed(&mpg.overlay,
                         v ? "Host turned friendly fire ON." : "Host turned friendly fire OFF.",
                         0, now, MP_OVL_FEED_MS);
    }
    if (mp_world_value(&mpg.net, MP_W_MATCH, "rule/enemies", &v) && (v == 0 || v == 1) &&
        v != mpg.net.host_coop_enemies) {
        mpg.net.host_coop_enemies = (int)v;
        mp_ovl_push_feed(&mpg.overlay,
                         v ? "Host turned twice the enemies ON (next load)." : "Host turned twice the enemies OFF (next load).",
                         0, now, MP_OVL_FEED_MS);
    }
}

static int mpg_team_of(int slot)
{
    char key[24];
    int m = mpg_mode();
    int32_t v;
    if (slot < 0 || slot >= MP_MAX_PLAYERS)
        return 0;
    snprintf(key, sizeof key, "t/%d", slot);
    if (mp_world_value(&mpg.net, MP_W_MATCH, key, &v) && (v == 1 || v == 2))
        return (int)v;
    if (mp_mode_is_team(m))
        return (slot % 2) + 1;
    if (m == MP_MODE_CONTAGION)
        return slot == 1 ? 2 : 1;
    return 0;
}

/* Whether this player's shots can hurt the player in slot `other`. */
static int mpg_can_hit(int other)
{
    int m = mpg_mode();
    int ff = mpg.net.cfg.role == MP_HOST ? mpg.net.cfg.friendly_fire : mpg.net.host_friendly_fire;
    if (m == MP_MODE_COOP || m == MP_MODE_LAST_STAND)
        return ff;
    if (mp_mode_is_team(m) || m == MP_MODE_CONTAGION)
        return mpg_team_of(other) != mpg_team_of(mpg.net.slot) || ff;
    return 1;   /* all free-for-all and PvP modes */
}

/* The game's AddCharacter (0x5C9B20) was called: a level adds a character. The Windows hook and DCotE Recomp call this
 * before the game adds it. Characters this code adds (other players, second enemies, horde waves) aren't kept. */
static void mpg_character_added(int player, const char *name, const char *script, const char *model)
{
    struct MpAdded *a;
    if (!mpg.on || mpg.adding || player || !name || !script || !model || !strncmp(name, "MpPlayer", 8) ||
        !strncmp(name, "MpHorde", 7))
        return;
    if (strlen(script) < sizeof mpg.level_char_script && strlen(model) < sizeof mpg.level_char_model) {
        int i, dup = 0;
        if (!mpg.level_char_script[0]) {
            snprintf(mpg.level_char_script, sizeof mpg.level_char_script, "%s", script);
            snprintf(mpg.level_char_model, sizeof mpg.level_char_model, "%s", model);
        }
        for (i = 0; i < mpg.donor_count; i++)
            if (!strcmp(mpg.donors[i].model, model))
                dup = 1;
        if (!dup && mpg.donor_count < MPG_DONOR_MAX) {
            snprintf(mpg.donors[mpg.donor_count].script, sizeof mpg.donors[0].script, "%s", script);
            snprintf(mpg.donors[mpg.donor_count].model, sizeof mpg.donors[0].model, "%s", model);
            mpg.donor_count++;
        }
    }
    if (!mpg_coop_on() && mpg_mode() != MP_MODE_LAST_STAND)
        return;
    if (mpg.added_count >= MPG_ADDED_MAX || strlen(name) + 2 > sizeof a->name || strlen(model) + 2 > MPG_MODEL_NAME ||
        strlen(script) + 1 > sizeof a->script)
        return;
    a = &mpg.added[mpg.added_count++];
    memset(a, 0, sizeof *a);
    snprintf(a->name, sizeof a->name, "%s", name);
    snprintf(a->script, sizeof a->script, "%s", script);
    snprintf(a->model, sizeof a->model, "%s", model);
    a->twin = -1;
}

/* the character in use with this name, or 0 */
static uint32_t mpg_char_named(const char *name)
{
    int i;
    for (i = 0; i < MPG_CHAR_COUNT; i++) {
        uint32_t c = mpg_char(i);
        char here[MPG_ADDED_NAME];
        if (!(mpg.ops.rd32(c) & 0xFF))
            continue;
        mpg_char_name(c, here, sizeof here);
        if (!strcmp(here, name))
            return c;
    }
    return 0;
}

/* in the registry's list of active characters (0x5C9960 puts its place there) */
static int mpg_char_active(uint32_t c)
{
    uint32_t place = (c - MPG_CHARS) / MPG_CHAR_SIZE, count = mpg.ops.rd32(MPG_ACTIVE_COUNT), i;
    for (i = 0; i < count && i < MPG_CHAR_COUNT; i++)
        if (mpg.ops.rd32(MPG_ACTIVE_LIST + 4 * i) == place)
            return 1;
    return 0;
}

/* the type and variant CreateModel gave this model in this level (0x5C9C50 reads the same table); 0 if none */
static int mpg_model_kind(const char *model, int *type, int *variant)
{
    uint32_t count = mpg.ops.rd32(MPG_MODEL_COUNT), i, k;
    for (i = 0; i < count && i < MPG_MODEL_MAX; i++) {
        uint32_t at = MPG_MODELS + i * MPG_MODEL_SIZE;
        for (k = 0; k < MPG_MODEL_NAME; k++) {
            uint32_t v = mpg.ops.rd32(at + k) & 0xFF;
            if (v != (uint32_t)(unsigned char)model[k])
                break;
            if (!v) {
                *type = (int32_t)mpg.ops.rd32(at + MPG_MODEL_NAME);
                *variant = (int32_t)mpg.ops.rd32(at + MPG_MODEL_NAME + 4);
                return 1;
            }
        }
    }
    return 0;
}

static int mpg_chars_used(void)
{
    int i, used = 0;
    for (i = 0; i < MPG_CHAR_COUNT; i++)
        used += (mpg.ops.rd32(mpg_char(i)) & 0xFF) != 0;
    return used;
}

static void mpg_coop_enemies(uint32_t now)
{
    int i;
    if (!mpg_coop_on())
        return;
    for (i = 0; i < mpg.added_count; i++) {
        struct MpAdded *a = &mpg.added[i];
        uint32_t c, t;
        if (a->skip)
            continue;
        if (!a->at) {
            a->at = now ? now : 1;
            continue;
        }
        c = mpg_char_named(a->name);
        if (a->twin < 0) {
            char name[MPG_ADDED_NAME + 1], model[MPG_MODEL_NAME + 1];   /* a->name and a->model leave room for the + */
            int type, variant;
            uint32_t death;
            if (now - a->at < MPG_TWIN_WAIT_MS)
                continue;   /* its startup script sets whether it is an enemy */
            if (!c) {
                if (now - a->at > MPG_TWIN_GIVE_UP_MS)
                    a->skip = 1;
                continue;
            }
            death = mpg.ops.rd32(c + MPG_CHAR_DEATH);
            if ((death && (mpg.ops.rd32(death) & 0xFF)) || !(mpg.ops.rdf(c + MPG_CHAR_FRIENDLY) < 0.5f) ||
                !(mpg.ops.rdf(c + MPG_CHAR_AI_TARGET) >= 0.5f)) {
                a->skip = 1;   /* dead, a friend, or not something to fight */
                continue;
            }
            if (mpg_chars_used() + MP_MAX_PLAYERS >= MPG_CHAR_COUNT ||
                mpg.ops.rd32(MPG_MODEL_COUNT) + 1 + MP_MAX_PLAYERS > MPG_MODEL_MAX)
                continue;   /* room is kept for the other players' characters; a character may go later */
            if (!mpg_model_kind(a->model, &type, &variant)) {
                mpg_say("%s: its model %s isn't in this level's models, no second one", a->name, a->model);
                a->skip = 1;
                continue;
            }
            snprintf(name, sizeof name, "%s+", a->name);
            snprintf(model, sizeof model, "%s+", a->model);
            mpg.adding = 1;
            if (!mpg_model_kind(model, &type, &variant))
                mpg.ops.create_model(model, type, variant);
            a->twin = mpg.ops.add_character(name, a->script, model);
            mpg.adding = 0;
            if (a->twin < 0) {
                mpg_say("%s: no room for a second one", a->name);
                a->skip = 1;
                continue;
            }
            a->made = now ? now : 1;
            mpg_say("co-op enemies: %s comes twice, as %s", a->name, name);
            continue;
        }
        t = mpg_find(a->twin);
        if (!t) {
            a->skip = 1;   /* the level took it away */
            continue;
        }
        if (mpg_char_active(t) && !mpg_nav_ok(t)) {
            mpg_say("%s+: no ground the game can find, taken out (#226)", a->name);
            mpg.ops.deactivate(a->twin);
            a->skip = 1;
            continue;
        }
        if ((c && mpg_char_active(c)) != mpg_char_active(t)) {
            if (c && mpg_char_active(c))
                mpg.ops.activate(a->twin);
            else
                mpg.ops.deactivate(a->twin);
        }
        if (!a->placed && c && mpg_char_active(c) && mpg_char_active(t) && now - a->made >= MPG_TWIN_WAIT_MS &&
            mpg.ops.rd32(t + MPG_CHAR_MOVER)) {
            MpVec at;
            if (mpg_position(c, &at) && mpg_placed(at)) {
                at.x += MPG_TWIN_APART;
                mpg_point(at);
                mpg.ops.teleport(mpg.ops.rd32(t + MPG_CHAR_MOVER), mpg.ops.point);
                a->placed = 1;
            }
        }
    }
}

static void mpg_friendly_fire(uint32_t player, uint32_t now)
{
    int i;
    char key[MPG_LEVEL + 32];
    uint32_t death;
    if (!mpg.ops.rdf || !mpg.ops.wrf || !mpg.level_now[0] || strlen(mpg.level_now) + 8 >= MP_KEY || !mpg.level_since || mpg.unloading || mpg.net.slot < 0)
        return;
    for (i = 0; i < MP_MAX_PLAYERS; i++) {
        MpRemote *r = &mpg.remote[i];
        uint32_t c = i != mpg.net.slot && r->id >= 0 ? mpg_find(r->id) : 0;
        int on = mpg_can_hit(i);
        float health, full;
        if (!c)
            continue;
        if (mpg.ops.rdf(c + MPG_CHAR_AI_TARGET) != 0.0f)
            mpg.ops.wrf(c + MPG_CHAR_AI_TARGET, 0.0f);
        if (mpg.ops.rdf(c + MPG_CHAR_HITTABLE) != (on ? 1.0f : 0.0f))
            mpg.ops.wrf(c + MPG_CHAR_HITTABLE, on ? 1.0f : 0.0f);
        health = mpg.ops.rdf(c + MPG_CHAR_HEALTH);
        if (r->ff_id != r->id || !(health > MPG_STANDIN_HEALTH * 0.5f)) {
            /* a new character, or its script set its Health again: no hit */
            r->ff_id = r->id;
            mpg.ops.wrf(c + MPG_CHAR_HEALTH, MPG_STANDIN_HEALTH);
            continue;
        }
        if (!(health < MPG_STANDIN_HEALTH))
            continue;
        mpg.ops.wrf(c + MPG_CHAR_HEALTH, MPG_STANDIN_HEALTH);
        full = mpg.ops.rdf(c + MPG_CHAR_FULL_HEALTH);
        if (!(full > 0.0f && full < 10000.0f))
            full = 100.0f;
        if (on) {
            int32_t total = 0, add = (int32_t)((MPG_STANDIN_HEALTH - health) / full * MPG_HURT_SCALE + 0.5f);
            if (add < 1)
                continue;
            if (add > (int32_t)MPG_HURT_SCALE)
                add = (int32_t)MPG_HURT_SCALE;
            snprintf(key, sizeof key, "%s/%d/%d", mpg.level_now, i, mpg.net.slot);
            mp_world_value(&mpg.net, MP_W_HURT, key, &total);
            mp_world_set(&mpg.net, MP_W_HURT, key, total + add);
            if (mpg_mode() == MP_MODE_BLOODTHIRST)
                mpg.blood_heal_until = (now + 4000u) | 1u;   /* hitting others pauses drain and restores vigor */
            mpg_say("hit player %d's character: %.1f%% of a player's health, shared", i, add / 10.0f);
        }
    }
    /* the hits on this player, in the other games */
    death = player ? mpg.ops.rd32(player + MPG_CHAR_DEATH) : 0;
    for (i = 0; i < MP_MAX_PLAYERS; i++) {
        int32_t total = 0, part;
        if (i == mpg.net.slot)
            continue;
        snprintf(key, sizeof key, "%s/%d/%d", mpg.level_now, mpg.net.slot, i);
        mp_world_value(&mpg.net, MP_W_HURT, key, &total);
        if (!mpg.hurt_ready || total < mpg.hurt_taken[i]) {
            mpg.hurt_taken[i] = total;   /* hits from before this player came, or from a player who had this slot */
            continue;
        }
        part = total - mpg.hurt_taken[i];
        if (!part)
            continue;
        mpg.hurt_taken[i] = total;
        if (!mpg.ops.hurt_player || !player || (death && (mpg.ops.rd32(death) & 0xff)))
            continue;
        mpg.last_attacker = i;
        mpg.last_hit_at = now ? now : 1;
        mpg.extract_since = 0;   /* a hit interrupts extraction in Escape from Innsmouth */
        mpg.ops.hurt_player(part > (int32_t)MPG_HURT_SCALE ? 1.0f : part / MPG_HURT_SCALE);
        mpg_say("player %d's shot hit this player: %.1f%% of its health", i, part / 10.0f);
    }
    mpg.hurt_ready = 1;
}

/* ---- who joins and leaves ------------------------------------------------------------------- */

/* A line for the screen for MPG_FLASH_MS, after any line still there (several players at once) */
static void mpg_flash(const char *text, uint32_t now)
{
    size_t len = strlen(mpg.flash);
    mpg_say("%s", text);
    if (len && (int32_t)(mpg.flash_until - now) > 0 && len + 1 + strlen(text) < sizeof mpg.flash)
        snprintf(mpg.flash + len, sizeof mpg.flash - len, " %s", text);
    else
        snprintf(mpg.flash, sizeof mpg.flash, "%s", text);
    mpg.flash_until = (now + MPG_FLASH_MS) | 1u;
}

/* Compares the players with the last frame's. Once the level has started, a player who joins or leaves, the host who
 * stops answering and the host who answers again are said on the screen. While the host doesn't answer, a joining
 * player forgets everyone; they aren't said to leave, and when the host answers again only real changes are said. */
/* ---- the next level, together (#201) ---------------------------------------------------------- */

static int mpg_visited(const char *level)
{
    int i;
    for (i = 0; i < mpg.visited_count; i++)
        if (!strcmp(mpg.visited[i], level))
            return 1;
    return 0;
}

static void mpg_visit(const char *level)
{
    if (!level[0] || mpg_visited(level))
        return;
    if (mpg.visited_count == MPG_VISITED) {   /* the oldest goes */
        memmove(mpg.visited[0], mpg.visited[1], sizeof mpg.visited - sizeof mpg.visited[0]);
        mpg.visited_count--;
    }
    snprintf(mpg.visited[mpg.visited_count++], MPG_LEVEL, "%s", level);
}

/* One player goes on to the next level (in 01 House, the one who uses the crystal), and the others stay where they
 * are. Each level a player goes on to is shared (MP_W_LEVEL); a game still in a level it has been in for
 * MPG_FOLLOW_MS, MPG_FOLLOW_MS after another player went on to a level this player hasn't been in, starts that level
 * the way the session's first level starts (ops.start_level). Waiting lets a game that is on its way there by itself,
 * through the same cutscene, get there first. Only levels this player hasn't been in are followed: never back. */
static void mpg_follow_level(uint32_t now)
{
    int i;
    int32_t have;
    const char *next = NULL;
    if (mpg.level_now[0] && !mpg_visited(mpg.level_now)) {
        mpg_visit(mpg.level_now);
        if (mpg.level_changed && !mp_world_value(&mpg.net, MP_W_LEVEL, mpg.level_now, &have)) {
            mpg_say("this player went on to %s: shared, for the others to follow", mpg.level_now);
            mp_world_set(&mpg.net, MP_W_LEVEL, mpg.level_now, mpg.net.slot + 1);
        }
    }
    if (!mpg.ops.start_level || mpg.net.slot < 0)
        return;
    for (i = 0; i < mpg.net.world.count && !next; i++) {
        const MpWorldEntry *e = &mpg.net.world.e[i];
        if (e->type == MP_W_LEVEL && e->value != mpg.net.slot + 1 && mpg_level_name_ok(e->key) && !mpg_visited(e->key))
            next = e->key;
    }
    if (!next) {
        mpg.follow_level[0] = 0;
        return;
    }
    if (strcmp(next, mpg.follow_level)) {
        snprintf(mpg.follow_level, sizeof mpg.follow_level, "%.*s", MPG_LEVEL - 1, next);
        mpg.follow_seen = now ? now : 1;
        mpg_say("another player went on to %s: this game goes there too in %u seconds, unless it gets there first",
                next, MPG_FOLLOW_MS / 1000u);
        return;
    }
    if (now - mpg.follow_seen < MPG_FOLLOW_MS || !mpg.level_since || now - mpg.level_since < MPG_FOLLOW_MS)
        return;
    mpg_say("going on to %s, where another player is", next);
    mpg_flash("Going on to the next level with the other player", now);
    mpg_visit(next);   /* once: if the game doesn't go there, it isn't asked again */
    mpg.follow_level[0] = 0;
    mpg.ops.start_level(next);
}

static void mpg_players(uint32_t now)
{
    char text[MP_NAME + 64];
    int i;
    if (mpg.net.cfg.role != MP_HOST) {
        if (mpg.net.slot < 0) {
            /* a host that forgot this player lets it in again within a second: only a longer wait is said */
            if (!mpg.slot_lost_at)
                mpg.slot_lost_at = now | 1u;
            if (mpg.had_slot && mpg.started && !mpg.host_lost && now - mpg.slot_lost_at >= 2000) {
                mpg.host_lost = 1;
                mpg_say("the host doesn't answer: trying to join again");
            }
            return;
        }
        mpg.had_slot = 1;
        mpg.slot_lost_at = 0;
        if (mpg.host_lost) {
            mpg.host_lost = 0;
            mpg_flash("The host answers again.", now);
        }
    }
    for (i = 0; i < MP_MAX_PLAYERS; i++) {
        const char *name = i != mpg.net.slot && mpg.net.peers[i].used ? mpg.net.peers[i].name : "";
        if (!strcmp(name, mpg.roster[i]))
            continue;
        if (mpg.started && mpg.roster[i][0]) {
            snprintf(text, sizeof text, "%s left the game.", mpg.roster[i]);
            mpg_flash(text, now);
        }
        if (mpg.started && name[0]) {
            snprintf(text, sizeof text, "%s joined the game.", name);
            mpg_flash(text, now);
        }
        snprintf(mpg.roster[i], sizeof mpg.roster[i], "%s", name);
    }
}

/* ---- multiplayer modes (docs/multiplayer-modes.md, protocol 11) ------------------------------ */

static const char *mpg_slot_name(int slot)
{
    if (slot == mpg.net.slot)
        return mpg.net.cfg.name;
    if (slot >= 0 && slot < MP_MAX_PLAYERS && mpg.net.peers[slot].used && mpg.net.peers[slot].name[0])
        return mpg.net.peers[slot].name;
    return "Player";
}

static int mpg_slot_active(int slot)
{
    return slot >= 0 && slot < MP_MAX_PLAYERS && (slot == mpg.net.slot || mpg.net.peers[slot].used);
}

static int mpg_slot_pos(int slot, MpVec here, uint32_t now, MpVec *out)
{
    MpState s;
    if (slot == mpg.net.slot) {
        *out = here;
        return mpg_placed(here);
    }
    if (!mp_remote(&mpg.net, slot, now, &s) || !mpg_placed(s.pos))
        return 0;
    *out = s.pos;
    return 1;
}

/* Map-relative anchor point for objectives, relics, zones and exits (index 0..3). */
static MpVec mpg_anchor(int index)
{
    static const float off[4][2] = { { 0.0f, 0.0f }, { 450.0f, 0.0f }, { -450.0f, 0.0f }, { 0.0f, 500.0f } };
    MpVec p = mpg.match_origin;
    int k = index >= 0 && index < 4 ? index : 0;
    p.x += off[k][0];
    p.y += off[k][1];
    return p;
}

/* Counts total pickups marked taken in the shared world (for Escape from Innsmouth loot score). */
static int mpg_pickups_taken(void)
{
    int i, count = 0;
    for (i = 0; i < mpg.net.world.count; i++)
        if (mpg.net.world.e[i].type == MP_W_TAKEN && mpg.net.world.e[i].value == 1)
            count++;
    return count;
}

/* Spawns a wave of enemies for Last Stand (co-op horde, #211) using the level's hostile character templates. */
static void mpg_horde_spawn(int wave, MpVec near_pos)
{
    int want = 2 + wave * 2, i, made = 0, tmpl = -1;
    for (i = 0; i < mpg.added_count; i++) {
        uint32_t c = mpg_char_named(mpg.added[i].name);
        if (c && mpg.ops.rdf && mpg.ops.rdf(c + MPG_CHAR_FRIENDLY) < 0.5f &&
            mpg.ops.rdf(c + MPG_CHAR_AI_TARGET) >= 0.5f) {
            tmpl = i;
            break;
        }
    }
    if (tmpl < 0 && mpg.added_count > 0)
        tmpl = 0;
    if (tmpl < 0)
        return;
    for (i = 0; i < want; i++) {
        char name[32], model[32];
        int type, variant;
        int32_t id;
        uint32_t c;
        if (mpg_chars_used() + MP_MAX_PLAYERS + 2 >= MPG_CHAR_COUNT ||
            mpg.ops.rd32(MPG_MODEL_COUNT) + 1 + MP_MAX_PLAYERS >= MPG_MODEL_MAX)
            break;
        if (!mpg_model_kind(mpg.added[tmpl].model, &type, &variant))
            break;
        snprintf(name, sizeof name, "MpHorde_W%u_%u", (unsigned)(wave & 0xFFFF), (unsigned)(i & 0xFF));
        snprintf(model, sizeof model, "MpHM_%u_%u", (unsigned)(wave & 0xFFFF), (unsigned)(i & 0xFF));
        mpg.adding = 1;
        mpg.ops.create_model(model, type, variant);
        id = mpg.ops.add_character(name, mpg.added[tmpl].script, model);
        mpg.adding = 0;
        if (id < 0)
            break;
        mpg.ops.activate(id);
        c = mpg_find(id);
        if (c && mpg.ops.rd32(c + MPG_CHAR_MOVER) && mpg_placed(near_pos)) {
            MpVec at = near_pos;
            float ang = (float)i * 1.2566f;
            at.x += cosf(ang) * 320.0f;
            at.y += sinf(ang) * 320.0f;
            mpg_point(at);
            mpg.ops.teleport(mpg.ops.rd32(c + MPG_CHAR_MOVER), mpg.ops.point);
        }
        made++;
    }
    mpg.horde_spawn_count = made;
    mpg_say("Last Stand wave %d: spawned %d enemies", wave, made);
}

static int mpg_horde_alive(int wave)
{
    char prefix[24];
    int i, alive = 0;
    snprintf(prefix, sizeof prefix, "MpHorde_W%d_", wave);
    for (i = 0; i < MPG_CHAR_COUNT; i++) {
        uint32_t c = mpg_char(i), death;
        char name[32];
        if (!(mpg.ops.rd32(c) & 0xFF))
            continue;
        mpg_char_name(c, name, sizeof name);
        if (strncmp(name, prefix, strlen(prefix)))
            continue;
        death = mpg.ops.rd32(c + MPG_CHAR_DEATH);
        if (!death || !(mpg.ops.rd32(death) & 0xFF))
            alive++;
    }
    return alive;
}

/* Weapon set chosen by the host (synced via MP_W_MATCH "weapons", staying wire-compatible with protocol 11). */
static int mpg_weapon_set(void)
{
    int v = mpg_match_get("weapons", -1);
    if (v >= 0 && v < MP_WEAPONS_COUNT)
        return v;
    if (mpg.net.cfg.role == MP_HOST && mpg.net.cfg.weapon_set >= 0 && mpg.net.cfg.weapon_set < MP_WEAPONS_COUNT)
        return mpg.net.cfg.weapon_set;
    return MP_WEAPONS_DEFAULT;
}

static void mpg_give_weapon(const char *name, int ammo, int equip)
{
    int32_t args[2];
    if (!mpg.ops.vm_call || !name || !name[0])
        return;
    args[0] = ammo;
    args[1] = equip;
    mpg.wc_applying = 1;
    mpg.ops.vm_call(554, name, 2, args);
    mpg.wc_applying = 0;
}

/* Grants the match's weapon loadout via VM function 554 (AddPlayerWeaponItem).
 * On 01_HOUSE in non-Co-op modes, Level Default upgrades to Pistols so players are not unarmed (#25, #211). */
static void mpg_grant_weapons(int set)
{
    int eff = set;
    if (!mpg.ops.vm_call)
        return;
    if (eff == MP_WEAPONS_DEFAULT && mpg_mode() != MP_MODE_COOP && !strcmp(mpg.level_now, "01_HOUSE"))
        eff = MP_WEAPONS_PISTOLS;
    switch (eff) {
    case MP_WEAPONS_PISTOLS:
        mpg_give_weapon("coltsemi", 60, 1);
        mpg_give_weapon("coltrevolver", 60, 0);
        break;
    case MP_WEAPONS_SHOTGUNS:
        mpg_give_weapon("shotgundouble", 60, 1);
        mpg_give_weapon("coltsemi", 30, 0);
        break;
    case MP_WEAPONS_RIFLES:
        mpg_give_weapon("springfieldrifle", 40, 1);
        mpg_give_weapon("coltsemi", 30, 0);
        break;
    case MP_WEAPONS_THOMPSONS:
        mpg_give_weapon("tommygun", 240, 1);
        mpg_give_weapon("coltsemi", 30, 0);
        break;
    case MP_WEAPONS_MELEE:
        mpg_give_weapon("crowbar", 1, 1);
        mpg_give_weapon("knife", 1, 0);
        break;
    case MP_WEAPONS_ALL:
        mpg_give_weapon("crowbar", 1, 0);
        mpg_give_weapon("knife", 1, 0);
        mpg_give_weapon("coltsemi", 60, 0);
        mpg_give_weapon("coltrevolver", 60, 0);
        mpg_give_weapon("shotgundouble", 60, 0);
        mpg_give_weapon("springfieldrifle", 40, 0);
        mpg_give_weapon("tommygun", 240, 1);
        mpg_give_weapon("lightninggun", 100, 0);
        break;
    default:
        return;
    }
    mpg_say("granted weapon set: %s", mp_weapons_name(eff));
}

/* Host starts (or restarts) a match round in the shared world table. */
static void mpg_match_reset(int round_num, uint32_t now)
{
    int i, m = mpg_mode(), lives = mpg_lives_limit();
    char key[24];
    mpg.match_start = now ? now : 1;
    mpg.round_over_at = 0;
    mpg.horde_wave_spawned = 0;
    mpg.horde_spawn_count = 0;
    mpg.raid_hold_ms = 0;
    mpg.wave_wait_until = 0;
    mpg_match_set("phase", 1);
    mpg_match_set("round", round_num);
    mpg_match_set("weapons", mpg.net.cfg.weapon_set);
    mpg_match_set("win", 0);
    mpg_match_set("rem", mpg_time_limit());
    mpg_match_set("ts/1", 0);
    mpg_match_set("ts/2", 0);
    mpg_match_set("relic/0", 0);
    mpg_match_set("relic/1", 0);
    mpg_match_set("relic/2", 0);
    mpg_match_set("zone/0", 0);
    mpg_match_set("zone/1", 0);
    mpg_match_set("zone/2", 0);
    mpg_match_set("raid/obj", 0);
    mpg_match_set("raid/pct", 0);
    mpg_match_set("trib/n", 0);
    mpg_match_set("hunted", 1);
    mpg_match_set("wave", m == MP_MODE_LAST_STAND ? 1 : 0);
    mpg_match_set("wave_left", 0);
    mpg_match_set("wave_kills", 0);
    for (i = 0; i < MP_MAX_PLAYERS; i++) {
        int team = 0;
        if (mp_mode_is_team(m))
            team = ((i + (m == MP_MODE_RAID && (round_num % 2 == 0) ? 1 : 0)) % 2) + 1;
        else if (m == MP_MODE_CONTAGION)
            team = i == 1 ? 2 : 1;
        snprintf(key, sizeof key, "k/%d", i); mpg_match_set(key, 0);
        snprintf(key, sizeof key, "d/%d", i); mpg_match_set(key, 0);
        snprintf(key, sizeof key, "s/%d", i); mpg_match_set(key, 0);
        snprintf(key, sizeof key, "l/%d", i); mpg_match_set(key, lives);
        snprintf(key, sizeof key, "t/%d", i); mpg_match_set(key, team);
        snprintf(key, sizeof key, "inf/%d", i); mpg_match_set(key, m == MP_MODE_CONTAGION && i == 1 ? 1 : 0);
        snprintf(key, sizeof key, "ext/%d", i); mpg_match_set(key, 0);
        snprintf(key, sizeof key, "loot/%d", i); mpg_match_set(key, 0);
    }
    mpg_say("match %s round %d started", mp_mode_name(m), round_num);
}

static void mpg_match_finish(int winner, uint32_t now)
{
    mpg_match_set("phase", 2);
    mpg_match_set("win", winner);
    mpg.round_over_at = now ? now : 1;
    mpg_say("match %s round over: winner %d", mp_mode_name(mpg_mode()), winner);
}

static void mpg_match_winner_text(int win, char *out, size_t size)
{
    if (win >= 1 && win <= MP_MAX_PLAYERS)
        snprintf(out, size, "%s wins!", mpg_slot_name(win - 1));
    else if (win == 101)
        snprintf(out, size, "Team 1 wins!");
    else if (win == 102)
        snprintf(out, size, "Team 2 wins!");
    else if (win == 103)
        snprintf(out, size, "Humans win!");
    else if (win == 104)
        snprintf(out, size, "Deep Ones win!");
    else
        snprintf(out, size, "Draw!");
}

static void mpg_match_process_death(int victim, int attacker, MpVec here, uint32_t now)
{
    char key[24];
    int m = mpg_mode(), limit = mpg_score_limit();
    snprintf(key, sizeof key, "d/%d", victim);
    mpg_match_set(key, mpg_match_get(key, 0) + 1);
    if (attacker >= 0 && attacker < MP_MAX_PLAYERS && attacker != victim) {
        int k;
        snprintf(key, sizeof key, "k/%d", attacker);
        k = mpg_match_get(key, 0) + 1;
        mpg_match_set(key, k);
        if (m == MP_MODE_DEATHMATCH || m == MP_MODE_BLOODTHIRST) {
            snprintf(key, sizeof key, "s/%d", attacker);
            mpg_match_set(key, k);
            if (limit > 0 && k >= limit)
                mpg_match_finish(attacker + 1, now);
        } else if (m == MP_MODE_TDM) {
            int team = mpg_team_of(attacker);
            if (team == 1 || team == 2) {
                int ts;
                snprintf(key, sizeof key, "ts/%d", team);
                ts = mpg_match_get(key, 0) + 1;
                mpg_match_set(key, ts);
                if (limit > 0 && ts >= limit)
                    mpg_match_finish(100 + team, now);
            }
        }
    }
    /* Drop any carried relic on death */
    if (m == MP_MODE_RELIC_KEEPER && mpg_match_get("relic/0", 0) == victim + 1)
        mpg_match_set("relic/0", 0);
    if (m == MP_MODE_RELIC_HUNT) {
        if (mpg_match_get("relic/1", 0) == victim + 1) mpg_match_set("relic/1", 0);
        if (mpg_match_get("relic/2", 0) == victim + 1) mpg_match_set("relic/2", 0);
    }
    /* Elimination / Escape lives */
    if (m == MP_MODE_ELIMINATION || m == MP_MODE_ESCAPE) {
        int left;
        snprintf(key, sizeof key, "l/%d", victim);
        left = mpg_match_get(key, mpg_lives_limit()) - 1;
        if (left < 0) left = 0;
        mpg_match_set(key, left);
        if (m == MP_MODE_ESCAPE && left == 0) {
            snprintf(key, sizeof key, "loot/%d", victim);
            mpg_match_set(key, 0);
        }
    }
    /* Contagion: killed human joins the Deep Ones */
    if (m == MP_MODE_CONTAGION) {
        snprintf(key, sizeof key, "inf/%d", victim);
        mpg_match_set(key, 1);
        snprintf(key, sizeof key, "t/%d", victim);
        mpg_match_set(key, 2);
    }
    /* Hunted: killing the marked player passes the mark to the killer */
    if (m == MP_MODE_HUNTED && mpg_match_get("hunted", 1) == victim + 1 &&
        attacker >= 0 && attacker < MP_MAX_PLAYERS && attacker != victim) {
        mpg_match_set("hunted", attacker + 1);
    }
    /* Tribute: drop a gold token at the victim's position */
    if (m == MP_MODE_TRIBUTE) {
        MpVec vp;
        int n = mpg_match_get("trib/n", 0);
        if (n < 16 && mpg_slot_pos(victim, here, now, &vp)) {
            snprintf(key, sizeof key, "tx/%d", n); mpg_match_set(key, (int32_t)vp.x);
            snprintf(key, sizeof key, "ty/%d", n); mpg_match_set(key, (int32_t)vp.y);
            snprintf(key, sizeof key, "tv/%d", n); mpg_match_set(key, victim + 1);
            snprintf(key, sizeof key, "tok/%d", n); mpg_match_set(key, 1);
            mpg_match_set("trib/n", n + 1);
        }
    }
}

static void mpg_match_format_hud(int m, int phase, int rem, int limit)
{
    char key[24], win_text[64];
    int my = mpg.net.slot;
    mpg.hud[0] = 0;
    if (m == MP_MODE_COOP)
        return;
    if (phase == 2) {
        mpg_match_winner_text(mpg_match_get("win", 0), win_text, sizeof win_text);
        snprintf(mpg.hud, sizeof mpg.hud, "%s: %s Next round soon.", mp_mode_name(m), win_text);
        return;
    }
    if (m == MP_MODE_ESCAPE) {
        /* Escape from Innsmouth keeps the screen empty except extraction countdown and extracted state. */
        if (mpg.escape_extracted)
            snprintf(mpg.hud, sizeof mpg.hud, "Extracted! Loot banked: %d", mpg_match_get("loot/0", 0));
        else if (mpg.extract_since)
            snprintf(mpg.hud, sizeof mpg.hud, "Extracting... stay still and avoid hits");
        return;
    }
    if (m == MP_MODE_DEATHMATCH || m == MP_MODE_BLOODTHIRST) {
        int i, best = -1, best_s = -1, mine;
        snprintf(key, sizeof key, "s/%d", my);
        mine = mpg_match_get(key, 0);
        for (i = 0; i < MP_MAX_PLAYERS; i++) {
            int s;
            if (!mpg_slot_active(i)) continue;
            snprintf(key, sizeof key, "s/%d", i);
            s = mpg_match_get(key, 0);
            if (s > best_s) { best_s = s; best = i; }
        }
        snprintf(mpg.hud, sizeof mpg.hud, "%s | %02d:%02d | Kills: %d/%d | Leader: %s (%d)",
                 mp_mode_name(m), rem / 60, rem % 60, mine, limit,
                 best >= 0 ? mpg_slot_name(best) : "-", best_s > 0 ? best_s : 0);
    } else if (m == MP_MODE_TDM) {
        snprintf(mpg.hud, sizeof mpg.hud, "Team Deathmatch | %02d:%02d | Team 1: %d - Team 2: %d (to %d)",
                 rem / 60, rem % 60, mpg_match_get("ts/1", 0), mpg_match_get("ts/2", 0), limit);
    } else if (m == MP_MODE_ELIMINATION) {
        int i, alive = 0, mine;
        snprintf(key, sizeof key, "l/%d", my);
        mine = mpg_match_get(key, mpg_lives_limit());
        for (i = 0; i < MP_MAX_PLAYERS; i++) {
            if (!mpg_slot_active(i)) continue;
            snprintf(key, sizeof key, "l/%d", i);
            if (mpg_match_get(key, mpg_lives_limit()) > 0) alive++;
        }
        snprintf(mpg.hud, sizeof mpg.hud, "Elimination | %02d:%02d | Lives: %d | Alive: %d",
                 rem / 60, rem % 60, mine, alive);
    } else if (m == MP_MODE_RELIC_HUNT) {
        int c1 = mpg_match_get("relic/1", 0), c2 = mpg_match_get("relic/2", 0);
        snprintf(mpg.hud, sizeof mpg.hud, "Relic Hunt | %02d:%02d | T1 %d - T2 %d (to %d) | Relics: %s / %s",
                 rem / 60, rem % 60, mpg_match_get("ts/1", 0), mpg_match_get("ts/2", 0), limit,
                 c1 ? mpg_slot_name(c1 - 1) : "base", c2 ? mpg_slot_name(c2 - 1) : "base");
    } else if (m == MP_MODE_RELIC_KEEPER) {
        int c = mpg_match_get("relic/0", 0), mine;
        snprintf(key, sizeof key, "s/%d", my);
        mine = mpg_match_get(key, 0);
        snprintf(mpg.hud, sizeof mpg.hud, "Relic Keeper | %02d:%02d | Carrier: %s | Score: %d/%d",
                 rem / 60, rem % 60, c ? mpg_slot_name(c - 1) : "none", mine, limit);
    } else if (m == MP_MODE_ZONES) {
        static const char zc[3] = { '-', '1', '2' };
        int z0 = mpg_match_get("zone/0", 0), z1 = mpg_match_get("zone/1", 0), z2 = mpg_match_get("zone/2", 0);
        snprintf(mpg.hud, sizeof mpg.hud, "Zones | %02d:%02d | A:%c B:%c C:%c | T1 %d - T2 %d (to %d)",
                 rem / 60, rem % 60, zc[z0 >= 0 && z0 <= 2 ? z0 : 0], zc[z1 >= 0 && z1 <= 2 ? z1 : 0],
                 zc[z2 >= 0 && z2 <= 2 ? z2 : 0], mpg_match_get("ts/1", 0), mpg_match_get("ts/2", 0), limit);
    } else if (m == MP_MODE_CONTAGION) {
        int i, humans = 0, deep = 0;
        for (i = 0; i < MP_MAX_PLAYERS; i++) {
            if (!mpg_slot_active(i)) continue;
            snprintf(key, sizeof key, "inf/%d", i);
            if (mpg_match_get(key, 0)) deep++; else humans++;
        }
        snprintf(mpg.hud, sizeof mpg.hud, "Contagion | %02d:%02d | Humans: %d | Deep Ones: %d",
                 rem / 60, rem % 60, humans, deep);
    } else if (m == MP_MODE_HUNTED) {
        int h = mpg_match_get("hunted", 1), mine;
        snprintf(key, sizeof key, "s/%d", my);
        mine = mpg_match_get(key, 0);
        snprintf(mpg.hud, sizeof mpg.hud, "Hunted | %02d:%02d | Target: %s | Score: %d/%d",
                 rem / 60, rem % 60, mpg_slot_name(h - 1), mine, limit);
    } else if (m == MP_MODE_TRIBUTE) {
        int i, dropped = 0, n = mpg_match_get("trib/n", 0), mine;
        snprintf(key, sizeof key, "s/%d", my);
        mine = mpg_match_get(key, 0);
        for (i = 0; i < n && i < 16; i++) {
            snprintf(key, sizeof key, "tok/%d", i);
            if (mpg_match_get(key, 0)) dropped++;
        }
        snprintf(mpg.hud, sizeof mpg.hud, "Tribute | %02d:%02d | Gold: %d/%d | Dropped: %d",
                 rem / 60, rem % 60, mine, limit, dropped);
    } else if (m == MP_MODE_RAID) {
        int obj = mpg_match_get("raid/obj", 0), pct = mpg_match_get("raid/pct", 0), rd = mpg_match_get("round", 1);
        snprintf(mpg.hud, sizeof mpg.hud, "Raid R%d | %02d:%02d | Objective %c (%d%%) | T1 %d - T2 %d",
                 rd, rem / 60, rem % 60, 'A' + (obj >= 0 && obj <= 2 ? obj : 0), pct,
                 mpg_match_get("ts/1", 0), mpg_match_get("ts/2", 0));
    } else if (m == MP_MODE_LAST_STAND) {
        snprintf(mpg.hud, sizeof mpg.hud, "Last Stand | Wave %d | Enemies: %d | Kills: %d",
                 mpg_match_get("wave", 1), mpg_match_get("wave_left", 0), mpg_match_get("wave_kills", 0));
    }
}

static void mpg_match_frame(uint32_t player, MpVec here, uint32_t now)
{
    int m = mpg_mode(), phase, rem, limit = mpg_score_limit(), i;
    uint32_t death = player ? mpg.ops.rd32(player + MPG_CHAR_DEATH) : 0;
    int dead = death && (mpg.ops.rd32(death) & 0xFF);
    char key[24];
    if (!mpg.level_since || mpg.unloading || mpg.net.slot < 0) {
        mpg.hud[0] = 0;
        return;
    }
    if (m == MP_MODE_COOP) {
        mpg.hud[0] = 0;
        if (now - mpg.level_since >= MPG_SPAWN_MS) {
            if (mpg.net.cfg.role == MP_HOST && !mpg.coop_weapons_published && mpg.net.cfg.weapon_set != MP_WEAPONS_DEFAULT) {
                mpg_match_set("weapons", mpg.net.cfg.weapon_set);
                mpg.coop_weapons_published = 1;
            }
            if (!dead && !mpg.weapons_granted_round && mpg_weapon_set() != MP_WEAPONS_DEFAULT) {
                mpg.weapons_granted_round = 1;
                mpg_grant_weapons(mpg_weapon_set());
            }
        }
        return;
    }
    if (!mpg.match_origin_set && mpg_placed(here)) {
        mpg.match_origin = here;
        mpg.match_origin_set = 1;
        mpg.escape_pickups_base = mpg_pickups_taken();
    }
    /* Local death edge: report death + recent attacker to host */
    if (dead && !mpg.local_dead) {
        int atk = mpg.last_attacker >= 0 && now - mpg.last_hit_at <= 10000u ? mpg.last_attacker : -1;
        mpg.local_dead = 1;
        mpg.local_deaths++;
        mpg.extract_since = 0;
        snprintf(key, sizeof key, "kd/%d", mpg.net.slot);
        mpg_match_set(key, (mpg.local_deaths << 8) | (atk >= 0 ? atk + 1 : 0));
    } else if (!dead && mpg.local_dead) {
        mpg.local_dead = 0;
        if (mpg_match_get("phase", 0) == 1)
            mpg_grant_weapons(mpg_weapon_set());
    }
    /* Bloodthirst: drain local player health while alive in an active round unless recently dealt a hit */
    if (m == MP_MODE_BLOODTHIRST && mpg_match_get("phase", 0) == 1 && !dead && mpg.ops.hurt_player) {
        if (!mpg.blood_tick)
            mpg.blood_tick = now ? now : 1;
        else if (now - mpg.blood_tick >= 1500u) {
            mpg.blood_tick = now;
            if (!mpg.blood_heal_until || (int32_t)(now - mpg.blood_heal_until) >= 0)
                mpg.ops.hurt_player(0.015f);
        }
    }
    /* Escape from Innsmouth: local extraction zone check (5 seconds uninterrupted) */
    if (m == MP_MODE_ESCAPE && mpg_match_get("phase", 0) == 1 && !dead && !mpg.escape_extracted && mpg.match_origin_set) {
        MpVec exit_a = mpg_anchor(1), exit_b = mpg_anchor(2);
        int in_exit = mpg_distance(here, exit_a) < 220.0f || mpg_distance(here, exit_b) < 220.0f;
        int loot = (mpg_pickups_taken() - mpg.escape_pickups_base) * 100;
        if (loot < 0) loot = 0;
        snprintf(key, sizeof key, "loot/%d", mpg.net.slot);
        mpg_match_set(key, loot);
        if (in_exit) {
            if (!mpg.extract_since)
                mpg.extract_since = now ? now : 1;
            else if (now - mpg.extract_since >= 5000u) {
                mpg.escape_extracted = 1;
                snprintf(key, sizeof key, "ext/%d", mpg.net.slot);
                mpg_match_set(key, 1);
                mpg_flash("Extracted! Loot banked.", now);
            }
        } else {
            mpg.extract_since = 0;
        }
    }
    /* Host-authoritative match simulation (1 Hz) */
    if (mpg.net.cfg.role == MP_HOST) {
        phase = mpg_match_get("phase", 0);
        if (phase == 0 && mpg.match_origin_set)
            mpg_match_reset(1, now);
        phase = mpg_match_get("phase", 0);
        if (phase == 2) {
            if (mpg.round_over_at && now - mpg.round_over_at >= 10000u)
                mpg_match_reset(mpg_match_get("round", 1) + 1, now);
        } else if (phase == 1) {
            /* Process any newly reported player deaths */
            for (i = 0; i < MP_MAX_PLAYERS; i++) {
                int32_t kd;
                int seq, atk;
                snprintf(key, sizeof key, "kd/%d", i);
                kd = mpg_match_get(key, 0);
                seq = kd >> 8;
                atk = (kd & 0xFF) - 1;
                if (seq > mpg.host_deaths_seen[i]) {
                    mpg.host_deaths_seen[i] = seq;
                    mpg_match_process_death(i, atk, here, now);
                }
            }
            if (!mpg.match_tick || now - mpg.match_tick >= 1000u) {
                int tlim = mpg_time_limit(), elapsed;
                mpg.match_tick = now ? now : 1;
                elapsed = (int)((now - mpg.match_start) / 1000u);
                if (tlim > 0) {
                    rem = tlim - elapsed;
                    if (rem < 0) rem = 0;
                    mpg_match_set("rem", rem);
                }
                /* Mode-specific 1 Hz rules */
                if (m == MP_MODE_ELIMINATION) {
                    int alive = 0, last = -1, total_p = 0;
                    for (i = 0; i < MP_MAX_PLAYERS; i++) {
                        if (!mpg_slot_active(i)) continue;
                        total_p++;
                        snprintf(key, sizeof key, "l/%d", i);
                        if (mpg_match_get(key, mpg_lives_limit()) > 0) { alive++; last = i; }
                    }
                    if (total_p >= 2 && alive <= 1)
                        mpg_match_finish(alive == 1 ? last + 1 : 0, now);
                } else if (m == MP_MODE_CONTAGION) {
                    int humans = 0, total_p = 0;
                    for (i = 0; i < MP_MAX_PLAYERS; i++) {
                        if (!mpg_slot_active(i)) continue;
                        total_p++;
                        snprintf(key, sizeof key, "inf/%d", i);
                        if (!mpg_match_get(key, 0)) humans++;
                    }
                    if (total_p >= 2 && humans == 0)
                        mpg_match_finish(104, now);
                } else if (m == MP_MODE_HUNTED) {
                    int h = mpg_match_get("hunted", 1);
                    if (h >= 1 && h <= MP_MAX_PLAYERS && mpg_slot_active(h - 1)) {
                        int s;
                        snprintf(key, sizeof key, "s/%d", h - 1);
                        s = mpg_match_get(key, 0) + 1;
                        mpg_match_set(key, s);
                        if (limit > 0 && s >= limit)
                            mpg_match_finish(h, now);
                    }
                } else if (m == MP_MODE_RELIC_KEEPER) {
                    int c = mpg_match_get("relic/0", 0);
                    MpVec center = mpg_anchor(0), pos;
                    if (!c) {
                        for (i = 0; i < MP_MAX_PLAYERS; i++)
                            if (mpg_slot_active(i) && mpg_slot_pos(i, here, now, &pos) && mpg_distance(pos, center) < 200.0f) {
                                c = i + 1;
                                mpg_match_set("relic/0", c);
                                break;
                            }
                    } else if (mpg_slot_active(c - 1)) {
                        int s;
                        snprintf(key, sizeof key, "s/%d", c - 1);
                        s = mpg_match_get(key, 0) + 1;
                        mpg_match_set(key, s);
                        if (limit > 0 && s >= limit)
                            mpg_match_finish(c, now);
                    } else {
                        mpg_match_set("relic/0", 0);
                    }
                } else if (m == MP_MODE_RELIC_HUNT) {
                    MpVec base1 = mpg_anchor(1), base2 = mpg_anchor(2), pos;
                    int r1 = mpg_match_get("relic/1", 0), r2 = mpg_match_get("relic/2", 0);
                    for (i = 0; i < MP_MAX_PLAYERS; i++) {
                        int tm;
                        if (!mpg_slot_active(i) || !mpg_slot_pos(i, here, now, &pos)) continue;
                        tm = mpg_team_of(i);
                        if (tm == 1 && !r2 && mpg_distance(pos, base2) < 200.0f) { r2 = i + 1; mpg_match_set("relic/2", r2); }
                        if (tm == 2 && !r1 && mpg_distance(pos, base1) < 200.0f) { r1 = i + 1; mpg_match_set("relic/1", r1); }
                        if (r2 == i + 1 && mpg_distance(pos, base1) < 200.0f) {
                            int ts = mpg_match_get("ts/1", 0) + 1;
                            mpg_match_set("ts/1", ts);
                            mpg_match_set("relic/2", 0);
                            if (limit > 0 && ts >= limit) mpg_match_finish(101, now);
                        }
                        if (r1 == i + 1 && mpg_distance(pos, base2) < 200.0f) {
                            int ts = mpg_match_get("ts/2", 0) + 1;
                            mpg_match_set("ts/2", ts);
                            mpg_match_set("relic/1", 0);
                            if (limit > 0 && ts >= limit) mpg_match_finish(102, now);
                        }
                    }
                } else if (m == MP_MODE_ZONES) {
                    int z;
                    for (z = 0; z < 3; z++) {
                        MpVec zp = mpg_anchor(z), pos;
                        int t1 = 0, t2 = 0, owner;
                        for (i = 0; i < MP_MAX_PLAYERS; i++) {
                            if (!mpg_slot_active(i) || !mpg_slot_pos(i, here, now, &pos)) continue;
                            if (mpg_distance(pos, zp) < 250.0f) {
                                if (mpg_team_of(i) == 1) t1++; else t2++;
                            }
                        }
                        snprintf(key, sizeof key, "zone/%d", z);
                        owner = mpg_match_get(key, 0);
                        if (t1 > t2) { owner = 1; mpg_match_set(key, 1); }
                        else if (t2 > t1) { owner = 2; mpg_match_set(key, 2); }
                        if (owner == 1 || owner == 2) {
                            int ts;
                            snprintf(key, sizeof key, "ts/%d", owner);
                            ts = mpg_match_get(key, 0) + 1;
                            mpg_match_set(key, ts);
                            if (limit > 0 && ts >= limit)
                                mpg_match_finish(100 + owner, now);
                        }
                    }
                } else if (m == MP_MODE_TRIBUTE) {
                    int n = mpg_match_get("trib/n", 0), t;
                    MpVec pos, tp;
                    for (t = 0; t < n && t < 16; t++) {
                        int victim_slot;
                        snprintf(key, sizeof key, "tok/%d", t);
                        if (!mpg_match_get(key, 0)) continue;
                        snprintf(key, sizeof key, "tx/%d", t); tp.x = (float)mpg_match_get(key, 0);
                        snprintf(key, sizeof key, "ty/%d", t); tp.y = (float)mpg_match_get(key, 0);
                        snprintf(key, sizeof key, "tv/%d", t); victim_slot = mpg_match_get(key, 0) - 1;
                        tp.z = here.z;
                        for (i = 0; i < MP_MAX_PLAYERS; i++) {
                            if (i != victim_slot && mpg_slot_active(i) && mpg_slot_pos(i, here, now, &pos) &&
                                mpg_distance(pos, tp) < 180.0f) {
                                int s;
                                snprintf(key, sizeof key, "tok/%d", t); mpg_match_set(key, 0);
                                snprintf(key, sizeof key, "s/%d", i);
                                s = mpg_match_get(key, 0) + 1;
                                mpg_match_set(key, s);
                                if (limit > 0 && s >= limit)
                                    mpg_match_finish(i + 1, now);
                                break;
                            }
                        }
                    }
                } else if (m == MP_MODE_RAID) {
                    int obj = mpg_match_get("raid/obj", 0), atk = 0, def = 0;
                    MpVec op = mpg_anchor(obj + 1), pos;
                    for (i = 0; i < MP_MAX_PLAYERS; i++) {
                        if (!mpg_slot_active(i) || !mpg_slot_pos(i, here, now, &pos)) continue;
                        if (mpg_distance(pos, op) < 250.0f) {
                            if (mpg_team_of(i) == 1) atk++; else def++;
                        }
                    }
                    if (atk > def)
                        mpg.raid_hold_ms += 1000;
                    else if (mpg.raid_hold_ms > 0)
                        mpg.raid_hold_ms -= 500;
                    mpg_match_set("raid/pct", mpg.raid_hold_ms >= 5000 ? 100 : mpg.raid_hold_ms / 50);
                    if (mpg.raid_hold_ms >= 5000) {
                        int ts = mpg_match_get("ts/1", 0) + 1;
                        mpg_match_set("ts/1", ts);
                        mpg.raid_hold_ms = 0;
                        if (obj + 1 >= 3)
                            mpg_match_finish(101, now);
                        else
                            mpg_match_set("raid/obj", obj + 1);
                    }
                } else if (m == MP_MODE_LAST_STAND) {
                    int wave = mpg_match_get("wave", 1);
                    if (mpg.horde_wave_spawned != wave) {
                        if (!mpg.wave_wait_until || (int32_t)(now - mpg.wave_wait_until) >= 0) {
                            mpg_horde_spawn(wave, here);
                            mpg.horde_wave_spawned = wave;
                            mpg_match_set("wave_left", mpg.horde_spawn_count);
                        }
                    } else if (mpg.horde_spawn_count > 0) {
                        int alive = mpg_horde_alive(wave);
                        int prev_left = mpg_match_get("wave_left", alive);
                        if (alive < prev_left)
                            mpg_match_set("wave_kills", mpg_match_get("wave_kills", 0) + (prev_left - alive));
                        mpg_match_set("wave_left", alive);
                        if (alive == 0) {
                            mpg_match_set("wave", wave + 1);
                            mpg.wave_wait_until = (now + 5000u) | 1u;
                        }
                    }
                }
                /* Time limit expiration check */
                if (tlim > 0 && elapsed >= tlim && mpg_match_get("phase", 0) == 1) {
                    if (m == MP_MODE_CONTAGION) {
                        mpg_match_finish(103, now);   /* humans survived */
                    } else if (m == MP_MODE_RAID) {
                        mpg_match_finish(102, now);   /* defenders held */
                    } else if (mp_mode_is_team(m)) {
                        int s1 = mpg_match_get("ts/1", 0), s2 = mpg_match_get("ts/2", 0);
                        mpg_match_finish(s1 > s2 ? 101 : s2 > s1 ? 102 : 0, now);
                    } else {
                        int best = 0, best_s = -1, tie = 0;
                        for (i = 0; i < MP_MAX_PLAYERS; i++) {
                            int s;
                            if (!mpg_slot_active(i)) continue;
                            snprintf(key, sizeof key, m == MP_MODE_ESCAPE ? "loot/%d" : "s/%d", i);
                            s = mpg_match_get(key, 0);
                            if (s > best_s) { best_s = s; best = i + 1; tie = 0; }
                            else if (s == best_s) tie = 1;
                        }
                        mpg_match_finish(tie ? 0 : best, now);
                    }
                }
            }
        }
    }
    phase = mpg_match_get("phase", 1);
    if (phase == 1 && !dead && now - mpg.level_since >= MPG_SPAWN_MS) {
        int round_now = mpg_match_get("round", 1);
        if (mpg.weapons_granted_round != round_now) {
            mpg.weapons_granted_round = round_now;
            mpg_grant_weapons(mpg_weapon_set());
        }
    }
    rem = mpg_match_get("rem", mpg_time_limit());
    mpg_match_format_hud(m, phase, rem, limit);
}

/* What the screen says once the level has started: a host that doesn't answer, a flash, or the active mode HUD */
static void mpg_show(uint32_t now)
{
    char text[sizeof mpg.notice];
    if (mpg.host_lost) {
        snprintf(text, sizeof text, "The host%s%s%s doesn't answer. Trying to join again; close the game to stop.",
                 mpg.roster[0][0] ? " (" : "", mpg.roster[0], mpg.roster[0][0] ? ")" : "");
        mpg_notice(text);
    } else if (mpg.flash[0] && (int32_t)(mpg.flash_until - now) > 0) {
        mpg_notice(mpg.flash);
    } else {
        mpg.flash[0] = 0;
        mpg_notice(mpg.hud[0] ? mpg.hud : NULL);
    }
}

/* ---- each frame ------------------------------------------------------------------------------ */

static void mpg_frame(uint32_t now)
{
    mpg.now_ms = now;
    mp_ovl_prune_feed(&mpg.overlay, now);
    if (!mpg.coop_loaded && mpg.on)
        mpg_coop_load_on_start();
    MpState mine, *state = NULL;
    uint32_t player;
    int i, slot, here = 0;
    if (!mpg.on)
        return;
    /* the game only runs with the focus (a game started behind another window never had it); in a session it runs anyway */
    if (mpg.ops.wake && !(mpg.ops.rd32(MPG_APP_ACTIVE) & 0xFF) && now - mpg.woken >= 1000) {
        mpg.woken = now;
        mpg.ops.wake();
    }
    if (!mpg.started) {
        if (!mpg.ops.rd32(MPG_MENU_SHOWN))
            mpg.menu_since = 0;
        else if (!mpg.menu_since)
            mpg.menu_since = now ? now : 1;
        else if (now - mpg.menu_since >= MPG_MENU_WAIT_MS) {
            char why[256];
            if (mpg.net.cfg.role == MP_HOST && mp_players(&mpg.net) < 2) {
                /* the host starts the level with the first player who joins, so their cutscenes and scripts begin together */
                if (!mpg.waiting_said || now - mpg.waiting_said >= 30000) {
                    mpg.waiting_said = now ? now : 1;
                    mpg_say("waiting at the main menu for another player to join");
                }
                snprintf(why, sizeof why, "Waiting for another player to join (%d/%d, %s on %s%s%s). Don't choose anything "
                         "in the menu: the game starts by itself.", mp_players(&mpg.net), MP_MAX_PLAYERS,
                         mp_mode_name(mpg_mode()), mpg.net.cfg.level, mpg.net.psynet ? ", room " : "",
                         mpg.net.psynet ? mpg.net.cfg.room : "");
                mpg_notice(why);
            } else if (mpg.net.cfg.role == MP_HOST || mpg.net.slot >= 0) {
                mpg_menu_ready();
            } else if (mpg.net.refused) {
                snprintf(why, sizeof why, "the host %s refused this player: %s", mpg_host_text(),
                         mpg.net.refused == REFUSE_FULL ? "the game is full" :
                         mpg.net.refused == REFUSE_BUILD ? "it has another version of the launcher or the game" :
                         mpg.net.refused == REFUSE_MODS ? "it does not allow mods" :
                         "it plays another level");
                mpg_give_up(why);
                return;
            } else if (now - mpg.menu_since < MPG_GIVE_UP_MS) {
                snprintf(why, sizeof why, "Joining the host %s. Don't choose anything in the menu: the game starts "
                         "by itself.", mpg_host_text());
                mpg_notice(why);
            } else if (mpg.net.psynet && !strncmp(mpg.net.error, "PsyNet: ", 8) &&
                       strcmp(mpg.net.error, "PsyNet: UNSUPPORTED_GAME")) {
                /* the server refused outright (RATE_LIMIT, INVALID_ROOM, ERROR...): say so, not "no answer" */
                snprintf(why, sizeof why, "the PsyNet server refused to join room %s: %s", mpg.net.cfg.room, mpg.net.error + 8);
                mpg_give_up(why);
                return;
            } else if (mpg.net.psynet) {
                snprintf(why, sizeof why, "no answer from room %s in %u seconds: %s", mpg.net.cfg.room, MPG_GIVE_UP_MS / 1000u,
                         !strcmp(mpg.net.error, "PsyNet: UNSUPPORTED_GAME") ? "the PsyNet server doesn't take DCotE games" :
                         mpg.net.room_other_game ? "that code is another game's room. Check the code with the host" :
                         mpg.net.room_missing ? "the PsyNet server has no room with that code. Check the code, and that the "
                         "host's game is running" : "the host's game doesn't answer through the PsyNet server");
                mpg_give_up(why);
                return;
            } else {
                snprintf(why, sizeof why, "no answer from the host at %s in %u seconds. Check that the host's game is "
                         "running, that the address is right, and that the host's firewall lets the game use UDP port %d",
                         mpg.net.cfg.address, MPG_GIVE_UP_MS / 1000u, mpg.net.cfg.port);
                mpg_give_up(why);
                return;
            }
        }
    }
    slot = (int)mpg.ops.rd32(MPG_PLAYER_SLOT);
    player = slot >= 0 && slot < MPG_CHAR_COUNT ? mpg_char(slot) : 0;
    memset(&mine, 0, sizeof mine);
    if (player && (mpg.ops.rd32(player) & 0xFF) && mpg_position(player, &mine.pos) && mpg_placed(mine.pos)) {
        uint32_t dt = now - mpg.last_pos_time;
        if (mpg.last_pos_time && dt > 0 && dt < 500) {
            float k = 1000.0f / (float)dt;
            /* smoothed, because frames are uneven */
            mpg.vel.x = mpg.vel.x * 0.7f + (mine.pos.x - mpg.last_pos.x) * k * 0.3f;
            mpg.vel.y = mpg.vel.y * 0.7f + (mine.pos.y - mpg.last_pos.y) * k * 0.3f;
            mpg.vel.z = mpg.vel.z * 0.7f + (mine.pos.z - mpg.last_pos.z) * k * 0.3f;
        }
        mpg.last_pos = mine.pos;
        mpg.last_pos_time = now;
        /* standing: the position still changes a little from frame to frame; that isn't a speed to go on with */
        if (!mpg.moved_at || mpg_distance(mine.pos, mpg.still_from) > MPG_STILL_MOVE) {
            mpg.still_from = mine.pos;
            mpg.moved_at = now ? now : 1;
        } else if (now - mpg.moved_at >= MPG_STILL_MS) {
            mpg.vel.x = mpg.vel.y = mpg.vel.z = 0.0f;
        }
        mine.vel = mpg.vel;
        mine.time = now;
        {
            MpVec look;
            if (mpg.ops.view && mpg.ops.view(&look) && isfinite(look.x) && isfinite(look.y) && isfinite(look.z) &&
                fabsf(look.x) + fabsf(look.y) > 1e-3f) {
                mpg.yaw = atan2f(look.x, look.y);
                mpg.pitch = asinf(look.z > 1.0f ? 1.0f : look.z < -1.0f ? -1.0f : look.z);
            } else if (sqrtf(mine.vel.x * mine.vel.x + mine.vel.y * mine.vel.y) > MPG_FACE_SPEED) {
                mpg.yaw = atan2f(mine.vel.x, mine.vel.y);   /* without a camera: the way the player walks */
            }
            mine.yaw = mpg.yaw;
            mine.pitch = mpg.pitch;
        }
        if (sqrtf(mine.vel.x * mine.vel.x + mine.vel.y * mine.vel.y) > MPG_RUN)
            mine.flags |= MP_RUNNING;
        if (fabsf(mine.vel.z) > 80.0f)
            mine.flags |= MP_JUMPING;
        {
            uint32_t pd = mpg.ops.rd32(player + MPG_CHAR_DEATH);
            if (pd && (mpg.ops.rd32(pd) & 0xFF))
                mine.flags |= MP_DEAD;
        }
        here = 1;
    }
    /* a level that went away with the player in it: the player is in a level again once the next one is there */
    if (mpg.unloading) {
        if (!here)
            mpg.unload_here = 0;
        else if (mpg_unloaded(now))
            mpg.unloading = 0;
        else
            here = 0;
    }
    if (here && mpg.level_since) {
        mpg_check_level(now);
        here = !mpg.unloading;
    }
    if (here) {
        state = &mine;
        if (!mpg.level_since) {
            mpg.level_since = now ? now : 1;
            mpg_level_begins();
        }
        mpg.last_seen = now;
    } else if (mpg.level_since && now - mpg.last_seen > 1000) {
        /* no player for a second: a new level is loading, and its characters are new */
        mpg_new_level();
    }
    mp_update(&mpg.net, state, now);
    mpg_sync_rules_from_world(now);
    mpg_players(now);
    if (mpg.started)
        mpg_show(now);
    if (state)
        mpg_world(now);
    if (mpg.unloading)
        state = NULL;   /* the world found the level going away: nobody is made again in it */
    if (state)
        mpg_follow_level(now);
    mpg_progress(state ? player : 0, mine.pos, now);
    if (state) {
        mpg_events_frame(player, now);
        mpg_mirror_frame(player, now);
        mpg_world_commands_frame(now);
        mpg_friendly_fire(player, now);
        mpg_coop_enemies(now);
        mpg_match_frame(player, mine.pos, now);
    }
    mpg_write_status(now, state != NULL);
    if (state && now - mpg.last_log >= 5000) {
        mpg.last_log = now;
        mpg_say("%d players. Here %.0f %.0f %.0f, speed %.0f, looking at %.0f degrees, %.0f up", mp_players(&mpg.net),
                mine.pos.x, mine.pos.y, mine.pos.z, sqrtf(mine.vel.x * mine.vel.x + mine.vel.y * mine.vel.y),
                mine.yaw * 57.2958f, mine.pitch * 57.2958f);
        for (i = 0; i < MP_MAX_PLAYERS; i++) {
            MpState s;
            MpVec at;
            uint32_t c = mpg.remote[i].id >= 0 ? mpg_find(mpg.remote[i].id) : 0;
            if (i != mpg.net.slot && c && mpg_position(c, &at) && mp_remote(&mpg.net, i, now, &s)) {
                uint32_t actor = mpg.ops.rd32(c + MPG_CHAR_ACTOR);
                float facing = actor && (actor = mpg.ops.rd32(actor)) != 0 ? mpg.ops.rdf(actor + MPG_ACTOR_YAW) : 0.0f;
                MpPeer *p = &mpg.net.peers[i];
                MpRemote *r = &mpg.remote[i];
                mpg_say("  player %d's character at %.0f %.0f %.0f, %.0f from where that player is; faces %.0f degrees, "
                        "that player looks at %.0f. While that player stood it moved %.0f and turned %.0f degrees. "
                        "Longest wait for a state %u ms, %u times past the newest. %d stop orders", i, at.x, at.y, at.z,
                        mpg_distance(at, s.pos), mp_turn(0.0f, facing, 1.0f) * 57.2958f, s.yaw * 57.2958f, r->drift,
                        r->turned * 57.2958f, p->gap_max, p->ahead_count, r->stops);
                r->drift = r->turned = 0.0f;
                r->stops = 0;
                p->gap_max = 0;
                p->ahead_count = 0;
            }
        }
    }
    if (!state || now - mpg.level_since < MPG_SPAWN_MS)
        return;
    for (i = 0; i < MP_MAX_PLAYERS; i++) {
        MpState s;
        MpRemote *r = &mpg.remote[i];
        if (i == mpg.net.slot)
            continue;
        if (!mp_remote(&mpg.net, i, now, &s)) {
            if (r->id >= 0 && !mpg.net.peers[i].used) {
                if (mpg_find(r->id))
                    mpg.ops.deactivate(r->id);
                r->id = -1;
            }
            continue;
        }
        if (r->id < 0) {
            if (r->gone_at && mpg_find(r->gone_id) && now - r->gone_at < MPG_GONE_MAX_MS)
                continue;   /* the game still has the character that was taken out */
            if (r->gone_at && (int32_t)(now - r->retry) >= 0) {
                if (mpg_find(r->gone_id))
                    mpg_say("player %d: the old character is still there after %u seconds: making the new one anyway",
                            i, MPG_GONE_MAX_MS / 1000u);
                r->gone_at = 0;
            }
            if ((int32_t)(now - r->retry) >= 0 && mpg_placed(s.pos))
                mpg_spawn(i, s.pos, now);
        } else {
            mpg_drive(i, &s, now);
        }
    }
}

#endif
