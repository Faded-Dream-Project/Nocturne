/*
    nc_resource.c - generation-counter resource handles

    Public handles (NcMesh, NcTexture, NcModel) are passed by value, so a
    caller can keep a copy after nc_unload_*. The old schemes matched raw
    pointers (models) or trusted ids (meshes, textures): re-using a stale
    handle after unload re-dereferenced freed memory or - worse - silently
    operated on an id the driver had already recycled into a new object.

    This module fixes that for the CPU-side bookkeeping. Every resource is
    entered into a slot table entry that pairs a live generation counter
    with a small "kind tag + payload" record. The handle itself carries
    index + generation, so:

      - a stale handle (generation mismatch) is detected as stale, logs a
        warning and no-ops
      - a freed slot can never validate again: freeing bumps the slot's
        generation once more
      - the table grows dynamically (doubling, no fixed cap)

    Threading: a single pthread mutex guards the whole table. Register and
    release are short critical sections (find/touch a slot, never user
    code), so one lock is simple and correct; a lock-free scheme would
    only pay off with contention we do not have - loads and unloads are
    orders of magnitude rarer than draws. Documented here so the next
    reader does not have to re-derive it.

    What this is NOT: the table does not track the GPU ids themselves -
    the renderer driver owns those. The payload is the raw GPU-side ids
    plus CPU-side metadata the owner module supplies as void* context, so
    each module decides what "valid" means for its resources.
*/

#include "nc_internal.h"

#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h> // CRITICAL_SECTION is used instead of pthreads
#else
#include <pthread.h>
#endif

//----------------------------------------------------------------------------------
// Slot table
//----------------------------------------------------------------------------------

typedef enum NcResKind {
    NC_RES_INACTIVE = 0,
    NC_RES_MESH,
    NC_RES_TEXTURE,
    NC_RES_MODEL,
} NcResKind;


// What the table remembers for a live resource. The owner record is the
// ground truth the handle must still match: the GPU-side ids plus the
// CPU metadata the module will see again in a stale copy of the struct.
typedef struct NcResSlot {
    unsigned int generation; // even = free, odd = live (see pack/unpack)
    NcResKind kind;
    void *owner;   // NcRes*Owner record above, or the model's own data
} NcResSlot;

typedef struct NcResTable {
    NcResSlot *slots;
    int capacity;      // power of two, grows by doubling
    int in_use;        // number of live slots (for stats/logging only)
    int next_hint;     // search restart hint to keep allocation O(1) amortized
#ifdef _WIN32
    CRITICAL_SECTION lock;
#else
    pthread_mutex_t lock;
#endif
    bool initialized;
} NcResTable;

static NcResTable table;

// A packed handle: the generation keeps the odd/even invariant above, so
// index 0 generation 0 is the "never valid" zero handle - a zeroed
// NcMesh/NcTexture/NcModel fails validation without touching the table.
typedef struct NcResHandle {
    unsigned int generation;
    int index;
} NcResHandle;

static NcResHandle unpack(unsigned int handle)
{
    NcResHandle out;
    out.index = (int)(handle >> 16);
    out.generation = handle & 0xFFFFu;
    return out;
}

static unsigned int pack(int index, unsigned int generation)
{
    // 16 bits of index (up to 65k slots), 16 of generation. Zero stays the
    // canonical invalid handle: index 0, generation 0. A slot cycles ~32k
    // times before its generation wraps, far beyond a game session's churn.
    return ((unsigned int)index << 16) | (generation & 0xFFFFu);
}

static void nc__res_lock(void)
{
#ifdef _WIN32
    EnterCriticalSection(&table.lock);
#else
    pthread_mutex_lock(&table.lock);
#endif
}

static void nc__res_unlock(void)
{
#ifdef _WIN32
    LeaveCriticalSection(&table.lock);
#else
    pthread_mutex_unlock(&table.lock);
#endif
}

// Grows the slot array (caller holds the lock). Doubles from 16, so the
// amortized cost of N inserts is O(N).
static bool nc__res_grow(void)
{
    int capacity = table.capacity ? table.capacity * 2 : 16;
    NcResSlot *slots = realloc(table.slots, (size_t)capacity * sizeof(*slots));
    if (!slots)
        return false;
    // New slots read as inactive with generation 0.
    memset(slots + table.capacity, 0,
           (size_t)(capacity - table.capacity) * sizeof(*slots));
    table.slots = slots;
    table.capacity = capacity;
    return true;
}

void nc__res_init(void)
{
    if (table.initialized)
        return;
#ifdef _WIN32
    InitializeCriticalSection(&table.lock);
#else
    pthread_mutex_init(&table.lock, NULL);
#endif
    table.initialized = true;
}

void nc__res_shutdown(void)
{
    if (!table.initialized)
        return;
    // Free the owner records of any resource the user never unloaded. All
    // three mint helpers (mesh, texture, model) malloc their records, so
    // dropping them here is the safety net for engine lifetime leaks; the
    // GPU-side objects were already released by the module shutdowns.
    int leaked = 0;
    for (int i = 0; i < table.capacity; i++)
        if (table.slots[i].owner)
        {
            leaked++;
            free(table.slots[i].owner);
        }
    if (leaked)
        nc_log(NC_LOG_WARNING, "nc__res_shutdown: %d owner records freed (resources never unloaded)", leaked);
    free(table.slots);
    memset(&table, 0, sizeof(table));
}

// Registers a resource of the given kind and returns its handle. The
// owner pointer is opaque metadata the module validates against later.
unsigned int nc__res_register(NcResKindTag kind, void *owner)
{
    if (!table.initialized || !owner)
        return 0;
    nc__res_lock();
    int index = -1;
    // Start at the hint so a burst of loads does not rescan slot 0..N.
    for (int probe = 0; probe < table.capacity; probe++)
    {
        int i = (table.next_hint + probe) % table.capacity;
        if (table.slots[i].kind == NC_RES_INACTIVE)
        {
            index = i;
            break;
        }
    }
    if (index < 0)
    {
        if (!nc__res_grow())
        {
            nc__res_unlock();
            nc_log(NC_LOG_ERROR, "nc__res_register: out of memory growing the resource table");
            return 0;
        }
        index = table.capacity / 2; // first slot of the fresh half
    }

    NcResSlot *slot = &table.slots[index];
    slot->generation += 1u; // free(even) -> live(odd)
    slot->kind = (NcResKind)kind;
    slot->owner = owner;
    table.in_use++;
    table.next_hint = (index + 1) % table.capacity;
    unsigned int handle = pack(index, slot->generation);

    nc__res_unlock();
    return handle;
}

// Validates a handle against the table. Returns the owner record when the
// handle refers to a live resource of the expected kind; NULL otherwise
// (stale, wrong kind or never-issued). Never logs: callers decide whether
// a miss is a warning (stale unload) or an error (stale draw).
void *nc__res_validate(unsigned int handle, NcResKindTag kind)
{
    if (!table.initialized || !handle)
        return NULL;
    NcResHandle h = unpack(handle);
    if (h.index < 0 || h.index >= table.capacity)
        return NULL;
    nc__res_lock();
    NcResSlot *slot = &table.slots[h.index];
    void *owner = NULL;
    if (slot->kind == (NcResKind)kind && slot->generation == h.generation)
        owner = slot->owner;
    nc__res_unlock();
    return owner;
}

// Rebind: replaces the owner record of a live handle (the owning module
// rewrote its record in place and the handle must keep validating).
void *nc__res_rebind(unsigned int handle, NcResKindTag kind, void *owner)
{
    if (!table.initialized || !handle || !owner)
        return NULL;
    NcResHandle h = unpack(handle);
    if (h.index < 0 || h.index >= table.capacity)
        return NULL;
    nc__res_lock();
    NcResSlot *slot = &table.slots[h.index];
    void *previous = NULL;
    if (slot->kind == (NcResKind)kind && slot->generation == h.generation)
    {
        previous = slot->owner;
        slot->owner = owner;
    }
    nc__res_unlock();
    return previous;
}

// Retires a resource. Returns the owner record so the caller can release
// the real payload, or NULL when the handle is already stale (the caller
// then logs the "already unloaded" warning).
void *nc__res_release(unsigned int handle, NcResKindTag kind)
{

    if (!table.initialized || !handle)
        return NULL;
    NcResHandle h = unpack(handle);
    if (h.index < 0 || h.index >= table.capacity)
        return NULL;
    nc__res_lock();
    NcResSlot *slot = &table.slots[h.index];
    void *owner = NULL;
    if (slot->kind == (NcResKind)kind && slot->generation == h.generation)
    {
        owner = slot->owner;
        slot->owner = NULL;
        slot->kind = NC_RES_INACTIVE;
        slot->generation += 1u; // live(odd) -> free(even)
        // The next registration on this slot gets the next odd generation,
        // so the stale handle's (old, even) generation can never match.
        table.in_use--;

    }

    nc__res_unlock();
    return owner;
}
