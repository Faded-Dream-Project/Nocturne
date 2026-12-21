/*
    Optional 2D rigid disks. Semi-implicit Euler, positional correction and
    sequential contact impulses. A solid disk has inertia mass*radius^2/2.
*/
#include "nocturne.h"
#include <math.h>
#include <stddef.h>

static bool finite_pair(NcVec2 v) { return isfinite(v.x) && isfinite(v.y); }

// The unit normal points from B toward A. NULL B means a stationary wall.
static void resolve(NcBody2D *a, NcBody2D *b, NcVec2 n, float depth, NcPhysics2D settings)
{
    float ma = a->inverse_mass, mb = b ? b->inverse_mass : 0;
    float sum = ma+mb;
    if (sum <= 0)
        return;
    if (ma)
        a->position = nc_vec2_add(a->position,nc_vec2_scale(n,depth*ma/sum));
    if (mb)
        b->position = nc_vec2_sub(b->position,nc_vec2_scale(n,depth*mb/sum));

    NcVec2 velocity = ma ? a->velocity : nc_vec2(0,0);
    if (mb)
        velocity = nc_vec2_sub(velocity,b->velocity);
    float speed = nc_vec2_dot(velocity,n);
    if (speed >= 0)
        return;
    float impulse = -(1+settings.restitution)*speed/sum;
    NcVec2 tangent = {-n.y,n.x};
    float slip = nc_vec2_dot(velocity,tangent);
    if (ma)
        slip -= a->angular_velocity*a->radius;
    if (mb)
        slip -= b->angular_velocity*b->radius;
    float bound = impulse*settings.friction;
    float friction = nc_clamp(-slip/(3*sum),-bound,bound);
    NcVec2 change = nc_vec2_add(nc_vec2_scale(n,impulse),nc_vec2_scale(tangent,friction));
    if (ma)
    {
        a->velocity = nc_vec2_add(a->velocity,nc_vec2_scale(change,ma));
        a->angular_velocity -= 2*friction*ma/a->radius;
    }
    if (mb)
    {
        b->velocity = nc_vec2_sub(b->velocity,nc_vec2_scale(change,mb));
        b->angular_velocity -= 2*friction*mb/b->radius;
    }
}

static void wall_contact(NcBody2D *body, NcRect r, NcPhysics2D settings)
{
    NcVec2 p = body->position;
    NcVec2 closest = {nc_clamp(p.x,r.x,r.x+r.width),nc_clamp(p.y,r.y,r.y+r.height)};
    NcVec2 delta = nc_vec2_sub(p,closest);
    float distance = nc_vec2_length(delta);
    if (distance > body->radius)
        return;
    if (distance > 0)
        resolve(body,NULL,nc_vec2_scale(delta,1/distance),body->radius-distance,settings);
    else
    {
        // Center inside the wall. Push out through its closest face.
        const NcVec2 normals[] = {{-1,0},{1,0},{0,-1},{0,1}};
        float gaps[] = {p.x-r.x,r.x+r.width-p.x,p.y-r.y,r.y+r.height-p.y};
        int face = 0;
        for (int i = 1; i < 4; ++i)
            if (gaps[i] < gaps[face])
                face = i;
        resolve(body,NULL,normals[face],body->radius+gaps[face],settings);
    }
}

bool nc_step_physics2d(NcPhysics2D s, NcBody2D *bodies, int count,
                       const NcRect *walls, int wall_count, float seconds)
{
    if (count < 0 || (count && !bodies) || wall_count < 0 || (wall_count && !walls) ||
        !finite_pair(s.gravity) || !isfinite(seconds) || seconds <= 0 ||
        !(s.restitution >= 0 && s.restitution <= 1) || !isfinite(s.friction) ||
        s.friction < 0 || s.substeps < 1 || s.substeps > 128)
        return false;
    for (int i = 0; i < count; ++i)
    {
        NcBody2D b = bodies[i];
        if (!finite_pair(b.position) || !finite_pair(b.velocity) ||
            !isfinite(b.radius) || b.radius <= 0 || !isfinite(b.inverse_mass) ||
            b.inverse_mass < 0 || !isfinite(b.angle) || !isfinite(b.angular_velocity))
            return false;
    }
    for (int i = 0; i < wall_count; ++i)
        if (!nc_rects_overlap(walls[i],walls[i]))
            return false;

    float dt = seconds/s.substeps;
    for (int step = 0; step < s.substeps; ++step)
    {
        for (int i = 0; i < count; ++i)
        {
            NcBody2D *a = bodies+i;
            if (!a->inverse_mass)
                continue;
            a->velocity = nc_vec2_add(a->velocity,nc_vec2_scale(s.gravity,dt));
            a->position = nc_vec2_add(a->position,nc_vec2_scale(a->velocity,dt));
            a->angle += a->angular_velocity*dt;
        }
        for (int pass = 0; pass < 4; ++pass)
            for (int i = 0; i < count; ++i)
            {
                NcBody2D *a = bodies+i;
                for (int j = i+1; j < count; ++j)
                {
                    NcBody2D *b = bodies+j;
                    NcVec2 axis = nc_vec2_sub(a->position,b->position);
                    float distance = nc_vec2_length(axis);
                    float depth = a->radius+b->radius-distance;
                    if (depth >= 0)
                    {
                        NcVec2 n = distance > 0 ? nc_vec2_scale(axis,1/distance) : nc_vec2(1,0);
                        resolve(a,b,n,depth,s);
                    }
                }
                if (a->inverse_mass)
                    for (int j = 0; j < wall_count; ++j)
                        wall_contact(a,walls[j],s);
            }
    }
    return true;
}
