// Test the optional library without opening a window or creating a renderer.
#include "nocturne.h"
#include <math.h>
#include <stdio.h>

static int failures;
static void check(bool result, const char *label)
{
    printf("%s %s\n", result ? "ok" : "FAIL", label);
    failures += !result;
}

int main(void)
{
    NcPhysics2D s = {{0,0},1,0,1};
    NcBody2D pair[] = {
        {.position={-1,0},.velocity={1,0},.radius=1,.inverse_mass=1},
        {.position={1,0},.velocity={-1,0},.radius=1,.inverse_mass=1}
    };
    check(nc_step_physics2d(s,pair,2,NULL,0,0.1f) && pair[0].velocity.x == -1 &&
          pair[1].velocity.x == 1 && pair[1].position.x-pair[0].position.x >= 2,
          "elastic disks exchange velocities and separate");
    pair[0].inverse_mass = 0;
    pair[1].velocity.x = -1;
    check(nc_step_physics2d(s,pair,2,NULL,0,0.1f) && pair[0].position.x == -1 &&
          pair[1].velocity.x == 1, "fixed body stays put");
    pair[1].position = pair[0].position;
    check(nc_step_physics2d(s,pair,2,NULL,0,0.01f) && pair[1].position.x >= 1,
          "overlapping bodies separate");
    NcRect floor_rect = {-50,10,100,2};
    NcBody2D disk = {.radius=1,.inverse_mass=1,.velocity={2,0}};
    s = (NcPhysics2D){{0,10},0,0.5f,4};
    for (int i = 0; i < 240; ++i)
        nc_step_physics2d(s,&disk,1,&floor_rect,1,1.0f/60);
    check(fabsf(disk.position.y-9) < 0.001f && fabsf(disk.velocity.y) < 0.001f,
          "disk settles on floor under gravity");
    check(disk.velocity.x > 0 && disk.velocity.x < 2 && disk.angular_velocity > 0 &&
          fabsf(disk.velocity.x-disk.angular_velocity*disk.radius) < 0.001f,
          "contact friction produces rolling");
    disk.position.y = 10.1f;
    check(nc_step_physics2d(s,&disk,1,&floor_rect,1,0.01f) && disk.position.y <= 9.001f,
          "embedded center resolves through nearest face");
    float x = disk.position.x;
    s.substeps = 0;
    check(!nc_step_physics2d(s,&disk,1,NULL,0,1) && disk.position.x == x,
          "bad settings rejected before integration");
    return failures != 0;
}
