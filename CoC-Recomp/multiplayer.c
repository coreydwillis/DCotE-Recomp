/* Native adapter for the same two-seat 01 House experiment as the Windows hook. */
#include "rt32.h"
#include "multiplayer.h"
#include "movement_link.h"

#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#define GAME_SINGLETON 0x0040FED0u
#define START_LEVEL 0x0040EB30u
#define PLAYER_POSITION 0x007AB350u
#define PROXY_MARKER 987654.0f

static MpLink movement_link;
static int enabled, requested, proxy_ready;
static const char *arena;
static uint32_t last_log;

int coc_mp_configure(void)
{
    struct stat data;
    int state = mp_configure(&movement_link, getenv("DCOTE_MP_SEAT"),
                             getenv("DCOTE_MP_ADDRESS"), getenv("DCOTE_MP_CODE"));
    if (state <= 0)
        return state;
    arena = getenv("DCOTE_MP_BUNDLE");
    if (!arena || arena[0] != '/' || stat(arena, &data) || !S_ISREG(data.st_mode))
        return -1;
    enabled = 1;
    return 1;
}

int coc_mp_active(void)
{
    return enabled;
}

int coc_mp_arena_path(const char *relative, char *output, size_t size)
{
    if (!enabled || strcasecmp(relative, "Scripts/01_house.bat"))
        return 0;
    int written = snprintf(output, size, "%s", arena);
    return written > 0 && (size_t)written < size;
}

void coc_mp_start(CPU *c)
{
    if (!enabled || requested)
        return;
    requested = 1;
    CPU caller = *c;
    uint32_t level = gstrdup("01_HOUSE");
    c->ecx = guest_call(c, GAME_SINGLETON, 0, NULL);
    if (level && c->ecx) {
        uint32_t args[] = { level, 0 };
        rt_log("[multiplayer] seat %d requested 01_HOUSE after menu initialization", movement_link.seat);
        guest_call(c, START_LEVEL, 2, args);
    }
    *c = caller;
}

/* Zero preserves the original teleport. One holds the proxy. Two applies a received position. */
int coc_mp_proxy(uint32_t point, uint32_t *replacement)
{
    static uint32_t proxy_point;
    struct timespec clock;
    MpPosition remote;
    if (!enabled || !point || rdf(point) != PROXY_MARKER ||
        rdf(point + 4) != PROXY_MARKER + 1 || rdf(point + 8) != PROXY_MARKER + 2)
        return 0;
    if (!proxy_ready) {
        proxy_ready = 1;
        rt_log("[multiplayer] seat %d entered the 01_HOUSE proxy script", movement_link.seat);
    }
    if (clock_gettime(CLOCK_MONOTONIC, &clock) != 0)
        return 1;
    uint32_t now = (uint32_t)(clock.tv_sec * 1000ull + clock.tv_nsec / 1000000);
    MpPosition local = { rdf(PLAYER_POSITION), rdf(PLAYER_POSITION + 4), rdf(PLAYER_POSITION + 8) };
    if (!mp_update(&movement_link, local, now, &remote))
        return 1;
    if (!proxy_point)
        proxy_point = gmalloc(sizeof(remote));
    if (!proxy_point)
        return 1;
    wrf(proxy_point, remote.x);
    wrf(proxy_point + 4, remote.y);
    wrf(proxy_point + 8, remote.z);
    *replacement = proxy_point;
    if (now - last_log >= 250) {
        rt_log("[multiplayer] local %u %.2f %.2f %.2f | remote %u %.2f %.2f %.2f", movement_link.next_sequence,
               local.x, local.y, local.z, movement_link.remote_sequence, remote.x, remote.y, remote.z);
        last_log = now;
    }
    return 2;
}
