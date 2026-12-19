/* nc_particles.c - fixed-capacity CPU simulation for sprites and billboards. */
#include "nc_internal.h"

#include <math.h>

NcParticleEmitter nc_make_particle_emitter(NcParticle *storage, int capacity,
                                            NcParticleSettings settings, uint32_t seed)
{
    NcParticleEmitter e = {0};
    if (!storage || capacity <= 0 || (size_t)capacity > SIZE_MAX / sizeof(*storage))
        return e;
    e.particles = storage;
    e.capacity = capacity;
    e.settings = settings;
    e.seed = seed;
    return e;
}

static bool nc__valid_emitter(const NcParticleEmitter *e)
{
    return e && e->particles && e->capacity > 0 && e->count >= 0 && e->count <= e->capacity;
}

static float nc__particle_random(NcParticleEmitter *e)
{
    e->seed = e->seed * 1664525u + 1013904223u;
    return (float)(e->seed >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

static NcParticle *nc__spawn_particle(NcParticleEmitter *e)
{
    NcParticle *p = &e->particles[e->count++];
    p->position = e->position;
    p->velocity = e->settings.velocity;
    p->velocity.x += nc__particle_random(e) * e->settings.spread.x;
    p->velocity.y += nc__particle_random(e) * e->settings.spread.y;
    p->velocity.z += nc__particle_random(e) * e->settings.spread.z;
    p->age = 0;
    p->lifetime = e->settings.lifetime;
    return p;
}

int nc_emit_particles(NcParticleEmitter *e, int count)
{
    if (!nc__valid_emitter(e) || count <= 0 ||
        !(e->settings.lifetime > 0) || !isfinite(e->settings.lifetime))
        return 0;
    if (count > e->capacity - e->count)
        count = e->capacity - e->count;
    for (int i = 0; i < count; i++)
        nc__spawn_particle(e);
    return count;
}

static void nc__advance_particle(NcParticle *p, NcVec3 acceleration, float dt)
{
    NcVec3 dv = nc_vec3_scale(acceleration, dt);
    NcVec3 average = nc_vec3_add(p->velocity, nc_vec3_scale(dv, 0.5f));
    p->position = nc_vec3_add(p->position, nc_vec3_scale(average, dt));
    p->velocity = nc_vec3_add(p->velocity, dv);
    p->age += dt;
}

void nc_update_particles(NcParticleEmitter *e, float dt)
{
    if (!nc__valid_emitter(e) || !(dt > 0) || !isfinite(dt))
        return;

    // Compact in spawn order so transparent draws remain stable.
    int alive = 0;
    for (int i = 0; i < e->count; i++)
    {
        NcParticle p = e->particles[i];
        if (p.age + dt < p.lifetime)
        {
            nc__advance_particle(&p, e->settings.acceleration, dt);
            e->particles[alive++] = p;
        }
    }
    e->count = alive;

    double rate = e->settings.rate;
    float lifetime = e->settings.lifetime;
    if (!(rate > 0) || !isfinite(rate) || !(lifetime > 0) || !isfinite(lifetime))
        return;

    // Work backwards from the last birth time to skip expired particles and
    // cap the work after a long frame. Spawn the retained particles oldest first.
    double births;
    e->remainder = modf(e->remainder + rate * dt, &births);
    int available = e->capacity - alive;
    int n = births >= available ? available : (int)births;
    for (int i = n - 1; i >= 0; i--)
    {
        float age = (float)((i + e->remainder) / rate);
        if (age < lifetime)
            nc__advance_particle(nc__spawn_particle(e), e->settings.acceleration, age);
    }
}

static void nc__draw_particles(const NcParticleEmitter *e, NcTexture texture, bool world)
{
    if (!nc.ready || !texture.id || !nc__valid_emitter(e) || nc__mode3d_active() != world)
        return;
    for (int i = 0; i < e->count; i++)
    {
        const NcParticle *p = &e->particles[i];
        if (!(p->lifetime > 0))
            continue;
        float size = nc_lerp(e->settings.start_size, e->settings.end_size, p->age / p->lifetime);
        if (!(size > 0) || !isfinite(size))
            continue;
        if (world)
            nc_draw_billboard(texture, p->position, nc_vec2(size, size), e->settings.tint);
        else
        {
            NcRect dest = { p->position.x - size/2, p->position.y - size/2, size, size };
            NcRect src = { 0, 0, (float)texture.width, (float)texture.height };
            nc_draw_texture_pro(texture, src, dest, (NcVec2){0}, 0, e->settings.tint);
        }
    }
}

void nc_draw_particles_2d(const NcParticleEmitter *e, NcTexture texture)
{
    nc__draw_particles(e, texture, false);
}

void nc_draw_particles_3d(const NcParticleEmitter *e, NcTexture texture)
{
    nc__draw_particles(e, texture, true);
}
