/* The score - see gta_score.h for whose rules these are.
 *
 * Licence: MIT (ours).
 */
#include <stdio.h>
#include "gta_score.h"

#define SCORE_CAP  999999999L

void gta_score_init(gta_score *s)
{
    int i;
    for (i = 0; i < GTA_CRIME_COUNT; i++)
        s->total[i] = 0;
    s->score = 0;
    s->multiplier = 1;
    s->streak_type = -1;
    s->streak_count = 0;
    s->streak_timer = 0;
    s->last_award = 0;
    s->kills = 0;
    s->gouranga = 0;
    s->heat = 0;
    s->level = 0;
    s->no_police = 0;
    gta_score_new_life(s);
}

/* ---- the wanted level --------------------------------------------------- */

/* THE CITY'S THRESHOLDS (221): heat at which 1..4 heads begin - Liberty
 * City 151/251/351/501, San Andreas 101/201/251/376, Vice City
 * 101/176/251/351 (WANTED.md A.2; INC_HEADS's table is these plus one). */
static const int city_thr[3][5] = {
    { 0, 151, 251, 351, 501 },
    { 0, 101, 201, 251, 376 },
    { 0, 101, 176, 251, 351 },
};
static int score_city;                  /* 0 Liberty, 1 San Andreas, 2 Vice */

void gta_score_set_city(int style)
{
    score_city = (style >= 1 && style <= 3) ? style - 1 : 0;
}

int gta_score_threshold(int level)
{
    if (level < 0) level = 0;
    if (level > 4) level = 4;
    return city_thr[score_city][level];
}

int gta_score_level_of(int heat)
{
    int l = 0;
    while (l < 4 && heat >= city_thr[score_city][l + 1])
        l++;
    return l;
}

/* What each report is worth, in the original's own numbers. */
static int crime_heat(int crime)
{
    switch (crime) {
    case GTA_CRIME_SHUNT:   return 2;
    case GTA_CRIME_RUNOVER: return 50;
    case GTA_CRIME_HIJACK:  return 10;
    case GTA_CRIME_CARJACK: return 15;
    case GTA_CRIME_GTA:     return 50;
    case GTA_CRIME_FIREARM: return 1;
    case GTA_CRIME_MURDER:  return 100;
    case 9:                 return 100;
    default:                return 0;
    }
}

int gta_score_crime(gta_score *s, int crime)
{
    int before = s->level;
    if (crime >= 0 && crime < GTA_CRIME_COUNT) {
        s->crimes[crime]++;
        s->total[crime]++;
    }
    s->heat += crime_heat(crime);
    if (s->heat > GTA_HEAT_CAP)
        s->heat = GTA_HEAT_CAP;
    /* the original's table, "Police Deactivated": the level is forced to 0 */
    s->level = s->no_police ? 0 : gta_score_level_of(s->heat);
    if (s->level != before) {
        printf("gta: wanted level %d -> %d (heat %d, crime %d)\n",
               before, s->level, s->heat, crime);
        fflush(stdout);
    }
    return s->level;
}

void gta_score_force_level(gta_score *s, int level)
{
    int before = s->level;
    if (level < 0) level = 0;
    if (level > 4) level = 4;
    if (s->heat < gta_score_threshold(level))
        s->heat = gta_score_threshold(level);
    s->level = s->no_police ? 0 : gta_score_level_of(s->heat);
    if (s->level != before) {
        printf("gta: wanted level %d -> %d (forced, heat %d)\n",
               before, s->level, s->heat);
        fflush(stdout);
    }
}

void gta_score_clear_heat(gta_score *s)
{
    if (s->level || s->heat) {
        printf("gta: wanted level cleared (was %d, heat %d)\n",
               s->level, s->heat);
        fflush(stdout);
    }
    s->heat = 0;
    s->level = 0;
}

void gta_score_new_life(gta_score *s)
{
    int i;
    for (i = 0; i < GTA_CRIME_COUNT; i++)
        s->crimes[i] = 0;
}

void gta_score_tick(gta_score *s)
{
    if (s->streak_timer > 0 && --s->streak_timer == 0) {
        s->streak_type = -1;
        s->streak_count = 0;
    }
}

/* The value of a type, from the original's table. Only the entries the port
 * can reach are here; everything else falls through to 100, which is what its
 * default branch awards. */
static long type_value(int type)
{
    switch (type) {
    case GTA_SCORE_TYPE_CIVILIAN: return 100;
    case 2:                       return 1000;  /* police */
    case 5: case 0xd:             return 500;
    case 0xa:                     return 10000;
    case 0xc:                     return 5000;
    case GTA_SCORE_TYPE_CAR:      return 100;
    case GTA_SCORE_TYPE_RAM:      return 10;
    case 0x14:                    return 100;   /* a car blown up */
    case 0x28: case 0x29: case 0x2a: return 300; /* police, ambulance, engine */
    default:                      return 100;
    }
}

/* The base a reason is worth: 2 -> 3, 3/7/8 -> 10, 4 -> 7, 5/6 -> 2, else 1. */
static int reason_base(int reason)
{
    switch (reason) {
    case 2:            return 3;
    case 3: case 7: case 8: return 10;
    case 4:            return 7;
    case 5: case 6:    return 2;
    default:           return 1;
    }
}

long gta_score_add(gta_score *s, long value)
{
    long award = (long)s->multiplier * value;
    s->score += award;
    if (s->score > SCORE_CAP)
        s->score = SCORE_CAP;
    s->last_award = award;
    return award;
}

long gta_score_event(gta_score *s, int type, int reason)
{
    int base = reason_base(reason);
    long factor;

    if (type == GTA_SCORE_TYPE_TEAM) {
        /* the original's routine: taken off, never below 0, no streak, no popup */
        s->score -= 10000L;
        if (s->score < 0)
            s->score = 0;
        s->last_award = 0;
        return 0;
    }
    if (type == 0)
        return 0;
    if ((type >= 1 && type <= 9) || type == 0xa || type == 0xc
        || type == 0xd || type == 0xe)
        s->kills++;

    /* THE STREAK: the same type again inside the window counts up, anything
     * else starts a new one. */
    if (s->streak_type == type && s->streak_timer > 0) {
        if (s->streak_count < 30)
            s->streak_count++;
    } else {
        s->streak_type = type;
        s->streak_count = 1;
    }
    s->streak_timer = GTA_SCORE_STREAK_TICKS;

    /* Type 1 multiplies by the COUNT; every other type doubles per repeat,
     * FROM A BASE OF 1 TOO. The original doubles first and only then asks
     * whether the result is above 1 (the original's routine l.47-57), so the bare
     * count survives only for the first kill of a base-1 streak; this port
     * read it as "base 1 is the count" and paid 100, 200, 300 where
     * GTA8.EXE pays 100, 200, 400 (measured in DOSBox-X by Payphone City's
     * author too). */
    if (type == GTA_SCORE_TYPE_CIVILIAN) {
        factor = (long)s->streak_count * base;
    } else {
        int k;
        factor = base;
        for (k = 1; k < s->streak_count && k < 20; k++)
            factor *= 2;
    }

    {
        long award = gta_score_add(s, factor * type_value(type));
        /* GOURANGA!: the seventh of a type-7 streak, whatever killed them */
        if (type == GTA_SCORE_TYPE_KRISHNA && s->streak_count == 7) {
            award += gta_score_add(s, GTA_SCORE_GOURANGA);
            s->gouranga = 1;
        }
        s->last_award = award;
        if (type < 0x10)
            printf("gta: kill scored - type %d reason %d, streak %d, %ld"
                   " (score %ld)\n", type, reason, s->streak_count, award,
                   s->score);
        return award;
    }
}
