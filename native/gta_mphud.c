/* gta_mphud.c - the multiplayer HUD. See gta_mphud.h.
 *
 * Portable C89, no floats, no Amiga headers, no sprintf (broken on the
 * Amiga's libc - CLAUDE.md). Licence: MIT (ours).
 */
#include <stdio.h>
#include <string.h>

#include "gta_mphud.h"
#include "gta_map.h"
#include "gta_trig.h"
#include "gta_hud.h"

gta_mphud gta_mphud_state;

/* THE FOUR COLOURS ARE REMAPS OF THE MISSION ARROW, which is how the
 * script's red arrow gets its red (gta_main.c RED_ARROW_REMAP 3). Measured
 * on all three style files with a host probe - the average of the arrow's
 * pixels through each table (STREAM_E.md):
 *     0   the arrow's own yellow   (207,199,0 core)
 *     3   red                      196, 30, 30
 *     4   green                     34,196, 30
 *     5   cyan                      30,196,196
 * Blue (remap 32, 30,129,196) was the other candidate; cyan is brighter on
 * dark tarmac and still a different hue from the green. */
const int gta_mphud_remap[GTA_MPHUD_COLOURS] = { 0, 3, 4, 5 };

/* The mission arrow's own numbers (gta_main.c, ARROW_BASE_FOOT): it settles
 * this many world px short of the target along the longer axis. */
#define MPH_ARROW_BASE   16
/* Size, as a percentage of the 12x10 sprite: the mission arrow's own 300
 * (the developer's "3x"). At 220 the first test frames showed a smudge. */
#define MPH_ARROW_SCALE 300
/* How far inside the picture's edge an off-screen opponent's arrow stops,
 * in SCREEN pixels - the arrow at 300% is about 36 px long, and it is
 * drawn with its centre on the point. */
#define MPH_EDGE_MARGIN  20
/* The pager sprite's width plus a gap: the scoreboard keeps out of it. */
#define MPH_PAGER_W      82

/* ------------------------------------------------------------------ */
/* the inks                                                            */

static long lum(const unsigned char *pal, int i)
{
    return (long)pal[i * 3] * 3 + (long)pal[i * 3 + 1] * 6 + pal[i * 3 + 2];
}

static long vivid(const unsigned char *pal, int i)
{
    int r = pal[i * 3], g = pal[i * 3 + 1], b = pal[i * 3 + 2];
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    return 2L * mx - mn;
}

/* EACH PLAYER'S TEXT COLOUR IS HIS ARROW'S: the most vivid pixel of the
 * mission arrow once it has gone through his remap - `2*max - min` of its
 * RGB, so bright AND saturated. Plain "brightest" picked the arrow's pale
 * highlight and gave pink, mint and pale blue (first test run). Worked out once from
 * the tile set, so the scoreboard and the arrow can never disagree. */
static void make_inks(gta_mphud *h, const gta_tiles *t, int sprite)
{
    int c, i;
    const unsigned char *pal = t->palette;
    long best = -1, worst = -1;
    for (i = 1; i < 256; i++) {
        long l = lum(pal, i);
        if (best < 0 || l > best) { best = l; h->white = (unsigned char)i; }
        if (worst < 0 || l < worst) { worst = l; h->dark = (unsigned char)i; }
    }
    for (c = 0; c < GTA_MPHUD_COLOURS; c++) {
        int r = gta_mphud_remap[c];
        const unsigned char *map = (r > 0 && t->remaps && r < t->n_remaps)
                                 ? t->remaps + (long)r * 256 : 0;
        long bl = -1;
        h->ink[c] = h->white;
        if (sprite >= 0 && sprite < t->n_sprites) {
            const gta_tile_sprite *s = &t->sprites[sprite];
            const unsigned char *px = t->sprite_pixels + s->off;
            long n = (long)s->w * s->h, k;
            for (k = 0; k < n; k++) {
                int v = px[k];
                if (!v) continue;
                if (map) v = map[v];
                if (vivid(pal, v) > bl) { bl = vivid(pal, v); h->ink[c] = (unsigned char)v; }
            }
        }
    }
    h->inks_ok = 1;
    printf("gta: mphud - inks");
    for (c = 0; c < GTA_MPHUD_COLOURS; c++)
        printf(" %d=(%d,%d,%d)", h->ink[c], pal[h->ink[c] * 3],
               pal[h->ink[c] * 3 + 1], pal[h->ink[c] * 3 + 2]);
    printf(", white %d, shadow %d\n", h->white, h->dark);
    fflush(stdout);
}

/* ------------------------------------------------------------------ */
/* text, flat in one ink, with the font's own drop shadow              */

static int glyph_of(const gta_font *f, const char *s)
{
    int c = (unsigned char)*s - '!';
    /* no lower case in pager1: printed in capitals, as gta_font does */
    if (*s >= 'a' && *s <= 'z' && (c >= f->n_chars || f->blank[c]))
        c = (*s - 'a' + 'A') - '!';
    return c;
}

/* pager1.fon has no '-' (its glyph is empty), and "TAG - YOU ARE IT" came
 * out as "TAG  YOU ARE IT"; a missing dash is drawn as a bar of ours. */
static int no_dash(const gta_font *f, const char *s)
{
    int c = glyph_of(f, s);
    return *s == '-' && (c < 0 || c >= f->n_chars || f->blank[c]);
}

static int text_w(const gta_font *f, const char *s)
{
    int x = 0;
    for (; *s; s++) {
        int c = glyph_of(f, s);
        if (no_dash(f, s)) x += f->height / 2 + 1;
        else x += (c < 0 || c >= f->n_chars) ? f->space : f->widths[c] + 1;
    }
    return x;
}

static void text_run(const gta_font *f, unsigned char *dst, int pitch,
                     int sw, int sh, int x, int y, const char *s, int ink)
{
    for (; *s; s++) {
        int c = glyph_of(f, s), gw, row, col;
        const unsigned char *g;
        if (no_dash(f, s)) {
            int py = y + f->height / 2 - 1;
            gw = f->height / 2;
            for (row = 0; row < 2; row++, py++)
                if (py >= 0 && py < sh)
                    for (col = 0; col < gw; col++)
                        if (x + col >= 0 && x + col < sw)
                            dst[(long)py * pitch + x + col] = (unsigned char)ink;
            x += gw + 1;
            continue;
        }
        if (c < 0 || c >= f->n_chars) { x += f->space; continue; }
        gw = f->widths[c];
        g = f->pixels + f->offsets[c];
        for (row = 0; row < f->height; row++) {
            int py = y + row;
            unsigned char *d;
            if (py < 0 || py >= sh) continue;
            d = dst + (long)py * pitch;
            for (col = 0; col < gw; col++) {
                int px = x + col;
                if (g[row * gw + col] && px >= 0 && px < sw)
                    d[px] = (unsigned char)ink;
            }
        }
        x += gw + 1;
    }
}

static void text(const gta_mphud *h, const gta_font *f, unsigned char *dst,
                 int pitch, int sw, int sh, int x, int y, const char *s,
                 int ink)
{
    text_run(f, dst, pitch, sw, sh, x + 1, y + 1, s, h->dark);
    text_run(f, dst, pitch, sw, sh, x, y, s, ink);
}

/* "P2 12" or, when the window is too narrow for four of those, "12".
 * No sprintf - see the head of the file. */
static void entry(char *buf, int slot, long score, int long_form)
{
    char *p = buf;
    if (long_form) {
        *p++ = 'P';
        *p++ = (char)('1' + slot);
        *p++ = ' ';
    }
    p = gta_hud_int(p, score);
    *p = 0;
}

/* ------------------------------------------------------------------ */

void gta_mphud_message(gta_mphud *h, const char *s, int colour, int ticks)
{
    strncpy(h->msg, s, GTA_MPHUD_MSG - 1);
    h->msg[GTA_MPHUD_MSG - 1] = 0;
    h->msg_colour = colour;
    h->msg_ticks = ticks;
}

void gta_mphud_draw(gta_mphud *h, unsigned char *dst, int pitch,
                    int sw, int sh, int x, int y, int w, int hgt,
                    const gta_font *font, const gta_tiles *t, int sprite)
{
    char buf[GTA_MPHUD_MAX][16];
    int k, n = 0, total_l = 0, total_s = 0, long_form, cx, row, mid;
    int gap = 6;

    if (!h->on || !font || !t)
        return;
    if (!h->inks_ok)
        make_inks(h, t, sprite);

    /* THE SCOREBOARD: centred, on its own row under the top one. The top
     * row is the single player's (pager / weapon icon on the left, the
     * district name and the wanted heads in the middle, the score and lives
     * on the right) and the right column carries the weapon name, HP and
     * the frenzy clocks down to y+36 - the first test run put the line
     * there and it collided with all of them. The middle under the district
     * box is the free part - except that the PAGER (80x30, top left) comes
     * down to y+30 whenever a message is up. So: the long form ("P2 12")
     * only when it fits clear of the pager on both sides, and the line is
     * pushed right of the pager when centring would put it under it - in
     * the 192-px window the second test run had it 13 px into the pager -
     * as long as it stays clear of the HP line (~40 px) on the right. */
    for (k = 0; k < GTA_MPHUD_MAX; k++) {
        if (!h->p[k].active) continue;
        entry(buf[k], k, h->p[k].score, 1);
        total_l += text_w(font, buf[k]) + (n ? gap : 0);
        entry(buf[k], k, h->p[k].score, 0);
        total_s += text_w(font, buf[k]) + (n ? gap : 0);
        n++;
    }
    long_form = total_l <= w - 2 * MPH_PAGER_W;
    row = y + 18;
    {
        int tw = long_form ? total_l : total_s;
        cx = x + (w - tw) / 2;
        if (cx < x + MPH_PAGER_W && x + MPH_PAGER_W + tw <= x + w - 40)
            cx = x + MPH_PAGER_W;
        mid = cx + tw / 2;
    }
    for (k = 0; k < GTA_MPHUD_MAX; k++) {
        int ew, ink;
        if (!h->p[k].active) continue;
        entry(buf[k], k, h->p[k].score, long_form);
        ew = text_w(font, buf[k]);
        ink = h->ink[(unsigned)h->p[k].colour % GTA_MPHUD_COLOURS];
        text(h, font, dst, pitch, sw, sh, cx, row, buf[k], ink);
        /* HIS OWN ENTRY is underlined, so a player can find himself */
        if (k == h->self) {
            int ux, uy = row + font->height;
            if (uy >= 0 && uy + 1 < sh)
                for (ux = cx; ux < cx + ew - 1; ux++)
                    if (ux >= 0 && ux < sw) {
                        dst[(long)uy * pitch + ux] = (unsigned char)ink;
                        if (ux + 1 < sw)
                            dst[(long)(uy + 1) * pitch + ux + 1] = h->dark;
                    }
        }
        cx += ew + gap;
    }

    /* THE CLOCK, m:ss, centred under the scoreboard (not the window: in
     * the narrow window the scoreboard may have moved right); red for the last ten
     * seconds. */
    if (h->clock_secs >= 0) {
        char c[16], *p;
        long s = h->clock_secs;
        p = gta_hud_int(c, s / 60);
        *p++ = ':';
        *p++ = (char)('0' + (s % 60) / 10);
        *p++ = (char)('0' + s % 10);
        *p = 0;
        text(h, font, dst, pitch, sw, sh, mid - text_w(font, c) / 2,
             row + font->height + 3, c, s <= 10 ? h->ink[1] : h->white);
    }

    /* THE EVENT LINE, centred a quarter of the way down - clear of the
     * HUD rows above it and of the BUSTED / WASTED card in the middle. */
    if (h->msg_ticks > 0 && h->msg[0]) {
        int mw = text_w(font, h->msg);
        int my = y + hgt / 4;
        int ink = h->msg_colour < 0 ? h->white
                : h->ink[(unsigned)h->msg_colour % GTA_MPHUD_COLOURS];
        if (my < row + 2 * font->height + 6)
            my = row + 2 * font->height + 6;
        text(h, font, dst, pitch, sw, sh, x + (w - mw) / 2, my, h->msg, ink);
    }
}

/* ------------------------------------------------------------------ */
/* the arrows                                                           */

static long labs_(long v) { return v < 0 ? -v : v; }

void gta_mphud_arrows(gta_mphud *h, gta_view *v, int sprite,
                      long sx, long sy, int grid, long standoff,
                      int rw, int rh, int zoom)
{
    int k;
    long hx, hy, ex, ey, ox, oy, margin;

    if (!h->on || sprite < 0 || !v)
        return;
    if (zoom <= 0) zoom = 32;
    /* the visible half-extents in world px - the mission arrow's own test */
    hx = ((long)rw / 2) * 32 / zoom;
    hy = ((long)rh / 2) * 32 / zoom;
    margin = (long)MPH_EDGE_MARGIN * 32 / zoom;
    ex = hx - margin; if (ex < 8) ex = 8;
    ey = hy - margin; if (ey < 8) ey = 8;
    /* where the player stands in the picture, world px from its centre */
    ox = (sx - v->cam_x) >> 16;
    oy = (sy - v->cam_y) >> 16;

    for (k = 0; k < GTA_MPHUD_MAX; k++) {
        const gta_mphud_player *p = &h->p[k];
        long dx, dy, r;
        int a, ux, uy;
        if (!p->active || k == h->self)
            continue;
        dx = p->x - sx;
        dy = p->y - sy;
        if (labs_(dx >> 16) < 2 && labs_(dy >> 16) < 2)
            continue;               /* standing on him: no bearing */
        a = (int)(gta_dir16(dx, dy) >> 16) & 255;
        ux = gta_sin(a);            /* q14, +x */
        uy = -gta_cos(a);           /* q14, +y (north is -y) */
        if (labs_((p->x - v->cam_x) >> 16) <= hx
            && labs_((p->y - v->cam_y) >> 16) <= hy) {
            /* ON SCREEN: the mission arrow's resting place, `base` short of
             * him along the longer axis, never inside the stand-off. */
            long ax = labs_(dx) >> 16, ay = labs_(dy) >> 16;
            r = (ax > ay ? ax : ay) - MPH_ARROW_BASE;
        } else {
            /* OFF SCREEN: out along the bearing to the picture's edge, less
             * the margin - the first of the two edges the ray meets. */
            long rx = 0x7fffffffL, ry = 0x7fffffffL;
            if (ux > 0) rx = ((ex - ox) << 14) / ux;
            else if (ux < 0) rx = ((-ex - ox) << 14) / ux;
            if (uy > 0) ry = ((ey - oy) << 14) / uy;
            else if (uy < 0) ry = ((-ey - oy) << 14) / uy;
            r = rx < ry ? rx : ry;
        }
        if (r < standoff) r = standoff;
        gta_render_add_sprite_r(v,
            sx + ((((long)ux * r) >> 14) << 16),
            sy + ((((long)uy * r) >> 14) << 16),
            GTA_MAP_LAYERS, grid, sprite, a,
            gta_mphud_remap[(unsigned)p->colour % GTA_MPHUD_COLOURS]);
        gta_render_sprite_scale(v, MPH_ARROW_SCALE);
    }
}

/* ------------------------------------------------------------------ */
/* the test fixture                                                     */

/* Where the fakes stand, world px from the player when `mphud` ran: one
 * two blocks off (on screen in every window), one twenty blocks off (off
 * screen), one eighty blocks off (far). */
static const long fx_off[GTA_MPHUD_MAX][2] = {
    { 0, 0 }, { 70, -50 }, { 640, 240 }, { -2400, -1600 }
};
static const long fx_score[GTA_MPHUD_MAX] = { 12, 3, 7, 0 };

void gta_mphud_fixture(gta_mphud *h, int n, long sx, long sy)
{
    int k;
    memset(h->p, 0, sizeof h->p);
    h->msg[0] = 0;
    h->msg_ticks = 0;
    if (n < 2) {
        h->on = 0;
        h->fx_on = 0;
        printf("gta: mphud - off\n");
        fflush(stdout);
        return;
    }
    if (n > GTA_MPHUD_MAX) n = GTA_MPHUD_MAX;
    h->on = 1;
    h->self = 0;
    h->fx_on = n;
    h->fx_tick = 0;
    h->clock_secs = 5 * 60;
    for (k = 0; k < n; k++) {
        h->p[k].active = 1;
        h->p[k].colour = k;
        h->p[k].score = fx_score[k];
        h->p[k].x = sx + (fx_off[k][0] << 16);
        h->p[k].y = sy + (fx_off[k][1] << 16);
        printf("gta: mphud - P%d colour %d at (%ld,%ld) score %ld\n", k + 1,
               k, h->p[k].x >> 16, h->p[k].y >> 16, h->p[k].score);
    }
    gta_mphud_message(h, "MATCH ON", -1, 100);
    fflush(stdout);
}

void gta_mphud_tick(gta_mphud *h, long sx, long sy)
{
    if (h->msg_ticks > 0 && --h->msg_ticks == 0)
        h->msg[0] = 0;
    if (!h->fx_on)
        return;
    /* this screen's player is wherever the real one is */
    h->p[h->self].x = sx;
    h->p[h->self].y = sy;
    h->fx_tick++;
    if (h->fx_tick % 50 == 0 && h->clock_secs > 0)
        h->clock_secs--;
    /* A FAKE EVENT every three seconds, in turn: a kill that moves the
     * scoreboard, then the tag line. */
    if (h->fx_tick % 150 == 0) {
        int e = (int)(h->fx_tick / 150) % 3;
        if (e == 1 && h->fx_on >= 2) {
            h->p[1].score++;
            gta_mphud_message(h, "P2 KILLED P1", h->p[1].colour, 100);
        } else if (e == 2) {
            gta_mphud_message(h, "TAG - YOU ARE IT", -1, 100);
        } else if (h->fx_on >= 3) {
            h->p[2].score++;
            gta_mphud_message(h, "P3 KILLED P2", h->p[2].colour, 100);
        }
        printf("gta: mphud - event \"%s\", clock %ld\n", h->msg,
               h->clock_secs);
        fflush(stdout);
    }
}
