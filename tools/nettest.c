/* nettest.c - host unit test for native/gta_net.c (the multiplayer link).
 *
 *   gcc -std=c89 -pedantic -Wall -Wextra -o build/host/nettest tools/nettest.c native/gta_net.c
 *   build/host/nettest [port]
 *
 * What it checks, in order:
 *   1. the wire format: encode/decode round trip, every single-bit flip of a
 *      packet rejected, bad lengths rejected;
 *   2. the serial framer on a byte stream: 2000 frames fed in random chunk
 *      sizes with random junk between them and 1 frame in 8 corrupted - every
 *      intact frame must come out, no corrupted one may;
 *   3. UDP over localhost: a host and a joiner, the host learning the joiner,
 *      200 messages each way, then injected garbage, a duplicate, a seq jump
 *      (lost packets) and a stranger's packet, each counted where it belongs;
 *   4. the serial back end over a socketpair (the "cable"), with noise,
 *      a truncated frame and a corrupted frame on the line.
 * Prints PASS/FAIL per check and "NETTEST OK" / "NETTEST FAILED" at the end.
 */
#define _POSIX_C_SOURCE 200112L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>
#include "../native/gta_net.h"

static int fails = 0;

static void check(int ok, const char *what)
{
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) fails++;
}

static unsigned long rs = 12345;
static unsigned int rnd(unsigned int n)
{
    rs = rs * 1103515245UL + 12345UL;
    return (unsigned int)((rs >> 16) & 0x7FFF) % n;
}

static void nap(void)
{
    struct timespec t;
    t.tv_sec = 0;
    t.tv_nsec = 2000000L;   /* 2 ms */
    nanosleep(&t, 0);
}

/* poll until a message arrives or ~1 s passes */
static int poll_wait(gta_net *n, gta_net_msg *m)
{
    int i, r;
    for (i = 0; i < 500; i++) {
        r = gta_net_poll(n, m);
        if (r != 0) return r;
        nap();
    }
    return 0;
}

static void drain(gta_net *n)
{
    gta_net_msg m;
    int i;
    for (i = 0; i < 50; i++) { while (gta_net_poll(n, &m) > 0) ; nap(); }
}

/* ------------------------------------------------------------ 1. wire */

static void test_wire(void)
{
    unsigned char p[GTA_NET_MAXPKT], q[GTA_NET_MAXPKT];
    unsigned char pay[GTA_NET_MAXPAY];
    gta_net_msg m;
    int i, len, bit, ok = 1;
    for (i = 0; i < GTA_NET_MAXPAY; i++) pay[i] = (unsigned char)(i * 7 + 3);
    len = gta_net_encode(p, 3, 0xBEEF, 0x12345678UL, pay, 40);
    check(len == GTA_NET_HDR + 40 + 2, "encode length");
    check(gta_net_decode(p, len, &m) == 1 && m.sender == 3 && m.seq == 0xBEEF &&
          m.tick == 0x12345678UL && m.len == 40 && memcmp(m.data, pay, 40) == 0,
          "decode round trip");
    for (bit = 0; bit < len * 8; bit++) {
        memcpy(q, p, (size_t)len);
        q[bit >> 3] ^= (unsigned char)(1 << (bit & 7));
        if (gta_net_decode(q, len, &m)) ok = 0;
    }
    check(ok, "every single-bit flip rejected");
    check(gta_net_decode(p, len - 1, &m) == 0, "truncated packet rejected");
    check(gta_net_encode(q, 0, 0, 0, pay, GTA_NET_MAXPAY + 1) == -1, "oversize payload refused");
    len = gta_net_encode(p, 0, 0, 0, 0, 0);
    check(len == GTA_NET_HDR + 2 && gta_net_decode(p, len, &m) == 1 && m.len == 0,
          "empty payload");
}

/* ---------------------------------------------------------- 2. framer */

static void test_framer(void)
{
    static unsigned char stream[200000];
    static unsigned char intact[2000];
    int slen = 0, i, k, frames = 2000, got = 0, wrong = 0, pos;
    unsigned long want = 0;
    gta_net_framer f;
    unsigned char pkt[GTA_NET_MAXPKT];
    int plen;
    gta_net_msg m;

    for (i = 0; i < frames; i++) {
        unsigned char pay[GTA_NET_MAXPAY];
        int len = (int)rnd(GTA_NET_MAXPAY + 1), j;
        int junk = rnd(4) == 0 ? (int)rnd(20) : 0;
        for (j = 0; j < junk; j++) stream[slen++] = (unsigned char)rnd(256);
        for (j = 0; j < len; j++) pay[j] = (unsigned char)rnd(256);
        stream[slen++] = GTA_NET_SYNC;
        plen = gta_net_encode(stream + slen, 1, (unsigned int)i, (unsigned long)i, pay, len);
        intact[i] = 1;
        if (rnd(8) == 0) {                       /* hit this frame */
            stream[slen + (int)rnd((unsigned)plen)] ^= (unsigned char)(1 + rnd(255));
            intact[i] = 0;
        }
        slen += plen;
        if (intact[i]) want++;
    }
    gta_net_framer_init(&f);
    pos = 0;
    while (pos < slen || f.fill) {
        int chunk = 1 + (int)rnd(40);
        if (chunk > slen - pos) chunk = slen - pos;
        k = gta_net_framer_feed(&f, stream + pos, chunk);
        pos += k;
        while (gta_net_framer_next(&f, pkt, &plen)) {
            if (!gta_net_decode(pkt, plen, &m) || m.tick >= (unsigned long)frames ||
                !intact[m.tick]) wrong++;
            else got++;
        }
        if (pos >= slen && k == 0) break;
    }
    printf("      framer: %d of %lu intact frames recovered, %d wrong, %lu rejected, %lu junk bytes\n",
           got, want, wrong, f.bad, f.junk);
    check((unsigned long)got == want, "framer recovers every intact frame");
    check(wrong == 0, "framer passes no corrupted frame");
}

/* ------------------------------------------------------------- 3. UDP */

static int raw_send(int s, unsigned short port, const unsigned char *p, int len)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(0x7F000001UL);
    return (int)sendto(s, p, (size_t)len, 0, (struct sockaddr *)&a, sizeof a);
}

static void test_udp(unsigned short port)
{
    gta_net_cfg hc, jc;
    gta_net *h, *j;
    gta_net_msg m;
    gta_net_stats hs;
    char err[128];
    unsigned char pkt[GTA_NET_MAXPKT];
    int i, ok, len, raw;
    unsigned char b[8];

    gta_net_defaults(&hc);
    hc.host = 1; hc.my_id = 0; hc.port = port;
    h = gta_net_open(&hc, err, sizeof err);
    check(h != 0, "udp host opens");
    if (!h) { printf("      %s\n", err); return; }
    check(gta_net_state(h) == GTA_NET_ST_WAIT && gta_net_send(h, 1, "x", 1) == 0,
          "udp host with no peer: WAIT, send goes nowhere");

    /* a second host on the same port must fail cleanly */
    {
        gta_net *h2 = gta_net_open(&hc, err, sizeof err);
        check(h2 == 0 && err[0], "second bind on a taken port fails with a reason");
        printf("      (reason: %s)\n", err);
        if (h2) gta_net_close(h2);
    }

    gta_net_defaults(&jc);
    jc.host = 0; jc.my_id = 1; jc.addr = "127.0.0.1"; jc.port = port;
    j = gta_net_open(&jc, err, sizeof err);
    check(j != 0, "udp joiner opens");
    if (!j) { printf("      %s\n", err); gta_net_close(h); return; }
    printf("      %s / %s\n", gta_net_describe(h), gta_net_describe(j));

    check(gta_net_send(j, 0, "hello", 5) == 1, "joiner sends hello");
    ok = poll_wait(h, &m) == 1 && m.sender == 1 && m.len == 5 && memcmp(m.data, "hello", 5) == 0;
    check(ok, "host receives hello");
    check(gta_net_peers(h) == 1 && gta_net_state(h) == GTA_NET_ST_OPEN, "host learned the joiner");

    ok = 1;
    for (i = 1; i <= 200; i++) {
        b[0] = (unsigned char)i; b[1] = (unsigned char)(i >> 8); b[2] = 0x55;
        if (gta_net_send(j, (unsigned long)i, b, 3) != 1) ok = 0;
        if (gta_net_send(h, (unsigned long)(1000 + i), b, 3) != 1) ok = 0;
        if (poll_wait(h, &m) != 1 || m.tick != (unsigned long)i || m.gap || m.data[0] != b[0]) ok = 0;
        if (poll_wait(j, &m) != 1 || m.tick != (unsigned long)(1000 + i) || m.gap || m.data[1] != b[1]) ok = 0;
    }
    check(ok, "200 messages each way, in order, no gaps");

    /* injections from a plain socket, as sender id 7 */
    raw = socket(AF_INET, SOCK_DGRAM, 0);
    fcntl(raw, F_SETFL, fcntl(raw, F_GETFL, 0) | O_NONBLOCK);
    gta_net_get_stats(h, &hs);
    len = gta_net_encode(pkt, 7, 10, 500, "a", 1); raw_send(raw, port, pkt, len);
    check(poll_wait(h, &m) == 1 && m.sender == 7 && m.seq == 10 && m.gap == 0, "id 7 seq 10 accepted");
    len = gta_net_encode(pkt, 7, 13, 503, "b", 1); raw_send(raw, port, pkt, len);
    check(poll_wait(h, &m) == 1 && m.seq == 13 && m.gap == 2, "seq 13 after 10: gap 2 reported");
    len = gta_net_encode(pkt, 7, 12, 502, "c", 1); raw_send(raw, port, pkt, len);  /* late */
    len = gta_net_encode(pkt, 7, 13, 503, "b", 1); raw_send(raw, port, pkt, len);  /* duplicate */
    len = gta_net_encode(pkt, 7, 14, 504, "d", 1); pkt[GTA_NET_HDR] ^= 0x10;
    raw_send(raw, port, pkt, len);                                                /* corrupted */
    raw_send(raw, port, (const unsigned char *)"garbage!", 8);                    /* not ours */
    len = gta_net_encode(pkt, 7, 15, 505, "e", 1); raw_send(raw, port, pkt, len);
    ok = poll_wait(h, &m) == 1 && m.seq == 15 && m.gap == 1 && m.data[0] == 'e';
    check(ok, "late + duplicate + corrupted + garbage skipped, seq 15 next with gap 1");
    {
        gta_net_stats h2;
        gta_net_get_stats(h, &h2);
        printf("      host stats: recvd %lu bad %lu lost %lu dup %lu peers %d\n",
               h2.recvd, h2.bad, h2.lost, h2.dup, gta_net_peers(h));
        check(h2.dup - hs.dup == 2 && h2.bad - hs.bad == 2 && h2.lost - hs.lost == 3,
              "counted: 2 dup, 2 bad, 3 lost");
        check(gta_net_peers(h) == 2, "host learned id 7 as a second peer");
    }
    drain(h);
    gta_net_close(j);
    check(gta_net_send(h, 9, "z", 1) == 2, "host still sends to both peers after the joiner left");
    close(raw);
    gta_net_close(h);
}

/* ---------------------------------------------- 4. serial over a pipe */

static void test_serial(void)
{
    int sv[2], i, ok;
    gta_net_cfg a, b;
    gta_net *na, *nb;
    gta_net_msg m;
    gta_net_stats st;
    char err[128];
    unsigned char pkt[GTA_NET_MAXPKT + 1];
    int len;

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) { check(0, "socketpair"); return; }
    fcntl(sv[0], F_SETFL, fcntl(sv[0], F_GETFL, 0) | O_NONBLOCK);
    fcntl(sv[1], F_SETFL, fcntl(sv[1], F_GETFL, 0) | O_NONBLOCK);
    gta_net_defaults(&a); a.kind = GTA_NET_SERIAL; a.host = 1; a.my_id = 0; a.host_fd = sv[0];
    gta_net_defaults(&b); b.kind = GTA_NET_SERIAL; b.host = 0; b.my_id = 1; b.host_fd = sv[1];
    na = gta_net_open(&a, err, sizeof err);
    nb = gta_net_open(&b, err, sizeof err);
    check(na && nb, "serial ends open on a socketpair");
    if (!na || !nb) return;
    printf("      %s\n", gta_net_describe(na));

    ok = 1;
    for (i = 0; i < 100; i++) {
        unsigned char d[4];
        d[0] = (unsigned char)i; d[1] = 0xA5; d[2] = GTA_NET_MAGIC; d[3] = 1; /* sync-lookalikes */
        if (gta_net_send(na, (unsigned long)i, d, 4) != 1) ok = 0;
        if (gta_net_send(nb, (unsigned long)(i + 5000), d, 4) != 1) ok = 0;
    }
    for (i = 0; i < 100; i++) {
        if (poll_wait(nb, &m) != 1 || m.tick != (unsigned long)i || m.data[0] != (unsigned char)i || m.gap) ok = 0;
        if (poll_wait(na, &m) != 1 || m.tick != (unsigned long)(i + 5000) || m.gap) ok = 0;
    }
    check(ok, "100 frames each way, payload full of sync-lookalike bytes");

    /* noise, a truncated frame, a corrupted frame, then two good ones */
    {
        static const unsigned char noise[] = { 0x00, 0xA5, 0x13, 0xFF, 0xA5, 0x47, 0x01, 0x02, 0x99 };
        if (write(sv[0], noise, sizeof noise) < 0) ok = 0;
        pkt[0] = GTA_NET_SYNC;
        len = gta_net_encode(pkt + 1, 0, 100, 900, "trunc", 5);
        if (write(sv[0], pkt, (size_t)(1 + len / 2)) < 0) ok = 0;       /* cut short */
        len = gta_net_encode(pkt + 1, 0, 101, 901, "bad!", 4);
        pkt[1 + GTA_NET_HDR + 1] ^= 0x40;
        if (write(sv[0], pkt, (size_t)(1 + len)) < 0) ok = 0;            /* corrupted */
    }
    gta_net_send(na, 902, "ok1", 3);   /* na's seq is 100 here: 100 and 101 were */
    gta_net_send(na, 903, "ok2", 3);   /* written by hand, so seq jumps - fine   */
    ok = poll_wait(nb, &m) == 1 && m.tick == 902 && memcmp(m.data, "ok1", 3) == 0;
    check(ok, "after noise + truncated + corrupted frame, the next good frame arrives");
    ok = poll_wait(nb, &m) == 1 && m.tick == 903;
    check(ok, "and the one after it");
    gta_net_get_stats(nb, &st);
    printf("      serial rx stats: recvd %lu bad %lu lost %lu dup %lu\n", st.recvd, st.bad, st.lost, st.dup);
    check(st.bad >= 1, "the bad frames were counted");

    gta_net_close(na);
    gta_net_close(nb);
    close(sv[0]);
    close(sv[1]);

    gta_net_defaults(&a); a.kind = GTA_NET_SERIAL;
    na = gta_net_open(&a, err, sizeof err);
    check(na == 0 && err[0], "serial with no cable fails with a reason");
    printf("      (reason: %s)\n", err);
}

int main(int argc, char **argv)
{
    unsigned short port = (unsigned short)(argc > 1 ? atoi(argv[1]) : 44044);
    printf("--- wire format\n");   test_wire();
    printf("--- serial framer\n"); test_framer();
    printf("--- udp, localhost port %u\n", (unsigned)port); test_udp(port);
    printf("--- serial back end over a socketpair\n"); test_serial();
    printf(fails ? "NETTEST FAILED (%d)\n" : "NETTEST OK\n", fails);
    return fails ? 1 : 0;
}
