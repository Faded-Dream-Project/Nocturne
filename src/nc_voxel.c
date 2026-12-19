/*
    nc_voxel.c - voxel math: ray casts and AABB sweeps

    Pure math on NcBounds3/NcIVec3: no engine state, no window needed, no
    allocation. Three pieces a voxel game wants:

      - nc_ray_vs_aabb: slab-method ray/AABB test with the hit distance,
        point and face normal.
      - nc_ray_voxel: DDA grid traversal (Amanatides & Woo). The ray walks
        cell by cell in exact grid order; each cell is offered to a `solid`
        callback until one stops it. Cost is proportional to the number of
        cells crossed, never to grid size, and there is no floating-point
        accumulation error because stepping happens in parametric space.
      - nc_sweep_aabb: first-person-style movement resolution. The box is
        moved axis by axis; after each axis, overlapping solid cells push
        it back out along that axis only, so sliding along walls works and
        the caller gets which axes hit (for jumping vs grounded checks).

    Degenerate inputs (zero direction, non-finite values, empty solid
    grids) return no-hit results rather than looping forever.
*/

#include "nc_internal.h"

#include <float.h>
#include <math.h>

static bool nc__ray_valid(NcVec3 origin, NcVec3 direction)
{
    return isfinite(origin.x) && isfinite(origin.y) && isfinite(origin.z) &&
           isfinite(direction.x) && isfinite(direction.y) && isfinite(direction.z) &&
           (direction.x != 0.0f || direction.y != 0.0f || direction.z != 0.0f);
}

NcRayHit nc_ray_vs_aabb(NcVec3 origin, NcVec3 direction, NcBounds3 bounds,
                        float max_distance)
{
    NcRayHit out;
    out.hit = false;
    out.distance = 0.0f;
    out.point = origin;
    out.cell = (NcIVec3){0, 0, 0};
    out.normal = (NcVec3){0, 0, 0};
    if (!nc__ray_valid(origin, direction) || max_distance < 0.0f ||
        !isfinite(max_distance))
        return out;

    // Slab test: track the entering t (tmin) and the exit (tmax).
    float tmin = 0.0f, tmax = max_distance;
    NcVec3 normal = {0, 0, 0};
    const float *o = &origin.x;
    const float *d = &direction.x;
    const float *lo = &bounds.min.x;
    const float *hi = &bounds.max.x;
    for (int axis = 0; axis < 3; axis++)
    {
        if (d[axis] == 0.0f)
        {
            if (o[axis] < lo[axis] || o[axis] > hi[axis])
                return out; // parallel and outside this slab
            continue;
        }
        float t1 = (lo[axis] - o[axis]) / d[axis];
        float t2 = (hi[axis] - o[axis]) / d[axis];
        float sign = -1.0f;
        if (t1 > t2)
        {
            float t = t1;
            t1 = t2;
            t2 = t;
            sign = 1.0f;
        }
        if (t1 > tmin)
        {
            tmin = t1;
            normal = (NcVec3){0, 0, 0};
            (&normal.x)[axis] = sign;
        }
        if (t2 < tmax)
            tmax = t2;
        if (tmin > tmax)
            return out;
    }

    // Inside the box: tmin stays 0 with no face normal; report the entry face
    // of the nearest slab instead so the normal is meaningful.
    if (tmin <= 0.0f)
    {
        // already inside: find the nearest exit face for the normal
        float best = FLT_MAX;
        normal = (NcVec3){0, 0, 0};
        for (int axis = 0; axis < 3; axis++)
        {
            if (d[axis] == 0.0f)
                continue;
            float to_lo = (lo[axis] - o[axis]) / d[axis];
            float to_hi = (hi[axis] - o[axis]) / d[axis];
            float t = to_lo < to_hi ? to_lo : to_hi;
            if (t >= 0.0f && t < best)
            {
                best = t;
                normal = (NcVec3){0, 0, 0};
                (&normal.x)[axis] = (d[axis] > 0.0f ? -1.0f : 1.0f);
            }
        }
        tmin = 0.0f;
    }

    out.hit = true;
    out.distance = tmin;
    out.point = nc_vec3_add(origin, nc_vec3_scale(direction, tmin));
    out.cell = (NcIVec3){ (int)floorf(out.point.x), (int)floorf(out.point.y),
                          (int)floorf(out.point.z) };
    out.normal = normal;
    return out;
}

NcRayHit nc_ray_voxel(NcVec3 origin, NcVec3 direction, float max_distance,
                      NcVoxelSolid solid, void *user)
{
    NcRayHit out;
    out.hit = false;
    out.distance = 0.0f;
    out.point = origin;
    out.cell = (NcIVec3){0, 0, 0};
    out.normal = (NcVec3){0, 0, 0};
    if (!solid || !nc__ray_valid(origin, direction) ||
        max_distance <= 0.0f || !isfinite(max_distance))
        return out;

    // Amanatides & Woo: which cell we are in, how far to the next boundary
    // per axis, and how much t one full cell step costs per axis.
    int cell[3] = { (int)floorf(origin.x), (int)floorf(origin.y),
                    (int)floorf(origin.z) };
    int step[3];
    float t_max[3], t_delta[3];
    const float *o = &origin.x;
    const float *d = &direction.x;
    for (int axis = 0; axis < 3; axis++)
    {
        step[axis] = d[axis] > 0.0f ? 1 : (d[axis] < 0.0f ? -1 : 0);
        if (step[axis] != 0)
        {
            float boundary = (float)(cell[axis] + (step[axis] > 0 ? 1 : 0));
            t_max[axis] = (boundary - o[axis]) / d[axis];
            t_delta[axis] = fabsf(1.0f / d[axis]);
            if (t_max[axis] < 0.0f)
                t_max[axis] = 0.0f;
        }
        else
        {
            t_max[axis] = FLT_MAX;
            t_delta[axis] = FLT_MAX;
        }
    }

    // The origin cell itself can be solid.
    if (solid(cell[0], cell[1], cell[2], user))
    {
        out.hit = true;
        out.distance = 0.0f;
        out.point = origin;
        out.cell = (NcIVec3){ cell[0], cell[1], cell[2] };
        out.normal = nc_vec3_scale(direction, -1.0f);
        // normalized direction means this already is unit length
        NcVec3 n = nc_vec3_normalize(out.normal);
        out.normal = n;
        return out;
    }

    float t = 0.0f;
    NcVec3 normal = {0, 0, 0};
    int guard = 0;
    while (t <= max_distance && guard++ < 100000)
    {
        // Advance to the nearest boundary crossing.
        int axis = 0;
        if (t_max[1] < t_max[axis])
            axis = 1;
        if (t_max[2] < t_max[axis])
            axis = 2;
        t = t_max[axis];
        if (t > max_distance)
            break;
        cell[axis] += step[axis];
        normal = (NcVec3){0, 0, 0};
        (&normal.x)[axis] = (float)(-step[axis]);
        t_max[axis] += t_delta[axis];

        if (solid(cell[0], cell[1], cell[2], user))
        {
            out.hit = true;
            out.distance = t;
            out.point = nc_vec3_add(origin, nc_vec3_scale(direction, t));
            out.cell = (NcIVec3){ cell[0], cell[1], cell[2] };
            out.normal = normal;
            return out;
        }
        if (step[0] == 0 && step[1] == 0 && step[2] == 0)
            break; // degenerate direction guarded above; safety net
    }
    return out;
}

NcSweepResult nc_sweep_aabb(NcBounds3 box, NcVec3 delta,
                            NcVoxelSolid solid, void *user)
{
    NcSweepResult out;
    out.box = box;
    out.hit_x = out.hit_y = out.hit_z = false;
    if (!solid || !isfinite(delta.x) || !isfinite(delta.y) || !isfinite(delta.z))
        return out;

    // Axis-by-axis: move, then push out of any solid cell along that axis
    // only, so sliding along walls emerges naturally.
    for (int axis = 0; axis < 3; axis++)
    {
        float d = (&delta.x)[axis];
        if (d == 0.0f)
            continue;
        float *minv = (&out.box.min.x) + axis;
        float *maxv = (&out.box.max.x) + axis;
        float size = *maxv - *minv;
        *minv += d;
        *maxv += d;

        // Probe every cell the moved box overlaps. Boxes in these games are
        // under two cells per axis, so this is a handful of probes.
        int lo[3], hi[3];
        for (int a = 0; a < 3; a++)
        {
            lo[a] = (int)floorf((&out.box.min.x)[a]);
            hi[a] = (int)floorf((&out.box.max.x)[a]);
        }
        bool blocked = false;
        for (int x = lo[0]; x <= hi[0] && !blocked; x++)
            for (int y = lo[1]; y <= hi[1] && !blocked; y++)
                for (int z = lo[2]; z <= hi[2] && !blocked; z++)
                    if (solid(x, y, z, user))
                        blocked = true;
        if (!blocked)
            continue;

        // Push back to the nearest free cell boundary along this axis.
        if (d > 0.0f)
        {
            float boundary = floorf(*maxv);   // cell the max corner entered
            *maxv = boundary;
            *minv = boundary - size;
        }
        else
        {
            float boundary = floorf(*minv) + 1.0f; // cell above the min corner
            *minv = boundary;
            *maxv = boundary + size;
        }
        if (axis == 0) out.hit_x = true;
        if (axis == 1) out.hit_y = true;
        if (axis == 2) out.hit_z = true;
    }
    return out;
}
