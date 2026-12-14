// The lighting of the Xbox version (xbox_lighting, character_lighting, character_specular). Adapted from CoCFix by Peter
// Lockett (cerwym), MIT; this is xbox_lighting.h of the Windows version. The game uses the same bytecode for different
// materials, so a pixel shader is known by the file that the game opened last, and its bytecode must be the game's own.
#include "rt32.h"
#include "fixes.h"
#include "lighting_shaders.h"
#include <dirent.h>
#include <string.h>
#include <strings.h>

extern const uint32_t *(*rt_shader_replace)(int ps, const uint32_t *tok, size_t n, size_t *out_n);

enum { LMAP, LMAP_DETAIL, SKIN, SKIN_DAMAGE, SKIN_SPEC, SKIN_SPEC_DAMAGE, MOVABLE };
static const char *const pixels[] = {"BackgroundDiffuseLmap.pso", "BackgroundDiffuseLmapDetail.pso", "SkinningBump_0.pso",
    "SkinningBump_0_Damage.pso", "SkinningBumpSpec_16.pso", "SkinningBumpSpec_16_Damage.pso"};
static const struct { const uint32_t *tok; size_t n; } replacements[] = {
#define R(a) {a, sizeof a / sizeof a[0]}
    R(sh_lmap), R(sh_lmap_detail), R(sh_skin), R(sh_skin_damage), R(sh_skin_spec), R(sh_skin_spec_damage)};
#define MAX_TOKENS 8192u
static struct { char file[96]; int kind; size_t n; uint32_t *tok; } known[32];
static size_t nknown;
static _Thread_local size_t opened;             // 1 + the shader whose file this thread opened last; 0: none
static _Thread_local uint32_t changed[MAX_TOKENS];

static int on_scenery(void) { return coc_cfg.xbox_lighting; }
static int on_characters(void) { return coc_cfg.character_lighting == 2 || (coc_cfg.character_lighting == 0 && coc_cfg.xbox_lighting); }
int coc_lighting_on(void) { return on_scenery() || on_characters(); }

static int kind_of(const char *name) {
    size_t len = strlen(name);
    for (size_t i = 0; i < sizeof pixels / sizeof pixels[0]; i++) if (!strcasecmp(name, pixels[i])) return (int)i;
    return len > 20 && !strncasecmp(name, "Movable_VertexLight_", 20) && !strcasecmp(name + len - 4, ".vso") ? MOVABLE : -1;
}

// a file that the game opened. A shader that isn't one of these, or comes from a mod, clears the note
void coc_lighting_file(const char *path, int redirected) {
    const char *name = strrchr(path, '/');
    if (!name || strlen(name) < 6 || strcasecmp(name + strlen(name) - 4, ".pso")) return;
    opened = 0;
    if (redirected || name - path < 8 || strncasecmp(name - 8, "/SHADERS", 8)) return;
    for (size_t i = 0; i < nknown; i++) if (known[i].kind != MOVABLE && !strcasecmp(known[i].file, name + 1)) opened = i + 1;
}

// The vertex shader of movable objects adds dot(c11, c11) to the length of the light; the Xbox version doesn't. The one
// instruction that does it reads a constant 0 instead.
static int normalize(uint32_t *t, size_t n) {
    size_t hit = 0, matches = 0;
    uint32_t zero = 0;
    for (size_t i = 1; i < n && t[i] != 0xFFFFu;) {
        if ((t[i] & 0xFFFFu) == 0xFFFEu) { i += 1 + ((t[i] >> 16) & 0x7FFFu); continue; }
        if (t[i] == 0x08u && i + 3 < n && (t[i + 1] & 0x80000000u) && t[i + 2] == 0xA0E4000Bu && t[i + 3] == 0xA0E4000Bu) { hit = i; matches++; }
        if (!zero && t[i] == 0x51u && i + 5 < n && (t[i + 1] & 0xF0001800u) == 0xA0000000u)
            for (uint32_t lane = 1; lane <= 3 && !zero; lane++)
                if (!(t[i + 2 + lane] & 0x7FFFFFFFu)) zero = 0xA0000000u | (lane * 0x55u << 16) | (t[i + 1] & 0x7FFu);
        i += t[i] == 0x51u ? 6 : 1;
    }
    if (matches != 1 || !zero) return 0;
    t[hit + 2] = t[hit + 3] = zero;
    return 1;
}

static const uint32_t *replace(int ps, const uint32_t *tok, size_t n, size_t *out_n) {
    size_t k = nknown;
    if (ps) {
        if (opened) k = opened - 1;
        opened = 0;
    } else {
        for (size_t i = 0; i < nknown && k == nknown; i++)
            if (known[i].kind == MOVABLE && known[i].n == n && !memcmp(known[i].tok, tok, n * 4)) k = i;
    }
    if (k == nknown || !(ps && known[k].kind >= SKIN ? on_characters() : on_scenery())) return NULL;
    const char *file = known[k].file;
    if (known[k].n != n || memcmp(known[k].tok, tok, n * 4)) { rt_log("[lighting] %s is not the game's own; not changed", file); return NULL; }
    if (ps) {
        n = replacements[known[k].kind].n;
        memcpy(changed, replacements[known[k].kind].tok, n * 4);
        float mark = LIGHTING_SPECULAR_MARK, strength = (float)coc_cfg.character_specular / 100.0f;
        for (size_t i = 0; i < n; i++) if (!memcmp(&changed[i], &mark, 4)) memcpy(&changed[i], &strength, 4);
    } else {
        memcpy(changed, tok, n * 4);
        if (!normalize(changed, n)) { rt_log("[lighting] %s could not be changed", file); return NULL; }
    }
    rt_log("[lighting] %s: Xbox", file);
    *out_n = n;
    return changed;
}

void coc_lighting_init(void) {
    char folder[1100], path[1400];
    if (!coc_lighting_on()) return;
    snprintf(folder, sizeof folder, "%s/../Resources/PC/SHADERS", rt_game_dir);
    DIR *d = opendir(folder);
    if (!d) { rt_log("[lighting] no folder %s", folder); return; }
    for (struct dirent *e; nknown < sizeof known / sizeof known[0] && (e = readdir(d));) {
        int kind = kind_of(e->d_name);
        if (kind < 0 || strlen(e->d_name) >= sizeof known[0].file) continue;
        snprintf(path, sizeof path, "%s/%s", folder, e->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        uint32_t *t = malloc((MAX_TOKENS + 1) * 4);
        size_t bytes = t ? fread(t, 1, (MAX_TOKENS + 1) * 4, f) : 0;
        fclose(f);
        if (bytes < 8 || bytes % 4 || bytes > MAX_TOKENS * 4 || t[bytes / 4 - 1] != 0xFFFFu) { free(t); continue; }
        strcpy(known[nknown].file, e->d_name);
        known[nknown].kind = kind;
        known[nknown].n = bytes / 4;
        known[nknown++].tok = t;
    }
    closedir(d);
    rt_log("[lighting] %zu shaders of the game found", nknown);
    rt_shader_replace = replace;
}
