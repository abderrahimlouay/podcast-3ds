#include "platform.h"
#include <3ds.h>

static bool ptm, light, closed, dark; // dark: we turned the screens off
static int awake;

void platform_power_start(void)
{
    ptm = R_SUCCEEDED(ptmuInit());
    light = R_SUCCEEDED(gspLcdInit());
}

void platform_power_stop(void)
{
    if (dark && light) GSPLCD_PowerOnAllBacklights();
    if (light) gspLcdExit();
    if (ptm) ptmuExit();
    ptm = light = closed = dark = false;
}

int64_t platform_free_space(void)
{
    FS_ArchiveResource r;
    if (R_FAILED(FSUSER_GetSdmcArchiveResource(&r))) return -1;
    return (int64_t)r.freeClusters * r.clusterSize;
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
    // Only while we keep it awake: otherwise the console goes to sleep now, and sees to the screens itself.
    if (light && closed && awake) { GSPLCD_PowerOffAllBacklights(); dark = true; }
    if (light && !closed && dark) { GSPLCD_PowerOnAllBacklights(); dark = false; }
    return closed;
}
