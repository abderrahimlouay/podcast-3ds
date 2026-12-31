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

// The console counts every free block, which can take many seconds on a large card, and nothing else reaches the card meanwhile.
int64_t platform_free_space(bool look)
{
    static int64_t space = -1;
    static u64 asked;
    if (!look || (space >= 0 && osGetTime() - asked < 10 * 60 * 1000)) return space;
    FS_ArchiveResource r;
    const u64 before = osGetTime();
    platform_doing("asking for the free space");
    if (R_SUCCEEDED(FSUSER_GetSdmcArchiveResource(&r))) space = (int64_t)r.freeClusters * r.clusterSize;
    asked = osGetTime();
    platform_doing("in a page");
    platform_note("the free space was asked", (int)(asked - before));
    return space;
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
