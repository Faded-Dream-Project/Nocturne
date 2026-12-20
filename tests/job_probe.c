/* job probe for the manual sanitizer pass: a burst of short jobs with
   completion callbacks that touch their user data, polled per frame like
   a game loop. Not an example; compiled ad hoc under sanitizers. */
#include "nocturne.h"
#include <stdio.h>

#define PROBE_ITEMS 200

typedef struct Item { int value; volatile int done; } Item;

static void work(void *user)
{
    Item *it = (Item *)user;
    it->value += 1;
}

static void complete(void *user)
{
    Item *it = (Item *)user;
    it->done = 1;
}

int main(void)
{
    if (!nc_open_window(128, 128, "probe"))
        return 1;
    static Item items[PROBE_ITEMS];
    for (int i = 0; i < PROBE_ITEMS; i++)
    {
        items[i].value = i;
        nc_run_job(work, &items[i], complete);
    }
    int frames = 0;
    while (frames < 30 && !nc_window_should_close())
    {
        nc_begin_drawing();
        nc_poll_jobs();
        nc_end_drawing();
        frames++;
    }
    nc_wait_jobs();
    int complete_count = 0;
    for (int i = 0; i < PROBE_ITEMS; i++)
        complete_count += items[i].done && items[i].value == i + 1;
    printf("probe: %d/%d jobs completed cleanly\n", complete_count, PROBE_ITEMS);
    nc_close_window();
    return complete_count == PROBE_ITEMS ? 0 : 1;
}
