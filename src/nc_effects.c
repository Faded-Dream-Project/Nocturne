#include "nc_internal.h"
#include <math.h>
#include <stdio.h>
#ifndef NC_GPU
#include "nc_gl.h"
#include "nc_effects.glsl.h"
static NcShader nc__sprite_shader;
#else
NcEffectParams nc__effect;
#endif

void nc__effects_shutdown(void)
{
#ifndef NC_GPU
    if (nc__sprite_shader.id)
        nc_unload_shader(nc__sprite_shader);
    nc__sprite_shader = (NcShader){0};
#else
    nc__effect = (NcEffectParams){0};
#endif
}

static bool nc__start_effect(NcTexture source, const NcEffectParams *e)
{
    if (!nc.ready || nc__mode3d_active() || !nc__effect_allowed(source.id,e->auxiliary))
        return false;
#ifdef NC_GPU
    nc__flush_batch();
    nc__effect = *e;
#else
    static const char *vertex =
        "attribute vec2 aPos; attribute vec2 aUV; attribute vec4 aColor; uniform mat4 uMvp;\n"
        "varying vec2 vUV; varying vec4 vColor;\n"
        "void main(){vUV=aUV; vColor=aColor; gl_Position=uMvp*vec4(aPos,0.,1.);}\n";
    if (!nc__sprite_shader.id)
        nc__sprite_shader = nc_load_shader_from_string(vertex,nc__effect_fs);
    NcShader s = nc__sprite_shader;
    if (!s.id)
        return false;
    nc_begin_shader_mode(s);
    int unit = 1;
    nc_gl.ActiveTexture(GL_TEXTURE1);
    nc_gl.BindTexture(GL_TEXTURE_2D,e->auxiliary ? e->auxiliary : source.id);
    nc_gl.ActiveTexture(GL_TEXTURE0);
    nc_set_shader_value_int(s,nc_get_shader_location(s,"uAux"),&unit,1);
    nc_set_shader_value(s,nc_get_shader_location(s,"fxParams"),e->params,4);
    nc_set_shader_value(s,nc_get_shader_location(s,"fxAmbient"),e->ambient,4);
    for (int i = 0; i < (int)e->params[3] && i < 8; i++)
    {
        char name[32];
        snprintf(name,sizeof name,"fxLights[%d]",i);
        nc_set_shader_value(s,nc_get_shader_location(s,name),e->lights[i],4);
        snprintf(name,sizeof name,"fxColors[%d]",i);
        nc_set_shader_value(s,nc_get_shader_location(s,name),e->colors[i],4);
    }
#endif
    return true;
}

void nc__end_effect(void)
{
#ifdef NC_GPU
    nc__flush_batch();
    nc__effect = (NcEffectParams){0};
#else
    nc_end_shader_mode();
#endif
}

bool nc__begin_distance(NcTexture texture, NcFontMode mode, float smoothing)
{
    NcEffectParams e = {.params = {(float)mode, nc_clamp(smoothing * .5f,.001f,.5f)}};
    return nc__start_effect(texture,&e);
}

static void nc__effect_color(float *v, NcColor c)
{
    v[0] = c.r / 255.f;
    v[1] = c.g / 255.f;
    v[2] = c.b / 255.f;
    v[3] = c.a / 255.f;
}

bool nc_draw_lit_sprite(NcTexture diffuse, NcTexture normals, NcRect dest, NcColor ambient,
                        const NcSpriteLight *lights, int count)
{
    if (!normals.id || count < 0 || count > 8 || (count && !lights) ||
        diffuse.width <= 0 || diffuse.height <= 0 || dest.width <= 0 || dest.height <= 0)
        return false;
    NcEffectParams e = {.params={3,diffuse.width,diffuse.height,count}, .auxiliary=normals.id};
    nc__effect_color(e.ambient,ambient);
    for (int i = 0; i < count; i++)
    {
        if (!(lights[i].radius > 0) || !isfinite(lights[i].radius))
            return false;
        e.lights[i][0] = lights[i].position.x;
        e.lights[i][1] = lights[i].position.y;
        e.lights[i][2] = lights[i].position.z;
        e.lights[i][3] = lights[i].radius;
        nc__effect_color(e.colors[i],lights[i].color);
    }
    if (!nc__start_effect(diffuse,&e))
        return false;
    nc_draw_texture_pro(diffuse,(NcRect){0},dest,(NcVec2){0},0,NC_WHITE);
    nc__end_effect();
    return true;
}

bool nc_draw_ssao(NcRenderTexture src, float radius, float strength)
{
    if (!src.id || !src.depth.id || src.width <= 0 || src.height <= 0 ||
        !isfinite(radius) || radius <= 0 || !isfinite(strength) || strength < 0)
        return false;
    NcEffectParams e = {.params={4,radius/src.width,radius/src.height,0}, .auxiliary=src.depth.id};
    e.ambient[0] = strength;
    if (!nc__start_effect(src.texture,&e))
        return false;
    int w,h;
    if (!nc__target_size(&w,&h))
    {
        w = nc.window_width;
        h = nc.window_height;
    }
    nc_draw_texture_pro(src.texture,(NcRect){0},(NcRect){0,0,w,h},(NcVec2){0},0,NC_WHITE);
    nc__end_effect();
    return true;
}
