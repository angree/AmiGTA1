/* gta_net.c - the message link for lockstep multiplayer. See gta_net.h.
 *
 * Layout: the portable core first (wire format, framer, sequence tracking,
 * the public functions), then the back ends behind four small functions each:
 *
 *   udp_open / udp_send / udp_recv / udp_close
 *   ser_open / ser_write / ser_read / ser_close
 *
 * once for AmigaOS (bsdsocket.library, serial.device) and once for the host
 * (POSIX sockets, a file descriptor as the cable). No snprintf here: it is
 * C99, and this file is C89 -pedantic clean on the host, so the error strings
 * are concatenated by hand.
 */
#ifndef __amigaos__
#define _POSIX_C_SOURCE 200112L
#endif

#include <stdlib.h>
#include <string.h>
#include "gta_net.h"

#ifdef __amigaos__
#include <exec/types.h>
#include <exec/io.h>
#include <proto/exec.h>
#include <proto/bsdsocket.h>
#include <devices/serial.h>
#include <sys/filio.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#endif

/* ---------------------------------------------------------------- state */

typedef struct net_peer {
    int used;
    int id;                  /* sender id, -1 = the host we joined */
    struct sockaddr_in sa;
} net_peer;

struct gta_net {
    gta_net_cfg cfg;
    int state;
    char err[112];
    char desc[96];
    unsigned int tx_seq;
    /* per sender id: next expected seq, and whether one was seen */
    unsigned short rx_next[256];
    unsigned char rx_seen[256];
    gta_net_stats st;
    net_peer peer[GTA_NET_MAXPEERS];   /* host: learned; join: [0] = the host */
    /* UDP */
    long sock;
    /* serial */
    gta_net_framer fr;
#ifdef __amigaos__
    struct MsgPort *ser_port;
    struct IOExtSer *ser_rd;
    struct IOExtSer *ser_wr;
    int ser_open;
    int ser_wr_busy;
    int ser_q_len;
    unsigned char ser_q[1024];            /* frames waiting for the line */
    unsigned char ser_txbuf[512];         /* what the pending CMD_WRITE sends */
#endif
};

/* -------------------------------------------------------- small strings */

static void s_cat(char *dst, int cap, const char *s)
{
    int n = (int)strlen(dst);
    while (*s && n < cap - 1) dst[n++] = *s++;
    dst[n] = 0;
}

static void s_catu(char *dst, int cap, unsigned long v)
{
    char t[12];
    int i = 11;
    t[i] = 0;
    do { t[--i] = (char)('0' + (int)(v % 10)); v /= 10; } while (v && i > 0);
    s_cat(dst, cap, t + i);
}

static void set_err(gta_net *n, const char *a, const char *b)
{
    n->err[0] = 0;
    s_cat(n->err, sizeof n->err, a);
    if (b) s_cat(n->err, sizeof n->err, b);
}

static void copy_err(char *err, int errlen, const char *s)
{
    if (err && errlen > 0) { err[0] = 0; s_cat(err, errlen, s); }
}

/* ---------------------------------------------------------- wire format */

unsigned int gta_net_fletcher16(const unsigned char *p, int len)
{
    unsigned int a = 0, b = 0;
    int i;
    for (i = 0; i < len; i++) {
        a = (a + p[i]) % 255;
        b = (b + a) % 255;
    }
    return (b << 8) | a;
}

int gta_net_encode(unsigned char *out, int sender, unsigned int seq,
                   unsigned long tick, const void *data, int len)
{
    unsigned int c;
    if (len < 0 || len > GTA_NET_MAXPAY) return -1;
    out[0] = GTA_NET_MAGIC;
    out[1] = GTA_NET_VERSION;
    out[2] = (unsigned char)sender;
    out[3] = (unsigned char)len;
    out[4] = (unsigned char)(seq >> 8);
    out[5] = (unsigned char)seq;
    out[6] = (unsigned char)(tick >> 24);
    out[7] = (unsigned char)(tick >> 16);
    out[8] = (unsigned char)(tick >> 8);
    out[9] = (unsigned char)tick;
    if (len) memcpy(out + GTA_NET_HDR, data, (size_t)len);
    c = gta_net_fletcher16(out, GTA_NET_HDR + len);
    out[GTA_NET_HDR + len] = (unsigned char)(c >> 8);
    out[GTA_NET_HDR + len + 1] = (unsigned char)c;
    return GTA_NET_HDR + len + 2;
}

static int header_ok(const unsigned char *p)
{
    return p[0] == GTA_NET_MAGIC && p[1] == GTA_NET_VERSION &&
           p[2] != 0xFF && p[3] <= GTA_NET_MAXPAY;
}

int gta_net_decode(const unsigned char *pkt, int pktlen, gta_net_msg *m)
{
    int len;
    unsigned int c;
    if (pktlen < GTA_NET_HDR + 2 || !header_ok(pkt)) return 0;
    len = pkt[3];
    if (pktlen != GTA_NET_HDR + len + 2) return 0;
    c = gta_net_fletcher16(pkt, GTA_NET_HDR + len);
    if (pkt[GTA_NET_HDR + len] != (unsigned char)(c >> 8) ||
        pkt[GTA_NET_HDR + len + 1] != (unsigned char)c) return 0;
    m->sender = pkt[2];
    m->len = len;
    m->seq = ((unsigned int)pkt[4] << 8) | pkt[5];
    m->tick = ((unsigned long)pkt[6] << 24) | ((unsigned long)pkt[7] << 16) |
              ((unsigned long)pkt[8] << 8) | (unsigned long)pkt[9];
    m->gap = 0;
    if (len) memcpy(m->data, pkt + GTA_NET_HDR, (size_t)len);
    return 1;
}

/* --------------------------------------------------------------- framer */

void gta_net_framer_init(gta_net_framer *f)
{
    f->fill = 0;
    f->bad = 0;
    f->junk = 0;
}

int gta_net_framer_feed(gta_net_framer *f, const unsigned char *p, int n)
{
    int room = (int)sizeof f->buf - f->fill;
    if (n > room) n = room;
    if (n > 0) { memcpy(f->buf + f->fill, p, (size_t)n); f->fill += n; }
    return n > 0 ? n : 0;
}

static void fr_drop(gta_net_framer *f, int k)
{
    memmove(f->buf, f->buf + k, (size_t)(f->fill - k));
    f->fill -= k;
}

int gta_net_framer_next(gta_net_framer *f, unsigned char *pkt, int *len)
{
    for (;;) {
        int i = 0, plen;
        gta_net_msg tmp;
        while (i < f->fill && f->buf[i] != GTA_NET_SYNC) i++;
        if (i) { f->junk += (unsigned long)i; fr_drop(f, i); }
        if (f->fill < 1 + GTA_NET_HDR) return 0;
        if (!header_ok(f->buf + 1)) { f->bad++; fr_drop(f, 1); continue; }
        plen = GTA_NET_HDR + f->buf[4] + 2;
        if (f->fill < 1 + plen) return 0;
        if (!gta_net_decode(f->buf + 1, plen, &tmp)) { f->bad++; fr_drop(f, 1); continue; }
        memcpy(pkt, f->buf + 1, (size_t)plen);
        *len = plen;
        fr_drop(f, 1 + plen);
        return 1;
    }
}

/* ============================================================ back ends */

#ifdef __amigaos__

/* ---------------------------------------------- AmigaOS: bsdsocket UDP */

struct Library *SocketBase = 0;
static int socket_users = 0;

#define NET_EWOULDBLOCK 35   /* bsdsocket's errno is BSD's, not libnix's */

static int udp_resolve(const char *addr, unsigned short port, struct sockaddr_in *sa)
{
    unsigned long a;
    memset(sa, 0, sizeof *sa);
    sa->sin_len = sizeof *sa;
    sa->sin_family = AF_INET;
    sa->sin_port = htons(port);
    a = inet_addr((STRPTR)addr);
    if (a == 0xFFFFFFFFUL) {
        struct hostent *h = gethostbyname((STRPTR)addr);
        if (!h || h->h_length != 4) return 0;
        memcpy(&sa->sin_addr, h->h_addr_list[0], 4);
    } else {
        sa->sin_addr.s_addr = a;
    }
    return 1;
}

static int udp_open(gta_net *n)
{
    struct sockaddr_in me;
    long one = 1;
    unsigned short port = n->cfg.port;
    if (!SocketBase) {
        SocketBase = OpenLibrary((CONST_STRPTR)"bsdsocket.library", 4);
        if (!SocketBase) {
            set_err(n, "bsdsocket.library not found - no TCP/IP stack running", 0);
            return 0;
        }
    }
    socket_users++;
    n->sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (n->sock < 0) { set_err(n, "socket() failed", 0); return 0; }
    memset(&me, 0, sizeof me);
    me.sin_len = sizeof me;
    me.sin_family = AF_INET;
    me.sin_addr.s_addr = INADDR_ANY;
    me.sin_port = htons(n->cfg.host ? port : n->cfg.local_port);
    if (bind(n->sock, (struct sockaddr *)&me, sizeof me) < 0) {
        set_err(n, "bind() failed - port in use?", 0);
        return 0;
    }
    if (IoctlSocket(n->sock, FIONBIO, (APTR)&one) < 0) {
        set_err(n, "IoctlSocket(FIONBIO) failed", 0);
        return 0;
    }
    if (!n->cfg.host) {
        if (!n->cfg.addr || !udp_resolve(n->cfg.addr, port, &n->peer[0].sa)) {
            set_err(n, "cannot resolve host address ", n->cfg.addr ? n->cfg.addr : "(none)");
            return 0;
        }
        n->peer[0].used = 1;
        n->peer[0].id = -1;
    }
    return 1;
}

static int udp_send(gta_net *n, net_peer *p, const unsigned char *pkt, int len)
{
    return sendto(n->sock, (APTR)pkt, len, 0, (struct sockaddr *)&p->sa,
                  sizeof p->sa) == len;
}

/* 1 = a datagram in buf (*len, *from), 0 = none, -1 = error */
static int udp_recv(gta_net *n, unsigned char *buf, int cap, int *len,
                    struct sockaddr_in *from)
{
    socklen_t fl = sizeof *from;
    long r = recvfrom(n->sock, (APTR)buf, cap, 0, (struct sockaddr *)from, &fl);
    if (r < 0) {
        long e = Errno();
        if (e == NET_EWOULDBLOCK) return 0;
        /* ICMP port unreachable and the like: not fatal for a datagram link */
        return 0;
    }
    *len = (int)r;
    return 1;
}

static void udp_close(gta_net *n)
{
    if (n->sock >= 0 && SocketBase) CloseSocket(n->sock);
    n->sock = -1;
    if (socket_users > 0 && --socket_users == 0 && SocketBase) {
        CloseLibrary(SocketBase);
        SocketBase = 0;
    }
}

static int same_addr(const struct sockaddr_in *a, const struct sockaddr_in *b)
{
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

/* ------------------------------------------- AmigaOS: serial.device */

static int ser_open(gta_net *n)
{
    const char *dev = n->cfg.device ? n->cfg.device : SERIALNAME;
    n->ser_port = CreateMsgPort();
    if (!n->ser_port) { set_err(n, "serial: no message port", 0); return 0; }
    n->ser_rd = (struct IOExtSer *)CreateIORequest(n->ser_port, sizeof(struct IOExtSer));
    n->ser_wr = (struct IOExtSer *)CreateIORequest(n->ser_port, sizeof(struct IOExtSer));
    if (!n->ser_rd || !n->ser_wr) { set_err(n, "serial: no IO request", 0); return 0; }
    n->ser_rd->io_SerFlags = SERF_XDISABLED;
    if (OpenDevice((CONST_STRPTR)dev, (ULONG)n->cfg.unit,
                   (struct IORequest *)n->ser_rd, 0) != 0) {
        set_err(n, "cannot open ", dev);
        s_cat(n->err, sizeof n->err, " (in use, or no such unit?)");
        return 0;
    }
    n->ser_open = 1;
    n->ser_rd->IOSer.io_Command = SDCMD_SETPARAMS;
    n->ser_rd->io_Baud = (ULONG)n->cfg.baud;
    n->ser_rd->io_ReadLen = 8;
    n->ser_rd->io_WriteLen = 8;
    n->ser_rd->io_StopBits = 1;
    n->ser_rd->io_RBufLen = 4096;
    n->ser_rd->io_SerFlags = SERF_XDISABLED | (n->cfg.baud > 19200 ? SERF_RAD_BOOGIE : 0);
    if (DoIO((struct IORequest *)n->ser_rd) != 0) {
        set_err(n, "serial: SETPARAMS refused (baud?)", 0);
        return 0;
    }
    /* the write request is a copy of the opened read request */
    memcpy(n->ser_wr, n->ser_rd, sizeof(struct IOExtSer));
    n->ser_wr_busy = 0;
    return 1;
}

/* Reaps a finished write and starts the next from the queue. Never waits:
   a game tick must not stall on a line that is slow, or that nobody is
   listening on (WinUAE with no serial port configured, a cable pulled). */
static void ser_kick(gta_net *n)
{
    int k;
    if (n->ser_wr_busy) {
        if (!CheckIO((struct IORequest *)n->ser_wr)) return;
        WaitIO((struct IORequest *)n->ser_wr);
        n->ser_wr_busy = 0;
    }
    if (n->ser_q_len == 0) return;
    k = n->ser_q_len < (int)sizeof n->ser_txbuf ? n->ser_q_len : (int)sizeof n->ser_txbuf;
    memcpy(n->ser_txbuf, n->ser_q, (size_t)k);
    memmove(n->ser_q, n->ser_q + k, (size_t)(n->ser_q_len - k));
    n->ser_q_len -= k;
    n->ser_wr->IOSer.io_Command = CMD_WRITE;
    n->ser_wr->IOSer.io_Data = (APTR)n->ser_txbuf;
    n->ser_wr->IOSer.io_Length = (ULONG)k;
    SendIO((struct IORequest *)n->ser_wr);
    n->ser_wr_busy = 1;
}

/* queues one frame; 0 = the queue is full (the line is not draining) */
static int ser_write(gta_net *n, const unsigned char *pkt, int len)
{
    ser_kick(n);
    if (n->ser_q_len + len + 1 > (int)sizeof n->ser_q) return 0;
    n->ser_q[n->ser_q_len] = GTA_NET_SYNC;
    memcpy(n->ser_q + n->ser_q_len + 1, pkt, (size_t)len);
    n->ser_q_len += len + 1;
    ser_kick(n);
    return 1;
}

/* reads whatever is buffered, never waits: bytes into buf, count returned */
static int ser_read(gta_net *n, unsigned char *buf, int cap)
{
    ULONG avail;
    ser_kick(n);
    n->ser_rd->IOSer.io_Command = SDCMD_QUERY;
    if (DoIO((struct IORequest *)n->ser_rd) != 0) return -1;
    avail = n->ser_rd->IOSer.io_Actual;
    if (avail == 0) return 0;
    if (avail > (ULONG)cap) avail = (ULONG)cap;
    n->ser_rd->IOSer.io_Command = CMD_READ;
    n->ser_rd->IOSer.io_Data = (APTR)buf;
    n->ser_rd->IOSer.io_Length = avail;
    if (DoIO((struct IORequest *)n->ser_rd) != 0) return -1;
    return (int)n->ser_rd->IOSer.io_Actual;
}

static void ser_close(gta_net *n)
{
    if (n->ser_open) {
        if (n->ser_wr_busy) {
            /* abort the frame still going out rather than hang on a line
               nobody listens to; whatever is queued behind it is dropped */
            if (!CheckIO((struct IORequest *)n->ser_wr))
                AbortIO((struct IORequest *)n->ser_wr);
            WaitIO((struct IORequest *)n->ser_wr);
            n->ser_wr_busy = 0;
        }
        CloseDevice((struct IORequest *)n->ser_rd);
        n->ser_open = 0;
    }
    if (n->ser_wr) DeleteIORequest((struct IORequest *)n->ser_wr);
    if (n->ser_rd) DeleteIORequest((struct IORequest *)n->ser_rd);
    if (n->ser_port) DeleteMsgPort(n->ser_port);
    n->ser_wr = 0; n->ser_rd = 0; n->ser_port = 0;
}

#else /* ------------------------------------------- host: POSIX sockets */

static int udp_resolve(const char *addr, unsigned short port, struct sockaddr_in *sa)
{
    struct addrinfo hints, *res = 0;
    memset(sa, 0, sizeof *sa);
    sa->sin_family = AF_INET;
    sa->sin_port = htons(port);
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(addr, 0, &hints, &res) != 0 || !res) return 0;
    sa->sin_addr = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
    freeaddrinfo(res);
    return 1;
}

static int udp_open(gta_net *n)
{
    struct sockaddr_in me;
    int fl;
    unsigned short port = n->cfg.port;
    n->sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (n->sock < 0) { set_err(n, "socket() failed: ", strerror(errno)); return 0; }
    memset(&me, 0, sizeof me);
    me.sin_family = AF_INET;
    me.sin_addr.s_addr = htonl(INADDR_ANY);
    me.sin_port = htons(n->cfg.host ? port : n->cfg.local_port);
    if (bind((int)n->sock, (struct sockaddr *)&me, sizeof me) < 0) {
        set_err(n, "bind() failed: ", strerror(errno));
        return 0;
    }
    fl = fcntl((int)n->sock, F_GETFL, 0);
    if (fl < 0 || fcntl((int)n->sock, F_SETFL, fl | O_NONBLOCK) < 0) {
        set_err(n, "O_NONBLOCK failed: ", strerror(errno));
        return 0;
    }
    if (!n->cfg.host) {
        if (!n->cfg.addr || !udp_resolve(n->cfg.addr, port, &n->peer[0].sa)) {
            set_err(n, "cannot resolve host address ", n->cfg.addr ? n->cfg.addr : "(none)");
            return 0;
        }
        n->peer[0].used = 1;
        n->peer[0].id = -1;
    }
    return 1;
}

static int udp_send(gta_net *n, net_peer *p, const unsigned char *pkt, int len)
{
    return sendto((int)n->sock, pkt, (size_t)len, 0, (struct sockaddr *)&p->sa,
                  sizeof p->sa) == len;
}

static int udp_recv(gta_net *n, unsigned char *buf, int cap, int *len,
                    struct sockaddr_in *from)
{
    socklen_t fl = sizeof *from;
    long r = (long)recvfrom((int)n->sock, buf, (size_t)cap, 0,
                            (struct sockaddr *)from, &fl);
    if (r < 0) return 0;   /* EAGAIN, or an ICMP error: not fatal for datagrams */
    *len = (int)r;
    return 1;
}

static void udp_close(gta_net *n)
{
    if (n->sock >= 0) close((int)n->sock);
    n->sock = -1;
}

static int same_addr(const struct sockaddr_in *a, const struct sockaddr_in *b)
{
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

static int ser_open(gta_net *n)
{
    if (n->cfg.host_fd < 0) { set_err(n, "serial: no cable on this host (cfg.host_fd)", 0); return 0; }
    return 1;
}

static int ser_write(gta_net *n, const unsigned char *pkt, int len)
{
    unsigned char b[GTA_NET_MAXPKT + 1];
    b[0] = GTA_NET_SYNC;
    memcpy(b + 1, pkt, (size_t)len);
    return write(n->cfg.host_fd, b, (size_t)(len + 1)) == len + 1;
}

static int ser_read(gta_net *n, unsigned char *buf, int cap)
{
    long r = (long)read(n->cfg.host_fd, buf, (size_t)cap);
    if (r < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? 0 : -1;
    return (int)r;
}

static void ser_close(gta_net *n)
{
    (void)n;   /* the fd belongs to the caller */
}

#endif

/* ========================================================= public part */

void gta_net_defaults(gta_net_cfg *cfg)
{
    memset(cfg, 0, sizeof *cfg);
    cfg->kind = GTA_NET_UDP;
    cfg->port = GTA_NET_PORT;
    cfg->baud = 19200;
    cfg->host_fd = -1;
}

static void describe(gta_net *n)
{
    n->desc[0] = 0;
    if (n->cfg.kind == GTA_NET_UDP) {
        s_cat(n->desc, sizeof n->desc, n->cfg.host ? "udp host :" : "udp join ");
        if (!n->cfg.host) { s_cat(n->desc, sizeof n->desc, n->cfg.addr ? n->cfg.addr : "?"); s_cat(n->desc, sizeof n->desc, ":"); }
        s_catu(n->desc, sizeof n->desc, n->cfg.port);
    } else {
        s_cat(n->desc, sizeof n->desc, "serial ");
        s_cat(n->desc, sizeof n->desc, n->cfg.device ? n->cfg.device : "serial.device");
        s_cat(n->desc, sizeof n->desc, " unit ");
        s_catu(n->desc, sizeof n->desc, (unsigned long)n->cfg.unit);
        s_cat(n->desc, sizeof n->desc, " ");
        s_catu(n->desc, sizeof n->desc, (unsigned long)n->cfg.baud);
        s_cat(n->desc, sizeof n->desc, " baud");
    }
    s_cat(n->desc, sizeof n->desc, ", id ");
    s_catu(n->desc, sizeof n->desc, (unsigned long)n->cfg.my_id);
}

static void free_net(gta_net *n)
{
    if (n->cfg.kind == GTA_NET_UDP) udp_close(n); else ser_close(n);
    free(n);
}

gta_net *gta_net_open(const gta_net_cfg *cfg, char *err, int errlen)
{
    gta_net *n;
    int ok;
    copy_err(err, errlen, "");
    if (!cfg || (cfg->kind != GTA_NET_UDP && cfg->kind != GTA_NET_SERIAL)) {
        copy_err(err, errlen, "unknown link kind");
        return 0;
    }
    if (cfg->my_id < 0 || cfg->my_id > 254) {
        copy_err(err, errlen, "sender id must be 0..254");
        return 0;
    }
    n = (gta_net *)malloc(sizeof *n);
    if (!n) { copy_err(err, errlen, "out of memory"); return 0; }
    memset(n, 0, sizeof *n);
    n->cfg = *cfg;
    if (!n->cfg.port) n->cfg.port = GTA_NET_PORT;
    if (n->cfg.baud <= 0) n->cfg.baud = 19200;
    n->sock = -1;
    gta_net_framer_init(&n->fr);
    describe(n);
    ok = (n->cfg.kind == GTA_NET_UDP) ? udp_open(n) : ser_open(n);
    if (!ok) {
        copy_err(err, errlen, n->err);
        free_net(n);
        return 0;
    }
    n->state = (n->cfg.kind == GTA_NET_UDP && n->cfg.host) ? GTA_NET_ST_WAIT : GTA_NET_ST_OPEN;
    return n;
}

void gta_net_close(gta_net *n)
{
    if (n) free_net(n);
}

int gta_net_send(gta_net *n, unsigned long tick, const void *data, int len)
{
    unsigned char pkt[GTA_NET_MAXPKT];
    int plen, i, sent = 0;
    if (!n || n->state == GTA_NET_ST_ERROR) return -1;
    plen = gta_net_encode(pkt, n->cfg.my_id, n->tx_seq, tick, data, len);
    if (plen < 0) { set_err(n, "send: payload too long", 0); return -1; }
    n->tx_seq = (n->tx_seq + 1) & 0xFFFF;
    if (n->cfg.kind == GTA_NET_SERIAL) {
        if (!ser_write(n, pkt, plen)) { n->st.txerr++; return 0; }
        n->st.sent++;
        return 1;
    }
    for (i = 0; i < GTA_NET_MAXPEERS; i++) {
        if (!n->peer[i].used) continue;
        if (udp_send(n, &n->peer[i], pkt, plen)) { n->st.sent++; sent++; }
        else n->st.txerr++;
    }
    return sent;
}

/* sequence check: 1 = deliver (m->gap set), 0 = drop as old/duplicate */
static int seq_accept(gta_net *n, gta_net_msg *m)
{
    int id = m->sender & 0xFF;
    unsigned int d;
    if (!n->rx_seen[id]) {
        n->rx_seen[id] = 1;
        n->rx_next[id] = (unsigned short)((m->seq + 1) & 0xFFFF);
        return 1;
    }
    d = (m->seq - n->rx_next[id]) & 0xFFFF;
    if (d >= 0x8000) { n->st.dup++; return 0; }
    m->gap = (int)d;
    n->st.lost += d;
    n->rx_next[id] = (unsigned short)((m->seq + 1) & 0xFFFF);
    return 1;
}

static void learn_peer(gta_net *n, int id, const struct sockaddr_in *from)
{
    int i, freeslot = -1;
    for (i = 0; i < GTA_NET_MAXPEERS; i++) {
        if (n->peer[i].used && n->peer[i].id == id) {
            n->peer[i].sa = *from;   /* a joiner may come back on a new port */
            return;
        }
        if (!n->peer[i].used && freeslot < 0) freeslot = i;
    }
    if (freeslot < 0) return;    /* full: heard, but not sent to */
    n->peer[freeslot].used = 1;
    n->peer[freeslot].id = id;
    n->peer[freeslot].sa = *from;
    n->state = GTA_NET_ST_OPEN;
}

int gta_net_poll(gta_net *n, gta_net_msg *m)
{
    unsigned char buf[sizeof(((gta_net_framer *)0)->buf)];   /* >= GTA_NET_MAXPKT, and room for a whole framer refill */
    int len;
    if (!n || n->state == GTA_NET_ST_ERROR) return -1;
    if (n->cfg.kind == GTA_NET_SERIAL) {
        for (;;) {
            int r;
            if (gta_net_framer_next(&n->fr, buf, &len)) {
                n->st.bad = n->fr.bad;
                if (!gta_net_decode(buf, len, m)) continue;  /* cannot happen: the framer checked it */
                if (m->sender == n->cfg.my_id) continue;     /* our own echo on a looped line */
                if (!seq_accept(n, m)) continue;
                n->st.recvd++;
                return 1;
            }
            n->st.bad = n->fr.bad;
            r = ser_read(n, buf, (int)sizeof n->fr.buf - n->fr.fill);
            if (r < 0) { n->state = GTA_NET_ST_ERROR; set_err(n, "serial read failed", 0); return -1; }
            if (r == 0) return 0;
            gta_net_framer_feed(&n->fr, buf, r);
        }
    }
    for (;;) {
        struct sockaddr_in from;
        if (!udp_recv(n, buf, (int)sizeof buf, &len, &from)) return 0;
        if (!gta_net_decode(buf, len, m)) { n->st.bad++; continue; }
        if (n->cfg.host) {
            learn_peer(n, m->sender, &from);
        } else if (!same_addr(&from, &n->peer[0].sa)) {
            n->st.bad++;           /* not from our host */
            continue;
        }
        if (!seq_accept(n, m)) continue;
        n->st.recvd++;
        return 1;
    }
}

int gta_net_state(const gta_net *n)
{
    return n ? n->state : GTA_NET_ST_CLOSED;
}

const char *gta_net_error(const gta_net *n)
{
    return n ? n->err : "not open";
}

const char *gta_net_describe(const gta_net *n)
{
    return n ? n->desc : "closed";
}

void gta_net_get_stats(const gta_net *n, gta_net_stats *s)
{
    if (n) *s = n->st; else memset(s, 0, sizeof *s);
}

int gta_net_peers(const gta_net *n)
{
    int i, c = 0;
    if (!n) return 0;
    for (i = 0; i < GTA_NET_MAXPEERS; i++) if (n->peer[i].used) c++;
    return c;
}
