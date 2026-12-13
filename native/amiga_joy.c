/*
 * amiga_joy - the joystick in port 1, through lowlevel.library.
 * See amiga_joy.h. Licence: MIT (ours).
 */
#include <exec/types.h>
#include <libraries/lowlevel.h>
#include <proto/exec.h>
#include <proto/lowlevel.h>
#include <stdio.h>

#include "amiga_joy.h"

struct Library *LowLevelBase;
static int tried;

int amiga_joy_read(int port)
{
    ULONG s, type;
    int r = 0;
    if (!tried) {
        tried = 1;
        LowLevelBase = OpenLibrary((CONST_STRPTR)"lowlevel.library", 40L);
        printf("gta: joystick - lowlevel.library %s\n",
               LowLevelBase ? "open, port 1 is player 2's" : "missing, no joystick");
        fflush(stdout);
    }
    if (!LowLevelBase)
        return -1;
    s = ReadJoyPort((ULONG)port);
    type = s & JP_TYPE_MASK;
    if (type != JP_TYPE_JOYSTK && type != JP_TYPE_GAMECTLR)
        return -1;
    if (s & JPF_JOY_UP)        r |= AMIGA_JOY_UP;
    if (s & JPF_JOY_DOWN)      r |= AMIGA_JOY_DOWN;
    if (s & JPF_JOY_LEFT)      r |= AMIGA_JOY_LEFT;
    if (s & JPF_JOY_RIGHT)     r |= AMIGA_JOY_RIGHT;
    if (s & JPF_BUTTON_RED)    r |= AMIGA_JOY_FIRE;
    if (s & JPF_BUTTON_BLUE)   r |= AMIGA_JOY_FIRE2;
    return r;
}

void amiga_joy_close(void)
{
    if (LowLevelBase) {
        CloseLibrary(LowLevelBase);
        LowLevelBase = 0;
    }
}
