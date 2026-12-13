/* gta_net.h - the message link for lockstep multiplayer (MULTIPLAYER_PLAN.md 5b).
 *
 * One small interface, two back ends:
 *
 *   GTA_NET_UDP     UDP datagrams through bsdsocket.library (AmigaOS with
 *                   Roadshow/AmiTCP/Miami, AROS, MorphOS). The library is
 *                   opened at run time with OpenLibrary, so a machine with no
 *                   TCP/IP stack still starts the game: gta_net_open() just
 *                   fails with an error string. On the host (no __amigaos__)
 *                   the same back end is plain POSIX sockets, for tools/nettest.c.
 *   GTA_NET_SERIAL  raw bytes through serial.device, for a null-modem cable
 *                   between two Amigas. A sync byte frames each packet; the
 *                   packet's own checksum finds the frame again after noise.
 *                   On the host, a file descriptor (cfg.host_fd) stands in for
 *                   the cable.
 *
 * Every packet, on either link, is
 *
 *   0  'G'            magic
 *   1  1              version
 *   2  sender id      0..254, the player slot of whoever sent it
 *   3  length         payload bytes, 0..GTA_NET_MAXPAY
 *   4  seq   (u16 BE) per-sender packet counter, +1 for every packet sent
 *   6  tick  (u32 BE) the simulation tick the payload belongs to
 *  10  payload
 *  10+len  Fletcher-16 (u16 BE) over bytes 0 .. 10+len-1
 *
 * and on the serial line each packet is preceded by GTA_NET_SYNC (0xA5).
 * A bad checksum is dropped and counted (stats.bad); a jump in seq is counted
 * as lost packets and reported in msg.gap; an old or repeated seq is dropped
 * and counted (stats.dup). Nothing is retransmitted: the lockstep layer on top
 * decides what to do about a hole (resend its inputs for the last N ticks in
 * every packet, which costs a few bytes and needs no acknowledgements).
 *
 * Topology: a star. The host binds GTA_NET_PORT (or cfg.port); a joiner binds
 * any port and sends to the host. The host learns each joiner's address from
 * the first valid packet carrying that sender id, and gta_net_send() on the
 * host goes to every peer it has learned. Relaying player A's packets to
 * player B (3-4 players) is the lockstep layer's job, not this one's.
 *
 * Portable C89, no floats, no sprintf. Nothing in the game calls this yet.
 */
#ifndef GTA_NET_H
#define GTA_NET_H

#define GTA_NET_MAXPAY   64
#define GTA_NET_HDR      10
#define GTA_NET_MAXPKT   (GTA_NET_HDR + GTA_NET_MAXPAY + 2)
#define GTA_NET_SYNC     0xA5
#define GTA_NET_MAGIC    0x47      /* 'G' */
#define GTA_NET_VERSION  1
#define GTA_NET_PORT     4404
#define GTA_NET_MAXPEERS 4

#define GTA_NET_UDP      1
#define GTA_NET_SERIAL   2

/* gta_net_state() */
#define GTA_NET_ST_CLOSED 0
#define GTA_NET_ST_OPEN   1        /* joiner, or host with at least one peer */
#define GTA_NET_ST_WAIT   2        /* host with no peer learned yet */
#define GTA_NET_ST_ERROR  3

typedef struct gta_net_cfg {
    int kind;                /* GTA_NET_UDP or GTA_NET_SERIAL */
    int host;                /* 1 = host, 0 = join */
    int my_id;               /* sender id written into every packet, 0..254 */
    /* UDP */
    const char *addr;        /* join: the host's address, dotted quad or name */
    unsigned short port;     /* the host's port; 0 = GTA_NET_PORT */
    unsigned short local_port; /* join: own port, 0 = any */
    /* serial */
    const char *device;      /* 0 = "serial.device" */
    int unit;
    long baud;               /* 0 = 19200 */
    int host_fd;             /* host build only: a stream fd standing in for the cable; -1 = none */
} gta_net_cfg;

typedef struct gta_net_msg {
    unsigned long tick;
    int sender;
    int len;
    unsigned int seq;
    int gap;                 /* packets from this sender missing just before this one */
    unsigned char data[GTA_NET_MAXPAY];
} gta_net_msg;

typedef struct gta_net_stats {
    unsigned long sent;      /* packets handed to the link (per destination) */
    unsigned long recvd;     /* valid packets delivered by gta_net_poll */
    unsigned long bad;       /* bad checksum / bad header / truncated */
    unsigned long lost;      /* sum of the seq gaps seen */
    unsigned long dup;       /* old or repeated seq, dropped */
    unsigned long txerr;     /* sends the link refused */
} gta_net_stats;

typedef struct gta_net gta_net;

/* Fills cfg with defaults: UDP, join, id 0, port GTA_NET_PORT, serial unit 0
   at 19200, host_fd -1. */
void gta_net_defaults(gta_net_cfg *cfg);

/* Opens the link. Returns 0 and writes a reason into err (always
   NUL-terminated, may be truncated) when it cannot - no TCP stack, no such
   device, port taken, bad address. */
gta_net *gta_net_open(const gta_net_cfg *cfg, char *err, int errlen);

/* Sends one message. Returns how many destinations it went to (0 for a host
   that has not heard from anyone yet), -1 on a link error (see
   gta_net_error). len must be 0..GTA_NET_MAXPAY. Never blocks: on serial
   the frame joins a 1 KB queue that drains through an asynchronous
   CMD_WRITE (gta_net_poll keeps it moving); a full queue - a line that is
   not draining - returns 0 and counts stats.txerr. */
int gta_net_send(gta_net *n, unsigned long tick, const void *data, int len);

/* Takes one received message, without blocking. 1 = *m filled, 0 = nothing
   waiting, -1 = the link failed (see gta_net_error). Bad, duplicate and old
   packets are counted and skipped, never returned. */
int gta_net_poll(gta_net *n, gta_net_msg *m);

void gta_net_close(gta_net *n);

int gta_net_state(const gta_net *n);
const char *gta_net_error(const gta_net *n);   /* "" when there is none */
const char *gta_net_describe(const gta_net *n); /* "udp host :4404, 1 peer" etc */
void gta_net_get_stats(const gta_net *n, gta_net_stats *s);
int gta_net_peers(const gta_net *n);

/* The wire format on its own, for tests and for the serial framer.
   encode returns the packet length (GTA_NET_HDR + len + 2), or -1 when len
   is out of range. decode returns 1 for a valid packet, 0 for a bad one. */
unsigned int gta_net_fletcher16(const unsigned char *p, int len);
int gta_net_encode(unsigned char *out, int sender, unsigned int seq,
                   unsigned long tick, const void *data, int len);
int gta_net_decode(const unsigned char *pkt, int pktlen, gta_net_msg *m);

/* The serial framer: feed it bytes in any chunks, take whole packets out.
   It hunts for GTA_NET_SYNC, checks header and checksum, and on a bad frame
   skips one byte and hunts again, so noise costs only the frames it hit. */
typedef struct gta_net_framer {
    unsigned char buf[2 * (GTA_NET_MAXPKT + 1)];
    int fill;
    unsigned long bad;       /* frames rejected */
    unsigned long junk;      /* bytes skipped while hunting for a sync */
} gta_net_framer;

void gta_net_framer_init(gta_net_framer *f);
/* Copies up to n bytes in; returns how many it took (it stops when full -
   take packets out with _next and feed the rest). */
int gta_net_framer_feed(gta_net_framer *f, const unsigned char *p, int n);
/* 1 = a valid packet copied to pkt (GTA_NET_MAXPKT bytes of room), its
   length in *len; 0 = need more bytes. */
int gta_net_framer_next(gta_net_framer *f, unsigned char *pkt, int *len);

#endif
