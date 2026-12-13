/*
 * amiga_joy - the joystick in port 1, for player 2 (MULTIPLAYER_PLAN.md).
 *
 * Read through lowlevel.library's ReadJoyPort, which AmigaOS 3.1, AROS and
 * MorphOS all have, so no chip register is touched. No library, or nothing
 * plugged in: amiga_joy_read returns -1 and the game simply has no
 * joystick.
 *
 * Licence: MIT (ours).
 */
#ifndef AMIGA_JOY_H
#define AMIGA_JOY_H

#define AMIGA_JOY_UP     1
#define AMIGA_JOY_DOWN   2
#define AMIGA_JOY_LEFT   4
#define AMIGA_JOY_RIGHT  8
#define AMIGA_JOY_FIRE  16      /* the red button, the only one a joystick has */
#define AMIGA_JOY_FIRE2 32      /* blue, on a CD32 pad */

/* The state of port `port` (1 = the joystick port) as AMIGA_JOY_* bits,
 * or -1 when there is no joystick to read. Opens the library on first use. */
int  amiga_joy_read(int port);

/* Closes the library again (amigagfx_close time). */
void amiga_joy_close(void);

#endif
