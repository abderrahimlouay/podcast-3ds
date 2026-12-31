// What only the console has. sd.c, the file layer under SQLite, needs no header: SQLite calls it.
#pragma once
#include <stdbool.h>

bool platform_network_start(void); // before anything of net. false: no connections, the rest of the app works
void platform_network_stop(void);
