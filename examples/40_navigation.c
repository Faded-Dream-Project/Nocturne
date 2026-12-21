// Pick a destination, compare the A* route with a direct swept move,
// and use a BVH to find walls near the moving square.
#include "nocturne.h"
#include <stddef.h>
#include <math.h>

enum { COLS = 24, ROWS = 13, CELLS = COLS*ROWS, TILE = 32, LEFT = 32, TOP = 92 };

static NcVec2 center(int id)
{
    return nc_vec2(LEFT+(id%COLS+0.5f)*TILE, TOP+(id/COLS+0.5f)*TILE);
}

static NcRect square(NcVec2 p, float half)
{
    return (NcRect){p.x-half,p.y-half,2*half,2*half};
}

int main(void)
{
    if (!nc_open_window_ex(832,550,"Nocturne - route planner",NC_FLAG_FIXED_SIZE))
        return 1;
    unsigned char blocked[CELLS] = {0};
    NcBounds3 boxes[CELLS];
    int walls = 0, start = 6*COLS+1, goal = 6*COLS+22;
    bool diagonal = true, changed = true;
    int path[CELLS], length = 0;
    NcSpatialIndex *index = NULL;
    for (int x = 5; x < COLS; x += 6)
        for (int y = 0; y < ROWS; ++y)
            blocked[y*COLS+x] = (x/6)%2 ? y > 2 : y < ROWS-3;

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
        if (nc_key_pressed(NC_KEY_SPACE))
        {
            diagonal = !diagonal;
            changed = true;
        }
        NcVec2 mouse = nc_get_mouse_position();
        if (mouse.x >= LEFT && mouse.x < LEFT+COLS*TILE &&
            mouse.y >= TOP && mouse.y < TOP+ROWS*TILE)
        {
            int id = ((int)mouse.y-TOP)/TILE*COLS+((int)mouse.x-LEFT)/TILE;
            if (nc_mouse_button_pressed(NC_MOUSE_BUTTON_LEFT) && id != start && id != goal)
            {
                blocked[id] ^= 1;
                changed = true;
            }
            if (!blocked[id] && nc_mouse_button_pressed(NC_MOUSE_BUTTON_RIGHT))
            {
                goal = id;
                changed = true;
            }
        }
        if (changed)
        {
            walls = 0;
            for (int i = 0; i < CELLS; ++i)
                if (blocked[i])
                {
                    NcVec2 p = center(i);
                    boxes[walls++] = (NcBounds3){{p.x-16,p.y-16,0},{p.x+16,p.y+16,0}};
                }
            nc_free_spatial_index(index);
            index = nc_build_spatial_index(NC_SPATIAL_BVH,boxes,walls,0);
            length = nc_grid_path(blocked,COLS,ROWS,start,goal,diagonal,path,CELLS);
            changed = false;
        }
        NcVec2 a = center(start), b = center(goal), delta = nc_vec2_sub(b,a);
        NcBounds3 region = {{fminf(a.x,b.x)-10,fminf(a.y,b.y)-10,0},
                            {fmaxf(a.x,b.x)+10,fmaxf(a.y,b.y)+10,0}};
        int ids[CELLS];
        int n = nc_query_spatial(index,region,ids,CELLS);
        NcVec2 stop = b;
        float distance = nc_vec2_length(delta);
        for (int i = 0; i < n; ++i)
        {
            NcVec3 corner = boxes[ids[i]].min;
            NcRect wall = {corner.x,corner.y,TILE,TILE};
            NcRayHit hit = nc_sweep_rect(square(a,10),delta,wall);
            if (hit.hit && hit.distance < distance)
            {
                distance = hit.distance;
                stop = nc_vec2(hit.point.x,hit.point.y);
            }
        }

        nc_clear(NC_NOCTURNE);
        nc_draw_text(LEFT,24,NC_WHITE,"Route planner     %s     %d cells",
                     diagonal ? "8 directions" : "4 directions",length);
        nc_draw_text(LEFT,53,NC_SKYBLUE,"Left click edits walls    Right click sets goal    Space toggles diagonals");
        for (int i = 0; i < CELLS; ++i)
        {
            NcVec2 p = center(i);
            nc_draw_rectangle(p.x-15,p.y-15,30,30,
                              blocked[i] ? NC_COLOR(82,77,123,255) : NC_COLOR(30,26,58,255));
        }
        for (int i = 1; i < length; ++i)
        {
            NcVec2 p = center(path[i-1]), q = center(path[i]);
            nc_draw_line(p.x,p.y,q.x,q.y,4,NC_SKYBLUE);
        }
        nc_draw_line(a.x,a.y,stop.x,stop.y,2,NC_ORANGE);
        nc_draw_rectangle_lines(stop.x-10,stop.y-10,20,20,2,NC_ORANGE);
        nc_draw_rectangle(a.x-10,a.y-10,20,20,NC_WHITE);
        nc_draw_circle(b.x,b.y,8,NC_LIME);
        nc_draw_text(LEFT,520,NC_ORANGE,"Orange shows direct travel before contact.  %s",
                     length ? "Blue shows the route." : "No route available.");
        nc_end_drawing();
    }
    nc_free_spatial_index(index);
    nc_close_window();
    return 0;
}
