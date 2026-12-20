/* DCoTE multiplayer: the network part, the same on every system.
 *
 * The same file is in DCotE-Launcher (src/multiplayer, for the Windows game hook) and in DCotE-Recomp (CoC-Recomp, for
 * macOS and Linux). tests/shared_sources_test.ps1 checks that the two copies match. Change both together.
 *
 * One player hosts and the others join the host's address. Every message is one UDP datagram, sent to the host or by it.
 * The host gives each player a number (a slot), passes every player's state on to the others, and sends the list of
 * players once a second. A player that is silent for MP_TIMEOUT_MS is gone.
 *
 * Every datagram starts with 16 bytes: "DCMP", the protocol version, the kind, the sender's slot, 0, the session
 * number and a sequence number, all little-endian. A datagram of the wrong length, kind, version or session, or with a
 * number that isn't finite, is dropped.
 *
 * No game memory is used here: the caller gives the time and its own state, and reads the others' states. */
#ifndef DCOTE_MP_NET_H
#define DCOTE_MP_NET_H

#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET mp_socket;
#define MP_NO_SOCKET INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int mp_socket;
#define MP_NO_SOCKET (-1)
#endif

#define MP_VERSION 12
#define MP_PORT 39741
#define MP_MAX_PLAYERS 8
#define MP_NAME 24
#define MP_LEVEL 24
#define MP_TIMEOUT_MS 5000u
#define MP_STATE_MS 50u      /* 20 states a second */
#define MP_ROSTER_MS 1000u
#define MP_JOIN_MS 500u      /* a joining player asks again until the host answers */
#define MP_DELAY_MS 100u     /* others are shown this far behind their newest state, between two states */
#define MP_HISTORY 16        /* states kept of each other player */
#define MP_AHEAD_MS 200u     /* past the newest state, a moving player goes on in its direction this long at most */
#define MP_STILL_SPEED 5.0f  /* slower than this, in units a second: standing, and not moved on past its newest state */
#define MP_LAG_MS 2000u      /* the other computer's clock is measured again from the datagrams of this long */

enum { MP_HOST = 1, MP_JOIN = 2 };
/* PING is the launcher asking whether a host is there before it starts the game (with session 0, from any address);
 * the host answers PONG with its player count and level, and is not joined by it. */
enum { MSG_JOIN = 1, MSG_WELCOME = 2, MSG_REFUSE = 3, MSG_STATE = 4, MSG_ROSTER = 5, MSG_LEAVE = 6, MSG_PING = 7, MSG_PONG = 8,
       MSG_WORLD = 9, MSG_WORLD_SET = 10, MSG_WORLD_ACK = 11 };
enum { REFUSE_FULL = 1, REFUSE_LEVEL = 2, REFUSE_BUILD = 3, REFUSE_UNKNOWN = 4 /* not in the game (any more): join */,
       REFUSE_MODS = 5 /* the host does not allow mods */ };
enum { MP_RUNNING = 1, MP_CROUCHED = 2, MP_JUMPING = 4, MP_DEAD = 8 };
enum {
    MP_MODE_COOP = 0,
    MP_MODE_DEATHMATCH = 1,
    MP_MODE_TDM = 2,
    MP_MODE_ELIMINATION = 3,
    MP_MODE_RELIC_HUNT = 4,
    MP_MODE_RELIC_KEEPER = 5,
    MP_MODE_ZONES = 6,
    MP_MODE_CONTAGION = 7,
    MP_MODE_HUNTED = 8,
    MP_MODE_TRIBUTE = 9,
    MP_MODE_BLOODTHIRST = 10,
    MP_MODE_RAID = 11,
    MP_MODE_LAST_STAND = 12,
    MP_MODE_ESCAPE = 13,
    MP_MODE_COUNT = 14
};

static const char *mp_mode_id(int mode)
{
    static const char *const ids[MP_MODE_COUNT] = {
        "coop", "deathmatch", "tdm", "elimination", "relic_hunt", "relic_keeper", "zones",
        "contagion", "hunted", "tribute", "bloodthirst", "raid", "last_stand", "escape"
    };
    return mode >= 0 && mode < MP_MODE_COUNT ? ids[mode] : ids[0];
}

static const char *mp_mode_name(int mode)
{
    static const char *const names[MP_MODE_COUNT] = {
        "Co-op", "Deathmatch", "Team Deathmatch", "Elimination", "Relic Hunt", "Relic Keeper", "Zones",
        "Contagion", "Hunted", "Tribute", "Bloodthirst", "Raid", "Last Stand", "Escape from Innsmouth"
    };
    return mode >= 0 && mode < MP_MODE_COUNT ? names[mode] : names[0];
}

static int mp_mode_from_id(const char *id)
{
    int i;
    if (!id || !id[0])
        return MP_MODE_COOP;
    for (i = 0; i < MP_MODE_COUNT; i++)
        if (!strcmp(id, mp_mode_id(i)))
            return i;
    return MP_MODE_COOP;
}

static int mp_mode_is_team(int mode)
{
    return mode == MP_MODE_TDM || mode == MP_MODE_RELIC_HUNT || mode == MP_MODE_ZONES || mode == MP_MODE_RAID;
}

enum {
    MP_WEAPONS_DEFAULT = 0,
    MP_WEAPONS_PISTOLS = 1,
    MP_WEAPONS_SHOTGUNS = 2,
    MP_WEAPONS_RIFLES = 3,
    MP_WEAPONS_THOMPSONS = 4,
    MP_WEAPONS_MELEE = 5,
    MP_WEAPONS_ALL = 6,
    MP_WEAPONS_COUNT = 7
};

static const char *mp_weapons_id(int set)
{
    static const char *const ids[MP_WEAPONS_COUNT] = {
        "default", "pistols", "shotguns", "rifles", "thompsons", "melee", "all"
    };
    return set >= 0 && set < MP_WEAPONS_COUNT ? ids[set] : ids[0];
}

static const char *mp_weapons_name(int set)
{
    static const char *const names[MP_WEAPONS_COUNT] = {
        "Level Default", "Pistols", "Shotguns", "Rifles", "Tommy Guns", "Melee Only", "All Weapons"
    };
    return set >= 0 && set < MP_WEAPONS_COUNT ? names[set] : names[0];
}

static int mp_weapons_from_id(const char *id)
{
    int i;
    if (!id || !id[0])
        return MP_WEAPONS_DEFAULT;
    for (i = 0; i < MP_WEAPONS_COUNT; i++)
        if (!strcmp(id, mp_weapons_id(i)))
            return i;
    return MP_WEAPONS_DEFAULT;
}

typedef struct { float x, y, z; } MpVec;

/* ---- the shared world -------------------------------------------------------------------------
 * Things that must be the same in every game, such as who is dead or which doors are open, as a table of facts: a
 * type, a key (a name, such as 01_HOUSE/Police2) and a value. Every fact is a state, not a change, so setting one to
 * the value it has does nothing, and a level script that runs on every computer can't make a thing happen twice.
 * The host keeps the table and numbers each change. Each player is sent every fact newer than the last number it
 * answered for, again until it answers, so a lost datagram is sent again and a player who joins late gets the lot.
 * A player's own changes go to the host the same way (MSG_WORLD_SET), and the host's answer gives the number that
 * holds them, so the change counts as this player's until its copy of the table has it. */
#define MP_KEY 96                 /* the longest key, with its end: a level script's object names run to 60 (#230) */
#define MP_WORLD_MAX 2048
#define MP_WORLD_BATCH 8          /* facts in a datagram */
#define MP_WORLD_RESEND_MS 200u
enum { MP_W_DEAD = 1, MP_W_DOOR = 2, MP_W_INT = 3, MP_W_FLOAT = 4,
       MP_W_LOCK = 5, MP_W_ITEM = 6, MP_W_SPENT = 7, MP_W_GATE = 8,
       MP_W_TAKEN = 9 /* a pickup someone took: gone in every game (protocol 7) */,
       MP_W_LEVEL = 10 /* a level a player went on to, its value that player's slot + 1: the others follow (protocol 8) */,
       MP_W_HURT = 11 /* "<level>/<hurt slot>/<shooter slot>": how much the shooter's hits on that player's character have
                         taken in this level, in thousandths of the player's health, added up (protocol 9) */,
       MP_W_CMD = 12 /* "<level>/<function>/<object>": what a level script last set an object to with one of the game's
                        script functions (#230), such as a barrier, a trigger or a ladder; its value the function's
                        number arguments (protocol 10) */,
       MP_W_MATCH = 13 /* match rules, scores, lives, waves, relics, zones, tributes and extraction state (protocol 11) */,
       MP_W_RAN = 14 /* "<level>/<script>": how many times a level script that every game plays was set off, counted in
                        each game (#231, protocol 12) */ };
#define MP_W_LAST MP_W_RAN

typedef struct {
    uint8_t type;
    char key[MP_KEY];
    int32_t value;     /* a float's bits for MP_W_FLOAT */
    uint32_t seq;      /* the host's number for it; in a player's own changes, that player's number */
    uint32_t held_at;  /* a player's own change: the host's number that holds it, once the host has answered */
} MpWorldEntry;

typedef struct {
    MpWorldEntry e[MP_WORLD_MAX];
    int count;
    uint32_t seq;      /* the newest number: on the host, of the table; on a player, the newest it has */
} MpWorld;

typedef struct {
    uint32_t time;   /* the sender's clock, in ms */
    MpVec pos, vel;  /* the game's units, and units a second */
    uint8_t flags;
    float yaw;       /* where the player looks, in radians as a character's facing: the direction is (sin, cos) */
    float pitch;     /* up (+) or down (-), in radians */
} MpState;

typedef struct {
    int used;
    char name[MP_NAME];
    uint32_t heard;           /* when the last datagram came */
    struct sockaddr_in addr;  /* the host: where this player is */
    MpState s[MP_HISTORY];    /* the newest states, oldest first: s[states - 1] the newest */
    int states;
    /* this computer's clock minus the sender's, as the fastest datagram of the last two windows of MP_LAG_MS shows it:
     * with it, a state is shown at its own time, however unevenly the network brings them */
    int32_t lag, lag_now, lag_before;
    uint32_t lag_from;
    uint32_t came;            /* when the newest state came, on this computer's clock */
    uint32_t gap_max;         /* for the log: the longest wait between two states since the last report */
    uint32_t ahead_count;     /* for the log: how often the newest state was too old to show between two */
    uint32_t last_seq;
    uint32_t world_acked;     /* the host: this player has the table up to this number */
    uint32_t world_sent, world_sent_from;
    uint32_t set_have;        /* the host: this player's own changes, up to this number of its own */
} MpPeer;

typedef struct {
    int role;                 /* MP_HOST or MP_JOIN */
    char address[64];         /* the host's address, for MP_JOIN */
    int port;
    char name[MP_NAME];
    char level[MP_LEVEL];
    uint32_t session;         /* 0 for none */
    uint32_t build;           /* of the game's exe: players must have the same */
    int difficulty;           /* the host's: 1 easy, 2 normal, 3 hard, 4 mythos; 0 as each game has it */
    int friendly_fire;        /* the host's: 1 when players' shots hurt each other */
    int coop_enemies;         /* the host's: 1 for a second of each enemy (#203) */
    int allow_mods;           /* the host's: 1 when mod packs are allowed; 0 turns them off and refuses modded clients */
    int mods_active;          /* a joining player: 1 when mod packs are active in this game */
    int mode;                 /* MP_MODE_* */
    int score_limit;          /* the host's: 0 for the mode's default */
    int time_limit;           /* the host's: seconds, 0 for the mode's default */
    int lives;                /* the host's: for Elimination, 0 for default (3) */
    int weapon_set;           /* the host's: MP_WEAPONS_* */
} MpConfig;

typedef struct {
    MpConfig cfg;
    mp_socket fd;
    struct sockaddr_in host;  /* MP_JOIN: where the host is */
    int slot;                 /* this player's, or -1 until the host answers */
    int refused;              /* a REFUSE_ reason */
    int host_difficulty;      /* MP_JOIN: the difficulty the host's welcome gave, 0 for none */
    int host_friendly_fire;   /* MP_JOIN: 1 when the host's welcome said players' shots hurt each other */
    int host_coop_enemies;    /* MP_JOIN: 1 when the host's welcome said each enemy comes twice (#203) */
    int host_allow_mods;      /* MP_JOIN: 1 when the host's welcome allowed mods */
    int host_mode;            /* MP_JOIN: MP_MODE_* from the host's welcome */
    int host_score_limit;     /* MP_JOIN: score limit from the host's welcome */
    int host_time_limit;      /* MP_JOIN: time limit in seconds from the host's welcome */
    int host_lives;           /* MP_JOIN: lives limit from the host's welcome */
    int host_team;            /* MP_JOIN: team assigned by the host (0 none, 1 or 2) */
    uint32_t seq, last_state, last_roster, last_join, heard_host;
    MpPeer peers[MP_MAX_PLAYERS];
    void (*log)(const char *text);
    char error[160];
    int send_error;           /* the last error of sendto, logged when it changes; 0 when the last send went */
    uint32_t joins_sent, join_since, last_wait_log, last_ping_log;
    struct sockaddr_in last_pinger;
    MpWorld world;            /* the host's table; a player's copy of it */
    MpWorld mine;             /* a player: its own changes the host hasn't put in this copy yet */
    uint32_t mine_acked, mine_sent, mine_sent_from;
    int world_full;           /* the table was full once: logged */
} MpNet;

/* ---- logging --------------------------------------------------------------------------------- */

static void mp_say(MpNet *n, const char *format, ...)
{
    char text[256];
    va_list list;
    if (!n->log)
        return;
    va_start(list, format);
    vsnprintf(text, sizeof text, format, list);
    va_end(list);
    text[sizeof text - 1] = 0;
    n->log(text);
}

/* ---- packing --------------------------------------------------------------------------------- */

typedef struct { uint8_t *p; size_t n, at; int bad; } MpBuf;

static void mp_put(MpBuf *b, const void *v, size_t k)
{
    if (b->at + k > b->n) { b->bad = 1; return; }
    memcpy(b->p + b->at, v, k);
    b->at += k;
}
static void mp_put8(MpBuf *b, uint8_t v) { mp_put(b, &v, 1); }
static void mp_put16(MpBuf *b, uint16_t v)
{
    uint8_t e[2] = { (uint8_t)v, (uint8_t)(v >> 8) };
    mp_put(b, e, 2);
}
static void mp_put32(MpBuf *b, uint32_t v)
{
    uint8_t e[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    mp_put(b, e, 4);
}
static void mp_putf(MpBuf *b, float f) { uint32_t v; memcpy(&v, &f, 4); mp_put32(b, v); }
static void mp_putvec(MpBuf *b, MpVec v) { mp_putf(b, v.x); mp_putf(b, v.y); mp_putf(b, v.z); }
static void mp_putname(MpBuf *b, const char *s, size_t k)
{
    char t[128] = { 0 };   /* the longest name sent: MP_KEY */
    size_t i;
    if (k > sizeof t)
        k = sizeof t;
    for (i = 0; i + 1 < k && s[i]; i++)
        t[i] = s[i];
    mp_put(b, t, k);
}

static void mp_get(MpBuf *b, void *v, size_t k)
{
    if (b->at + k > b->n) { b->bad = 1; memset(v, 0, k); return; }
    memcpy(v, b->p + b->at, k);
    b->at += k;
}
static uint8_t mp_get8(MpBuf *b) { uint8_t v; mp_get(b, &v, 1); return v; }
static uint16_t mp_get16(MpBuf *b)
{
    uint8_t e[2];
    mp_get(b, e, 2);
    return (uint16_t)(e[0] | (uint16_t)e[1] << 8);
}
static uint32_t mp_get32(MpBuf *b)
{
    uint8_t e[4];
    mp_get(b, e, 4);
    return e[0] | (uint32_t)e[1] << 8 | (uint32_t)e[2] << 16 | (uint32_t)e[3] << 24;
}
static float mp_getf(MpBuf *b)
{
    uint32_t v = mp_get32(b);
    float f;
    memcpy(&f, &v, 4);
    if (!isfinite(f) || f > 1e7f || f < -1e7f)
        b->bad = 1;
    return f;
}
static MpVec mp_getvec(MpBuf *b) { MpVec v; v.x = mp_getf(b); v.y = mp_getf(b); v.z = mp_getf(b); return v; }
/* an angle in radians: more than a turn either way isn't one */
static float mp_get_angle(MpBuf *b)
{
    float a = mp_getf(b);
    if (a > 7.0f || a < -7.0f)
        b->bad = 1;
    return a;
}

/* from angle a towards b by k (0 to 1), the short way round */
static float mp_turn(float a, float b, float k)
{
    float d = b - a;
    while (d > 3.14159265f)
        d -= 6.28318531f;
    while (d < -3.14159265f)
        d += 6.28318531f;
    return a + d * k;
}
/* a name from the network: printable ASCII only, always ended */
static void mp_getname(MpBuf *b, char *out, size_t k)
{
    size_t i;
    mp_get(b, out, k);
    out[k - 1] = 0;
    for (i = 0; out[i]; i++)
        if ((unsigned char)out[i] < 32 || (unsigned char)out[i] > 126)
            out[i] = '?';
}

#define MP_HEADER 16
static void mp_header(MpNet *n, MpBuf *b, int kind, int slot)
{
    mp_put(b, "DCMP", 4);
    mp_put8(b, MP_VERSION);
    mp_put8(b, (uint8_t)kind);
    mp_put8(b, (uint8_t)slot);
    mp_put8(b, 0);
    mp_put32(b, n->cfg.session);
    mp_put32(b, ++n->seq);
}

/* the length of each kind, after the header */
static size_t mp_body(int kind)
{
    switch (kind) {
    case MSG_JOIN: return MP_NAME + 4 + MP_LEVEL + 1;
    case MSG_WELCOME: return 2 + MP_LEVEL + 11;
    case MSG_REFUSE: return 1;
    case MSG_STATE: return 4 + 24 + 1 + 8;
    case MSG_ROSTER: return 1 + MP_MAX_PLAYERS * (1 + MP_NAME);
    case MSG_LEAVE: return 0;
    case MSG_PING: return 0;
    case MSG_PONG: return 1 + MP_LEVEL + 4;
    case MSG_WORLD: case MSG_WORLD_SET: return 4 + 4 + 1 + MP_WORLD_BATCH * (1 + 4 + MP_KEY + 4);
    case MSG_WORLD_ACK: return 8;
    }
    return (size_t)-1;
}

/* ---- sockets --------------------------------------------------------------------------------- */

static void mp_close_socket(mp_socket s)
{
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
}

static int mp_resolve(const char *name, int port, struct sockaddr_in *out)
{
    struct addrinfo hints, *found = NULL;
    char service[16];
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    snprintf(service, sizeof service, "%d", port);
    if (getaddrinfo(name, service, &hints, &found) != 0 || !found)
        return 0;
    memcpy(out, found->ai_addr, sizeof *out);
    freeaddrinfo(found);
    return 1;
}

static void mp_addr_text(const struct sockaddr_in *a, char *out, size_t size)
{
    uint32_t v = ntohl(a->sin_addr.s_addr);
    snprintf(out, size, "%u.%u.%u.%u:%u", v >> 24, v >> 16 & 255, v >> 8 & 255, v & 255, ntohs(a->sin_port));
}

static void mp_say(MpNet *n, const char *format, ...);
static int mp_players(const MpNet *n);

/* A failed send is logged once, until sends go again: that is often the whole story (no route, a blocked network). */
static void mp_send(MpNet *n, const uint8_t *data, size_t k, const struct sockaddr_in *to)
{
    char where[32];
#ifdef _WIN32
    int e = sendto(n->fd, (const char *)data, (int)k, 0, (const struct sockaddr *)to, sizeof *to) < 0 ? WSAGetLastError() : 0;
#else
    int e = sendto(n->fd, (const char *)data, k, 0, (const struct sockaddr *)to, sizeof *to) < 0 ? errno : 0;
#endif
    if (e == n->send_error)
        return;
    mp_addr_text(to, where, sizeof where);
    if (!e)
        mp_say(n, "sending to %s works again", where);
#ifdef _WIN32
    else
        mp_say(n, "can't send to %s: Windows socket error %d", where, e);
#else
    else if (e == EHOSTUNREACH || e == EPERM)
        mp_say(n, "can't send to %s: %s. On macOS, turn on the launcher in System Settings > Privacy & Security > "
                  "Local Network", where, strerror(e));
    else
        mp_say(n, "can't send to %s: %s", where, strerror(e));
#endif
    n->send_error = e;
}

/* Opens the socket: the host listens on its port, a joining player on any. 1 on success; error says why. */
static int mp_open(MpNet *n, const MpConfig *cfg, void (*log)(const char *))
{
    struct sockaddr_in at;
    int i;
#ifdef _WIN32
    WSADATA wsa;
    u_long nonblocking = 1;
#endif
    memset(n, 0, sizeof *n);
    n->cfg = *cfg;
    n->cfg.name[MP_NAME - 1] = n->cfg.level[MP_LEVEL - 1] = n->cfg.address[sizeof n->cfg.address - 1] = 0;
    if (!n->cfg.port)
        n->cfg.port = MP_PORT;
    n->log = log;
    n->slot = -1;
    n->fd = MP_NO_SOCKET;
    for (i = 0; i < MP_MAX_PLAYERS; i++)
        n->peers[i].used = 0;
#ifdef _WIN32
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        snprintf(n->error, sizeof n->error, "the network can't be used");
        return 0;
    }
#endif
    if (n->cfg.role == MP_JOIN && !mp_resolve(n->cfg.address, n->cfg.port, &n->host)) {
        snprintf(n->error, sizeof n->error, "the address %s can't be found", n->cfg.address);
        return 0;
    }
    n->fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (n->fd == MP_NO_SOCKET) {
        snprintf(n->error, sizeof n->error, "no socket");
        return 0;
    }
    memset(&at, 0, sizeof at);
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_ANY);
    at.sin_port = htons((uint16_t)(n->cfg.role == MP_HOST ? n->cfg.port : 0));
    if (bind(n->fd, (struct sockaddr *)&at, sizeof at) != 0) {
        snprintf(n->error, sizeof n->error, "UDP port %d is in use", n->cfg.port);
        mp_close_socket(n->fd);
        n->fd = MP_NO_SOCKET;
        return 0;
    }
#ifdef _WIN32
    ioctlsocket(n->fd, FIONBIO, &nonblocking);
    {
        /* without this, a datagram to a player who quit makes the next read fail (WSAECONNRESET) */
        BOOL off = FALSE;
        DWORD ignored;
        WSAIoctl(n->fd, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, NULL, 0, &ignored, NULL, NULL);
    }
#else
    fcntl(n->fd, F_SETFL, fcntl(n->fd, F_GETFL, 0) | O_NONBLOCK);
#endif
    if (n->cfg.role == MP_HOST) {
        n->slot = 0;
        n->peers[0].used = 1;
        memcpy(n->peers[0].name, n->cfg.name, MP_NAME);
        mp_say(n, "hosting %s on UDP port %d", n->cfg.level, n->cfg.port);
    } else {
        char where[32];
        mp_addr_text(&n->host, where, sizeof where);
        mp_say(n, "joining %s (%s), protocol version %d", n->cfg.address, where, MP_VERSION);
    }
    return 1;
}

static void mp_send_kind(MpNet *n, int kind, int slot, const struct sockaddr_in *to)
{
    uint8_t d[64];
    MpBuf b = { d, sizeof d, 0, 0 };
    mp_header(n, &b, kind, slot);
    if (!b.bad)
        mp_send(n, d, b.at, to);
}

static void mp_close(MpNet *n)
{
    int i;
    if (n->fd == MP_NO_SOCKET)
        return;
    if (n->cfg.role == MP_JOIN && n->slot >= 0) {
        mp_send_kind(n, MSG_LEAVE, n->slot, &n->host);
    } else if (n->cfg.role == MP_HOST) {
        for (i = 1; i < MP_MAX_PLAYERS; i++)
            if (n->peers[i].used)
                mp_send_kind(n, MSG_LEAVE, 0, &n->peers[i].addr);
    }
    mp_close_socket(n->fd);
    n->fd = MP_NO_SOCKET;
#ifdef _WIN32
    WSACleanup();
#endif
}

/* ---- the players ----------------------------------------------------------------------------- */

static void mp_forget(MpNet *n, int slot, const char *why)
{
    MpPeer *p = &n->peers[slot];
    if (!p->used)
        return;
    mp_say(n, "player %d (%s) left: %s", slot, p->name, why);
    memset(p, 0, sizeof *p);
}

static void mp_store_state(MpPeer *p, const MpState *s, uint32_t seq, uint32_t now)
{
    int32_t lag = (int32_t)(now - s->time);
    /* an older datagram that came late is dropped. The sequence number can wrap around. */
    if (p->states && ((int32_t)(seq - p->last_seq) <= 0 || (int32_t)(s->time - p->s[p->states - 1].time) <= 0))
        return;
    p->last_seq = seq;
    if (!p->states) {
        p->lag_now = p->lag_before = lag;
        p->lag_from = now;
    } else {
        if (now - p->came > p->gap_max)
            p->gap_max = now - p->came;
        if (now - p->lag_from >= MP_LAG_MS) {
            p->lag_before = p->lag_now;
            p->lag_now = lag;
            p->lag_from = now;
        } else if (lag < p->lag_now) {
            p->lag_now = lag;
        }
    }
    p->lag = p->lag_now < p->lag_before ? p->lag_now : p->lag_before;
    p->came = now;
    if (p->states == MP_HISTORY) {
        memmove(p->s, p->s + 1, sizeof p->s[0] * (MP_HISTORY - 1));
        p->states--;
    }
    p->s[p->states++] = *s;
}

static void mp_send_state_to(MpNet *n, int slot, const MpState *s, const struct sockaddr_in *to)
{
    uint8_t d[MP_HEADER + 64];
    MpBuf b = { d, sizeof d, 0, 0 };
    mp_header(n, &b, MSG_STATE, slot);
    mp_put32(&b, s->time);
    mp_putvec(&b, s->pos);
    mp_putvec(&b, s->vel);
    mp_put8(&b, s->flags);
    mp_putf(&b, s->yaw);
    mp_putf(&b, s->pitch);
    if (!b.bad)
        mp_send(n, d, b.at, to);
}

static void mp_send_roster(MpNet *n)
{
    uint8_t d[MP_HEADER + 1 + MP_MAX_PLAYERS * (1 + MP_NAME)];
    MpBuf b = { d, sizeof d, 0, 0 };
    int i, count = 0;
    mp_header(n, &b, MSG_ROSTER, 0);
    for (i = 0; i < MP_MAX_PLAYERS; i++)
        count += n->peers[i].used;
    mp_put8(&b, (uint8_t)count);
    for (i = 0; i < MP_MAX_PLAYERS; i++) {
        mp_put8(&b, (uint8_t)(n->peers[i].used ? i : 0xFF));
        mp_putname(&b, n->peers[i].used ? n->peers[i].name : "", MP_NAME);
    }
    if (b.bad)
        return;
    for (i = 1; i < MP_MAX_PLAYERS; i++)
        if (n->peers[i].used)
            mp_send(n, d, b.at, &n->peers[i].addr);
}

static int mp_same_addr(const struct sockaddr_in *a, const struct sockaddr_in *b)
{
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

static void mp_refuse(MpNet *n, int why, const struct sockaddr_in *to)
{
    uint8_t d[MP_HEADER + 1];
    MpBuf w = { d, sizeof d, 0, 0 };
    mp_header(n, &w, MSG_REFUSE, 0);
    mp_put8(&w, (uint8_t)why);
    mp_send(n, d, w.at, to);
}

/* the host: a datagram from a player */
/* ---- the shared world: the table ------------------------------------------------------------- */

static MpWorldEntry *mp_world_find(MpWorld *w, int type, const char *key)
{
    int i;
    for (i = 0; i < w->count; i++)
        if (w->e[i].type == type && !strcmp(w->e[i].key, key))
            return &w->e[i];
    return NULL;
}

/* puts a fact in a table with this number; NULL if the table is full */
static MpWorldEntry *mp_world_put(MpNet *n, MpWorld *w, int type, const char *key, int32_t value, uint32_t seq)
{
    MpWorldEntry *e = mp_world_find(w, type, key);
    if (!e) {
        if (w->count >= MP_WORLD_MAX) {
            if (!n->world_full)
                mp_say(n, "the shared world is full (%d facts): %s isn't shared", MP_WORLD_MAX, key);
            n->world_full = 1;
            return NULL;
        }
        e = &w->e[w->count++];
        memset(e, 0, sizeof *e);
        e->type = (uint8_t)type;
        snprintf(e->key, MP_KEY, "%s", key);
    }
    e->value = value;
    e->seq = seq;
    e->held_at = 0;
    if ((int32_t)(seq - w->seq) > 0)
        w->seq = seq;
    return e;
}

/* What the world says about a fact: this player's own change first, then the host's table. 0 if it says nothing. */
static int mp_world_value(MpNet *n, int type, const char *key, int32_t *value)
{
    MpWorldEntry *e = mp_world_find(&n->mine, type, key);
    if (!e)
        e = mp_world_find(&n->world, type, key);
    if (!e)
        return 0;
    *value = e->value;
    return 1;
}

/* A change in this game, to share. Nothing happens if the world says so already. */
static void mp_world_set(MpNet *n, int type, const char *key, int32_t value)
{
    int32_t have;
    if (!key[0] || strlen(key) >= MP_KEY || (mp_world_value(n, type, key, &have) && have == value))
        return;
    if (n->cfg.role == MP_HOST)
        mp_world_put(n, &n->world, type, key, value, n->world.seq + 1);
    else
        mp_world_put(n, &n->mine, type, key, value, n->mine.seq + 1);
}

/* the facts numbered after 'from', oldest first, as many as fit: all of those up to the newest sent */
static void mp_world_send(MpNet *n, const MpWorld *w, int kind, uint32_t from, const struct sockaddr_in *to)
{
    uint8_t d[MP_HEADER + 4 + 4 + 1 + MP_WORLD_BATCH * (1 + 4 + MP_KEY + 4)];
    MpBuf b = { d, sizeof d, 0, 0 };
    const MpWorldEntry *pick[MP_WORLD_BATCH];
    uint32_t last = from;
    int count = 0, i, k;
    while (count < MP_WORLD_BATCH) {
        const MpWorldEntry *next = NULL;
        for (i = 0; i < w->count; i++)
            if ((int32_t)(w->e[i].seq - last) > 0 && (!next || (int32_t)(w->e[i].seq - next->seq) < 0))
                next = &w->e[i];
        if (!next)
            break;
        pick[count++] = next;
        last = next->seq;
    }
    if (!count)
        return;
    mp_header(n, &b, kind, n->slot < 0 ? 0 : n->slot);
    mp_put32(&b, from);
    mp_put32(&b, last);
    mp_put8(&b, (uint8_t)count);
    for (k = 0; k < MP_WORLD_BATCH; k++) {
        static const MpWorldEntry none;
        const MpWorldEntry *e = k < count ? pick[k] : &none;
        mp_put8(&b, e->type);
        mp_put32(&b, e->seq);
        mp_putname(&b, e->key, MP_KEY);
        mp_put32(&b, (uint32_t)e->value);
    }
    if (!b.bad)
        mp_send(n, d, b.at, to);
}

static void mp_world_ack(MpNet *n, uint32_t have, uint32_t table, const struct sockaddr_in *to)
{
    uint8_t d[MP_HEADER + 8];
    MpBuf b = { d, sizeof d, 0, 0 };
    mp_header(n, &b, MSG_WORLD_ACK, n->slot < 0 ? 0 : n->slot);
    mp_put32(&b, have);
    mp_put32(&b, table);
    if (!b.bad)
        mp_send(n, d, b.at, to);
}

/* Reads a MSG_WORLD or MSG_WORLD_SET into the table 'into', taking only facts numbered after 'have' and only when none
 * is missing before them. The host gives the facts from a player new numbers of its own. Returns the new 'have'. */
static uint32_t mp_world_read(MpNet *n, MpBuf *b, MpWorld *into, uint32_t have, int renumber)
{
    uint32_t from = mp_get32(b), to = mp_get32(b);
    int count = mp_get8(b), k;
    MpWorldEntry got[MP_WORLD_BATCH];
    for (k = 0; k < MP_WORLD_BATCH; k++) {
        got[k].type = mp_get8(b);
        got[k].seq = mp_get32(b);
        mp_getname(b, got[k].key, MP_KEY);
        got[k].value = (int32_t)mp_get32(b);
    }
    if (b->bad || count > MP_WORLD_BATCH || (int32_t)(from - have) > 0 || (int32_t)(to - have) <= 0)
        return have;   /* a gap before it (it is sent again from 'have'), or nothing new */
    for (k = 0; k < count; k++) {
        int32_t old;
        if ((int32_t)(got[k].seq - have) <= 0 || got[k].type < MP_W_DEAD || got[k].type > MP_W_LAST || !got[k].key[0])
            continue;
        if ((got[k].type == MP_W_LOCK && got[k].value != 0 && got[k].value != 1) ||
            ((got[k].type == MP_W_ITEM || got[k].type == MP_W_SPENT || got[k].type == MP_W_TAKEN) && got[k].value != 1) ||
            ((got[k].type == MP_W_GATE || got[k].type == MP_W_LEVEL) && (got[k].value < 1 || got[k].value > MP_MAX_PLAYERS)) ||
            (got[k].type == MP_W_HURT && got[k].value < 0))
            continue;
        if (renumber && (got[k].type == MP_W_GATE || got[k].type == MP_W_LEVEL))
            got[k].value = renumber + 1;   /* the host knows which player it came from */
        if (!renumber)
            mp_world_put(n, into, got[k].type, got[k].key, got[k].value, got[k].seq);
        else if (!mp_world_value(n, got[k].type, got[k].key, &old) ||
                 (got[k].type != MP_W_GATE && got[k].type != MP_W_LEVEL && old != got[k].value))
            mp_world_put(n, into, got[k].type, got[k].key, got[k].value, into->seq + 1);
    }
    return to;
}

/* A player who is let in again starts a new copy of the table, and numbers its own changes again from 1, as the host
 * counts them again. */
static void mp_world_rejoin(MpNet *n)
{
    int i, k = 0;
    memset(&n->world, 0, sizeof n->world);
    for (i = 0; i < n->mine.count; i++)
        if (!n->mine.e[i].held_at) {
            n->mine.e[k] = n->mine.e[i];
            n->mine.e[k].seq = (uint32_t)k + 1;
            k++;
        }
    n->mine.count = k;
    n->mine.seq = (uint32_t)k;
    n->mine_acked = n->mine_sent_from = 0;
    n->mine_sent = 0;
}

/* sends what each side hasn't answered for, and forgets this player's changes that the table has now */
static void mp_world_update(MpNet *n, uint32_t now)
{
    int i, k;
    if (n->cfg.role == MP_HOST) {
        for (i = 1; i < MP_MAX_PLAYERS; i++) {
            MpPeer *p = &n->peers[i];
            if (!p->used || (int32_t)(n->world.seq - p->world_acked) <= 0)
                continue;
            if (now - p->world_sent >= MP_WORLD_RESEND_MS || p->world_acked != p->world_sent_from) {
                mp_world_send(n, &n->world, MSG_WORLD, p->world_acked, &p->addr);
                p->world_sent = now;
                p->world_sent_from = p->world_acked;
            }
        }
        return;
    }
    if (n->slot < 0)
        return;
    for (i = k = 0; i < n->mine.count; i++)
        if (!n->mine.e[i].held_at || (int32_t)(n->mine.e[i].held_at - n->world.seq) > 0)
            n->mine.e[k++] = n->mine.e[i];
    n->mine.count = k;
    if ((int32_t)(n->mine.seq - n->mine_acked) > 0 &&
        (now - n->mine_sent >= MP_WORLD_RESEND_MS || n->mine_acked != n->mine_sent_from)) {
        mp_world_send(n, &n->mine, MSG_WORLD_SET, n->mine_acked, &n->host);
        n->mine_sent = now;
        n->mine_sent_from = n->mine_acked;
    }
}

static void mp_host_read(MpNet *n, MpBuf *b, int kind, uint32_t seq, const struct sockaddr_in *from, uint32_t now)
{
    int i, slot = -1;
    for (i = 1; i < MP_MAX_PLAYERS; i++)
        if (n->peers[i].used && mp_same_addr(&n->peers[i].addr, from))
            slot = i;
    if (kind == MSG_JOIN) {
        char name[MP_NAME], level[MP_LEVEL];
        uint8_t d[MP_HEADER + 64];
        MpBuf w = { d, sizeof d, 0, 0 };
        uint32_t build;
        int mods_active, team;
        mp_getname(b, name, sizeof name);
        build = mp_get32(b);
        mp_getname(b, level, sizeof level);
        mods_active = mp_get8(b);
        if (b->bad)
            return;
        if (build != n->cfg.build) {
            mp_refuse(n, REFUSE_BUILD, from);
            return;
        }
        if (!n->cfg.allow_mods && mods_active) {
            mp_refuse(n, REFUSE_MODS, from);
            mp_say(n, "%s can't join: the host does not allow mods", name);
            return;
        }
        if (slot < 0) {
            for (i = 1; i < MP_MAX_PLAYERS && slot < 0; i++)
                if (!n->peers[i].used)
                    slot = i;
            if (slot < 0) {
                mp_refuse(n, REFUSE_FULL, from);
                mp_say(n, "%s can't join: %d players already", name, MP_MAX_PLAYERS);
                return;
            }
            memset(&n->peers[slot], 0, sizeof n->peers[slot]);
            n->peers[slot].used = 1;
            n->peers[slot].addr = *from;
            memcpy(n->peers[slot].name, name, MP_NAME);
            {
                uint32_t a = ntohl(from->sin_addr.s_addr);
                mp_say(n, "player %d (%s) joined from %u.%u.%u.%u", slot, name, a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255);
            }
            n->last_roster = now - MP_ROSTER_MS;  /* tell everyone now */
        }
        n->peers[slot].heard = now;
        team = mp_mode_is_team(n->cfg.mode) ? (slot % 2) + 1 : (n->cfg.mode == MP_MODE_CONTAGION ? (slot == 1 ? 2 : 1) : 0);
        mp_header(n, &w, MSG_WELCOME, slot);
        mp_put8(&w, (uint8_t)slot);
        mp_put8(&w, MP_MAX_PLAYERS);
        mp_putname(&w, n->cfg.level, MP_LEVEL);
        mp_put8(&w, (uint8_t)(n->cfg.difficulty >= 1 && n->cfg.difficulty <= 4 ? n->cfg.difficulty : 0));
        mp_put8(&w, (uint8_t)(n->cfg.friendly_fire ? 1 : 0));
        mp_put8(&w, (uint8_t)(n->cfg.coop_enemies ? 1 : 0));
        mp_put8(&w, (uint8_t)(n->cfg.allow_mods ? 1 : 0));
        mp_put8(&w, (uint8_t)(n->cfg.mode >= 0 && n->cfg.mode < MP_MODE_COUNT ? n->cfg.mode : 0));
        mp_put16(&w, (uint16_t)(n->cfg.score_limit > 0 && n->cfg.score_limit <= 65535 ? n->cfg.score_limit : 0));
        mp_put16(&w, (uint16_t)(n->cfg.time_limit > 0 && n->cfg.time_limit <= 65535 ? n->cfg.time_limit : 0));
        mp_put8(&w, (uint8_t)(n->cfg.lives > 0 && n->cfg.lives <= 255 ? n->cfg.lives : 0));
        mp_put8(&w, (uint8_t)team);
        mp_send(n, d, w.at, from);
        (void)level;
        return;
    }
    if (slot < 0) {
        /* a player this host let go, after a pause longer than the time-out. The answer is smaller than what came. */
        if (kind == MSG_STATE)
            mp_refuse(n, REFUSE_UNKNOWN, from);
        return;
    }
    n->peers[slot].heard = now;
    if (kind == MSG_LEAVE) {
        mp_forget(n, slot, "quit");
        n->last_roster = now - MP_ROSTER_MS;
    } else if (kind == MSG_STATE) {
        MpState s;
        s.time = mp_get32(b);
        s.pos = mp_getvec(b);
        s.vel = mp_getvec(b);
        s.flags = mp_get8(b);
        s.yaw = mp_get_angle(b);
        s.pitch = mp_get_angle(b);
        if (b->bad)
            return;
        mp_store_state(&n->peers[slot], &s, seq, now);
        /* pass it on to the other players, as this slot's */
        for (i = 1; i < MP_MAX_PLAYERS; i++)
            if (i != slot && n->peers[i].used)
                mp_send_state_to(n, slot, &s, &n->peers[i].addr);
    } else if (kind == MSG_WORLD_SET && slot > 0) {
        MpPeer *p = &n->peers[slot];
        p->set_have = mp_world_read(n, b, &n->world, p->set_have, slot);
        mp_world_ack(n, p->set_have, n->world.seq, from);
    } else if (kind == MSG_WORLD_ACK && slot > 0) {
        /* The player's answer is what its copy has, also when that is less than before: a player that gave this host
         * up and was let in again starts its copy again. Sending it more than it needs is harmless. */
        uint32_t have = mp_get32(b);
        if (!b->bad && (int32_t)(have - n->world.seq) <= 0)
            n->peers[slot].world_acked = have;
    }
}

/* a joining player: a datagram from the host */
static void mp_join_read(MpNet *n, MpBuf *b, int kind, int sender, uint32_t seq, const struct sockaddr_in *from, uint32_t now)
{
    int i;
    if (!mp_same_addr(from, &n->host))
        return;
    n->heard_host = now;
    if (kind == MSG_WELCOME) {
        int slot = mp_get8(b), difficulty, friendly_fire, coop_enemies, allow_mods, mode, score_limit, time_limit, lives, team;
        char level[MP_LEVEL];
        mp_get8(b);
        mp_getname(b, level, sizeof level);
        difficulty = mp_get8(b);
        friendly_fire = mp_get8(b);
        coop_enemies = mp_get8(b);
        allow_mods = mp_get8(b);
        mode = mp_get8(b);
        score_limit = mp_get16(b);
        time_limit = mp_get16(b);
        lives = mp_get8(b);
        team = mp_get8(b);
        if (b->bad || slot < 1 || slot >= MP_MAX_PLAYERS)
            return;
        n->host_difficulty = difficulty <= 4 ? difficulty : 0;
        n->host_friendly_fire = friendly_fire == 1;
        n->host_coop_enemies = coop_enemies == 1;
        n->host_allow_mods = allow_mods == 1;
        n->host_mode = mode < MP_MODE_COUNT ? mode : MP_MODE_COOP;
        n->host_score_limit = score_limit;
        n->host_time_limit = time_limit;
        n->host_lives = lives;
        n->host_team = team <= 2 ? team : 0;
        if (n->slot != slot) {
            mp_say(n, "the host answered after %u join requests: this is player %d, in %s (%s)", n->joins_sent, slot,
                   level, mp_mode_name(n->host_mode));
            n->joins_sent = n->join_since = 0;
            mp_world_rejoin(n);
        }
        if (level[0] && strcmp(level, n->cfg.level) != 0) {
            mp_say(n, "the host plays %s, switching from %s", level, n->cfg.level);
            snprintf(n->cfg.level, sizeof n->cfg.level, "%s", level);
        }
        n->slot = slot;
        n->peers[0].used = 1;
        n->peers[0].heard = now;
    } else if (kind == MSG_REFUSE) {
        int why = mp_get8(b);
        if (why == REFUSE_UNKNOWN) {
            if (n->slot >= 0) {
                mp_say(n, "the host lost this player, joining again");
                n->slot = -1;
                n->last_join = now - MP_JOIN_MS;
            }
            return;
        }
        n->refused = why;
        mp_say(n, "the host refused: %s", n->refused == REFUSE_FULL ? "the game is full" :
               n->refused == REFUSE_BUILD ? "a different version of the game" :
               n->refused == REFUSE_MODS ? "the host does not allow mods" : "another level");
    } else if (kind == MSG_LEAVE) {
        mp_say(n, "the host quit");
        for (i = 0; i < MP_MAX_PLAYERS; i++)
            if (i != n->slot)
                mp_forget(n, i, "the host quit");
        n->slot = -1;
    } else if (kind == MSG_ROSTER) {
        int seen[MP_MAX_PLAYERS] = { 0 }, me = 0;
        mp_get8(b);
        for (i = 0; i < MP_MAX_PLAYERS; i++) {
            int slot = mp_get8(b);
            char name[MP_NAME];
            mp_getname(b, name, sizeof name);
            if (b->bad)
                return;
            if (slot == n->slot)
                me = 1;
            if (slot >= MP_MAX_PLAYERS || slot == n->slot)
                continue;
            seen[slot] = 1;
            if (!n->peers[slot].used) {
                n->peers[slot].used = 1;
                mp_say(n, "player %d (%s) is here", slot, name);
            }
            memcpy(n->peers[slot].name, name, MP_NAME);
            n->peers[slot].heard = now;
        }
        if (!me && n->slot >= 0) {
            /* the host let this player go, after a pause longer than the time-out: join again */
            mp_say(n, "the host lost this player, joining again");
            n->slot = -1;
            n->last_join = now - MP_JOIN_MS;
            return;
        }
        for (i = 0; i < MP_MAX_PLAYERS; i++)
            if (!seen[i] && i != n->slot && n->peers[i].used)
                mp_forget(n, i, "left the game");
    } else if (kind == MSG_STATE) {
        MpState s;
        s.time = mp_get32(b);
        s.pos = mp_getvec(b);
        s.vel = mp_getvec(b);
        s.flags = mp_get8(b);
        s.yaw = mp_get_angle(b);
        s.pitch = mp_get_angle(b);
        if (b->bad || sender >= MP_MAX_PLAYERS || sender == n->slot)
            return;
        if (!n->peers[sender].used) {
            n->peers[sender].used = 1;
            snprintf(n->peers[sender].name, MP_NAME, "Player %d", sender + 1);
        }
        n->peers[sender].heard = now;
        mp_store_state(&n->peers[sender], &s, seq, now);
    } else if (kind == MSG_WORLD && n->slot >= 0) {
        n->world.seq = mp_world_read(n, b, &n->world, n->world.seq, 0);
        mp_world_ack(n, n->world.seq, 0, from);
    } else if (kind == MSG_WORLD_ACK && n->slot >= 0) {
        uint32_t have = mp_get32(b), table = mp_get32(b);
        if (b->bad)
            return;
        if ((int32_t)(have - n->mine.seq) > 0) {
            /* The host counts this player's changes further than this copy does: it kept this player while the player
             * gave it up and joined again (mp_world_rejoin). The changes not yet held go on from the host's count. */
            for (i = 0; i < n->mine.count; i++)
                n->mine.e[i].seq = have + 1 + (uint32_t)i;
            n->mine.seq = have + (uint32_t)n->mine.count;
            n->mine_acked = have;
            return;
        }
        for (i = 0; i < n->mine.count; i++)
            if ((int32_t)(n->mine.e[i].seq - have) <= 0 && !n->mine.e[i].held_at)
                n->mine.e[i].held_at = table ? table : 1;
        n->mine_acked = have;   /* less than before: the host has forgotten this player, and counts from 'have' again */
    }
}

/* Reads every datagram that came, sends this player's state at most every MP_STATE_MS (state may be NULL while it has
 * none, such as in a menu), and forgets players that went silent. Call it once a frame. */
static void mp_update(MpNet *n, const MpState *state, uint32_t now)
{
    uint8_t d[1200];   /* the longest datagram is a world batch, 865 bytes */
    int i;
    if (n->fd == MP_NO_SOCKET)
        return;
    for (i = 0; i < 256; i++) {   /* at most this many a frame, so a flood can't stop the game */
        struct sockaddr_in from;
#ifdef _WIN32
        int size = sizeof from;
#else
        socklen_t size = sizeof from;
#endif
        int got = (int)recvfrom(n->fd, (char *)d, sizeof d, 0, (struct sockaddr *)&from, &size);
        MpBuf b = { d, 0, 0, 0 };
        int kind, sender;
        uint32_t session, seq;
        if (got < 0) {
#ifdef _WIN32
            int e = WSAGetLastError();
            if (e == WSAEMSGSIZE || e == WSAECONNRESET)
                continue;   /* too long, or an answer to an earlier datagram: the next can be fine */
#endif
            break;
        }
        b.n = (size_t)got;
        if (got < MP_HEADER || memcmp(d, "DCMP", 4) != 0)
            continue;
        if (d[4] != MP_VERSION) {
            /* The header stays the same in every version, and so does REFUSE: a host tells a player of another
             * version, and that player knows why, instead of waiting. */
            if (n->cfg.role == MP_HOST && (d[5] == MSG_JOIN || d[5] == MSG_PING)) {
                if (!mp_same_addr(&from, &n->last_pinger) || now - n->last_ping_log > 10000) {
                    char where[32];
                    mp_addr_text(&from, where, sizeof where);
                    mp_say(n, "%s has protocol version %d, not %d: refused", where, d[4], MP_VERSION);
                    n->last_pinger = from;
                    n->last_ping_log = now;
                }
                mp_refuse(n, REFUSE_BUILD, &from);
            }
            else if (n->cfg.role == MP_JOIN && d[5] == MSG_REFUSE && got == MP_HEADER + 1 && mp_same_addr(&from, &n->host) &&
                     !n->refused) {
                n->refused = REFUSE_BUILD;
                mp_say(n, "the host refused: a different version of the game");
            }
            continue;
        }
        b.at = 5;
        kind = mp_get8(&b);
        sender = mp_get8(&b);
        mp_get8(&b);
        session = mp_get32(&b);
        seq = mp_get32(&b);
        if (session != n->cfg.session || (size_t)got != MP_HEADER + mp_body(kind))
            continue;
        if (kind == MSG_PING) {
            if (n->cfg.role == MP_HOST) {
                uint8_t p[MP_HEADER + 1 + MP_LEVEL + 4];
                MpBuf w = { p, sizeof p, 0, 0 };
                uint8_t flags = (uint8_t)((n->cfg.allow_mods ? 1 : 0) | (n->cfg.friendly_fire ? 2 : 0) |
                                          (n->cfg.coop_enemies ? 4 : 0));
                mp_header(n, &w, MSG_PONG, 0);
                mp_put8(&w, (uint8_t)mp_players(n));
                mp_putname(&w, n->cfg.level, MP_LEVEL);
                mp_put8(&w, (uint8_t)(n->cfg.difficulty >= 1 && n->cfg.difficulty <= 4 ? n->cfg.difficulty : 0));
                mp_put8(&w, flags);
                mp_put8(&w, (uint8_t)(n->cfg.mode >= 0 && n->cfg.mode < MP_MODE_COUNT ? n->cfg.mode : 0));
                mp_put8(&w, MP_MAX_PLAYERS);
                if (!w.bad)
                    mp_send(n, p, w.at, &from);
                if (!mp_same_addr(&from, &n->last_pinger) || now - n->last_ping_log > 10000) {
                    char where[32];
                    mp_addr_text(&from, where, sizeof where);
                    mp_say(n, "a launcher at %s checked that this game hosts", where);
                    n->last_pinger = from;
                    n->last_ping_log = now;
                }
            }
            continue;
        }
        if (n->cfg.role == MP_HOST)
            mp_host_read(n, &b, kind, seq, &from, now);
        else
            mp_join_read(n, &b, kind, sender, seq, &from, now);
    }

    if (n->cfg.role == MP_HOST) {
        for (i = 1; i < MP_MAX_PLAYERS; i++)
            if (n->peers[i].used && now - n->peers[i].heard > MP_TIMEOUT_MS) {
                mp_forget(n, i, "no answer");
                n->last_roster = now - MP_ROSTER_MS;
            }
        if (now - n->last_roster >= MP_ROSTER_MS) {
            n->last_roster = now;
            mp_send_roster(n);
        }
    } else {
        if (n->slot >= 0 && now - n->heard_host > MP_TIMEOUT_MS) {
            mp_say(n, "the host doesn't answer");
            for (i = 0; i < MP_MAX_PLAYERS; i++)
                if (i != n->slot)
                    mp_forget(n, i, "the host doesn't answer");
            n->slot = -1;
        }
        if (n->slot < 0 && !n->refused && now - n->last_join >= MP_JOIN_MS) {
            uint8_t j[MP_HEADER + MP_NAME + 4 + MP_LEVEL + 1];
            MpBuf b = { j, sizeof j, 0, 0 };
            if (!n->join_since)
                n->join_since = n->last_wait_log = now ? now : 1;
            else if (now - n->last_wait_log >= 5000) {
                n->last_wait_log = now;
                mp_say(n, "no answer from the host at %s yet: %u join requests in %u seconds", n->cfg.address,
                       n->joins_sent, (now - n->join_since) / 1000u);
            }
            n->joins_sent++;
            n->last_join = now;
            mp_header(n, &b, MSG_JOIN, 0xFF);
            mp_putname(&b, n->cfg.name, MP_NAME);
            mp_put32(&b, n->cfg.build);
            mp_putname(&b, n->cfg.level, MP_LEVEL);
            mp_put8(&b, (uint8_t)(n->cfg.mods_active ? 1 : 0));
            if (!b.bad)
                mp_send(n, j, b.at, &n->host);
        }
    }

    mp_world_update(n, now);
    if (state && n->slot >= 0 && now - n->last_state >= MP_STATE_MS) {
        n->last_state = now;
        if (n->cfg.role == MP_HOST) {
            for (i = 1; i < MP_MAX_PLAYERS; i++)
                if (n->peers[i].used)
                    mp_send_state_to(n, 0, state, &n->peers[i].addr);
        } else {
            mp_send_state_to(n, n->slot, state, &n->host);
        }
    }
}

/* The number of players, this one included, while in a game. */
static int mp_players(const MpNet *n)
{
    int i, count = 0;
    for (i = 0; i < MP_MAX_PLAYERS; i++)
        count += n->peers[i].used || i == n->slot;
    return n->slot < 0 ? 0 : count;
}

/* Where another player is now, as far as is known: MP_DELAY_MS behind, on that player's own clock, between the two
 * states around that time, so the movement is smooth however unevenly the datagrams come. Past the newest state a moving
 * player goes on in the same direction for up to MP_AHEAD_MS; one standing stays where it is.
 * 0 if that player isn't here or has sent nothing. */
static int mp_remote(MpNet *n, int slot, uint32_t now, MpState *out)
{
    MpPeer *p;
    const MpState *newest, *a, *b;
    uint32_t t;
    int i;
    if (slot < 0 || slot >= MP_MAX_PLAYERS || slot == n->slot)
        return 0;
    p = &n->peers[slot];
    if (!p->used || !p->states)
        return 0;
    newest = &p->s[p->states - 1];
    *out = *newest;
    /* the time to show, on the sender's clock */
    t = now - (uint32_t)p->lag - MP_DELAY_MS;
    if ((int32_t)(t - newest->time) >= 0) {
        uint32_t ms = t - newest->time;
        float ahead = (float)(ms < MP_AHEAD_MS ? ms : MP_AHEAD_MS) / 1000.0f;
        if (ms > 0)
            p->ahead_count++;
        if (sqrtf(newest->vel.x * newest->vel.x + newest->vel.y * newest->vel.y + newest->vel.z * newest->vel.z) >= MP_STILL_SPEED) {
            out->pos.x += newest->vel.x * ahead;
            out->pos.y += newest->vel.y * ahead;
            out->pos.z += newest->vel.z * ahead;
        }
        return 1;
    }
    if ((int32_t)(t - p->s[0].time) <= 0) {
        *out = p->s[0];
        return 1;
    }
    for (i = p->states - 2; i > 0 && (int32_t)(t - p->s[i].time) < 0; i--)
        ;
    a = &p->s[i];
    b = &p->s[i + 1];
    {
        float k = (float)(t - a->time) / (float)(b->time - a->time);
        out->time = t;
        out->pos.x = a->pos.x + (b->pos.x - a->pos.x) * k;
        out->pos.y = a->pos.y + (b->pos.y - a->pos.y) * k;
        out->pos.z = a->pos.z + (b->pos.z - a->pos.z) * k;
        out->vel = b->vel;
        out->flags = b->flags;
        out->yaw = mp_turn(a->yaw, b->yaw, k);
        out->pitch = a->pitch + (b->pitch - a->pitch) * k;
    }
    return 1;
}

#endif
