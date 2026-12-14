// The glow around lamps (lamp_glow). The levels have a CORONA object on every lamp, with a size, a range and an intensity
// that scripts can switch off, but the PC version never draws them. The groups that the game registers are kept, and a glow
// is drawn right after each one in the scene. This is lamp_glow.h and corona_render.h of the Windows version.
#include "rt32.h"
#include "fixes.h"
#include <math.h>
#include <string.h>

void d3d9_enh_back_buffer(uint32_t *w, uint32_t *h);
uint32_t d3d9_frame(void);
extern int rt_draw_world;       // the pretransformed draws of this thread belong to the scene, not to the interface

#define G_CENTER      0x46DA90u   // thiscall (out): the center of a group
#define G_BOUNDS      0x46DF80u   // the bounds getter of the groups with a sphere at +5
#define G_DISPATCH    0x45F5E0u   // cdecl (renderer, pass, group, camera, binding, weights, amount)
#define G_VIEWPROJ    0x6F7010u   // float[16]: the camera of the scene
#define G_PORTAL      0x6B6944u   // int: -1 in the normal scene

enum { WARM, BLUE, RED };
typedef struct { uint32_t group, object; float size, range; int tint; uint32_t frame; } Group;
#define SLOTS 4096u
static Group groups[SLOTS];
static uint32_t ngroups;
static uint32_t corona;         // the CORONA object that the game sets up now
static uint32_t texture, texture_dev, scratch;
static int failed;

// The glow has no color of its own. The levels call these lamps BLUE_LIGHT_* and *_RED_*; node, size and range together
// belong to no other lamp.
static int tint_of(uint32_t node, float size, float range) {
    static const struct { uint16_t node; uint8_t size, range, tint; } lamps[] = {   // range in 1000 cm
        {30942, 5, 4, BLUE}, {30943, 5, 4, BLUE}, {30944, 5, 4, BLUE}, {30945, 5, 4, BLUE},
        {31411, 3, 4, BLUE}, {31412, 3, 4, BLUE}, {31413, 3, 4, BLUE}, {31414, 3, 4, BLUE},
        {31868, 3, 4, BLUE}, {31869, 3, 4, BLUE}, {31870, 3, 4, BLUE}, {31871, 3, 4, BLUE},
        {32263, 3, 4, BLUE}, {32264, 3, 4, BLUE}, {32265, 3, 4, BLUE}, {32266, 3, 4, BLUE},
        {30676, 6, 6, RED}, {30680, 6, 6, RED}, {31037, 6, 6, RED}, {31039, 6, 6, RED}, {31412, 6, 6, RED},
        {31950, 6, 6, RED}, {32037, 6, 6, RED}, {32275, 6, 6, RED}, {32334, 6, 6, RED}, {32740, 6, 6, RED},
        {32945, 6, 6, RED}, {33199, 6, 6, RED}, {33201, 6, 6, RED}, {33957, 6, 6, RED}, {34349, 6, 6, RED}};
    for (size_t i = 0; i < sizeof lamps / sizeof lamps[0]; i++)
        if (lamps[i].node == node && (float)lamps[i].size == size && (float)lamps[i].range * 1000.0f == range) return lamps[i].tint;
    return WARM;
}

// add: the CORONA object of a new group, or 0. The scene object tells a group from one that was freed at a level change
static Group *find(uint32_t group, uint32_t add) {
    uint32_t object = rd32(group + 0x34), slot = (group >> 4) & (SLOTS - 1);
    if (add && ngroups > SLOTS * 3 / 4) { memset(groups, 0, sizeof groups); ngroups = 0; }
    for (uint32_t k = 0; k < SLOTS; k++, slot = (slot + 1) & (SLOTS - 1)) {
        Group *g = &groups[slot];
        if (g->group && g->group != group) continue;
        if (add) {
            uint32_t size = rd32(add + 0x2C), range = rd32(add + 0x30), node = rd32(add + 0x40);
            if (!g->group) ngroups++;
            *g = (Group){.group = group, .object = object, .size = size ? rdf(size + 8) : 0.0f, .range = range ? rdf(range + 8) : 0.0f};
            g->tint = node ? tint_of(rd32(node + 8), g->size, g->range) : WARM;
        }
        return g->group && g->object == object ? g : NULL;
    }
    return NULL;
}

// 0x51E635: the CORONA object at esi gives its groups to the callback 0x51E560
void coc_corona(uint32_t object) { corona = object; }
// 0x51E560 (group, intensity): the start of the callback
void I_coc_corona_group(CPU *c) { if (corona && coc_cfg.glow) find(ARG(0), corona); }

typedef struct { float x, y, z, rhw; uint32_t color; float u, v; } Vertex;
typedef struct { Vertex halo[4], core[4]; int has_core; } Sprite;
typedef struct { uint32_t x, y, w, h; float zn, zf; } Viewport;

static int sprite_of(const Viewport *vp, const float *m, const float *p, const Group *g, float bounds, uint32_t intensity, Sprite *s) {
    static const uint32_t halos[] = {0xFFE8C4, 0x96BEFF, 0xFF6048}, cores[] = {0xFFF3DA, 0xCDE1FF, 0xFF9C84};
    float clip[4];
    for (int i = 0; i < 4; i++) clip[i] = p[0] * m[i] + p[1] * m[4 + i] + p[2] * m[8 + i] + m[12 + i];
    if (!(g->size > 0 && g->size <= 30 && g->range > 0 && g->range <= 50000 && clip[3] > 0 && clip[3] < g->range)) return 0;
    float depth = clip[2] / clip[3], h = (float)vp->h, w = (float)vp->w, left = (float)vp->x, top = (float)vp->y;
    if (!(depth > 0 && depth < 1)) return 0;
    float radius = h * sqrtf(m[1] * m[1] + m[5] * m[5] + m[9] * m[9]) * (g->size * 4.0f) / clip[3];
    // the lanterns at gates have size 6; smaller lamps (1.5 to 3) get a dimmer and tighter glow, so their glass stays visible
    float strength = fminf(fmaxf(g->size / 6.0f, 0.5f), 1.0f);
    radius = fminf(radius * (0.6f + 0.4f * strength), h * 0.16f);
    float x = left + w * (0.5f + 0.5f * clip[0] / clip[3]), y = top + h * (0.5f - 0.5f * clip[1] / clip[3]);
    if (!(radius >= 1 && x + radius >= left && x - radius < left + w && y + radius >= top && y - radius < top + h)) return 0;
    float fade = fminf(1.0f, (g->range - clip[3]) / (g->range * 0.25f));
    uint32_t alpha = (uint32_t)((float)(intensity < 255 ? intensity : 255) * fade * strength);
    if (!alpha) return 0;
    // the core moves toward the viewer by at most the radius of the lamp and 60 cm, so that the lamp doesn't cover it
    float forward = m[3] * m[3] + m[7] * m[7] + m[11] * m[11], core = depth;
    if (bounds > 0 && bounds < 200 && forward > 0.001f) {
        float per_unit = (m[2] * m[3] + m[6] * m[7] + m[10] * m[11]) / forward;
        float pull = fminf(fminf(bounds, 60.0f), clip[3] * 0.15f);
        core = (clip[2] - per_unit * pull) / (clip[3] - pull);
    }
    s->has_core = core > 0 && core < depth;
    for (int i = 0; i < 4; i++) {
        float u = (float)(i & 1), v = (float)(i >> 1), dx = (2 * u - 1) * radius, dy = (2 * v - 1) * radius;
        s->halo[i] = (Vertex){x + dx - 0.5f, y + dy - 0.5f, vp->zn + depth * (vp->zf - vp->zn), 1, (alpha * 3 / 8) << 24 | halos[g->tint], u, v};
        s->core[i] = (Vertex){x + dx * 0.65f - 0.5f, y + dy * 0.65f - 0.5f, vp->zn + core * (vp->zf - vp->zn), 1, (alpha * 7 / 8) << 24 | cores[g->tint], u, v};
    }
    return 1;
}

// a method of a Direct3D object, by its place in the interface
static uint32_t com(CPU *c, uint32_t obj, uint32_t method, int n, const uint32_t *args) {
    uint32_t a[12] = {obj};
    memcpy(a + 1, args, (size_t)n * 4);
    return guest_call(c, rd32(rd32(obj) + 4 * method), n + 1, a);
}
#define COM(obj, method, ...) com(c, obj, method, (int)(sizeof(uint32_t[]){__VA_ARGS__} / 4), (uint32_t[]){__VA_ARGS__})
#define FAILED(r) ((int32_t)(r) < 0)
enum { RELEASE = 2, DEV_CREATE_TEXTURE = 23, DEV_GET_TARGET = 38, DEV_GET_DEPTH = 40, DEV_GET_VIEWPORT = 48, DEV_SET_RS = 57,
       DEV_CREATE_BLOCK = 59, DEV_SET_TEXTURE = 65, DEV_SET_TSS = 67, DEV_SET_SAMPLER = 69, DEV_DRAW_UP = 83, DEV_SET_FVF = 89,
       DEV_SET_VS = 92, DEV_SET_PS = 107, SURFACE_DESC = 12, TEXTURE_LOCK = 19, TEXTURE_UNLOCK = 20, BLOCK_APPLY = 5 };

// the scene itself, not a shadow or the picture of a mirror
static int main_target(CPU *c, uint32_t dev) {
    uint32_t w, h, ok = 0;
    d3d9_enh_back_buffer(&w, &h);
    if (FAILED(COM(dev, DEV_GET_TARGET, 0, scratch))) return 0;
    uint32_t target = rd32(scratch);
    if (!target) return 0;
    if (!FAILED(COM(target, SURFACE_DESC, scratch + 16))) ok = rd32(scratch + 16 + 24) == w && rd32(scratch + 16 + 28) == h;
    com(c, target, RELEASE, 0, NULL);
    if (!ok || FAILED(COM(dev, DEV_GET_DEPTH, scratch)) || !rd32(scratch)) return 0;
    com(c, rd32(scratch), RELEASE, 0, NULL);
    return 1;
}

static int make_texture(CPU *c, uint32_t dev) {
    if (FAILED(COM(dev, DEV_CREATE_TEXTURE, 64, 64, 1, 0, 21 /* A8R8G8B8 */, 1 /* managed */, scratch, 0))) return 0;
    uint32_t t = rd32(scratch);
    if (FAILED(COM(t, TEXTURE_LOCK, 0, scratch, 0, 0))) { com(c, t, RELEASE, 0, NULL); return 0; }
    uint32_t pitch = rd32(scratch), bits = rd32(scratch + 4);
    for (uint32_t y = 0; y < 64; y++)
        for (uint32_t x = 0; x < 64; x++) {
            float dx = ((float)x - 31.5f) / 30.0f, dy = ((float)y - 31.5f) / 30.0f, f = fmaxf(1.0f - dx * dx - dy * dy, 0.0f);
            wr32(bits + y * pitch + x * 4, (uint32_t)(255.0f * f * f * f) << 24 | 0xFFFFFFu);
        }
    COM(t, TEXTURE_UNLOCK, 0);
    texture = t;
    texture_dev = dev;
    return 1;
}

static int draw(CPU *c, uint32_t dev, const Sprite *s) {
    static const uint16_t states[][3] = {   // method, state, value (the samplers and stages: stage 0)
        {DEV_SET_TSS, 11, 0}, {DEV_SET_TSS, 24, 0}, {DEV_SET_TSS, 1, 4}, {DEV_SET_TSS, 2, 2}, {DEV_SET_TSS, 3, 0},   // color: texture x vertex
        {DEV_SET_TSS, 4, 4}, {DEV_SET_TSS, 5, 2}, {DEV_SET_TSS, 6, 0}, {DEV_SET_TSS, 28, 1},                        // alpha: the same
        {DEV_SET_SAMPLER, 6, 2}, {DEV_SET_SAMPLER, 5, 2}, {DEV_SET_SAMPLER, 7, 0}, {DEV_SET_SAMPLER, 1, 3}, {DEV_SET_SAMPLER, 2, 3}, {DEV_SET_SAMPLER, 11, 0},
        {DEV_SET_RS, 7, 1}, {DEV_SET_RS, 14, 0}, {DEV_SET_RS, 23, 4},        // depth test, no depth write, less or equal
        {DEV_SET_RS, 27, 1}, {DEV_SET_RS, 171, 1}, {DEV_SET_RS, 19, 5}, {DEV_SET_RS, 20, 2},   // added by its alpha
        {DEV_SET_RS, 15, 0}, {DEV_SET_RS, 52, 0}, {DEV_SET_RS, 28, 0}, {DEV_SET_RS, 22, 1}, {DEV_SET_RS, 8, 3},   // no alpha test, stencil, fog, culling
        {DEV_SET_RS, 206, 0}, {DEV_SET_RS, 168, 7}, {DEV_SET_RS, 195, 0}, {DEV_SET_RS, 175, 0}};   // color only, no depth bias
    if (FAILED(COM(dev, DEV_CREATE_BLOCK, 1 /* all */, scratch))) return 0;
    uint32_t block = rd32(scratch), bad = 0;
    bad |= COM(dev, DEV_SET_VS, 0) | COM(dev, DEV_SET_PS, 0) | COM(dev, DEV_SET_FVF, 0x144 /* XYZRHW, DIFFUSE, TEX1 */);
    bad |= COM(dev, DEV_SET_TEXTURE, 0, texture);
    for (size_t i = 0; i < sizeof states / sizeof states[0]; i++)
        bad |= states[i][0] == DEV_SET_RS ? COM(dev, DEV_SET_RS, states[i][1], states[i][2]) : COM(dev, states[i][0], 0, states[i][1], states[i][2]);
    bad |= COM(dev, DEV_SET_TSS, 1, 1, 1) | COM(dev, DEV_SET_TSS, 1, 4, 1);   // one stage
    memcpy(G2H(scratch + 64), s->halo, sizeof s->halo + sizeof s->core);
    if (!FAILED(bad)) {
        rt_draw_world = 1;
        bad |= COM(dev, DEV_DRAW_UP, 5 /* strip */, 2, scratch + 64, sizeof(Vertex));
        if (s->has_core) bad |= COM(dev, DEV_DRAW_UP, 5, 2, scratch + 64 + (uint32_t)sizeof s->halo, sizeof(Vertex));
        rt_draw_world = 0;
    }
    bad |= com(c, block, BLOCK_APPLY, 0, NULL);
    com(c, block, RELEASE, 0, NULL);
    return !FAILED(bad);
}

static void glow(CPU *c, uint32_t dev, Group *g, uint32_t intensity) {
    uint32_t vt = rd32(g->group), frame = d3d9_frame() + 1;
    if (failed || g->frame == frame || !dev || rd32(vt + 8) != G_CENTER) return;
    if (!scratch && !(scratch = gcalloc(1, 512))) { failed = 1; return; }
    Viewport vp;
    Sprite s;
    float p[3], m[16];
    if (!main_target(c, dev) || FAILED(COM(dev, DEV_GET_VIEWPORT, scratch))) return;
    memcpy(&vp, G2H(scratch), sizeof vp);
    c->ecx = g->group;
    guest_call(c, G_CENTER, 1, &scratch);
    for (uint32_t i = 0; i < 3; i++) p[i] = rdf(scratch + 4 * i);
    memcpy(m, G2H(G_VIEWPROJ), sizeof m);
    if (!sprite_of(&vp, m, p, g, rd32(vt + 4) == G_BOUNDS ? rdf(g->group + 0x11) : 0.0f, intensity, &s)) return;
    if (((texture && texture_dev == dev) || make_texture(c, dev)) && draw(c, dev, &s)) g->frame = frame;
    else { failed = 1; rt_log("[glow] not drawn: Direct3D refused it"); }
}

// 0x46DE6E (call 0x45F5E0): a group is drawn. The patch pushed the return address
void I_coc_scene_group(CPU *c) {
    uint32_t renderer = ARG(0), pass = ARG(1), group = ARG(2);
    Group *g = NULL;
    if (coc_cfg.glow && ngroups && rd32(G_PORTAL) == 0xFFFFFFFFu && (pass == 1 || pass == 2) && (rd8(group + 0x2F) & 3) == 1 &&
        (rd8(group + 0x30) & 1) && (rd8(group + 0x39) & 0x3F))
        g = find(group, 0);
    call_ind(c, G_DISPATCH);
    if (!g) return;
    CPU keep = *c;
    glow(c, rd32(renderer + 0x68), g, (rd8(group + 0x39) & 0x3Fu) * 4u);
    *c = keep;
}
