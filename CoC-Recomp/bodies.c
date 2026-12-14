// How long bodies stay (body_fade_seconds). The death animation and the scripts fade a body with the same blend
// controller, and the registry of the characters removes the bodies of a fight on a timer of its own. The body stays in
// the scene until its fade here is complete. This is body_fade.h of the Windows version.
#include "rt32.h"
#include "fixes.h"
#include <string.h>

#define G_CLOCK      0x8A6788u   // float: the game clock
#define G_REGISTRY   0x8AAE10u   // the registry of the characters
#define G_LOOKUP     0x478940u   // cdecl (name) -> the character
#define G_AT_INDEX   0x5C9BB0u   // thiscall (index) -> the character
#define G_BLEND      0x4CB480u   // thiscall (name, opacity, seconds)
#define G_UPDATE     0x4CB3E0u   // thiscall ()
#define G_RESET      0x4CB620u   // thiscall ()
#define G_ACTOR      0x596610u   // thiscall ()
#define G_ANIMATION  0x59B1D0u   // thiscall (character)
#define G_SCRIPT     0x59B210u   // thiscall (character) -> float
#define G_DEACTIVATE 0x5C99F0u   // thiscall (index) -> byte

typedef struct {
    uint32_t actor, serial;
    char name[64];
    float fade_at, cleanup_at;
    int scripted, fading, finished, deferred, cleanup_index;
} Body;
static Body bodies[64];
#define NBODIES (sizeof bodies / sizeof bodies[0])

// A call of a game function that keeps the registers of the caller. The x87 result stays for a float function.
static uint32_t call(CPU *c, uint32_t fn, uint32_t self, int n, const uint32_t *a, double *st0) {
    CPU keep = *c;
    c->ecx = self;
    uint32_t r = guest_call(c, fn, n, a);
    if (st0) *st0 = c->st[c->top];
    *c = keep;
    return r;
}
static uint32_t lookup(CPU *c, uint32_t name) { return call(c, G_LOOKUP, 0, 1, &name, NULL); }
static uint32_t at_index(CPU *c, uint32_t registry, int index) { uint32_t i = (uint32_t)index; return call(c, G_AT_INDEX, registry, 1, &i, NULL); }
static uint32_t serial_of(uint32_t actor) { return rd32(actor + 0x44); }
// a normal death has the time of death at +0x10; a scripted one can play the same animation without it
static uint32_t death_state(uint32_t actor) { return rd32(actor + 0x1A0); }

static Body *queue_body(CPU *c, uint32_t actor, int scripted, const char *reason) {
    Body *empty = NULL;
    if (!actor) return NULL;
    const char *name = (const char *)G2H(actor + 1);
    size_t len = strnlen(name, sizeof bodies[0].name);
    if (!len || len >= sizeof bodies[0].name || lookup(c, actor + 1) != actor) return NULL;
    uint32_t serial = serial_of(actor);
    for (size_t i = 0; i < NBODIES; i++) {
        if (bodies[i].actor == actor && bodies[i].serial == serial) { bodies[i].scripted |= scripted; return &bodies[i]; }
        if (!bodies[i].actor && !empty) empty = &bodies[i];
    }
    if (!empty) return NULL;
    float start = rdf(G_CLOCK);
    uint32_t state = scripted ? 0 : death_state(actor);
    if (state && rd8(state)) {
        float died = rdf(state + 0x10);
        if (died >= 0.0f && died <= start) start = died;
    }
    memset(empty, 0, sizeof *empty);
    empty->actor = actor;
    empty->serial = serial;
    memcpy(empty->name, name, len + 1);
    empty->fade_at = start + (float)coc_cfg.body_fade;
    empty->scripted = scripted;
    empty->cleanup_index = -1;
    rt_log("[bodies] holding %s (%s)", empty->name, reason);
    return empty;
}

// The hooks take the place of a call: the patch pushes the return address first, and the hook removes it and the
// arguments as the game function does.
#define DONE(n) (c->esp += 4u + 4u * (n))

// 0x59BC05: the fade after the death animation
void I_coc_body_animation(CPU *c) {
    uint32_t actor = ARG(0);
    if (coc_cfg.body_fade == -1 || !queue_body(c, actor, 0, "death animation")) call(c, G_ANIMATION, c->ecx, 1, &actor, NULL);
    DONE(1);
}
// 0x5BC86E: the fade that a script starts; the result is the time that the script waits
void I_coc_body_script(CPU *c) {
    uint32_t actor = ARG(0);
    double seconds = 5.0;
    if (coc_cfg.body_fade == -1 || !queue_body(c, actor, 1, "scripted fade")) call(c, G_SCRIPT, c->ecx, 1, &actor, &seconds);
    FPUSH(c, seconds);
    DONE(1);
}
// 0x5B575B: the script removes the character
void I_coc_body_deactivate(CPU *c) {
    uint32_t index = ARG(0), registry = c->ecx, r = 0;
    uint32_t actor = coc_cfg.body_fade != -1 && (int32_t)index >= 0 ? at_index(c, registry, (int)index) : 0;
    int held = 0;
    for (size_t i = 0; actor && i < NBODIES; i++)
        if (bodies[i].scripted && !bodies[i].finished && bodies[i].actor == actor && bodies[i].serial == serial_of(actor)) {
            bodies[i].cleanup_index = (int)index;
            held = 1;
            break;
        }
    r = held ? 1u : call(c, G_DEACTIVATE, registry, 1, &index, NULL);
    c->eax = r;
    DONE(1);
}
// 0x5CA12F: the update of a character; its flag +0x4C tells the registry to remove it
void I_coc_body_actor(CPU *c) {
    uint32_t actor = c->ecx;
    uint8_t removing = rd8(actor + 0x4C);
    call(c, G_ACTOR, actor, 0, NULL, NULL);
    if (coc_cfg.body_fade != -1 && !removing && rd8(actor + 0x4C)) {
        uint32_t state = death_state(actor);
        Body *b = state && rd8(state) ? queue_body(c, actor, 0, "combat cleanup") : NULL;
        if (b && !b->finished) {
            wr8(actor + 0x4C, 0);
            if (!b->deferred) { b->deferred = 1; rt_log("[bodies] deferred the removal of %s", b->name); }
        }
    }
    DONE(0);
}
// 0x4B3402: the update of the blend controller
void I_coc_body_update(CPU *c) {
    uint32_t controller = c->ecx;
    call(c, G_UPDATE, controller, 0, NULL, NULL);
    float now = rdf(G_CLOCK);
    for (size_t i = 0; coc_cfg.body_fade != -1 && i < NBODIES; i++) {
        Body *b = &bodies[i];
        if (!b->actor) continue;
        uint32_t name = gstrdup(b->name);
        if (!name) rt_fatal("[bodies] out of guest memory");
        uint32_t actor = lookup(c, name);
        if (!actor || actor != b->actor || serial_of(actor) != b->serial) b->actor = 0;
        else if (b->finished || coc_cfg.body_fade == 0 || now < b->fade_at) { }
        else if (!b->fading) {
            uint32_t slot = 0;
            while (slot < 16 && rd8(controller + 0x54 + slot * 0x54)) slot++;   // the controller has sixteen slots
            if (slot < 16) {
                const float zero = 0.0f, five = 5.0f;
                uint32_t a[3] = {name, 0, 0};
                memcpy(&a[1], &zero, 4); memcpy(&a[2], &five, 4);
                call(c, G_BLEND, controller, 3, a, NULL);
                b->fading = 1;
                b->cleanup_at = now + 5.0f;
                rt_log("[bodies] fading %s", b->name);
            }
        } else if (now >= b->cleanup_at) {
            // the record stays until the character leaves the registry, so the same death is not held again
            b->finished = 1;
            if (b->cleanup_index >= 0 && at_index(c, G_REGISTRY, b->cleanup_index) == actor) {
                uint32_t index = (uint32_t)b->cleanup_index;
                call(c, G_DEACTIVATE, G_REGISTRY, 1, &index, NULL);
            }
        }
        gfree(name);
    }
    DONE(0);
}
// 0x58DD0C and 0x58DE6E: a new level
void I_coc_body_reset(CPU *c) {
    memset(bodies, 0, sizeof bodies);
    call(c, G_RESET, c->ecx, 0, NULL, NULL);
    DONE(0);
}
