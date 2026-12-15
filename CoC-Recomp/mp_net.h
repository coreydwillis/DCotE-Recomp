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

#define MP_VERSION 4
#define MP_PORT 39741
#define MP_MAX_PLAYERS 4
#define MP_NAME 24
#define MP_LEVEL 24
#define MP_TIMEOUT_MS 5000u
#define MP_STATE_MS 50u      /* 20 states a second */
#define MP_ROSTER_MS 1000u
#define MP_JOIN_MS 500u      /* a joining player asks again until the host answers */
#define MP_DELAY_MS 100u     /* others are shown this far in the past, between two states */

enum { MP_HOST = 1, MP_JOIN = 2 };
/* PING is the launcher asking whether a host is there before it starts the game (with session 0, from any address);
 * the host answers PONG with its player count and level, and is not joined by it. */
enum { MSG_JOIN = 1, MSG_WELCOME = 2, MSG_REFUSE = 3, MSG_STATE = 4, MSG_ROSTER = 5, MSG_LEAVE = 6, MSG_PING = 7, MSG_PONG = 8 };
enum { REFUSE_FULL = 1, REFUSE_LEVEL = 2, REFUSE_BUILD = 3, REFUSE_UNKNOWN = 4 /* not in the game (any more): join */ };
enum { MP_RUNNING = 1, MP_CROUCHED = 2 };

typedef struct { float x, y, z; } MpVec;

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
    MpState s[2];             /* the newest two states, s[1] the newest */
    uint32_t at[2];           /* when they came, on this computer's clock */
    int states;
    uint32_t last_seq;
} MpPeer;

typedef struct {
    int role;                 /* MP_HOST or MP_JOIN */
    char address[64];         /* the host's address, for MP_JOIN */
    int port;
    char name[MP_NAME];
    char level[MP_LEVEL];
    uint32_t session;         /* 0 for none */
    uint32_t build;           /* of the game's exe: players must have the same */
} MpConfig;

typedef struct {
    MpConfig cfg;
    mp_socket fd;
    struct sockaddr_in host;  /* MP_JOIN: where the host is */
    int slot;                 /* this player's, or -1 until the host answers */
    int refused;              /* a REFUSE_ reason */
    uint32_t seq, last_state, last_roster, last_join, heard_host;
    MpPeer peers[MP_MAX_PLAYERS];
    void (*log)(const char *text);
    char error[160];
    int send_error;           /* the last error of sendto, logged when it changes; 0 when the last send went */
    uint32_t joins_sent, join_since, last_wait_log, last_ping_log;
    struct sockaddr_in last_pinger;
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
static void mp_put32(MpBuf *b, uint32_t v)
{
    uint8_t e[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    mp_put(b, e, 4);
}
static void mp_putf(MpBuf *b, float f) { uint32_t v; memcpy(&v, &f, 4); mp_put32(b, v); }
static void mp_putvec(MpBuf *b, MpVec v) { mp_putf(b, v.x); mp_putf(b, v.y); mp_putf(b, v.z); }
static void mp_putname(MpBuf *b, const char *s, size_t k)
{
    char t[64] = { 0 };
    size_t i;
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
    case MSG_JOIN: return MP_NAME + 4 + MP_LEVEL;
    case MSG_WELCOME: return 2 + MP_LEVEL;
    case MSG_REFUSE: return 1;
    case MSG_STATE: return 4 + 24 + 1 + 8;
    case MSG_ROSTER: return 1 + MP_MAX_PLAYERS * (1 + MP_NAME);
    case MSG_LEAVE: return 0;
    case MSG_PING: return 0;
    case MSG_PONG: return 1 + MP_LEVEL;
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
    /* an older datagram that came late is dropped. The sequence number can wrap around. */
    if (p->states && (int32_t)(seq - p->last_seq) <= 0)
        return;
    p->last_seq = seq;
    p->s[0] = p->s[1];
    p->at[0] = p->at[1];
    p->s[1] = *s;
    p->at[1] = now;
    if (p->states < 2)
        p->states++;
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
static void mp_host_read(MpNet *n, MpBuf *b, int kind, uint32_t seq, const struct sockaddr_in *from, uint32_t now)
{
    int i, slot = -1;
    for (i = 1; i < MP_MAX_PLAYERS; i++)
        if (n->peers[i].used && mp_same_addr(&n->peers[i].addr, from))
            slot = i;
    if (kind == MSG_JOIN) {
        char name[MP_NAME], level[MP_LEVEL];
        uint8_t d[MP_HEADER + 32];
        MpBuf w = { d, sizeof d, 0, 0 };
        uint32_t build;
        mp_getname(b, name, sizeof name);
        build = mp_get32(b);
        mp_getname(b, level, sizeof level);
        if (b->bad)
            return;
        if (build != n->cfg.build) {
            mp_refuse(n, REFUSE_BUILD, from);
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
        mp_header(n, &w, MSG_WELCOME, slot);
        mp_put8(&w, (uint8_t)slot);
        mp_put8(&w, MP_MAX_PLAYERS);
        mp_putname(&w, n->cfg.level, MP_LEVEL);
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
        int slot = mp_get8(b);
        char level[MP_LEVEL];
        mp_get8(b);
        mp_getname(b, level, sizeof level);
        if (b->bad || slot < 1 || slot >= MP_MAX_PLAYERS)
            return;
        if (n->slot != slot) {
            mp_say(n, "the host answered after %u join requests: this is player %d, in %s", n->joins_sent, slot, level);
            n->joins_sent = n->join_since = 0;
        }
        if (strcmp(level, n->cfg.level) != 0)
            mp_say(n, "the host plays %s, and this game %s", level, n->cfg.level);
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
               n->refused == REFUSE_BUILD ? "a different version of the game" : "another level");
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
    }
}

/* Reads every datagram that came, sends this player's state at most every MP_STATE_MS (state may be NULL while it has
 * none, such as in a menu), and forgets players that went silent. Call it once a frame. */
static void mp_update(MpNet *n, const MpState *state, uint32_t now)
{
    uint8_t d[512];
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
                uint8_t p[MP_HEADER + 1 + MP_LEVEL];
                MpBuf w = { p, sizeof p, 0, 0 };
                mp_header(n, &w, MSG_PONG, 0);
                mp_put8(&w, (uint8_t)mp_players(n));
                mp_putname(&w, n->cfg.level, MP_LEVEL);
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
            uint8_t j[MP_HEADER + MP_NAME + 4 + MP_LEVEL];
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
            if (!b.bad)
                mp_send(n, j, b.at, &n->host);
        }
    }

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

/* Where another player is now, as far as is known: MP_DELAY_MS in the past, between the two newest states, so the
 * movement is smooth. Past the newest state it goes on in the same direction for up to a quarter of a second.
 * 0 if that player isn't here or has sent nothing. */
static int mp_remote(const MpNet *n, int slot, uint32_t now, MpState *out)
{
    const MpPeer *p;
    float t, span, ahead;
    if (slot < 0 || slot >= MP_MAX_PLAYERS || slot == n->slot)
        return 0;
    p = &n->peers[slot];
    if (!p->used || !p->states)
        return 0;
    *out = p->s[1];
    if (p->states < 2)
        return 1;
    /* the sender's clock tells the time between the two states; the delay is counted from when the newest came */
    span = (float)(uint32_t)(p->s[1].time - p->s[0].time);
    t = (float)(uint32_t)(now - p->at[1]) - (float)MP_DELAY_MS + span;
    if (span > 0 && span < 1000 && t < span) {
        float k = t < 0 ? 0 : t / span;
        out->pos.x = p->s[0].pos.x + (p->s[1].pos.x - p->s[0].pos.x) * k;
        out->pos.y = p->s[0].pos.y + (p->s[1].pos.y - p->s[0].pos.y) * k;
        out->pos.z = p->s[0].pos.z + (p->s[1].pos.z - p->s[0].pos.z) * k;
        out->yaw = mp_turn(p->s[0].yaw, p->s[1].yaw, k);
        out->pitch = p->s[0].pitch + (p->s[1].pitch - p->s[0].pitch) * k;
        return 1;
    }
    ahead = (t - span) / 1000.0f;
    if (ahead > 0.25f)
        ahead = 0.25f;
    if (ahead > 0) {
        out->pos.x += p->s[1].vel.x * ahead;
        out->pos.y += p->s[1].vel.y * ahead;
        out->pos.z += p->s[1].vel.z * ahead;
    }
    return 1;
}

#endif
