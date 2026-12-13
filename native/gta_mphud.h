/* gta_mphud.h - the multiplayer HUD: opponent arrows, the scoreboard line,
 * the match clock and the event line. MULTIPLAYER_PLAN.md section 3,
 * stream E.
 *
 * DATA IN ONLY. The caller fills a gta_mphud (who is in the match, where
 * they are, their colour and score, the clock, the message) and calls the
 * two draw functions; nothing in here reads a game global. The merger
 * feeds it from players[]; until there is a second player the autodrive
 * fixture `mphud <n>` (gta_mphud_fixture) fills it with fakes.
 *
 * Nothing is new art. The arrows are the mission arrow's sprite (the first
 * of the style file's "arrow" category) through the style file's own
 * palette remaps - the same way the script's RED arrow is coloured - and
 * the text is the original's pager1.fon, drawn flat in the player's ink.
 *
 * Portable C89, no floats, no Amiga headers. Licence: MIT (ours).
 */
#ifndef GTA_MPHUD_H
#define GTA_MPHUD_H

#include "gta_tiles.h"
#include "gta_font.h"
#include "gta_render.h"

#define GTA_MPHUD_MAX     4     /* = GTA_MP_MAX */
#define GTA_MPHUD_COLOURS 4     /* yellow, red, green, cyan */
#define GTA_MPHUD_MSG     40

typedef struct {
    int  active;        /* 0: this slot is not in the match - drawn nowhere */
    long x, y;          /* 16.16 world pixels (his car's, when he drives) */
    int  colour;        /* 0..GTA_MPHUD_COLOURS-1 */
    long score;         /* frags or points, whatever the mode counts */
} gta_mphud_player;

typedef struct {
    int on;                             /* 0: the whole HUD is off */
    int self;                           /* whose screen: gets no arrow */
    gta_mphud_player p[GTA_MPHUD_MAX];
    long clock_secs;                    /* match time left, -1 = no clock */
    char msg[GTA_MPHUD_MSG];            /* the event line, "" = none */
    int  msg_colour;                    /* -1 white, else a player colour */
    int  msg_ticks;                     /* sim ticks it stays up */

    /* ours: filled by gta_mphud_draw on first use, see gta_mphud.c */
    int  inks_ok;
    unsigned char ink[GTA_MPHUD_COLOURS], white, dark;

    /* the fixture's own state (gta_mphud_fixture / gta_mphud_tick) */
    int  fx_on;
    long fx_tick;
} gta_mphud;

/* The one instance gta_main.c's hooks use. All zero = off. */
extern gta_mphud gta_mphud_state;

/* The palette remap each colour's arrow is drawn through (0 = the arrow's
 * own yellow). Exported so the merger can dress the players' peds and cars
 * to match if it wants to. */
extern const int gta_mphud_remap[GTA_MPHUD_COLOURS];

/* Put up an event line for `ticks` simulation ticks (50 a second). */
void gta_mphud_message(gta_mphud *h, const char *text, int colour, int ticks);

/* ONCE PER SIMULATION TICK: runs the message's timeout and, when the
 * fixture is on, its fake match. (sx, sy) is this screen's player, 16.16. */
void gta_mphud_tick(gta_mphud *h, long sx, long sy);

/* QUEUE THE OPPONENT ARROWS with the frame's other sprites - call it next
 * to the mission arrow's arrow_draw(). The rule is the mission arrow's:
 * along the bearing from (sx,sy), `standoff` world px out at the least;
 * an opponent on screen gets it settled just short of him, one off screen
 * gets it out at the edge of the picture pointing his way. `grid` is the
 * player's layer; `sprite` the mission arrow's sprite (-1: nothing drawn);
 * rw/rh the rendered window in screen px and `zoom` screen px per block. */
void gta_mphud_arrows(gta_mphud *h, gta_view *v, int sprite,
                      long sx, long sy, int grid, long standoff,
                      int rw, int rh, int zoom);

/* DRAW THE SCOREBOARD, THE CLOCK AND THE EVENT LINE into the chunky
 * buffer, over the rest of the HUD. (x, y, w, hgt) is the picture inside
 * the screen (the letterbox bars excluded); `font` is pager1.fon, or NULL
 * for none (then nothing is drawn but the arrows). `t` and `sprite` are
 * where the player inks come from (the arrow through each remap). */
void gta_mphud_draw(gta_mphud *h, unsigned char *dst, int pitch,
                    int sw, int sh, int x, int y, int w, int hgt,
                    const gta_font *font, const gta_tiles *t, int sprite);

/* TEST FIXTURE `mphud <n>` in autodrive.txt: n players, this one and n-1
 * fakes put down at fixed offsets from (sx,sy) - one on screen, one off
 * it, one far away - with fake scores, a running clock and an event line
 * every few seconds. n < 2 turns it all off again. */
void gta_mphud_fixture(gta_mphud *h, int n, long sx, long sy);

#endif /* GTA_MPHUD_H */
