// Everything on the two screens. main.c starts it; it calls app for actions and storage for lists.
#pragma once
#include "../app/app.h"

bool ui_start(void); // after gfxInitDefault and romfsInit. false: no fonts or no memory
void ui_run(App *app); // until they leave
void ui_message(const char *title, const char *text);
void ui_stop(void);
