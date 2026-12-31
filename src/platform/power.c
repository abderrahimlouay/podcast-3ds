#include "platform.h"
#include <3ds.h>

static bool ptm, closed, dark; // dark: we turned the screens off
static int awake;

// The service is given back at once: the HOME menu uses it too, and may wait for ever while we hold it.
static void lights(bool on)
{
    if (R_FAILED(gspLcdInit())) return;
    if (on) GSPLCD_PowerOnAllBacklights(); else GSPLCD_PowerOffAllBacklights();
    gspLcdExit();
    dark = !on;
}

void platform_power_start(void)
{
    ptm = R_SUCCEEDED(ptmuInit());
}

void platform_power_stop(void)
{
    if (dark) lights(true);
    if (ptm) ptmuExit();
    ptm = closed = false;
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
    if (closed && awake) lights(false);
    if (!closed && dark) lights(true);
    return closed;
}
