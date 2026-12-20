/*
    24_jobs.c - the worker-thread job system.

    Submits 1000 small jobs (a dot-product of a 1024-vector pair each,
    plus a checksum accumulated with the completion callback on the main
    thread). The overlay shows jobs done, callbacks run and pool size.
    ESC or click quits after the wave completes.
*/

#include "nocturne.h"

#include <stdio.h>

enum { JOBS = 1000, VEC = 1024 };

typedef struct NcWorkItem {
    float a[VEC];
    float b[VEC];
    float dot;
    int index;
} NcWorkItem;

static NcWorkItem items[JOBS];
static int jobs_done = 0;               // main thread counts completions
static float checksum = 0.0f;           // main thread only, via callbacks

static void work(void *user)
{
    NcWorkItem *item = (NcWorkItem *)user;
    float sum = 0.0f;
    for (int i = 0; i < VEC; i++)
        sum += item->a[i] * item->b[i];
    item->dot = sum;
}

static void finished(void *user)
{
    NcWorkItem *item = (NcWorkItem *)user;
    checksum += item->dot;
    jobs_done++;
}

int main(void)
{
    if (!nc_open_window(640, 400, "Nocturne: jobs"))
        return 1;
    nc_set_target_fps(60);

    printf("pool: %d worker threads\n", nc_get_job_threads());

    for (int j = 0; j < JOBS; j++)
    {
        NcWorkItem *item = &items[j];
        item->index = j;
        for (int i = 0; i < VEC; i++)
        {
            item->a[i] = (float)((i + j) % 7) - 3.0f;
            item->b[i] = (float)((i * j) % 5) - 2.0f;
        }
    }

    int submitted = 0;
    for (int j = 0; j < JOBS; j++)
        if (nc_run_job(work, &items[j], finished))
            submitted++;

    printf("submitted %d jobs\n", submitted);

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        int callbacks = nc_poll_jobs();

        nc_clear(NC_NOCTURNE);
        nc_draw_text(24, 24, NC_WHITE, "jobs finished (callback side): %d / %d",
                     jobs_done, submitted);
        nc_draw_text(24, 48, NC_SKYBLUE, "callbacks run this frame: %d", callbacks);
        nc_draw_text(24, 72, NC_LIME, "checksum so far: %.2f", checksum);
        nc_draw_text(24, 96, NC_ORANGE, "pool: %d threads - ESC quits",
                     nc_get_job_threads());
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    // Wait for any stragglers, then print the total (work is all done by now).
    nc_wait_jobs();
    printf("done: %d jobs, checksum %.2f\n", jobs_done, checksum);
    nc_close_window();
    return 0;
}
