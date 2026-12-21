/* The multiplayer preview on macOS and Linux: connects mp_game.h (the same file as in DCotE-Launcher's
 * src/multiplayer) to the converted game. The Windows game hook does the same with the same addresses. */
#include "rt32.h"
#include "multiplayer.h"
#include "mp_game.h"

#include <time.h>
#include <unistd.h>

#define MP_REGISTRY 0x008AAE10u

static uint32_t point;

static uint32_t now_ms(void) { return (uint32_t)(rt_clock_ns() / 1000000u); }
static uint32_t m_rd32(uint32_t at) { return at ? rd32(at) : 0; }
static float m_rdf(uint32_t at) { return at ? rdf(at) : 0.0f; }
static void m_wrf(uint32_t at, float v) { wrf(at, v); }

/* a thiscall of the game: this in ecx, arguments on the stack */
static uint32_t call_this(uint32_t fn, uint32_t self, int n, const uint32_t *args)
{
    CPU *c = rt_cpu();
    CPU saved = *c;
    c->ecx = self;
    uint32_t r = guest_call(c, fn, n, args);
    *c = saved;
    return r;
}

/* the game keeps the strings it is given: copies in game memory that are never freed */
static void m_create_model(const char *name, int type, int variant)
{
    uint32_t args[] = { gstrdup(name), (uint32_t)type, (uint32_t)variant };
    if (args[0]) call_this(0x005C9BF0u, MP_REGISTRY, 3, args);
}
static int32_t m_add_character(const char *name, const char *script, const char *model)
{
    uint32_t args[] = { 0, gstrdup(name), gstrdup(script), gstrdup(model) };
    if (!args[1] || !args[2] || !args[3]) return -1;
    return (int32_t)call_this(0x005C9B20u, MP_REGISTRY, 4, args);
}
static void m_activate(int32_t id) { uint32_t a[] = { (uint32_t)id }; call_this(0x005C9960u, MP_REGISTRY, 1, a); }
static void m_deactivate(int32_t id) { uint32_t a[] = { (uint32_t)id }; call_this(0x005C99F0u, MP_REGISTRY, 1, a); }
static void m_move_to(uint32_t mover, uint32_t at, int run)
{
    uint32_t args[] = { at, run ? 1u : 0u, 0, 0, 0, 0, 1 };   // as MoveToPositionWithoutSuspend, no script context
    call_this(0x005BD970u, mover, 7, args);
}
static void m_teleport(uint32_t mover, uint32_t at) { uint32_t a[] = { at }; call_this(0x005BD5F0u, mover, 1, a); }

/* Match the PlayerTeleportXb script path and keep the player's current camera rotation. */
static int m_teleport_player(uint32_t at)
{
    uint32_t camera = call_this(0x00540EC0u, 0, 0, NULL);
    uint32_t rotation = camera ? call_this(0x0045D130u, camera, 0, NULL) : 0;
    if (!rotation)
        return 0;
    uint32_t args[] = { rd32(rotation), rd32(rotation + 4), rd32(rotation + 8), rd32(rotation + 12), at, 0 };
    call_this(0x005F2AA0u, 0, 6, args);
    return 1;
}
static void m_start_level(const char *level)
{
    CPU *c = rt_cpu();
    CPU saved = *c;
    uint32_t game = guest_call(c, 0x0040FED0u, 0, NULL);
    *c = saved;
    uint32_t args[] = { gstrdup(level) };   // as the game's level select (menu action 2): start the level by name
    if (game && args[0]) call_this(0x0040EA10u, game, 1, args);
}
static void m_log(const char *text) { rt_log("[multiplayer] %s", text); }

// a joining player can't play together: the reason in an alert, then the end of the game (at the main menu: nothing is lost)
static void m_fail(const char *text)
{
    rt_log("[multiplayer] %s", text);
    rt_fatal_alert(text);
    _exit(0);
}
/* WM_ACTIVATEAPP (active) to the game's window procedure, with the game's window (0x6C8040 +4) */
// where the camera looks: the camera (0x540EC0, a static at 0x7AB310) turns its forward axis (0x53E030)
static int m_view(MpVec *dir)
{
    CPU *c = rt_cpu();
    CPU saved = *c;
    uint32_t camera = guest_call(c, 0x00540EC0u, 0, NULL);
    *c = saved;
    uint32_t f = camera ? call_this(0x0053E030u, camera, 0, NULL) : 0;
    if (!f) return 0;
    dir->x = rdf(f);
    dir->y = rdf(f + 4);
    dir->z = rdf(f + 8);
    return 1;
}

// as the script function Kill (0x5B8620): CoCCharacterDeath on the character's death state
static void m_kill(uint32_t character)
{
    uint32_t death = m_rd32(character + MPG_CHAR_DEATH);
    uint32_t args[] = { character };
    if (death) call_this(0x0059B240u, death, 1, args);
}

// as SetDoorOpen (0x5F5D30): the door's +0x50 opens it, +0x54 closes it; no script waits for it
static void m_door(uint32_t door, int open)
{
    uint32_t vtable = m_rd32(door), fn = vtable ? m_rd32(vtable + (open ? 0x50u : 0x54u)) : 0;
    uint32_t args[] = { 1u, 0u };
    if (fn) call_this(fn, door, 2, args);
}

static void m_lock(uint32_t door, int locked)
{
    call_this(locked ? 0x004FDD10u : 0x004FDD20u, door, 0, NULL);
}

static int m_inventory(const char *name, int change)
{
    uint32_t inv = call_this(0x0042ADD0u, 0, 0, NULL), text = gstrdup(name);
    if (!inv || !text)
        return -1;
    uint32_t id = call_this(0x0042B320u, inv, 1, &text);
    gfree(text);
    if (id >= 64)
        return -1;
    uint32_t args[] = { id, 1, 1 };
    if (change > 0)
        call_this(0x0042A090u, inv, 3, args);
    else if (change < 0)
        call_this(0x0042A370u, inv, 1, args);
    return call_this(0x0042A020u, inv, 1, args) != 0;
}

static int m_hide_pickup(const char *name)
{
    uint32_t objects = call_this(0x004FD170u, 0, 0, NULL), args[] = { gstrdup(name), 0x12 };
    if (!objects || !args[0])
        return 0;
    uint32_t pickup = call_this(0x004FA810u, objects, 2, args);
    gfree(args[0]);
    if (!pickup || !rd32(pickup + 0x5C))
        return 0;
    uint32_t off = 0;
    call_this(0x0051A890u, pickup, 1, &off);
    return 1;
}

static int m_run_script(const char *path)
{
    uint32_t scripts = call_this(0x00489BB0u, 0, 0, NULL), text = gstrdup(path);
    if (!scripts || !text)
        return 0;
    uint32_t started = call_this(0x004895A0u, scripts, 1, &text);
    gfree(text);
    return started != 0;
}

/* A level script's global number (D_SetGlobalInt): 0x488F00 on the scripts (0x489BB0), not the lasting store.
   It asserts when the level's number store isn't made yet, so that is checked first. */
static int m_global_int(const char *name, int32_t *value)
{
    uint32_t scripts = call_this(0x00489BB0u, 0, 0, NULL);
    *value = 0;
    if (!scripts || !rd32(scripts + 0x11ECu + 4))
        return 0;
    uint32_t args[] = { gstrdup(name), gmalloc(4), 0 };
    int found = 0;
    if (args[0] && args[1]) {
        wr32(args[1], 0);
        found = (call_this(0x00488F00u, scripts, 3, args) & 0xFF) != 0;
        *value = (int32_t)rd32(args[1]);
    }
    if (args[0]) gfree(args[0]);
    if (args[1]) gfree(args[1]);
    return found;
}

/* The difficulty (1 easy to 4 mythos) where the main menu's difficulty screen puts it: +0x668 of 0x4B1B80's object */
static void m_set_difficulty(int level)
{
    uint32_t settings = call_this(0x004B1B80u, 0, 0, NULL);
    if (settings)
        wr32(settings + 0x668u, (uint32_t)level);
}

/* A hit on this game's player, as PlayerApplyDamage makes it: 0x24 bytes of damage (+0 where, 2 the torso; +4 the part
   of full health; +0x10 the kind, 1 a bullet) to 0x580C90 on the wound manager (0x580730) */
static void m_hurt_player(float part)
{
    uint32_t wounds = call_this(0x00580730u, 0, 0, NULL), damage, bits, i;
    if (!wounds || !(damage = gmalloc(0x24)))
        return;
    for (i = 0; i < 0x24; i += 4)
        wr32(damage + i, 0);
    memcpy(&bits, &part, 4);
    wr32(damage, 2);
    wr32(damage + 4, bits);
    wr32(damage + 0x10, 1);
    call_this(0x00580C90u, wounds, 1, &damage);
    gfree(damage);
}

static int m_catchup_pressed(void)
{
    extern uint8_t rt_keys[256];
    return rt_keys[0x79] != 0;   /* F10 */
}

static void m_scene_object(int type, const char *name)
{
    uint32_t objects = call_this(0x004FD170u, 0, 0, NULL), args[] = { gstrdup(name), (uint32_t)type };
    if (!objects || !args[0])
        return;
    uint32_t object = call_this(0x004FA810u, objects, 2, args), off = 0;
    gfree(args[0]);
    if (!object)
        return;
    if (type == MPG_SCENE_PLANAR)
        call_this(0x0050DEC0u, object, 1, &off);
    else if (type == MPG_SCENE_ANIMATION)
        call_this(0x00516AC0u, object, 0, NULL);
    else if (type == MPG_SCENE_STATIC && rd32(object + 0x2C) && rd32(object + 0x30)) {
        call_this(0x00510F50u, object, 1, &off);
        call_this(0x00510F30u, object, 1, &off);
    }
}

/* the level's object of this type and name: 0x4FA810 on the level's objects (0x4FD170), as m_hide_pickup finds one */
static uint32_t m_find_object(int type, const char *name)
{
    uint32_t objects = call_this(0x004FD170u, 0, 0, NULL), args[] = { gstrdup(name), (uint32_t)type };
    if (!objects || !args[0])
        return 0;
    uint32_t object = call_this(0x004FA810u, objects, 2, args);
    gfree(args[0]);
    return object;
}

static void m_wake(void)
{
    CPU *c = rt_cpu();
    CPU saved = *c;
    uint32_t args[] = { rd32(0x006C8044u), 0x1Cu, 1u, 0u };
    if (args[0]) guest_call(c, 0x00406910u, 4, args);
    *c = saved;
}

void rt_cocoa_notice(const char *text);   // cocoa32.m: over the picture; host_sdl.c: in the window's title

/* The line the session shows (who joins and leaves, a host that doesn't answer, the main menu's wait) */
static void m_notice(const char *text) { rt_cocoa_notice(text); }

/* Calls a script function as a level script would (#230): a context of its own, where only the stack (+0xC, its
   count at +0x8C) is read, with values from the scripts' own (0x5AE060 gives one, 0x5B16E0 copies a name into their
   strings, 0x5AE0F0 takes the result back). The call goes through the dispatcher's patch, which leaves it alone. */
#define MP_VM_VALUES 0x008AA554u
static int m_vm_call(uint32_t id, const char *name, int count, const int32_t *numbers)
{
    static uint32_t scratch;   /* 0x000 the context, 0x100 the name, 0x180 a value to copy from */
    size_t len = name ? strlen(name) : 0;
    uint32_t value, result, args[2];
    int k, first = name ? 0 : 1;   /* no name: the numbers only */
    if (count < 0 || count > 4 || len >= 0x80)
        return 0;
    if (!scratch && !(scratch = gcalloc(1, 0x200)))
        return 0;
    for (k = 0; k < 0x100; k += 4)
        wr32(scratch + (uint32_t)k, 0);
    for (k = 0; name && k <= (int)len; k++)
        wr8(scratch + 0x100u + (uint32_t)k, (uint8_t)name[k]);
    for (k = first; k <= count; k++) {
        value = call_this(0x005AE060u, MP_VM_VALUES, 0, NULL);
        if (!value)
            return 0;
        wr8(scratch + 0x180u, k ? 2 : 3);
        wr32(scratch + 0x181u, k ? (uint32_t)numbers[k - 1] : scratch + 0x100u);
        args[0] = scratch + 0x180u;
        call_this(0x005B16E0u, value, 1, args);
        wr32(scratch + 0xCu + 4u * (uint32_t)(k - first), value);
    }
    wr32(scratch + 0x8Cu, (uint32_t)(count + 1 - first));
    args[0] = id;
    args[1] = scratch;
    result = call_this(0x00608BC0u, 0, 2, args);
    if (result)
        call_this(0x005AE0F0u, MP_VM_VALUES, 1, &result);
    return 1;
}

int coc_mp_configure(void)
{
    char path[1100], why[160] = "";
    MpConfig cfg;
    MpGameOps ops = { m_rd32, m_rdf, m_wrf, 0, m_create_model, m_add_character, m_activate, m_deactivate,
                      m_move_to, m_teleport, m_start_level, m_log, m_wake, m_fail, m_view, m_kill, m_door,
                      m_lock, m_inventory, m_hide_pickup, m_run_script, m_catchup_pressed, m_scene_object, m_teleport_player,
                      m_find_object, m_notice, m_global_int, m_set_difficulty, m_hurt_player, m_vm_call };
    snprintf(path, sizeof path, "%s/multiplayer-session.txt", rt_game_dir);
    int found = mpg_read_session(path, &cfg, why, sizeof why);
    if (!found) return 0;
    snprintf(path, sizeof path, "%s/multiplayer.log", rt_game_dir);
    mpg_open_log(path);
    snprintf(path, sizeof path, "%s/multiplayer-status.txt", rt_game_dir);
    if (found < 0) {
        FILE *f = fopen(path, "w");
        mpg_say("not started: %s", why);
        if (f) { fprintf(f, "state=failed\nreason=%s\n", why); fclose(f); }
        return 0;
    }
    point = gmalloc(16);
    ops.point = point;
    if (!point || !mpg_begin(&ops, &cfg)) {
        FILE *f = fopen(path, "w");
        if (f) { fprintf(f, "state=failed\nreason=%s\n", point ? mpg.net.error : "no memory"); fclose(f); }
        return 0;
    }
    snprintf(mpg.status_path, sizeof mpg.status_path, "%s", path);
    rt_log("[multiplayer] %s as %s, level %s", cfg.role == MP_HOST ? "hosting" : "joining", cfg.name, cfg.level);
    return 1;
}

int coc_mp_active(void)
{
    return mpg.on;
}

// 0x565BC0 (count, lasting): a level sets its pools' sizes (its StaticPools). In a session they get room for the other
// players' characters: 01 House's 96 animation players ran out in a busy scene, and the game crashed (mpg_pool_size).
void I_coc_pool_size(CPU *c)
{
    uint32_t count = (uint32_t)ARG(0), size = mpg_pool_size(count, ARG(1) != 0);
    if (size != count) {
        wr32(c->esp + 4, size);
        rt_log("[multiplayer] a level's animation pool: %u places, %u in this session", count, size);
    }
}

// copies a string of guest memory, up to size - 1 bytes; 0 if it has no end there
static int mp_guest_string(uint32_t at, char *out, size_t size)
{
    size_t i;
    if (!at)
        return 0;
    for (i = 0; i + 1 < size; i++) {
        out[i] = (char)rd8(at + (uint32_t)i);
        if (!out[i])
            return 1;
    }
    return 0;
}

// 0x5C9B20 (player, name, script, model): the registry's AddCharacter. Co-op enemies keep what a level adds, to make a
// second of each enemy (#203, mpg_character_added).
void I_coc_add_character(CPU *c)
{
    char name[64], script[260], model[64];
    if (!mpg.on)
        return;
    if (mp_guest_string((uint32_t)ARG(1), name, sizeof name) && mp_guest_string((uint32_t)ARG(2), script, sizeof script) &&
        mp_guest_string((uint32_t)ARG(3), model, sizeof model))
        mpg_character_added((int)(ARG(0) & 0xFF), name, script, model);
}

// argument i of a call's n: a value (a type byte, then 4 bytes) on the context's stack, the last argument on top
static uint32_t mp_vm_arg(uint32_t ctx, int n, int i, int type)
{
    uint32_t count = rd32(ctx + 0x8Cu), value;
    if (count < (uint32_t)n || count > 32)
        return 0;
    value = rd32(ctx + 0xCu + 4u * (count - (uint32_t)n + (uint32_t)i));
    return value && rd8(value) == type ? value : 0;
}

// 0x608BC0 (number, script context): the script functions' dispatcher. The ones that set an object's state are shared
// in every player's game (#230, mpg_world_command).
/* the dispatcher's hook did the call itself (a muted one, #231): the patch returns */
static _Thread_local int mp_handled;
int coc_mp_handled(void) { return mp_handled; }

/* a player-only call of a mirrored script (#231): its arguments come off the stack and are freed, as the function
   would have, and the result is a new value of 0 (1.0 for a float); the dispatcher returns it (cdecl: the caller takes
   the arguments off) */
static void mp_vm_mute(CPU *c, uint32_t ctx, int row)
{
    uint32_t count = rd32(ctx + 0x8Cu), k, result;
    float one = 1.0f;
    for (k = 0; k < mpg_muted[row].args && count > 0 && count <= 32; k++) {
        uint32_t value = rd32(ctx + 0xCu + 4u * (count - 1));
        count--;
        wr32(ctx + 0x8Cu, count);
        if (value) call_this(0x005AE0F0u, 0x008AA554u, 1, &value);
    }
    result = call_this(0x005AE060u, 0x008AA554u, 0, NULL);
    if (result) {
        uint32_t bits;
        memcpy(&bits, &one, 4);
        wr8(result, mpg_muted[row].real ? 1 : 2);
        wr32(result + 1, mpg_muted[row].real ? bits : 0);
    }
    c->eax = result;
    c->esp += 4;
    mp_handled = 1;
}

void I_coc_vm_dispatch(CPU *c)
{
    char name[MP_KEY], script[260];
    uint32_t id = (uint32_t)ARG(0), ctx = (uint32_t)ARG(1), text, a, b, so;
    int shape, n, row;
    mp_handled = 0;
    if (mpg.on && ctx) {
        so = rd32(ctx + 0xBCu);
        row = mpg_vm_muted(id, so && mp_guest_string(so, script, sizeof script) ? script : NULL);
        if (row >= 0) {
            mp_vm_mute(c, ctx, row);
            return;
        }
    }
    if (!mpg.on || mpg.wc_applying || !ctx || !(shape = mpg_world_command_shape(id)))
        return;
    if (shape == MPG_WC_NUMBERS) {
        /* (number, number) and no name: a journal entry (#232) */
        a = mp_vm_arg(ctx, 2, 0, 2);
        b = mp_vm_arg(ctx, 2, 1, 2);
        if (!a || !b)
            return;
        so = rd32(ctx + 0xBCu);
        mpg_world_command(id, so && mp_guest_string(so, script, sizeof script) ? script : NULL, "#", (int32_t)rd32(a + 1),
                          (int32_t)rd32(b + 1), now_ms());
        return;
    }
    n = shape == MPG_WC_NAME_TWO ? 3 : 2;
    text = mp_vm_arg(ctx, n, 0, 3);
    a = mp_vm_arg(ctx, n, 1, 2);
    b = n == 3 ? mp_vm_arg(ctx, n, 2, 2) : a;
    if (!text || !a || !b || !mp_guest_string(rd32(text + 1), name, sizeof name))
        return;
    so = rd32(ctx + 0xBCu);
    mpg_world_command(id, so && mp_guest_string(so, script, sizeof script) ? script : NULL, name, (int32_t)rd32(a + 1),
                      (int32_t)rd32(b + 1), now_ms());
}

/* 0x4895A0: the game starts a level script (thiscall (path)); one a level object starts (0x504F50, a trigger walked
   into) may be played in every game (#231) */
void I_coc_game_script(CPU *c)
{
    char path[260];
    uint32_t text = (uint32_t)ARG(0);
    if (mpg.on && rd32(c->esp) == MPG_HOOK_RETURN && text && mp_guest_string(text, path, sizeof path))
        mpg_hook_script(path, now_ms());
}

void coc_mp_frame(void)
{
    if (mpg.on) mpg_frame(now_ms());
}

void coc_mp_level_file(const char *path)
{
    mpg_level_file(path);
}
