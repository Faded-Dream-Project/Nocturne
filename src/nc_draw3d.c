/*
    nc_draw3d.c - 3D camera, lighting, primitives, model drawing

    A second shader next to the 2D one: Blinn-Phong lighting with up to
    NC_MAX_LIGHTS directional or point lights plus ambient, sampled over the
    mesh's material texture. The 3D pipeline is immediate-mode: every draw
    submits its mesh directly (meshes are pre-uploaded, so a draw call is
    one uniform update + one indexed draw).
*/

#include "nc_internal.h"
#include "nc_gl.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

//----------------------------------------------------------------------------------
// Shaders
//----------------------------------------------------------------------------------

static const char *NC_SHADER_3D_VS =
    "#version 120            \n"
    "attribute vec3 aPos;     \n"
    "attribute vec3 aNormal;  \n"
    "attribute vec2 aUV;      \n"
    "attribute vec4 aColor;   \n"
    "uniform mat4 uModel;     \n"
    "uniform mat4 uViewProj;  \n"
    "varying vec3 vWorldPos;  \n"
    "varying vec3 vNormal;    \n"
    "varying vec2 vUV;        \n"
    "varying vec4 vColor;     \n"
    "void main()              \n"
    "{                        \n"
    "    vec4 world = uModel * vec4(aPos, 1.0); \n"
    "    vWorldPos = world.xyz;                \n"
    "    vNormal = mat3(uModel) * aNormal;     \n"
    "    vUV = aUV;           \n"
    "    vColor = aColor;     \n"
    "    gl_Position = uViewProj * world;     \n"
    "}                        \n";

static const char *NC_SHADER_3D_FS =
    "#version 120            \n"
    "varying vec3 vWorldPos;  \n"
    "varying vec3 vNormal;    \n"
    "varying vec2 vUV;        \n"
    "varying vec4 vColor;     \n"
    "uniform sampler2D uTexture; \n"
    "uniform vec4 uTint;      \n"
    "uniform vec4 uAmbient;   \n"
    "uniform vec3 uCameraPos; \n"
    "uniform float uUnlit;    \n"
    "uniform vec3 uLightPos[8];  \n"
    "uniform vec3 uLightDir[8];  \n"
    "uniform vec4 uLightColor[8];\n"
    "uniform float uLightRange[8];\n"
    "uniform float uLightType[8];\n"
    "uniform float uLightEnabled[8];\n"
    "void main()              \n"
    "{                        \n"
    "    vec4 texel = texture2D(uTexture, vUV) * vColor * uTint; \n"
    "    if (uUnlit > 0.5) { gl_FragColor = texel; return; } \n"
    "    vec3 normal = normalize(vNormal); \n"
    "    vec3 view_dir = normalize(uCameraPos - vWorldPos); \n"
    "    vec3 total = uAmbient.rgb * uAmbient.a; \n"
    "    for (int i = 0; i < 8; i++) { \n"
    "        if (uLightEnabled[i] < 0.5) continue; \n"
    "        vec3 light_dir;         \n"
    "        float atten = 1.0;      \n"
    "        if (uLightType[i] < 0.5) { \n"
    "            light_dir = normalize(-uLightDir[i]); \n"
    "        } else {                \n"
    "            vec3 to_light = uLightPos[i] - vWorldPos; \n"
    "            float dist = length(to_light);            \n"
    "            light_dir = to_light / max(dist, 0.0001); \n"
    "            if (uLightRange[i] > 0.0) {              \n"
    "                float d = clamp(dist / uLightRange[i], 0.0, 1.0); \n"
    "                atten = (1.0 - d) * (1.0 - d);       \n"
    "            }                 \n"
    "        }                     \n"
    "        float ndotl = max(dot(normal, light_dir), 0.0); \n"
    "        vec3 halfway = normalize(light_dir + view_dir); \n"
    "        float spec = pow(max(dot(normal, halfway), 0.0), 32.0) * 0.25; \n"
    "        total += uLightColor[i].rgb * uLightColor[i].a * atten * (ndotl + spec); \n"
    "    }                         \n"
    "    gl_FragColor = vec4(texel.rgb * total, texel.a); \n"
    "}                             \n";

//----------------------------------------------------------------------------------
// State
//----------------------------------------------------------------------------------

typedef struct NcDraw3D {
    unsigned int shader;
    int loc_model, loc_viewproj, loc_texture, loc_tint, loc_ambient, loc_camera, loc_unlit;
    int loc_light_pos, loc_light_dir, loc_light_color, loc_light_range;
    int loc_light_type, loc_light_enabled;

    bool active;           // inside begin/end_mode3d
    NcCamera3D camera;     // camera of the current mode3d block
    NcMat4 viewproj;

    NcLight lights[NC_MAX_LIGHTS];
    NcColor ambient;

    // Shared unit meshes for the primitive draw functions.
    NcMesh cube, sphere, cylinder, plane;

    // Grid cache: rebuilt only when parameters change.
    unsigned int grid_vbo;
    int grid_vertex_count;
    int grid_slices;
    float grid_spacing;
} NcDraw3D;

static NcDraw3D renderer3d = {0};

bool nc__mode3d_active(void)
{
    return renderer3d.active;
}

//----------------------------------------------------------------------------------
// Lifecycle
//----------------------------------------------------------------------------------

void nc__draw3d_init(void)
{
    renderer3d.shader = nc__gl_compile_shaders(NC_SHADER_3D_VS, NC_SHADER_3D_FS, "shader3d");
    if (renderer3d.shader == 0)
    {
        nc_log(NC_LOG_ERROR, "3D renderer init failed; 3D drawing will not work");
        return;
    }

    renderer3d.loc_model = nc_gl.GetUniformLocation(renderer3d.shader, "uModel");
    renderer3d.loc_viewproj = nc_gl.GetUniformLocation(renderer3d.shader, "uViewProj");
    renderer3d.loc_texture = nc_gl.GetUniformLocation(renderer3d.shader, "uTexture");
    renderer3d.loc_tint = nc_gl.GetUniformLocation(renderer3d.shader, "uTint");
    renderer3d.loc_ambient = nc_gl.GetUniformLocation(renderer3d.shader, "uAmbient");
    renderer3d.loc_camera = nc_gl.GetUniformLocation(renderer3d.shader, "uCameraPos");
    renderer3d.loc_unlit = nc_gl.GetUniformLocation(renderer3d.shader, "uUnlit");
    renderer3d.loc_light_pos = nc_gl.GetUniformLocation(renderer3d.shader, "uLightPos[0]");
    renderer3d.loc_light_dir = nc_gl.GetUniformLocation(renderer3d.shader, "uLightDir[0]");
    renderer3d.loc_light_color = nc_gl.GetUniformLocation(renderer3d.shader, "uLightColor[0]");
    renderer3d.loc_light_range = nc_gl.GetUniformLocation(renderer3d.shader, "uLightRange[0]");
    renderer3d.loc_light_type = nc_gl.GetUniformLocation(renderer3d.shader, "uLightType[0]");
    renderer3d.loc_light_enabled = nc_gl.GetUniformLocation(renderer3d.shader, "uLightEnabled[0]");

    // Sensible starting lighting: dim ambient + a sun-ish directional.
    renderer3d.ambient = NC_COLOR(30, 30, 45, 255);
    memset(&renderer3d.lights, 0, sizeof(renderer3d.lights));
    renderer3d.lights[0] = nc_make_directional_light((NcVec3){ 0.4f, -1.0f, 0.3f }, NC_WHITE);
    renderer3d.lights[0].enabled = true;

    renderer3d.cube = nc_gen_mesh_cube();
    renderer3d.sphere = nc_gen_mesh_sphere(24);
    renderer3d.cylinder = nc_gen_mesh_cylinder(24);
    renderer3d.plane = nc_gen_mesh_plane(1);
}

void nc__draw3d_shutdown(void)
{
    nc_unload_mesh(renderer3d.cube);
    nc_unload_mesh(renderer3d.sphere);
    nc_unload_mesh(renderer3d.cylinder);
    nc_unload_mesh(renderer3d.plane);
    if (renderer3d.grid_vbo != 0)
        nc_gl.DeleteBuffers(1, &renderer3d.grid_vbo);
    if (renderer3d.shader != 0)
        nc_gl.DeleteProgram(renderer3d.shader);
    memset(&renderer3d, 0, sizeof(renderer3d));
}

//----------------------------------------------------------------------------------
// Mode3d
//----------------------------------------------------------------------------------

void nc_begin_mode3d(NcCamera3D camera)
{
    if (!nc.ready || renderer3d.active)
        return;

    nc__flush_batch(); // 2D first: the pipelines share attribute state
    renderer3d.active = true;
    renderer3d.camera = camera;

    // Aspect of whatever is being drawn to: the offscreen target when a
    // texture mode is active, else the window.
    int target_w = nc.window_width;
    int target_h = nc.window_height;
    if (nc__texture_mode_active())
        nc__target_size(&target_w, &target_h);
    float aspect = (target_h > 0) ? (float)target_w / (float)target_h : 1.0f;

    NcMat4 proj;
    if (camera.projection == NC_CAMERA_ORTHOGRAPHIC)
    {
        float dist = nc_vec3_length(nc_vec3_sub(camera.position, camera.target));
        if (dist < 0.0001f)
            dist = 1.0f;
        proj = nc_mat4_ortho(-dist * aspect, dist * aspect, -dist, dist, 0.1f, 1000.0f);
    }
    else
    {
        if (camera.fov_y <= 0.0f)
            camera.fov_y = 60.0f;
        proj = nc_mat4_perspective(camera.fov_y, aspect, 0.1f, 1000.0f);
    }

    NcMat4 view = nc_mat4_look_at(camera.position, camera.target, camera.up);
    renderer3d.viewproj = nc_mat4_multiply(proj, view);
    if (nc__texture_mode_active())
        renderer3d.viewproj.m[5] = -renderer3d.viewproj.m[5];
    // Offscreen targets store bottom-up; negating NDC y keeps 3D content
    // upright when the target texture is drawn later (same flip the 2D
    // batch applies through its default projection).

    nc_gl.Enable(GL_DEPTH_TEST);
    nc_gl.UseProgram(renderer3d.shader);
    nc_gl.UniformMatrix4fv(renderer3d.loc_viewproj, 1, GL_FALSE, renderer3d.viewproj.m);
    nc_gl.Uniform1i(renderer3d.loc_texture, 0);

    // Camera for specular highlights.
    nc_gl.Uniform3f(renderer3d.loc_camera, camera.position.x, camera.position.y, camera.position.z);

    // Upload all lights once per mode3d block.
    nc_gl.Uniform4f(renderer3d.loc_ambient,
                    renderer3d.ambient.r / 255.0f, renderer3d.ambient.g / 255.0f,
                    renderer3d.ambient.b / 255.0f, renderer3d.ambient.a / 255.0f);
    float pos[NC_MAX_LIGHTS][3];
    float dir[NC_MAX_LIGHTS][3];
    float color[NC_MAX_LIGHTS][4];
    float range[NC_MAX_LIGHTS];
    float type[NC_MAX_LIGHTS];
    float enabled[NC_MAX_LIGHTS];
    for (int i = 0; i < NC_MAX_LIGHTS; i++)
    {
        const NcLight *l = &renderer3d.lights[i];
        NcVec3 nd = nc_vec3_normalize(l->direction);
        pos[i][0] = l->position.x; pos[i][1] = l->position.y; pos[i][2] = l->position.z;
        dir[i][0] = nd.x; dir[i][1] = nd.y; dir[i][2] = nd.z;
        color[i][0] = l->color.r / 255.0f;
        color[i][1] = l->color.g / 255.0f;
        color[i][2] = l->color.b / 255.0f;
        color[i][3] = l->color.a / 255.0f;
        range[i] = l->range;
        type[i] = (l->type == NC_LIGHT_POINT) ? 1.0f : 0.0f;
        enabled[i] = l->enabled ? 1.0f : 0.0f;
    }
    nc_gl.Uniform3fv(renderer3d.loc_light_pos, NC_MAX_LIGHTS, &pos[0][0]);
    nc_gl.Uniform3fv(renderer3d.loc_light_dir, NC_MAX_LIGHTS, &dir[0][0]);
    nc_gl.Uniform4fv(renderer3d.loc_light_color, NC_MAX_LIGHTS, &color[0][0]);
    nc_gl.Uniform1fv(renderer3d.loc_light_range, NC_MAX_LIGHTS, range);
    nc_gl.Uniform1fv(renderer3d.loc_light_type, NC_MAX_LIGHTS, type);
    nc_gl.Uniform1fv(renderer3d.loc_light_enabled, NC_MAX_LIGHTS, enabled);
}

void nc_end_mode3d(void)
{
    if (!nc.ready || !renderer3d.active)
        return;

    renderer3d.active = false;
    nc_gl.Disable(GL_DEPTH_TEST);
    nc__bind_2d_attributes(); // back to the 2D pipeline layout
}

NcVec2 nc_world_to_screen3d(NcCamera3D camera, NcVec3 world)
{
    NcVec2 out = { -1.0f, -1.0f };
    if (!nc.ready)
        return out;

    int target_w = nc.window_width;
    int target_h = nc.window_height;
    if (nc__texture_mode_active())
        nc__target_size(&target_w, &target_h);
    float aspect = (target_h > 0) ? (float)target_w / (float)target_h : 1.0f;
    NcMat4 proj = nc_mat4_perspective(camera.fov_y > 0.0f ? camera.fov_y : 60.0f,
                                      aspect, 0.1f, 1000.0f);
    NcMat4 view = nc_mat4_look_at(camera.position, camera.target, camera.up);
    NcMat4 viewproj = nc_mat4_multiply(proj, view);
    bool offscreen = nc__texture_mode_active();
    if (offscreen)
        viewproj.m[5] = -viewproj.m[5]; // see nc_world_to_screen3d

    // Project with an explicit w division.
    float x = viewproj.m[0] * world.x + viewproj.m[4] * world.y + viewproj.m[8] * world.z + viewproj.m[12];
    float y = viewproj.m[1] * world.x + viewproj.m[5] * world.y + viewproj.m[9] * world.z + viewproj.m[13];
    float w = viewproj.m[3] * world.x + viewproj.m[7] * world.y + viewproj.m[11] * world.z + viewproj.m[15];
    if (w <= 0.0f)
        return out;

    out.x = (x / w * 0.5f + 0.5f) * (float)target_w;
    // Offscreen targets render with NDC y negated (so their textures keep
    // the v=0-at-top convention); undo that for the screen-space answer.
    if (offscreen)
        out.y = (y / w * 0.5f + 0.5f) * (float)target_h;
    else
        out.y = (0.5f - y / w * 0.5f) * (float)target_h;
    return out;
}

//----------------------------------------------------------------------------------
// Mesh drawing
//----------------------------------------------------------------------------------

void nc__draw_mesh(const NcMesh *mesh, NcMat4 model, unsigned int texture,
                   NcColor tint, bool unlit)
{
    if (!renderer3d.active || mesh == NULL || mesh->vbo == 0)
        return;

    if (texture == 0)
        texture = nc__white_texture().id;

    nc_gl.BindTexture(GL_TEXTURE_2D, texture);
    nc_gl.UniformMatrix4fv(renderer3d.loc_model, 1, GL_FALSE, model.m);
    nc_gl.Uniform4f(renderer3d.loc_tint, tint.r / 255.0f, tint.g / 255.0f,
                    tint.b / 255.0f, tint.a / 255.0f);
    nc_gl.Uniform1f(renderer3d.loc_unlit, unlit ? 1.0f : 0.0f);

    // 3D vertex attributes for this mesh's buffer.
    nc_gl.BindBuffer(GL_ARRAY_BUFFER, mesh->vbo);
    nc_gl.EnableVertexAttribArray(0);
    nc_gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(NcVertex3D), (void *)0);
    nc_gl.EnableVertexAttribArray(1);
    nc_gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(NcVertex3D),
                              (void *)(3 * sizeof(float)));
    nc_gl.EnableVertexAttribArray(2);
    nc_gl.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(NcVertex3D),
                              (void *)(6 * sizeof(float)));
    nc_gl.EnableVertexAttribArray(3);
    nc_gl.VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(NcVertex3D),
                              (void *)(8 * sizeof(float)));

    nc_gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh->ibo);
    nc_gl.DrawElements(GL_TRIANGLES, mesh->index_count, GL_UNSIGNED_INT, NULL);

    // 3D draws bypass the 2D batch; count them in the render statistics.
    nc__stats.draw_calls++;
    nc__stats.triangles += mesh->index_count / 3;
    nc__stats.vertices += mesh->index_count;
}

//----------------------------------------------------------------------------------
// Primitives
//----------------------------------------------------------------------------------

void nc_draw_cube(NcVec3 center, NcVec3 size, NcColor color)
{
    NcMat4 model = nc_mat4_multiply(nc_mat4_translate(center.x, center.y, center.z),
                                    nc_mat4_scale(size.x, size.y, size.z));
    nc__draw_mesh(&renderer3d.cube, model, 0, color, false);
}

void nc_draw_sphere(NcVec3 center, float radius, NcColor color)
{
    NcMat4 model = nc_mat4_multiply(nc_mat4_translate(center.x, center.y, center.z),
                                    nc_mat4_scale(radius, radius, radius));
    nc__draw_mesh(&renderer3d.sphere, model, 0, color, false);
}

void nc_draw_cylinder(NcVec3 center, float radius, float height, NcColor color)
{
    NcMat4 model = nc_mat4_multiply(nc_mat4_translate(center.x, center.y, center.z),
                                    nc_mat4_scale(radius, height, radius));
    nc__draw_mesh(&renderer3d.cylinder, model, 0, color, false);
}

void nc_draw_plane(NcVec3 center, NcVec2 size, NcColor color)
{
    NcMat4 model = nc_mat4_multiply(nc_mat4_translate(center.x, center.y, center.z),
                                    nc_mat4_scale(size.x, 1.0f, size.y));
    nc__draw_mesh(&renderer3d.plane, model, 0, color, false);
}

// Rotation around an arbitrary axis (Rodrigues' formula as a matrix).
static NcMat4 nc__mat4_rotate_axis(NcVec3 axis, float degrees)
{
    float len = nc_vec3_length(axis);
    if (len < 0.00001f)
        return nc_mat4_identity();
    axis = nc_vec3_scale(axis, 1.0f / len);

    float rad = degrees * ((float)NC_PI_INTERNAL / 180.0f);
    float c = cosf(rad), s = sinf(rad), t = 1.0f - c;

    NcMat4 m = nc_mat4_identity();
    m.m[0] = t * axis.x * axis.x + c;
    m.m[1] = t * axis.x * axis.y + s * axis.z;
    m.m[2] = t * axis.x * axis.z - s * axis.y;
    m.m[4] = t * axis.x * axis.y - s * axis.z;
    m.m[5] = t * axis.y * axis.y + c;
    m.m[6] = t * axis.y * axis.z + s * axis.x;
    m.m[8] = t * axis.x * axis.z + s * axis.y;
    m.m[9] = t * axis.y * axis.z - s * axis.x;
    m.m[10] = t * axis.z * axis.z + c;
    return m;
}

void nc_draw_line3d(NcVec3 start, NcVec3 end, float thickness, NcColor color)
{
    NcVec3 delta = nc_vec3_sub(end, start);
    float length = nc_vec3_length(delta);
    if (length < 0.00001f)
        return;

    NcVec3 mid = nc_vec3_scale(nc_vec3_add(start, end), 0.5f);

    // Rotate the Y axis onto the line direction.
    NcVec3 axis = nc_vec3_cross((NcVec3){ 0.0f, 1.0f, 0.0f }, delta);
    float dot = nc_vec3_dot(nc_vec3_scale(delta, 1.0f / length), (NcVec3){ 0.0f, 1.0f, 0.0f });
    float degrees = acosf(dot > 1.0f ? 1.0f : (dot < -1.0f ? -1.0f : dot))
                    * (180.0f / (float)NC_PI_INTERNAL);

    NcMat4 model = nc_mat4_translate(mid.x, mid.y, mid.z);
    model = nc_mat4_multiply(model, nc__mat4_rotate_axis(axis, degrees));
    model = nc_mat4_multiply(model, nc_mat4_scale(thickness, length, thickness));
    nc__draw_mesh(&renderer3d.cube, model, 0, color, true); // lines are unlit
}

void nc_draw_grid(int slices, float spacing)
{
    if (!renderer3d.active || slices <= 0 || spacing <= 0.0f)
        return;

    // Rebuild the cached line buffer only when the parameters changed.
    if (renderer3d.grid_vbo == 0 || slices != renderer3d.grid_slices || spacing != renderer3d.grid_spacing)
    {
        int count = (slices + 1) * 2 * 2;
        NcVertex3D *verts = (NcVertex3D *)malloc((size_t)count * sizeof(NcVertex3D));
        if (verts == NULL)
            return;

        float half = slices * spacing * 0.5f;
        int i = 0;
        for (int s = 0; s <= slices; s++)
        {
            float p = -half + s * spacing;
            memset(&verts[i], 0, sizeof(NcVertex3D));
            verts[i].x = p; verts[i].z = -half;
            verts[i].r = verts[i].g = verts[i].b = verts[i].a = 1.0f;
            i++;
            memset(&verts[i], 0, sizeof(NcVertex3D));
            verts[i].x = p; verts[i].z = half;
            verts[i].r = verts[i].g = verts[i].b = verts[i].a = 1.0f;
            i++;
            memset(&verts[i], 0, sizeof(NcVertex3D));
            verts[i].x = -half; verts[i].z = p;
            verts[i].r = verts[i].g = verts[i].b = verts[i].a = 1.0f;
            i++;
            memset(&verts[i], 0, sizeof(NcVertex3D));
            verts[i].x = half; verts[i].z = p;
            verts[i].r = verts[i].g = verts[i].b = verts[i].a = 1.0f;
            i++;
        }

        if (renderer3d.grid_vbo == 0)
            nc_gl.GenBuffers(1, &renderer3d.grid_vbo);
        nc_gl.BindBuffer(GL_ARRAY_BUFFER, renderer3d.grid_vbo);
        nc_gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(count * sizeof(NcVertex3D)),
                         verts, GL_STATIC_DRAW);
        free(verts);

        renderer3d.grid_slices = slices;
        renderer3d.grid_spacing = spacing;
        renderer3d.grid_vertex_count = count;
    }

    // Draw the lines: unlit, dark gray, through the 3D shader.
    nc_gl.UniformMatrix4fv(renderer3d.loc_model, 1, GL_FALSE, nc_mat4_identity().m);
    nc_gl.Uniform4f(renderer3d.loc_tint, 0.35f, 0.35f, 0.4f, 1.0f);
    nc_gl.Uniform1f(renderer3d.loc_unlit, 1.0f);

    nc_gl.BindBuffer(GL_ARRAY_BUFFER, renderer3d.grid_vbo);
    nc_gl.EnableVertexAttribArray(0);
    nc_gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(NcVertex3D), (void *)0);
    nc_gl.EnableVertexAttribArray(1);
    nc_gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(NcVertex3D),
                              (void *)(3 * sizeof(float)));
    nc_gl.EnableVertexAttribArray(2);
    nc_gl.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(NcVertex3D),
                              (void *)(6 * sizeof(float)));
    nc_gl.EnableVertexAttribArray(3);
    nc_gl.VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(NcVertex3D),
                              (void *)(8 * sizeof(float)));

    nc_gl.DrawArrays(GL_LINES, 0, renderer3d.grid_vertex_count);
}

//----------------------------------------------------------------------------------
// Models
//----------------------------------------------------------------------------------

NcModel nc_load_model(const char *path)
{
    NcModel model = {0};
    NcMesh mesh = nc_load_mesh_from_obj(path);
    if (mesh.vbo == 0)
        return model;

    model.meshes = (NcMesh *)malloc(sizeof(NcMesh));
    if (model.meshes == NULL)
    {
        nc_unload_mesh(mesh);
        return model;
    }
    model.meshes[0] = mesh;
    model.mesh_count = 1;

    // Same name with .png next to the obj becomes the material, if present.
    char png[1024];
    snprintf(png, sizeof(png), "%s", path);
    size_t len = strlen(png);
    const char *dot = strrchr(png, '.');
    if (dot != NULL && (size_t)(dot - png) + 4 < sizeof(png))
        snprintf((char *)dot, sizeof(png) - (size_t)(dot - png), ".png");
    else if (len + 4 < sizeof(png))
        snprintf(png + len, sizeof(png) - len, ".png");

    FILE *f = fopen(png, "rb");
    if (f != NULL)
    {
        fclose(f);
        model.material = nc_load_texture(png);
    }

    return model;
}

void nc_unload_model(NcModel model)
{
    for (int i = 0; i < model.mesh_count; i++)
        nc_unload_mesh(model.meshes[i]);
    free(model.meshes);
    if (model.material.id != 0)
        nc_unload_texture(model.material);
}

void nc_draw_model(NcModel model, NcVec3 position, float scale, NcColor tint)
{
    NcMat4 m = nc_mat4_translate(position.x, position.y, position.z);
    m = nc_mat4_multiply(m, nc_mat4_scale(scale, scale, scale));
    for (int i = 0; i < model.mesh_count; i++)
        nc__draw_mesh(&model.meshes[i], m, model.material.id, tint, false);
}

void nc_draw_model_ex(NcModel model, NcVec3 position, NcVec3 rotation_deg,
                      float scale, NcColor tint)
{
    NcMat4 m = nc_mat4_translate(position.x, position.y, position.z);
    m = nc_mat4_multiply(m, nc_mat4_rotate_x(rotation_deg.x));
    m = nc_mat4_multiply(m, nc_mat4_rotate_y(rotation_deg.y));
    m = nc_mat4_multiply(m, nc_mat4_rotate_z(rotation_deg.z));
    m = nc_mat4_multiply(m, nc_mat4_scale(scale, scale, scale));
    for (int i = 0; i < model.mesh_count; i++)
        nc__draw_mesh(&model.meshes[i], m, model.material.id, tint, false);
}

//----------------------------------------------------------------------------------
// Lights
//----------------------------------------------------------------------------------

void nc_set_ambient_light(NcColor color)
{
    renderer3d.ambient = color;
}

void nc_set_light(int index, NcLight light)
{
    if (index < 0 || index >= NC_MAX_LIGHTS)
        return;
    renderer3d.lights[index] = light;
}

NcLight nc_make_directional_light(NcVec3 direction, NcColor color)
{
    NcLight light;
    memset(&light, 0, sizeof(light));
    light.enabled = true;
    light.type = NC_LIGHT_DIRECTIONAL;
    light.direction = direction;
    light.color = color;
    return light;
}

NcLight nc_make_point_light(NcVec3 position, NcColor color, float range)
{
    NcLight light;
    memset(&light, 0, sizeof(light));
    light.enabled = true;
    light.type = NC_LIGHT_POINT;
    light.position = position;
    light.color = color;
    light.range = range;
    return light;
}
