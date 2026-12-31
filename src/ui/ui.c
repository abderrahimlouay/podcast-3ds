#include <stdlib.h>
#include "screen.h"

Ui ui;

static aptHookCookie cookie;
static void hook(APT_HookType type, void *unused) { (void)unused; if (type == APTHOOK_ONRESTORE || type == APTHOOK_ONWAKEUP) { awake = 3; came_back = true; } }

bool ui_start(void)
{
    hidSetRepeatParameters(20, 4);
    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE) || !C2D_Init(8192)) return false;
    C2D_Prepare();
    top_target = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    low_target = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    set_theme(false);
    aptHook(&cookie, hook, NULL);
    return top_target && low_target && text_start() && icons_start();
}

static int setting(const char *name, int otherwise)
{
    char *value = storage_setting(ui.storage, name);
    int number = value ? atoi(value) : otherwise;
    free(value);
    return number;
}

void ui_run(App *app)
{
    ui = (Ui){ .app = app, .storage = app_storage(app) };
    ui.text_size = setting("text_size", 1) & 3;
    set_theme(setting("dark", 0));
    playing_restore();
    play_next = setting("play_next", 1);
    delete_played = setting("delete_played", 0);
    feeds_page();
    playing_close();
    downloads_stop();
    covers_stop();
}

void ui_stop(void)
{
    aptUnhook(&cookie);
    icons_stop();
    text_stop();
    C2D_Fini();
    C3D_Fini();
}
