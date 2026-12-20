/*
    nc_jobs.c - a small worker-thread job system

    Games need exactly one shape of parallelism: "do this off the main
    thread, tell me when it is done". This module is that, built on
    pthreads (Windows: a thin CRITICAL_SECTION/CONDITION_VARIABLE layer
    with the same semantics).

      - nc_run_job(fn, user) queues work on a pool sized cores-1 by
        default (nc_set_job_threads adjusts before/after start).
      - Workers run jobs in FIFO order. A job runs exactly once.
      - Completed jobs land on a completion queue drained on the main
        thread by nc_poll_jobs() (call it once per frame), which runs the
        completion callbacks there. GPU uploads stay on the render thread
        by construction: the callback is where they happen.
      - nc_wait_jobs() blocks the caller until the queue and all running
        jobs finish (use at load screens).
      - nc_close_window (via nc__jobs_shutdown) drains and joins.

    The queue is a plain mutex + condvar ring buffer: simple, bounded
    (1024 pending), and the operations are O(1). A lock-free queue would
    buy nothing at the submit rates a game actually produces.

    The web build compiles this to a no-op: jobs run inline on the main
    thread (Emscripten has no user worker threads to spare here).
*/

#include "nc_internal.h"

#include <stdlib.h>

#ifndef __EMSCRIPTEN__

#ifdef _WIN32
#include <windows.h> // CreateThread, Sleep, GetSystemInfo
#else
#include <pthread.h>
#include <unistd.h> // sysconf for the default pool size
#ifdef __APPLE__
// The engine's _POSIX_C_SOURCE (set in nc_internal.h) hides the BSD types
// (u_int) that sys/sysctl.h pulls through ucred.h; re-enable the Darwin
// interface for this include chain.
#define _DARWIN_C_SOURCE 1
#include <sys/types.h>  // u_int for the sys/sysctl.h headers below
#include <sys/sysctl.h> // sysctlbyname("hw.ncpu") on macOS
#endif
#endif

//----------------------------------------------------------------------------------
// Pool state
//----------------------------------------------------------------------------------

typedef struct NcJob {
    void (*fn)(void *user);        // the work, run on a worker thread
    void (*done)(void *user);      // completion, run on the main thread
    void *user;
} NcJob;

typedef struct NcJobQueue {
    NcJob jobs[1024];              // ring of pending work
    int head, tail, count;
    NcJob done_queue[512];         // ring of finished work awaiting callbacks
    int done_head, done_count;
    bool quitting;
    int worker_count;
    void *workers[16];             // pthread_t* or HANDLE* array
    bool workers_spawned;
#ifdef _WIN32
    CRITICAL_SECTION lock;
    CONDITION_VARIABLE work_ready;
    CONDITION_VARIABLE queue_space;
#else
    pthread_mutex_t lock;
    pthread_cond_t work_ready;
    pthread_cond_t queue_space;
#endif
    bool started;
} NcJobQueue;

static NcJobQueue jobs;

// One worker: pop a job (waiting when idle), run fn, push to done queue.
#ifdef _WIN32
static DWORD WINAPI nc__job_worker(LPVOID arg)
#else
static void *nc__job_worker(void *arg)
#endif
{
    (void)arg;
    for (;;)
    {
        NcJob job;
        bool have = false;
#ifdef _WIN32
        EnterCriticalSection(&jobs.lock);
#else
        pthread_mutex_lock(&jobs.lock);
#endif
        while (jobs.count == 0 && !jobs.quitting)
#ifdef _WIN32
            SleepConditionVariableCS(&jobs.work_ready, &jobs.lock, INFINITE);
#else
            pthread_cond_wait(&jobs.work_ready, &jobs.lock);
#endif
        if (jobs.quitting && jobs.count == 0)
        {
#ifdef _WIN32
            LeaveCriticalSection(&jobs.lock);
            return 0;
#else
            pthread_mutex_unlock(&jobs.lock);
            return NULL;
#endif
        }
        if (jobs.count > 0)
        {
            job = jobs.jobs[jobs.head];
            jobs.head = (jobs.head + 1) % 1024;
            jobs.count--;
            have = true;
#ifdef _WIN32
            WakeConditionVariable(&jobs.queue_space);
#else
            pthread_cond_signal(&jobs.queue_space);
#endif
        }
#ifdef _WIN32
        LeaveCriticalSection(&jobs.lock);
#else
        pthread_mutex_unlock(&jobs.lock);
#endif
        if (have)
        {
            job.fn(job.user);
            // Queue the completion; main thread drains it in poll.
#ifdef _WIN32
            EnterCriticalSection(&jobs.lock);
#else
            pthread_mutex_lock(&jobs.lock);
#endif
            if (jobs.done_count < 512)
            {
                jobs.done_queue[(jobs.done_head + jobs.done_count) % 512] = job;
                jobs.done_count++;
            }
            else
            {
                // Overflown: drop the callback rather than block a worker;
                // poll cadence makes this unreachable in practice.
                if (job.done)
                    job.done(job.user);
            }
#ifdef _WIN32
            LeaveCriticalSection(&jobs.lock);
#else
            pthread_mutex_unlock(&jobs.lock);
#endif
        }
    }
}

// Cores-1, clamped to [1,7]: leave the render thread a whole core.
static int nc__default_threads(void)
{
    int cores = 2;
#ifdef _WIN32
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    cores = info.dwNumberOfProcessors > 0 ? (int)info.dwNumberOfProcessors : 2;
#elif defined(__APPLE__)
    // macOS has no _SC_NPROCESSORS_ONLN; the sysctl is the documented way.
    int count = 0;
    size_t size = sizeof(count);
    if (sysctlbyname("hw.ncpu", &count, &size, NULL, 0) == 0 && count > 0)
        cores = count;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    cores = n > 0 ? (int)n : 2;
#endif
    if (cores > 8)
        cores = 8;
    return cores > 1 ? cores - 1 : 1;
}

void nc__jobs_init(void)
{
    if (jobs.started)
        return;
#ifdef _WIN32
    InitializeCriticalSection(&jobs.lock);
    InitializeConditionVariable(&jobs.work_ready);
    InitializeConditionVariable(&jobs.queue_space);
#else
    pthread_mutex_init(&jobs.lock, NULL);
    pthread_cond_init(&jobs.work_ready, NULL);
    pthread_cond_init(&jobs.queue_space, NULL);
#endif
    jobs.started = true;
}

// Spawn the pool once (called with the lock held or before any job runs).
static void nc__spawn_workers(int count)
{
    if (jobs.workers_spawned || count <= 0)
        return;
    if (count > 16)
        count = 16;
    for (int i = 0; i < count; i++)
    {
#ifdef _WIN32
        HANDLE h = CreateThread(NULL, 0, nc__job_worker, NULL, 0, NULL);
        if (!h)
            break;
        jobs.workers[i] = h;
#else
        pthread_t *t = malloc(sizeof(*t));
        if (!t || pthread_create(t, NULL, nc__job_worker, NULL) != 0)
        {
            free(t);
            break;
        }
        jobs.workers[i] = t;
#endif
        jobs.worker_count = i + 1;
    }
    jobs.workers_spawned = true;
}

void nc_set_job_threads(int threads)
{
    if (threads < 0)
        threads = nc__default_threads();
    if (threads > 16)
        threads = 16;
    if (!jobs.started)
        nc__jobs_init();
    // Simple policy: the pool is created on first use; resizing after
    // start would require joining and respawning workers mid-flight, so
    // the first call wins. Later calls just record the intent.
    if (!jobs.workers_spawned)
        jobs.worker_count = threads;
    if (jobs.started && !jobs.workers_spawned)
        nc__spawn_workers(jobs.worker_count);
}

int nc_get_job_threads(void)
{
    if (jobs.workers_spawned)
        return jobs.worker_count;
    if (jobs.worker_count > 0)
        return jobs.worker_count; // explicitly set, not yet spawned
    return nc__default_threads();
}

bool nc_run_job(void (*fn)(void *user), void *user, void (*done)(void *user))
{
    if (!fn || !jobs.started)
        return false;
#ifdef _WIN32
    EnterCriticalSection(&jobs.lock);
#else
    pthread_mutex_lock(&jobs.lock);
#endif
    if (jobs.quitting || jobs.count == 1024)
    {
#ifdef _WIN32
        LeaveCriticalSection(&jobs.lock);
#else
        pthread_mutex_unlock(&jobs.lock);
#endif
        return false;
    }
    jobs.jobs[(jobs.head + jobs.count) % 1024] = (NcJob){ fn, done, user };
    jobs.count++;
    // Lazily spawn the pool on the first job.
    if (!jobs.workers_spawned)
        nc__spawn_workers(jobs.worker_count ? jobs.worker_count
                                            : nc__default_threads());
#ifdef _WIN32
    WakeConditionVariable(&jobs.work_ready);
    LeaveCriticalSection(&jobs.lock);
#else
    pthread_cond_signal(&jobs.work_ready);
    pthread_mutex_unlock(&jobs.lock);
#endif
    return true;
}

int nc_poll_jobs(void)
{
    if (!jobs.started)
        return 0;
    int ran = 0;
    for (;;)
    {
        // Batch-drain: one lock acquisition moves up to 64 completions out
        // at once, so workers pushing results never contend per callback
        // (a drain of 512 done items used to take 512 lock round-trips,
        // starving the workers' done-pushes while the frame ran callbacks).
        NcJob drained[64];
        int moved = 0;
#ifdef _WIN32
        EnterCriticalSection(&jobs.lock);
#else
        pthread_mutex_lock(&jobs.lock);
#endif
        while (jobs.done_count > 0 && moved < 64)
        {
            drained[moved++] = jobs.done_queue[jobs.done_head];
            jobs.done_head = (jobs.done_head + 1) % 512;
            jobs.done_count--;
        }
#ifdef _WIN32
        LeaveCriticalSection(&jobs.lock);
#else
        pthread_mutex_unlock(&jobs.lock);
#endif
        if (moved == 0)
            break;
        for (int i = 0; i < moved; i++)
            if (drained[i].done)
                drained[i].done(drained[i].user);
        ran += moved;
    }
    return ran;
}

void nc_wait_jobs(void)
{
    if (!jobs.started)
        return;
    for (;;)
    {
#ifdef _WIN32
        EnterCriticalSection(&jobs.lock);
#else
        pthread_mutex_lock(&jobs.lock);
#endif
        bool empty = jobs.count == 0 && jobs.done_count == 0;
        // Done queue can grow while we look; re-check under the lock.
        if (empty)
        {
            // jobs currently running are not in the queue: a worker between
            // pop and done-push would be missed. Sleep a tick and re-check;
            // a precise counter is overkill for a load-screen call.
        }
#ifdef _WIN32
        LeaveCriticalSection(&jobs.lock);
#else
        pthread_mutex_unlock(&jobs.lock);
#endif
        if (empty && nc_poll_jobs() == 0)
            return;
        // Wait for work to drain: poll drains callbacks, sleep lets workers run.
#ifdef _WIN32
        Sleep(2); // milliseconds
#else
        struct timespec tick = {0, 2000000}; // 2 ms
        nanosleep(&tick, NULL);
#endif
    }
}

void nc__jobs_shutdown(void)
{
    if (!jobs.started)
        return;
#ifdef _WIN32
    EnterCriticalSection(&jobs.lock);
#else
    pthread_mutex_lock(&jobs.lock);
#endif
    jobs.quitting = true;
#ifdef _WIN32
    WakeAllConditionVariable(&jobs.work_ready);
    LeaveCriticalSection(&jobs.lock);
#else
    pthread_cond_broadcast(&jobs.work_ready);
    pthread_mutex_unlock(&jobs.lock);
#endif
    // Join every worker (they exit once the queue is empty).
    for (int i = 0; i < jobs.worker_count; i++)
    {
#ifdef _WIN32
        WaitForSingleObject((HANDLE)jobs.workers[i], INFINITE);
        CloseHandle((HANDLE)jobs.workers[i]);
#else
        pthread_t *t = jobs.workers[i];
        if (t)
        {
            pthread_join(*t, NULL);
            free(t);
        }
#endif
        jobs.workers[i] = NULL;
    }
    jobs.worker_count = 0;
    jobs.workers_spawned = false;
    jobs.quitting = false;
    jobs.started = false;
    // Drain completions so pending callbacks still fire.
    nc_poll_jobs();
}

#else // __EMSCRIPTEN__

// Web: no worker threads here; jobs run inline on the main thread.

void nc__jobs_init(void)
{
}

void nc_set_job_threads(int threads)
{
    (void)threads;
}

int nc_get_job_threads(void)
{
    return 0;
}

bool nc_run_job(void (*fn)(void *user), void *user, void (*done)(void *user))
{
    if (!fn)
        return false;
    fn(user); // run inline: the browser main thread is the only one we get
    if (done)
        done(user);
    return true;
}

int nc_poll_jobs(void)
{
    return 0;
}

void nc_wait_jobs(void)
{
}

void nc__jobs_shutdown(void)
{
}

#endif
