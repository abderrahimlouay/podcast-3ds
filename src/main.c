// The app on the 3DS: starts the parts, joins them, and stops them again.
#include <3ds.h>
#include <stdio.h>
#include <sys/stat.h>
#include "platform/platform.h"
#include "ui/ui.h"

u32 __stacksize__ = 256 * 1024;
u32 __ctru_linear_heap_size = 14 * 1024 * 1024; // for the GPU; the rest is ordinary memory

static void refuse(const char *why) // when not even text can be drawn
{
    consoleInit(GFX_BOTTOM, NULL);
    printf("\nThe app could not start:\n\n%s\n\nPress START.", why);
    while (aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gspWaitForVBlank(); }
}

int main(void)
{
    gfxInitDefault();
    romfsInit();
    mkdir("sdmc:/3ds", 0777);
    if (!ui_start()) refuse("The fonts could not be read.");
    else {
        platform_network_start();
        platform_power_start();
        mkdir("sdmc:/3ds/podcast", 0777);
        platform_watch_start("sdmc:/3ds/podcast/player.txt");
        App *app = app_open("sdmc:/3ds/podcast", "romfs:/cacert.pem");
        if (app) ui_run(app);
        else ui_message("The library cannot be opened", "It is /3ds/podcast/library.db on the SD card. Is the card full, or locked?");
        platform_doing("closing the library");
        app_close(app);
        platform_watch_stop();
        platform_power_stop();
        platform_network_stop();
        ui_stop();
    }
    romfsExit();
    gfxExit();
    return 0;
}
