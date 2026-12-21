/*
    CPU collision queries. Embed 2D shapes in the XY plane so the same
    closest-point and swept-volume tests work in both dimensions.
*/
#include "nc_internal.h"
#include <math.h>

static NcVec3 nc__xy3(NcVec2 v) { return nc_vec3(v.x, v.y, 0); }
static bool nc__finite_point3(NcVec3 v) { return isfinite(v.x) && isfinite(v.y) && isfinite(v.z); }
static bool nc__radius_ok(float r) { return isfinite(r) && r >= 0; }

static NcBounds3 nc__rect_box(NcRect r)
{
    return (NcBounds3){{r.x,r.y,0}, {r.x+r.width,r.y+r.height,0}};
}

static bool nc__box_ok(NcBounds3 b)
{
    return nc__finite_point3(b.min) && nc__finite_point3(b.max) &&
           b.min.x <= b.max.x && b.min.y <= b.max.y && b.min.z <= b.max.z;
}

bool nc_boxes_overlap(NcBounds3 a, NcBounds3 b)
{
    return nc__box_ok(a) && nc__box_ok(b) &&
           a.min.x <= b.max.x && a.max.x >= b.min.x &&
           a.min.y <= b.max.y && a.max.y >= b.min.y &&
           a.min.z <= b.max.z && a.max.z >= b.min.z;
}

bool nc_point_in_box(NcVec3 p, NcBounds3 b) { return nc_boxes_overlap((NcBounds3){p,p}, b); }
bool nc_point_in_rect(NcVec2 p, NcRect r) { return nc_point_in_box(nc__xy3(p), nc__rect_box(r)); }
bool nc_rects_overlap(NcRect a, NcRect b) { return nc_boxes_overlap(nc__rect_box(a), nc__rect_box(b)); }

bool nc_point_in_sphere(NcVec3 p, NcVec3 center, float radius)
{
    NcVec3 d = nc_vec3_sub(p, center);
    return nc__radius_ok(radius) && nc_vec3_dot(d,d) <= radius*radius;
}

bool nc_spheres_overlap(NcVec3 a, float ra, NcVec3 b, float rb)
{
    return nc__radius_ok(ra) && nc__radius_ok(rb) && nc_point_in_sphere(a,b,ra+rb);
}

bool nc_sphere_vs_box(NcVec3 p, float r, NcBounds3 box)
{
    if (!nc__box_ok(box))
        return false;
    NcVec3 closest = {nc_clamp(p.x,box.min.x,box.max.x), nc_clamp(p.y,box.min.y,box.max.y),
                      nc_clamp(p.z,box.min.z,box.max.z)};
    return nc_point_in_sphere(closest,p,r);
}

bool nc_point_in_circle(NcVec2 p, NcVec2 c, float r)
{
    return nc_point_in_sphere(nc__xy3(p),nc__xy3(c),r);
}

bool nc_circles_overlap(NcVec2 a, float ra, NcVec2 b, float rb)
{
    return nc_spheres_overlap(nc__xy3(a),ra,nc__xy3(b),rb);
}

bool nc_circle_vs_rect(NcVec2 p, float r, NcRect rect)
{
    return nc_sphere_vs_box(nc__xy3(p),r,nc__rect_box(rect));
}

bool nc_sphere_vs_capsule(NcVec3 p, float r, NcVec3 a, NcVec3 b, float radius)
{
    NcVec3 ab = nc_vec3_sub(b,a);
    float len2 = nc_vec3_dot(ab,ab);
    float t = len2 > 0 ? nc_clamp(nc_vec3_dot(nc_vec3_sub(p,a),ab)/len2,0,1) : 0;
    return nc_spheres_overlap(p,r,nc_vec3_lerp(a,b,t),radius);
}

bool nc_point_in_capsule2d(NcVec2 p, NcVec2 a, NcVec2 b, float r)
{
    return nc_sphere_vs_capsule(nc__xy3(p),0,nc__xy3(a),nc__xy3(b),r);
}

bool nc_capsules_overlap(NcVec3 a, NcVec3 b, float r, NcVec3 c, NcVec3 d, float s)
{
    // Closest pair is on an endpoint or at the common perpendicular.
    if (nc_sphere_vs_capsule(a,r,c,d,s) || nc_sphere_vs_capsule(b,r,c,d,s) ||
        nc_sphere_vs_capsule(c,s,a,b,r) || nc_sphere_vs_capsule(d,s,a,b,r))
        return true;
    NcVec3 u = nc_vec3_sub(b,a), v = nc_vec3_sub(d,c), w = nc_vec3_sub(c,a);
    NcVec3 n = nc_vec3_cross(u,v);
    float det = nc_vec3_dot(n,n);
    if (det <= 0)
        return false;
    float x = nc_vec3_dot(nc_vec3_cross(w,v),n)/det;
    float y = nc_vec3_dot(nc_vec3_cross(w,u),n)/det;
    return x >= 0 && x <= 1 && y >= 0 && y <= 1 &&
           nc_spheres_overlap(nc_vec3_lerp(a,b,x),r,nc_vec3_lerp(c,d,y),s);
}

static bool nc__inside_face(NcVec3 p, NcVec3 a, NcVec3 b, NcVec3 c, NcVec3 n)
{
    return nc_vec3_dot(n,n) > 0 &&
           nc_vec3_dot(nc_vec3_cross(nc_vec3_sub(b,a),nc_vec3_sub(p,a)),n) >= 0 &&
           nc_vec3_dot(nc_vec3_cross(nc_vec3_sub(c,b),nc_vec3_sub(p,b)),n) >= 0 &&
           nc_vec3_dot(nc_vec3_cross(nc_vec3_sub(a,c),nc_vec3_sub(p,c)),n) >= 0;
}

bool nc_point_in_triangle(NcVec2 p, NcVec2 a, NcVec2 b, NcVec2 c)
{
    NcVec3 n = nc_vec3_cross(nc__xy3(nc_vec2_sub(b,a)), nc__xy3(nc_vec2_sub(c,a)));
    return nc__inside_face(nc__xy3(p),nc__xy3(a),nc__xy3(b),nc__xy3(c),n);
}

bool nc_sphere_vs_triangle(NcVec3 p, float r, NcVec3 a, NcVec3 b, NcVec3 c)
{
    if (!nc__radius_ok(r))
        return false;
    NcVec3 n = nc_vec3_cross(nc_vec3_sub(b,a),nc_vec3_sub(c,a));
    float height = nc_vec3_dot(nc_vec3_sub(p,a),n);
    if (nc__inside_face(p,a,b,c,n))
        return height*height <= r*r*nc_vec3_dot(n,n);
    return nc_sphere_vs_capsule(p,r,a,b,0) || nc_sphere_vs_capsule(p,r,b,c,0) ||
           nc_sphere_vs_capsule(p,r,c,a,0);
}

bool nc_circle_vs_triangle(NcVec2 p, float r, NcVec2 a, NcVec2 b, NcVec2 c)
{
    return nc_sphere_vs_triangle(nc__xy3(p),r,nc__xy3(a),nc__xy3(b),nc__xy3(c));
}

NcRayHit nc_ray_vs_sphere(NcVec3 o, NcVec3 d, NcVec3 center, float radius, float limit)
{
    NcRayHit hit = {0};
    d = nc_vec3_normalize(d);
    if (!nc__radius_ok(radius) || !nc__radius_ok(limit) || !(nc_vec3_dot(d,d) > 0))
        return hit;
    NcVec3 offset = nc_vec3_sub(o,center);
    float b = nc_vec3_dot(offset,d), c = nc_vec3_dot(offset,offset)-radius*radius;
    float disc = b*b-c;
    if (!isfinite(disc) || disc < 0 || (c > 0 && b >= 0))
        return hit;
    float t = c <= 0 ? 0 : c/(-b+sqrtf(disc));
    if (t <= limit)
    {
        hit.hit = true;
        hit.distance = t;
        hit.point = nc_vec3_add(o,nc_vec3_scale(d,t));
        hit.normal = nc_vec3_normalize(nc_vec3_sub(hit.point,center));
    }
    return hit;
}

NcRayHit nc_ray_vs_circle(NcVec2 o, NcVec2 d, NcVec2 c, float r, float limit)
{
    return nc_ray_vs_sphere(nc__xy3(o),nc__xy3(d),nc__xy3(c),r,limit);
}

NcRayHit nc_ray_vs_rect(NcVec2 o, NcVec2 d, NcRect r, float limit)
{
    NcBounds3 b = nc__rect_box(r);
    if (!nc__box_ok(b))
        return (NcRayHit){0};
    return nc_ray_vs_aabb(nc__xy3(o),nc_vec3_normalize(nc__xy3(d)),b,limit);
}

NcRayHit nc_ray_vs_triangle(NcVec3 o, NcVec3 d, NcVec3 a, NcVec3 b, NcVec3 c, float limit)
{
    NcRayHit hit = {0};
    d = nc_vec3_normalize(d);
    NcVec3 n = nc_vec3_cross(nc_vec3_sub(b,a),nc_vec3_sub(c,a));
    float denom = nc_vec3_dot(n,d);
    if (!nc__radius_ok(limit) || denom == 0)
        return hit;
    float t = nc_vec3_dot(n,nc_vec3_sub(a,o))/denom;
    if (!(t >= 0 && t <= limit))
        return hit;
    NcVec3 p = nc_vec3_add(o,nc_vec3_scale(d,t));
    if (nc__inside_face(p,a,b,c,n))
    {
        hit.hit = true;
        hit.point = p;
        hit.distance = t;
        hit.normal = nc_vec3_normalize(denom > 0 ? nc_vec3_scale(n,-1) : n);
    }
    return hit;
}

NcRayHit nc_sweep_box(NcBounds3 moving, NcVec3 delta, NcBounds3 target)
{
    if (!nc__box_ok(moving) || !nc__box_ok(target) || !nc__finite_point3(delta))
        return (NcRayHit){0};
    NcVec3 half = nc_vec3_scale(nc_vec3_sub(moving.max,moving.min),0.5f);
    NcVec3 center = nc_vec3_add(moving.min,half);
    if (nc_boxes_overlap(moving,target))
        return (NcRayHit){.hit=true, .point=center};
    target.min = nc_vec3_sub(target.min,half);
    target.max = nc_vec3_add(target.max,half);
    return nc_ray_vs_aabb(center,nc_vec3_normalize(delta),target,nc_vec3_length(delta));
}

NcRayHit nc_sweep_rect(NcRect moving, NcVec2 delta, NcRect target)
{
    return nc_sweep_box(nc__rect_box(moving),nc__xy3(delta),nc__rect_box(target));
}

NcRayHit nc_sweep_sphere(NcVec3 p, float r, NcVec3 delta, NcVec3 target, float radius)
{
    if (!nc__radius_ok(r) || !nc__radius_ok(radius) || !nc__finite_point3(delta))
        return (NcRayHit){0};
    if (nc_spheres_overlap(p,r,target,radius))
        return (NcRayHit){.hit=true, .point=p};
    return nc_ray_vs_sphere(p,delta,target,r+radius,nc_vec3_length(delta));
}

NcRayHit nc_sweep_circle(NcVec2 p, float r, NcVec2 delta, NcVec2 target, float radius)
{
    return nc_sweep_sphere(nc__xy3(p),r,nc__xy3(delta),nc__xy3(target),radius);
}

bool nc_pick_ray(NcCamera3D camera, NcVec2 screen, int width, int height,
                 NcVec3 *origin, NcVec3 *direction)
{
    if (!origin || !direction || width <= 0 || height <= 0 || !isfinite(camera.fov_y) ||
        (camera.projection == NC_CAMERA_PERSPECTIVE && camera.fov_y >= 180))
        return false;
    NcVec3 forward = nc_vec3_normalize(nc_vec3_sub(camera.target,camera.position));
    NcVec3 right = nc_vec3_normalize(nc_vec3_cross(forward,camera.up));
    if (!(nc_vec3_dot(right,right) > 0))
        return false;
    NcVec3 up = nc_vec3_cross(right,forward);
    NcMat4 proj = nc__projection3d(camera,(float)width/height);
    float x = (2*screen.x/width-1)/proj.m[0], y = (1-2*screen.y/height)/proj.m[5];
    NcVec3 offset = nc_vec3_add(nc_vec3_scale(right,x),nc_vec3_scale(up,y));
    bool ortho = camera.projection == NC_CAMERA_ORTHOGRAPHIC;
    *origin = ortho ? nc_vec3_add(camera.position,offset) : camera.position;
    *direction = ortho ? forward : nc_vec3_normalize(nc_vec3_add(forward,offset));
    return nc__finite_point3(*origin) && nc_vec3_dot(*direction,*direction) > 0;
}
