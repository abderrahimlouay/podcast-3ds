#include "platform.h"
#include <3ds.h>

static bool ptm, light, closed;
static int awake;

void platform_power_start(void)
{
    ptm = R_SUCCEEDED(ptmuInit());
    light = R_SUCCEEDED(gspLcdInit());
}

void platform_power_stop(void)
{
    if (closed && light) GSPLCD_PowerOnAllBacklights();
    if (light) gspLcdExit();
    if (ptm) ptmuExit();
    ptm = light = closed = false;
}

void platform_awake(bool on)
{
    awake += on ? 1 : -1;
    aptSetSleepAllowed(awake == 0);
}

bool platform_lid_closed(void)
{
    u8 open = 1;
    if (!ptm || R_FAILED(PTMU_GetShellState(&open))) return false;
    if (closed == !open) return closed;
    closed = !open;
    if (light) { if (closed) GSPLCD_PowerOffAllBacklights(); else GSPLCD_PowerOnAllBacklights(); }
    return closed;
}
