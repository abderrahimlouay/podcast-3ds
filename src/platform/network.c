#include "platform.h"
#include <3ds.h>
#include <malloc.h>
#include <stdlib.h>

enum { MEMORY = 1 << 20 }; // for all sockets together
static u32 *memory;

bool platform_network_start(void)
{
    memory = memalign(0x1000, MEMORY);
    if (memory && R_SUCCEEDED(socInit(memory, MEMORY))) return true;
    free(memory);
    memory = NULL;
    return false;
}

void platform_network_stop(void)
{
    if (!memory) return;
    socExit();
    free(memory);
    memory = NULL;
}
