/* netprobe.c - a standalone test of the multiplayer link (native/gta_net.c).
 *
 * NOT linked into the game. Built by tools/bin/build.sh as build/netprobe
 * (Amiga) and buildable on the host too:
 *   gcc -std=c89 -pedantic -o netprobe tools/netprobe.c native/gta_net.c
 *
 *   netprobe                          args from PROGDIR:netprobe.txt, else selftest
 *   netprobe selftest [port]          UDP host + joiner in this one process over
 *                                     127.0.0.1, then serial.device open/send/close
 *   netprobe host [port] [n]          wait for joiners, send n packets, echo theirs
 *   netprobe join <addr> [port] [n]   send n packets to a host, print replies
 *   netprobe serhost [unit] [baud] [n]  the same over serial.device
 *   netprobe serjoin [unit] [baud] [n]
 *
 * Every packet's payload is "<who> <k>"; a received one is printed with its
 * tick, sender, seq and gap, and a host echoes each joiner packet back as
 * "echo <payload>". At the end the link's counters are printed, then
 * "netprobe done" and "autodrive done" - the second line is what the test
 * harness (winuae/harness/ssh-test.ps1) waits for, because the harness runs
 * whatever binary it is given as AmiGTA, with stdout going to gta.log.
 *
 * Started with NO arguments (that is how the harness's `run` loop starts it)
 * it then waits for Work:reload.txt like the game does, deletes it and exits
 * with RC 5, so the next test can reload the emulator's program as usual.
 * Started with arguments from a Shell it just exits.
 */
#ifndef __amigaos__
#define _POSIX_C_SOURCE 200112L
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../native/gta_net.h"

#ifdef __amigaos__
#include <proto/exec.h>
#include <proto/dos.h>
#define PROBE_DIR "PROGDIR:"
static void sleep_ticks(long t) { Delay(t); }            /* 1/50 s */
#else
#include <time.h>
#define PROBE_DIR ""
static void sleep_ticks(long t)
{
    struct timespec ts;
    ts.tv_sec = t / 50;
    ts.tv_nsec = (t % 50) * 20000000L;
    nanosleep(&ts, 0);
}
#endif

static void say(const char *s) { printf("%s\n", s); fflush(stdout); }

static void print_msg(const char *who, const gta_net_msg *m)
{
    char txt[GTA_NET_MAXPAY + 1];
    int i;
    for (i = 0; i < m->len; i++) txt[i] = (m->data[i] >= 32 && m->data[i] < 127) ? (char)m->data[i] : '.';
    txt[m->len] = 0;
    printf("%s rx tick %lu from %d seq %u gap %d: \"%s\"\n",
           who, m->tick, m->sender, m->seq, m->gap, txt);
    fflush(stdout);
}

static void print_stats(const char *who, const gta_net *n)
{
    gta_net_stats s;
    gta_net_get_stats(n, &s);
    printf("%s stats: sent %lu recvd %lu bad %lu lost %lu dup %lu txerr %lu peers %d\n",
           who, s.sent, s.recvd, s.bad, s.lost, s.dup, s.txerr, gta_net_peers(n));
    fflush(stdout);
}

/* builds "<who> <k>" without sprintf */
static int payload(char *out, const char *who, unsigned long k)
{
    char t[12];
    int i = 11, n;
    t[i] = 0;
    do { t[--i] = (char)('0' + (int)(k % 10)); k /= 10; } while (k && i > 0);
    n = (int)strlen(who);
    if (n > 40) n = 40;
    memcpy(out, who, (size_t)n);
    out[n++] = ' ';
    strcpy(out + n, t + i);
    return (int)strlen(out);
}

static unsigned short arg_port(int argc, char **argv, int i)
{
    return (unsigned short)(argc > i ? atoi(argv[i]) : GTA_NET_PORT);
}

/* ------------------------------------------------------------ selftest */

static int selftest_udp(unsigned short port)
{
    gta_net_cfg hc, jc;
    gta_net *h, *j;
    gta_net_msg m;
    char err[128], buf[48];
    int k, t, back = 0, there = 0;

    printf("selftest: UDP over 127.0.0.1 port %u\n", (unsigned)port); fflush(stdout);
    gta_net_defaults(&hc);
    hc.host = 1; hc.my_id = 0; hc.port = port;
    h = gta_net_open(&hc, err, sizeof err);
    if (!h) { printf("selftest: UDP host: OPEN FAILED: %s\n", err); fflush(stdout); return 0; }
    gta_net_defaults(&jc);
    jc.my_id = 1; jc.addr = "127.0.0.1"; jc.port = port;
    j = gta_net_open(&jc, err, sizeof err);
    if (!j) {
        printf("selftest: UDP join: OPEN FAILED: %s\n", err); fflush(stdout);
        gta_net_close(h);
        return 0;
    }
    printf("selftest: opened %s / %s\n", gta_net_describe(h), gta_net_describe(j)); fflush(stdout);
    for (k = 0; k < 20; k++) {
        gta_net_send(j, (unsigned long)k, buf, payload(buf, "join", (unsigned long)k));
        for (t = 0; t < 50; t++) {
            if (gta_net_poll(h, &m) == 1) {
                there++;
                if (k < 3) print_msg("host", &m);
                gta_net_send(h, m.tick, buf, payload(buf, "host", m.tick));
                break;
            }
            sleep_ticks(1);
        }
        for (t = 0; t < 50; t++) {
            if (gta_net_poll(j, &m) == 1) { back++; if (k < 3) print_msg("join", &m); break; }
            sleep_ticks(1);
        }
    }
    printf("selftest: UDP %d/20 arrived at the host, %d/20 came back\n", there, back);
    print_stats("host", h);
    print_stats("join", j);
    gta_net_close(j);
    gta_net_close(h);
    return there == 20 && back == 20;
}

static int selftest_serial(int unit, long baud)
{
    gta_net_cfg c;
    gta_net *n;
    gta_net_msg m;
    char err[128], buf[48];
    int k, got = 0;

    printf("selftest: serial.device unit %d at %ld baud (no cable expected)\n", unit, baud);
    fflush(stdout);
    gta_net_defaults(&c);
    c.kind = GTA_NET_SERIAL; c.host = 1; c.my_id = 0; c.unit = unit; c.baud = baud;
    n = gta_net_open(&c, err, sizeof err);
    if (!n) { printf("selftest: serial: OPEN FAILED: %s\n", err); fflush(stdout); return 0; }
    printf("selftest: opened %s\n", gta_net_describe(n)); fflush(stdout);
    for (k = 0; k < 3; k++) gta_net_send(n, (unsigned long)k, buf, payload(buf, "ser", (unsigned long)k));
    for (k = 0; k < 50; k++) {          /* 1 s: anything coming back is a loop plug */
        while (gta_net_poll(n, &m) == 1) { got++; print_msg("serial", &m); }
        sleep_ticks(1);
    }
    print_stats("serial", n);
    gta_net_close(n);
    printf("selftest: serial opened, sent, polled and closed without hanging (%d received)\n", got);
    fflush(stdout);
    return 1;
}

/* ---------------------------------------------------- host / join runs */

static int run_link(gta_net_cfg *c, int count)
{
    gta_net *n;
    gta_net_msg m;
    char err[128], buf[GTA_NET_MAXPAY + 8];
    const char *who = c->host ? "host" : "join";
    long t, quiet = 0, limit = 50L * 120;   /* give up after 2 minutes */
    int sent = 0;

    n = gta_net_open(c, err, sizeof err);
    if (!n) { printf("%s: OPEN FAILED: %s\n", who, err); fflush(stdout); return 0; }
    printf("%s: opened %s, sending %d packets, 1 every 0.1 s\n", who, gta_net_describe(n), count);
    fflush(stdout);
    for (t = 0; t < limit; t++) {
        int r;
        while ((r = gta_net_poll(n, &m)) == 1) {
            print_msg(who, &m);
            quiet = 0;
            if (c->host && m.len < GTA_NET_MAXPAY - 5) {
                memcpy(buf, "echo ", 5);
                memcpy(buf + 5, m.data, (size_t)m.len);
                gta_net_send(n, m.tick, buf, m.len + 5);
            }
        }
        if (r < 0) { printf("%s: LINK ERROR: %s\n", who, gta_net_error(n)); break; }
        if (sent < count && t % 5 == 0 &&
            (!c->host || gta_net_state(n) == GTA_NET_ST_OPEN)) {
            int d = gta_net_send(n, (unsigned long)t, buf, payload(buf, who, (unsigned long)sent));
            if (d < 0) { printf("%s: SEND ERROR: %s\n", who, gta_net_error(n)); break; }
            sent++;
        }
        if (sent >= count && ++quiet > 150) break;   /* 3 s of silence after the last one */
        sleep_ticks(1);
    }
    if (t >= limit) { printf("%s: gave up after 2 minutes\n", who); fflush(stdout); }
    print_stats(who, n);
    gta_net_close(n);
    return 1;
}

/* ---------------------------------------------------------------- main */

static int split(char *line, char **av, int max)
{
    int n = 0;
    char *p = line;
    while (*p && n < max) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') *p++ = 0;
        if (!*p) break;
        av[n++] = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
    }
    return n;
}

int main(int argc, char **argv)
{
    static char line[256];
    char *fav[16];
    int from_run = (argc < 2);
    int ok = 1;

    say("netprobe: the gta_net link test (MULTIPLAYER_PLAN.md 5b)");
    if (argc < 2) {
        FILE *f = fopen(PROBE_DIR "netprobe.txt", "r");
        fav[0] = argv[0];
        argc = 1;
        if (f) {
            if (fgets(line, sizeof line, f)) argc = 1 + split(line, fav + 1, 14);
            fclose(f);
            say("netprobe: arguments from netprobe.txt");
        }
        argv = fav;
    }
    if (argc < 2 || strcmp(argv[1], "selftest") == 0) {
        int u = selftest_udp(arg_port(argc, argv, 2));
        int s = selftest_serial(0, 19200);
        printf("netprobe: selftest UDP %s, serial %s\n", u ? "PASS" : "FAIL", s ? "PASS" : "FAIL");
        ok = u && s;
    } else if (strcmp(argv[1], "host") == 0 || strcmp(argv[1], "join") == 0) {
        gta_net_cfg c;
        int join = strcmp(argv[1], "join") == 0;
        gta_net_defaults(&c);
        c.host = !join;
        c.my_id = join ? 1 : 0;
        if (join) {
            if (argc < 3) { say("netprobe: join needs an address"); return 10; }
            c.addr = argv[2];
            c.port = arg_port(argc, argv, 3);
            ok = run_link(&c, argc > 4 ? atoi(argv[4]) : 20);
        } else {
            c.port = arg_port(argc, argv, 2);
            ok = run_link(&c, argc > 3 ? atoi(argv[3]) : 20);
        }
    } else if (strcmp(argv[1], "serhost") == 0 || strcmp(argv[1], "serjoin") == 0) {
        gta_net_cfg c;
        gta_net_defaults(&c);
        c.kind = GTA_NET_SERIAL;
        c.host = strcmp(argv[1], "serhost") == 0;
        c.my_id = c.host ? 0 : 1;
        c.unit = argc > 2 ? atoi(argv[2]) : 0;
        c.baud = argc > 3 ? atol(argv[3]) : 19200;
        ok = run_link(&c, argc > 4 ? atoi(argv[4]) : 20);
    } else {
        say("usage: netprobe [selftest [port] | host [port] [n] | join <addr> [port] [n] |");
        say("                 serhost [unit] [baud] [n] | serjoin [unit] [baud] [n]]");
        ok = 0;
    }
    say("netprobe done");
    say("autodrive done");

#ifdef __amigaos__
    if (from_run) {
        /* the harness's reload, as in the game: Work:reload.txt -> RC 5 */
        for (;;) {
            FILE *rf = fopen(PROBE_DIR "reload.txt", "r");
            if (rf) {
                fclose(rf);
                remove(PROBE_DIR "reload.txt");
                say("netprobe: reload.txt seen, leaving with RC 5");
                return 5;
            }
            if (SetSignal(0L, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) break;
            Delay(25);
        }
    }
#else
    (void)from_run;
#endif
    return ok ? 0 : 1;
}
