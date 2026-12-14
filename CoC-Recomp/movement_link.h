/* Shared two-seat LAN movement transport. The game adapters own actor state. */
#ifndef DCOTE_MOVEMENT_LINK_H
#define DCOTE_MOVEMENT_LINK_H

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET MpSocket;
typedef int MpAddressLength;
#define MP_INVALID_SOCKET INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int MpSocket;
typedef socklen_t MpAddressLength;
#define MP_INVALID_SOCKET (-1)
#endif

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { MP_PORT = 39741, MP_PACKET_SIZE = 28, MP_PEER_TIMEOUT = 1500 };

typedef struct { float x, y, z; } MpPosition;

typedef struct {
    MpSocket socket;
    struct sockaddr_in address, peer;
    uint32_t code, next_sequence, remote_sequence, remote_time;
    int seat, peer_known;
} MpLink;

static int mp_position_valid(MpPosition p)
{
    const float limit = 100000.0f;
    return p.x > -limit && p.x < limit && p.y > -limit && p.y < limit && p.z > -limit && p.z < limit;
}

/* Return zero for campaign play, one for a valid prototype session, and minus one for bad input. */
static int mp_configure(MpLink *link, const char *seat, const char *address, const char *code)
{
    const uint32_t loopback = htonl(INADDR_LOOPBACK);
    memset(link, 0, sizeof(*link));
    link->socket = MP_INVALID_SOCKET;
    if (!seat || !*seat)
        return 0;
    if (strcmp(seat, "1") && strcmp(seat, "2"))
        return -1;
    link->seat = seat[0] - '0';
    link->address.sin_family = AF_INET;
    link->address.sin_port = htons(MP_PORT);
    link->address.sin_addr.s_addr = loopback;
    if (address && *address && inet_pton(AF_INET, address, &link->address.sin_addr) != 1)
        return -1;
    if (link->seat == 2 && link->address.sin_addr.s_addr == htonl(INADDR_ANY))
        return -1;
    if (code && *code) {
        if (strlen(code) != 8 || strspn(code, "0123456789abcdefABCDEF") != 8)
            return -1;
        link->code = (uint32_t)strtoul(code, NULL, 16);
    }
    if (link->address.sin_addr.s_addr != loopback && link->code == 0)
        return -1;
    if (link->seat == 2) {
        link->peer = link->address;
        link->peer_known = 1;
    }
    return 1;
}

static void mp_close(MpLink *link)
{
    if (link->socket == MP_INVALID_SOCKET)
        return;
#ifdef _WIN32
    closesocket(link->socket);
    WSACleanup();
#else
    close(link->socket);
#endif
    link->socket = MP_INVALID_SOCKET;
}

static int mp_nonblocking(MpSocket socket)
{
#ifdef _WIN32
    u_long enabled = 1;
    return ioctlsocket(socket, FIONBIO, &enabled) == 0;
#else
    int flags = fcntl(socket, F_GETFL);
    return flags != -1 && fcntl(socket, F_SETFL, flags | O_NONBLOCK) != -1;
#endif
}

static int mp_open(MpLink *link)
{
    struct sockaddr_in local = link->address;
#ifdef _WIN32
    WSADATA version;
    if (WSAStartup(MAKEWORD(2, 2), &version))
        return 0;
#endif
    link->socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (link->socket == MP_INVALID_SOCKET) {
#ifdef _WIN32
        WSACleanup();
#endif
        return 0;
    }
    if (link->seat == 2) {
        local.sin_addr.s_addr = htonl(INADDR_ANY);
        local.sin_port = 0;
    }
    if (bind(link->socket, (const struct sockaddr *)&local, sizeof(local)) || !mp_nonblocking(link->socket)) {
        mp_close(link);
        return 0;
    }
    return 1;
}

static void mp_put_u32(unsigned char *out, uint32_t value)
{
    value = htonl(value);
    memcpy(out, &value, sizeof(value));
}

static uint32_t mp_get_u32(const unsigned char *in)
{
    uint32_t value;
    memcpy(&value, in, sizeof(value));
    return ntohl(value);
}

static void mp_put_float(unsigned char *out, float number)
{
    uint32_t bits;
    memcpy(&bits, &number, sizeof(bits));
    mp_put_u32(out, bits);
}

static float mp_get_float(const unsigned char *in)
{
    uint32_t bits = mp_get_u32(in);
    float number;
    memcpy(&number, &bits, sizeof(number));
    return number;
}

static int mp_same_endpoint(const struct sockaddr_in *a, const struct sockaddr_in *b)
{
    return a->sin_family == b->sin_family && a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

static int mp_update(MpLink *link, MpPosition local, uint32_t now, MpPosition *remote)
{
    unsigned char message[MP_PACKET_SIZE + 1];
    int received = 0;
    int i;

    if (link->socket == MP_INVALID_SOCKET && !mp_open(link))
        return 0;
    if (now - link->remote_time > MP_PEER_TIMEOUT) {
        link->remote_sequence = 0;
        if (link->seat == 1)
            link->peer_known = 0;
    }
    for (i = 0; i < 16; ++i) {
        struct sockaddr_in source;
        MpAddressLength source_length = sizeof(source);
        MpPosition candidate;
        uint32_t sequence;
        int size = (int)recvfrom(link->socket, (char *)message, sizeof(message), 0,
                                 (struct sockaddr *)&source, &source_length);
        if (size < 0)
            break;
        if (size != MP_PACKET_SIZE || memcmp(message, "DMP1", 4) ||
            mp_get_u32(message + 4) != link->code || mp_get_u32(message + 8) != (uint32_t)(3 - link->seat) ||
            (link->peer_known && !mp_same_endpoint(&link->peer, &source)))
            continue;
        sequence = mp_get_u32(message + 12);
        candidate.x = mp_get_float(message + 16);
        candidate.y = mp_get_float(message + 20);
        candidate.z = mp_get_float(message + 24);
        if (!sequence || (link->remote_sequence && (int32_t)(sequence - link->remote_sequence) <= 0) ||
            !mp_position_valid(candidate))
            continue;
        link->peer = source;
        link->peer_known = 1;
        link->remote_sequence = sequence;
        link->remote_time = now;
        *remote = candidate;
        received = 1;
    }
    if (link->peer_known && mp_position_valid(local)) {
        if (++link->next_sequence == 0)
            ++link->next_sequence;
        memcpy(message, "DMP1", 4);
        mp_put_u32(message + 4, link->code);
        mp_put_u32(message + 8, (uint32_t)link->seat);
        mp_put_u32(message + 12, link->next_sequence);
        mp_put_float(message + 16, local.x);
        mp_put_float(message + 20, local.y);
        mp_put_float(message + 24, local.z);
        sendto(link->socket, (const char *)message, MP_PACKET_SIZE, 0,
               (const struct sockaddr *)&link->peer, sizeof(link->peer));
    }
    return received;
}

#endif
