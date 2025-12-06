#include <inc/lib.h>

void _main(void)
{
    rsttst();
    void* ptrs[20];
    for (int i = 0; i < 20; i++) {
        ptrs[i] = malloc(PAGE_SIZE << 2);
    }
    for (int i = 0; i < 20; i++) {
        free(ptrs[i]);
    }
    inctst();
    cprintf("sc_ms_noleak_small finished.\n");
    return;
}
