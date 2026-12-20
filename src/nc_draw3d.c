/*
    nc_draw3d.c - 3D camera, lighting, primitives, model drawing

    A second shader next to the 2D one: Blinn-Phong lighting with up to
    NC_MAX_LIGHTS directional or point lights plus ambient, sampled over the
    mesh's material texture. Adjacent compatible draws share an
    instance buffer. Draw order is preserved for transparent surfaces.
*/

#include "nc_internal.h"
#include "nc_gl.h"
#include "nc_gfx.h"

#include <limits.h>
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
    "attribute mat4 aInstance; \n"
    "attribute vec4 aJoints, aWeights; \n"
    "uniform bool uSkinned; \n"
    "uniform mat4 uJoint[48]; \n"
    "uniform bool uInstanced;  \n"
    "uniform mat4 uModel;     \n"
    "uniform mat4 uViewProj;  \n"
    "varying vec3 vWorldPos;  \n"
    "varying float vViewDepth; \n" // camera view depth for cascade pick
    "varying vec3 vNormal;    \n"
    "varying vec2 vUV;        \n"
    "varying vec4 vColor;     \n"
    "void main()              \n"
    "{                        \n"
    "    mat4 model = uInstanced ? aInstance : uModel; \n"
    "    if (uSkinned) { \n"
    "        mat4 skin = aWeights.x * uJoint[int(aJoints.x)] \n"
    "                  + aWeights.y * uJoint[int(aJoints.y)] \n"
    "                  + aWeights.z * uJoint[int(aJoints.z)] \n"
    "                  + aWeights.w * uJoint[int(aJoints.w)]; \n"
    "        model = model * skin; \n"
    "    } \n"
    "    vec4 world = model * vec4(aPos, 1.0); \n"
    "    vWorldPos = world.xyz;                \n"
    "    vNormal = mat3(model) * aNormal;     \n"
    "    vUV = aUV;           \n"
    "    vColor = aColor;     \n"
    "    vec4 vp = uViewProj * world;         \n"
    "    gl_Position = vp;                     \n"
    "    vViewDepth = vp.w;                    \n"
    "}                        \n";

static const char *NC_SHADER_3D_FS_P1 =
    "#version 120            \n"
    "varying vec3 vWorldPos;  \n"
    "varying vec3 vNormal;    \n"
    "varying vec2 vUV;        \n"
    "varying vec4 vColor;     \n"
    "varying float vViewDepth; \n" // camera view depth for cascade pick
    "uniform sampler2D uTexture; \n"
    "uniform sampler2D uNormalMap; \n"
    "uniform sampler2D uOrmMap; \n"
    "uniform sampler2D uEmissiveMap; \n"
    "uniform vec4 uEmissiveFactor; \n"
    "uniform float uNormalMapOn; \n"
    "uniform float uOrmMapOn; \n"
    "uniform float uEmissiveMapOn; \n"
    "uniform vec4 uTint;      \n"
    "uniform vec4 uAmbient;   \n"
    "uniform vec3 uFogColor; uniform vec2 uFogRange; \n"
    "uniform vec3 uCameraPos; \n"
    "uniform float uUnlit;    \n"
    "uniform vec3 uLightPos[8];  \n"
    "uniform vec3 uLightDir[8];  \n"
    "uniform float uLightAngle[8]; \n" // spot half-angle; 0 = not a spot
    "uniform float uLightShadow[8]; \n" // 1 when this light samples the map
    "uniform vec4 uLightColor[8];\n"
    "uniform float uLightRange[8];\n"
    "uniform float uLightType[8];\n"
    "uniform float uLightEnabled[8];\n"
    "// PBR material (glTF metallic-roughness; defaults keep the classic look)\n"
    "uniform float uMetallic; \n"
    "uniform float uRoughness; \n"
    "uniform float uSpecularStrength; \n"
    "// Image-based lighting: an optional cubemap on unit 1 (0 disables).\n"
    "uniform samplerCube uIbl; \n"
    "uniform float uIblStrength; \n"
    "// Shadow cascade: view-projection of the light, depth map on unit 2.\n"
    "uniform mat4 uShadowMvp[4]; \n"      // per-cascade light matrices
    "uniform vec4 uShadowOffset; \n"       // x = 1/cascade count (atlas stride)
    "uniform vec4 uCascadeEnds; \n"       // far plane of each cascade (view z)
    "uniform int uCascadeCount; \n"
    "uniform sampler2D uShadowMap; \n"
    "uniform float uShadowStrength; \n"
    "float distribution_ggx(vec3 n, vec3 h, float r) { \n"
    "    float a = r * r; \n"
    "    float a2 = a * a; \n"
    "    float ndoth = max(dot(n, h), 0.0); \n"
    "    float d = ndoth * ndoth * (a2 - 1.0) + 1.0; \n"
    "    return a2 / (3.14159265 * d * d + 0.0001); \n"
    "} \n"
    "float geometry_smith(float ndotv, float ndotl, float r) { \n"
    "    float k = (r + 1.0) * (r + 1.0) / 8.0; \n"
    "    float g1 = ndotv / (ndotv * (1.0 - k) + k + 0.0001); \n"
    "    float g2 = ndotl / (ndotl * (1.0 - k) + k + 0.0001); \n"
    "    return g1 * g2; \n"
    "} \n"
    "vec3 fresnel_schlick(float c, vec3 f0, float vdoth) { \n"
    "    return f0 + (vec3(1.0) - f0) * pow(1.0 - vdoth, 5.0); \n"
    "} \n"
    ;
static const char *NC_SHADER_3D_FS_P2 =
    "void main()              \n"
    "{                        \n"
    "    vec4 texel = texture2D(uTexture, vUV) * vColor * uTint; \n"
    "    if (texel.a <= 0.0) discard; \n"
    "    float fog = 0.0; \n"
    "    if (uFogRange.y > uFogRange.x) \n"
    "        fog = clamp((distance(uCameraPos, vWorldPos)-uFogRange.x) / \n"
    "                    (uFogRange.y-uFogRange.x), 0.0, 1.0); \n"
    "    if (uUnlit > 0.5) { \n"
    "        gl_FragColor = vec4(mix(texel.rgb, uFogColor, fog), texel.a); return; \n"
    "    } \n"
    "    vec3 normal = normalize(vNormal); \n"
    "    // Normal map: a cheap, portable perturbation that works on GLSL\n"
    "    // 1.20-class shaders without derivative extensions - tilt the\n"
    "    // surface normal by the map's XY in a stable frame built from the\n"
    "    // view direction (screen-space-ish without dFdx).\n"
    "    if (uNormalMapOn > 0.5) { \n"
    "        vec3 nmap = texture2D(uNormalMap, vUV).rgb * 2.0 - 1.0; \n"
    "        vec3 ref = uCameraPos - vWorldPos; \n"
    "        vec3 tangent = normalize(cross(normal, ref + vec3(0.001, 0.0, 0.0))); \n"
    "        vec3 bitangent = cross(normal, tangent); \n"
    "        normal = normalize(normal + nmap.x * tangent * 0.75 + nmap.y * bitangent * 0.75); \n"
    "    } \n"
    "    vec3 view_dir = normalize(uCameraPos - vWorldPos); \n"
    "    // Material split: metals use the tint as F0, dielectrics ~0.04.\n"
    "    float metallic = uMetallic; \n"
    "    float roughness = uRoughness; \n"
    "    float occlusion = 1.0; \n"
    "    if (uOrmMapOn > 0.5) { \n"
    "        vec3 orm = texture2D(uOrmMap, vUV).rgb; \n"
    "        occlusion = orm.r; \n"
    "        roughness = orm.g; \n"
    "        metallic = orm.b; \n"
    "    } \n"
    "    vec3 f0 = mix(vec3(0.04), texel.rgb, metallic); \n"
    "    vec3 diffuse_albedo = texel.rgb * (1.0 - metallic); \n"
    "    float ndotv = max(dot(normal, view_dir), 0.0); \n"
    "    vec3 total = uAmbient.rgb * uAmbient.a * occlusion; \n"
    "    // IBL: roughness-filtered cubemap sample as a cheap specular term.\n"
    "    if (uIblStrength > 0.0) { \n"
    "        vec3 refl = reflect(-view_dir, normal); \n"
    "        vec3 ibl = textureCube(uIbl, refl).rgb; \n"
    "        float fres = pow(1.0 - ndotv, 5.0); \n"
    "        vec3 ks = mix(f0 * uIblStrength, vec3(1.0), fres * uSpecularStrength); \n"
    "        total += ibl * ks; \n"
    "        total += textureCube(uIbl, normal).rgb * uIblStrength * 0.35 * diffuse_albedo; \n"
    "    } \n"
    ;
static const char *NC_SHADER_3D_FS_P3 =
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
    "            float nl = max(dist, 0.0001); \n"
    "            float cosd = dot(-to_light / nl, uLightDir[i]); \n"
    "            float cut = cos(clamp(uLightAngle[i], 0.017, 1.553)); \n"
    "            atten *= mix(1.0, smoothstep(cut, cut + 0.03, cosd), \n"
    "                        step(0.001, uLightAngle[i])); \n"
    "        }                     \n"
    "        // Shadow factor from the cascades (0 = lit, 1 = in shadow),\n"
    "        // for the lights flagged as shadowed by the last pass. The\n"
    "        // fragment's view depth picks the tightest cascade; the map is\n"
    "        // an atlas with one cascade per horizontal slice.\n"
    "        float shadow = 0.0; \n"
    "        if (uShadowStrength > 0.0 && uLightShadow[i] > 0.5) { \n"
    "            float view_z = vViewDepth; \n"
    "            int cascade = 0; \n"
    "            for (int c = 1; c < 4; c++) { \n"
    "                if (c >= uCascadeCount) break; \n"
    "                float end = c == 1 ? uCascadeEnds.x \n"
    "                          : c == 2 ? uCascadeEnds.y \n"
    "                          : c == 3 ? uCascadeEnds.z : 1e9; \n"
    "                if (view_z > end) cascade = c; \n"
    "            } \n"
    "            vec4 sc = uShadowMvp[cascade] * vec4(vWorldPos, 1.0); \n"
    "            vec3 scoord = sc.xyz / max(sc.w, 0.0001); \n"
    "            if (scoord.x >= 0.0 && scoord.x <= 1.0 && \n"
    "                scoord.y >= 0.0 && scoord.y <= 1.0 && \n"
    "                scoord.z >= 0.0 && scoord.z <= 1.0) { \n"
    "                vec2 uv = vec2(scoord.x * uShadowOffset.x\n"
    "                               + uShadowOffset.x * float(cascade), scoord.y); \n"
    "                float refz = scoord.z - 0.0015; \n"
    "                float depth = texture2D(uShadowMap, uv).r; \n"
    "                if (depth < refz) shadow = uShadowStrength; \n"
    "            } \n"
    "        } \n"
    "        float ndotl = max(dot(normal, light_dir), 0.0); \n"
    "        vec3 halfway = normalize(light_dir + view_dir); \n"
    "        float ndoth = max(dot(normal, halfway), 0.0); \n"
    "        float vdoth = max(dot(view_dir, halfway), 0.0); \n"
    "        float d_term = distribution_ggx(normal, halfway, uRoughness); \n"
    "        float g_term = geometry_smith(ndotv, ndotl, uRoughness); \n"
    "        vec3 f_term = fresnel_schlick(0.04, f0, vdoth); \n"
    "        vec3 specular = d_term * g_term * f_term / \n"
    "                        (4.0 * ndotv * ndotl + 0.001); \n"
    "        // Classic diffuse response; GGX specular scaled by uSpecularStrength\n"
    "        vec3 brdf = diffuse_albedo * ndotl + specular * uSpecularStrength * 0.25; \n"
    "        total += uLightColor[i].rgb * uLightColor[i].a * atten * (1.0 - shadow) * brdf; \n"
    "    }                         \n"
    "    vec3 emissive = vec3(0.0); \n"
    "    if (uEmissiveMapOn > 0.5) \n"
    "        emissive = texture2D(uEmissiveMap, vUV).rgb * uEmissiveFactor.rgb; \n"
    "    gl_FragColor = vec4(mix(texel.rgb * total + emissive, uFogColor, fog), texel.a); \n"
    "}                             \n";

//----------------------------------------------------------------------------------
// State
//----------------------------------------------------------------------------------

enum { NC_MESH_BATCH_SIZE = 256 };

typedef struct NcMeshBatch {
    NcMesh mesh;
    unsigned int texture;
    NcColor tint;
    bool unlit, double_sided;
    int count;
    NcMat4 transforms[NC_MESH_BATCH_SIZE];
} NcMeshBatch;

typedef struct NcDraw3D {
    NcMeshBatch batch;
    bool skinned;
    unsigned int shader;
    int loc_model, loc_viewproj, loc_texture, loc_tint, loc_ambient, loc_camera, loc_unlit;
    int loc_light_pos, loc_light_dir, loc_light_color, loc_light_range;
    int loc_light_type, loc_light_enabled;

    bool active;           // inside begin/end_mode3d
    bool wireframe;
    unsigned int instance_vbo;
    int loc_instanced, loc_skinned, loc_joint;
    int loc_fog_color, loc_fog_range;
    int loc_metallic, loc_roughness, loc_specular;
    int loc_ibl, loc_ibl_strength;
    int loc_shadow_mvp, loc_shadow_map, loc_shadow_strength;
    int loc_shadow_mvps, loc_shadow_offset, loc_cascade_ends, loc_cascade_count;
    int loc_light_angle, loc_light_shadow;
    // Per-frame PBR/IBL/shadow state.
    float material_metallic, material_roughness, material_specular;
    NcMaterialMaps maps;          // normal/ORM/emissive (0 id = off)
    int loc_normal_map, loc_orm_map, loc_emissive_map, loc_emissive_factor;
    int loc_normal_on, loc_orm_on, loc_emissive_on;
    NcCubemap ibl;
    float ibl_strength;
    NcMat4 shadow_mvp;            // legacy: cascade 0's biased matrix
    NcMat4 shadow_mvps[4];        // per-cascade biased light matrices
    float cascade_ends[4];        // view-z far plane of each cascade
    int cascade_count;             // 1 = the classic single cascade
    int cascade_cursor;           // tile being recorded (-1 = none)
    NcVec3 cascade_dir;           // shared light direction across tiles
    NcVec3 cascade_center;         // shared tile center
    float cascade_base;            // full extents of the coarsest cascade
    unsigned int shadow_fbo;      // depth-only framebuffer of the cascade
    unsigned int shadow_texture; // GL depth texture of the shadow pass
    int shadow_size;              // cascade map size (per split, square)
    float shadow_strength;
    NcMat4 shadow_viewproj, saved_viewproj;
    bool in_shadow_pass;
    // Which light the recorded map shades: -1 = none, else the slot whose
    // type/position/direction matched the pass.
    int shadow_source;
    int light_culled[NC_LIGHT_BATCH]; // last upload's slot mapping
    int light_culled_count;
    NcVec3 shadow_position;   // spot/point pass origin for matching
    NcVec3 shadow_face;       // spot/point pass aim (directional: zero)
    NcColor fog_color;
    float fog_start, fog_end;
    NcVec3 billboard_right, billboard_up;
    NcVec3 camera;       // active 3D camera position (scene-path culling)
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

// Scene-path accessors (nc_scene.c, through the driver table): the active
// camera's view-projection and position for culling, valid inside mode3d.
NcMat4 nc__glop_viewproj(void)
{
    return renderer3d.viewproj;
}

NcVec3 nc__glop_camera_position(void)
{
    return renderer3d.camera;
}

static int nc__light_cull(int culled[NC_LIGHT_BATCH])
{
    int count = 0;
    for (int i = 0; i < NC_MAX_LIGHTS && count < NC_LIGHT_BATCH; i++)
        if (renderer3d.lights[i].enabled && renderer3d.lights[i].type == NC_LIGHT_DIRECTIONAL)
            culled[count++] = i;
    if (count == NC_LIGHT_BATCH)
        return count;
    // Score the remaining point lights: energy over range, distance to
    // the camera's look-at point as a proxy for scene relevance.
    int candidates[NC_MAX_LIGHTS];
    float scores[NC_MAX_LIGHTS];
    int n = 0;
    for (int i = 0; i < NC_MAX_LIGHTS; i++)
    {
        const NcLight *l = &renderer3d.lights[i];
        if (!l->enabled || (l->type != NC_LIGHT_POINT && l->type != NC_LIGHT_SPOT))
            continue;
        NcVec3 to_scene = nc_vec3_sub(renderer3d.camera, l->position);
        float dist = nc_vec3_length(to_scene);
        float energy = (l->color.r + l->color.g + l->color.b) / 765.0f *
                       (l->color.a / 255.0f);
        float r = l->range > 0.0f ? l->range : 1.0f;
        scores[n] = energy / (1.0f + dist / r);
        candidates[n] = i;
        n++;
    }
    for (int a = 0; a < n; a++) // stable insertion sort by descending score
        for (int b = a; b > 0 && scores[b] > scores[b - 1]; b--)
        {
            int ti = candidates[b]; candidates[b] = candidates[b - 1]; candidates[b - 1] = ti;
            float ts = scores[b]; scores[b] = scores[b - 1]; scores[b - 1] = ts;
        }
    for (int k = 0; k < n && count < NC_LIGHT_BATCH; k++)
        culled[count++] = candidates[k];
    return count;
}

bool nc__glop_mode3d_active(void)
{
    return renderer3d.active;
}

//----------------------------------------------------------------------------------
// Lifecycle
//----------------------------------------------------------------------------------

bool nc__draw3d_init(void)
{
    // The fragment shader exceeds the ISO C99 string limit as one literal,
    // so it is stored in two halves joined here once.
    static char fs_joined[8192];
    snprintf(fs_joined, sizeof(fs_joined), "%s%s%s", NC_SHADER_3D_FS_P1, NC_SHADER_3D_FS_P2, NC_SHADER_3D_FS_P3);
    renderer3d.shader = nc__gl_compile_shaders(NC_SHADER_3D_VS, fs_joined, "shader3d");
    if (renderer3d.shader == 0)
    {
        nc_log(NC_LOG_ERROR, "3D renderer init failed; 3D drawing will not work");
        return false;
    }

    bool instancing = nc_gl.DrawElementsInstanced != NULL;
#if !defined(NC_GLES3) && !defined(NC_GL33)
    int major = glfwGetWindowAttrib(nc.window, GLFW_CONTEXT_VERSION_MAJOR);
    int minor = glfwGetWindowAttrib(nc.window, GLFW_CONTEXT_VERSION_MINOR);
    if (major < 3 || (major == 3 && minor < 3))
        instancing = instancing && glfwExtensionSupported("GL_ARB_instanced_arrays") &&
                     glfwExtensionSupported("GL_ARB_draw_instanced");
#endif
    if (instancing)
        nc_gl.GenBuffers(1, &renderer3d.instance_vbo);
    renderer3d.loc_fog_color = nc_gl.GetUniformLocation(renderer3d.shader, "uFogColor");
    renderer3d.loc_metallic = nc_gl.GetUniformLocation(renderer3d.shader, "uMetallic");
    renderer3d.loc_roughness = nc_gl.GetUniformLocation(renderer3d.shader, "uRoughness");
    renderer3d.loc_specular = nc_gl.GetUniformLocation(renderer3d.shader, "uSpecularStrength");
    renderer3d.loc_normal_map = nc_gl.GetUniformLocation(renderer3d.shader, "uNormalMap");
    renderer3d.loc_orm_map = nc_gl.GetUniformLocation(renderer3d.shader, "uOrmMap");
    renderer3d.loc_emissive_map = nc_gl.GetUniformLocation(renderer3d.shader, "uEmissiveMap");
    renderer3d.loc_emissive_factor = nc_gl.GetUniformLocation(renderer3d.shader, "uEmissiveFactor");
    renderer3d.loc_normal_on = nc_gl.GetUniformLocation(renderer3d.shader, "uNormalMapOn");
    renderer3d.loc_orm_on = nc_gl.GetUniformLocation(renderer3d.shader, "uOrmMapOn");
    renderer3d.loc_emissive_on = nc_gl.GetUniformLocation(renderer3d.shader, "uEmissiveMapOn");
    renderer3d.loc_ibl = nc_gl.GetUniformLocation(renderer3d.shader, "uIbl");
    renderer3d.loc_ibl_strength = nc_gl.GetUniformLocation(renderer3d.shader, "uIblStrength");
    renderer3d.loc_shadow_mvp = nc_gl.GetUniformLocation(renderer3d.shader, "uShadowMvp");
    renderer3d.loc_shadow_mvps = nc_gl.GetUniformLocation(renderer3d.shader, "uShadowMvp[0]");
    renderer3d.loc_shadow_offset = nc_gl.GetUniformLocation(renderer3d.shader, "uShadowOffset");
    renderer3d.loc_cascade_ends = nc_gl.GetUniformLocation(renderer3d.shader, "uCascadeEnds");
    renderer3d.loc_cascade_count = nc_gl.GetUniformLocation(renderer3d.shader, "uCascadeCount");
    renderer3d.loc_light_angle = nc_gl.GetUniformLocation(renderer3d.shader, "uLightAngle");
    renderer3d.loc_light_shadow = nc_gl.GetUniformLocation(renderer3d.shader, "uLightShadow");
    renderer3d.loc_shadow_map = nc_gl.GetUniformLocation(renderer3d.shader, "uShadowMap");
    renderer3d.loc_shadow_strength = nc_gl.GetUniformLocation(renderer3d.shader, "uShadowStrength");
    // Classic look by default: full diffuse response, fixed specular.
    renderer3d.material_metallic = 0.0f;
    renderer3d.material_roughness = 0.5f;
    renderer3d.material_specular = 1.0f;
    renderer3d.loc_fog_range = nc_gl.GetUniformLocation(renderer3d.shader, "uFogRange");
    renderer3d.loc_skinned = nc_gl.GetUniformLocation(renderer3d.shader, "uSkinned");
    renderer3d.loc_joint = nc_gl.GetUniformLocation(renderer3d.shader, "uJoint[0]");
    renderer3d.loc_instanced = nc_gl.GetUniformLocation(renderer3d.shader, "uInstanced");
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
    return true;
}

void nc__draw3d_shutdown(void)
{
    nc_unload_mesh(renderer3d.cube);
    nc_unload_mesh(renderer3d.sphere);
    nc_unload_mesh(renderer3d.cylinder);
    nc_unload_mesh(renderer3d.plane);
    if (renderer3d.grid_vbo != 0)
        nc_gl.DeleteBuffers(1, &renderer3d.grid_vbo);
    if (renderer3d.instance_vbo)
        nc_gl.DeleteBuffers(1, &renderer3d.instance_vbo);
    if (renderer3d.shader != 0)
        nc_gl.DeleteProgram(renderer3d.shader);
    memset(&renderer3d, 0, sizeof(renderer3d));
}

//----------------------------------------------------------------------------------
// Mode3d
//----------------------------------------------------------------------------------

void nc__glop_set_fog(NcColor color, float start, float end)
{
    if (!nc.ready)
        return;
    renderer3d.fog_color = color;
    renderer3d.fog_start = start;
    renderer3d.fog_end = end;
    if (renderer3d.active)
    {
        nc__flush_mesh_batch();
        nc_gl.Uniform3f(renderer3d.loc_fog_color, color.r/255.0f, color.g/255.0f, color.b/255.0f);
        nc_gl.Uniform2f(renderer3d.loc_fog_range, start, end);
    }
}

void nc__gl_resume_3d(void)
{
    if (renderer3d.active)
        nc_gl.UseProgram(renderer3d.shader);
}

static void nc__upload_scene_uniforms(void)
{
    // Upload the current light batch. More lights than the
    // batch: cull to the most relevant NC_LIGHT_BATCH. All enabled
    // directional lights come first (in slot order), then point lights by
    // contribution score (color energy / distance-to-origin over range),
    // so the sun is never dropped for a table of candles.
    nc_gl.Uniform4f(renderer3d.loc_ambient,
                    renderer3d.ambient.r / 255.0f, renderer3d.ambient.g / 255.0f,
                    renderer3d.ambient.b / 255.0f, renderer3d.ambient.a / 255.0f);
    float pos[NC_LIGHT_BATCH][3];
    float dir[NC_LIGHT_BATCH][3];
    float color[NC_LIGHT_BATCH][4];
    float range[NC_LIGHT_BATCH];
    float type[NC_LIGHT_BATCH];
    float enabled[NC_LIGHT_BATCH];
    float angle[NC_LIGHT_BATCH];
    float shadowed[NC_LIGHT_BATCH];
    int culled[NC_LIGHT_BATCH];
    int batch_count = nc__light_cull(culled);
    memcpy(renderer3d.light_culled, culled, sizeof culled);
    renderer3d.light_culled_count = batch_count;
    for (int i = 0; i < NC_LIGHT_BATCH; i++)
    {
        int slot = i < batch_count ? culled[i] : -1;
        const NcLight *l = slot >= 0 ? &renderer3d.lights[slot] : NULL;
        if (!l)
        {
            memset(pos[i], 0, sizeof pos[i]);
            memset(dir[i], 0, sizeof dir[i]);
            memset(color[i], 0, sizeof color[i]);
            range[i] = type[i] = enabled[i] = 0;
            angle[i] = shadowed[i] = 0;
            continue;
        }
        NcVec3 nd = nc_vec3_normalize(l->direction);
        pos[i][0] = l->position.x; pos[i][1] = l->position.y; pos[i][2] = l->position.z;
        dir[i][0] = nd.x; dir[i][1] = nd.y; dir[i][2] = nd.z;
        color[i][0] = l->color.r / 255.0f;
        color[i][1] = l->color.g / 255.0f;
        color[i][2] = l->color.b / 255.0f;
        color[i][3] = l->color.a / 255.0f;
        range[i] = l->range;
        type[i] = (l->type == NC_LIGHT_DIRECTIONAL) ? 0.0f : 1.0f;
        enabled[i] = l->enabled ? 1.0f : 0.0f;
        angle[i] = l->type == NC_LIGHT_SPOT ? l->angle : 0.0f;
        shadowed[i] = slot == renderer3d.shadow_source ? 1.0f : 0.0f;
    }
    nc_gl.Uniform3fv(renderer3d.loc_light_pos, NC_LIGHT_BATCH, &pos[0][0]);
    nc_gl.Uniform3fv(renderer3d.loc_light_dir, NC_LIGHT_BATCH, &dir[0][0]);
    nc_gl.Uniform4fv(renderer3d.loc_light_color, NC_LIGHT_BATCH, &color[0][0]);
    nc_gl.Uniform1fv(renderer3d.loc_light_range, NC_LIGHT_BATCH, range);
    nc_gl.Uniform1fv(renderer3d.loc_light_type, NC_LIGHT_BATCH, type);
    nc_gl.Uniform1fv(renderer3d.loc_light_enabled, NC_LIGHT_BATCH, enabled);
    nc_gl.Uniform1fv(renderer3d.loc_light_angle, NC_LIGHT_BATCH, angle);
    nc_gl.Uniform1fv(renderer3d.loc_light_shadow, NC_LIGHT_BATCH, shadowed);

    // PBR material + maps + IBL + shadow cascade uniforms.
    nc_gl.Uniform1f(renderer3d.loc_metallic, renderer3d.material_metallic);
    nc_gl.Uniform1f(renderer3d.loc_roughness, renderer3d.material_roughness);
    nc_gl.Uniform1f(renderer3d.loc_specular, renderer3d.material_specular);
    // Normal/ORM/emissive maps on units 3/4/5; 0 id keeps the unit dark
    // and the On flag off so the shader skips them.
    nc_gl.ActiveTexture(GL_TEXTURE3);
    nc_gl.BindTexture(GL_TEXTURE_2D, renderer3d.maps.normal.id);
    nc_gl.Uniform1i(renderer3d.loc_normal_map, 3);
    nc_gl.Uniform1f(renderer3d.loc_normal_on, renderer3d.maps.normal.id ? 1.0f : 0.0f);
    nc_gl.ActiveTexture(GL_TEXTURE4);
    nc_gl.BindTexture(GL_TEXTURE_2D, renderer3d.maps.orm.id);
    nc_gl.Uniform1i(renderer3d.loc_orm_map, 4);
    nc_gl.Uniform1f(renderer3d.loc_orm_on, renderer3d.maps.orm.id ? 1.0f : 0.0f);
    nc_gl.ActiveTexture(GL_TEXTURE5);
    nc_gl.BindTexture(GL_TEXTURE_2D, renderer3d.maps.emissive.id);
    nc_gl.Uniform1i(renderer3d.loc_emissive_map, 5);
    nc_gl.Uniform1f(renderer3d.loc_emissive_on, renderer3d.maps.emissive.id ? 1.0f : 0.0f);
    float ef[4] = { renderer3d.maps.emissive_factor.r / 255.0f,
                    renderer3d.maps.emissive_factor.g / 255.0f,
                    renderer3d.maps.emissive_factor.b / 255.0f,
                    renderer3d.maps.emissive_factor.a / 255.0f };
    nc_gl.Uniform4fv(renderer3d.loc_emissive_factor, 1, ef);
    nc_gl.ActiveTexture(GL_TEXTURE0);
    nc_gl.Uniform1f(renderer3d.loc_ibl_strength, renderer3d.ibl_strength);
    nc_gl.UniformMatrix4fv(renderer3d.loc_shadow_mvp, 1, GL_FALSE, renderer3d.shadow_mvp.m);
    nc_gl.UniformMatrix4fv(renderer3d.loc_shadow_mvps, 4, GL_FALSE, renderer3d.shadow_mvps[0].m);
    nc_gl.Uniform4fv(renderer3d.loc_cascade_ends, 1, renderer3d.cascade_ends);
    nc_gl.Uniform1i(renderer3d.loc_cascade_count, renderer3d.cascade_count);
    {
        float offset[4] = {renderer3d.cascade_count > 0 ? 1.0f / renderer3d.cascade_count : 1.0f, 0, 0, 0};
        nc_gl.Uniform4fv(renderer3d.loc_shadow_offset, 1, offset);
    }
    nc_gl.Uniform1f(renderer3d.loc_shadow_strength, renderer3d.shadow_strength);
    // IBL cubemap binds to unit 1, the shadow map to unit 2; the 2D
    // texture on unit 0 stays as the mesh material.
    nc_gl.ActiveTexture(GL_TEXTURE1);
    if (renderer3d.ibl.id)
        nc_gl.BindTexture(GL_TEXTURE_CUBE_MAP, renderer3d.ibl.id);
    else
        nc_gl.BindTexture(GL_TEXTURE_CUBE_MAP, 0);
    nc_gl.Uniform1i(renderer3d.loc_ibl, 1);
    nc_gl.ActiveTexture(GL_TEXTURE2);
    if (renderer3d.shadow_texture && !renderer3d.in_shadow_pass)
        nc_gl.BindTexture(GL_TEXTURE_2D, renderer3d.shadow_texture);
    nc_gl.Uniform1i(renderer3d.loc_shadow_map, 2);
    nc_gl.ActiveTexture(GL_TEXTURE0);
}

void nc__glop_begin_mode3d(NcCamera3D camera)
{
    if (!nc.ready || renderer3d.active)
        return;

    nc__flush_batch(); // 2D first: the pipelines share attribute state
    renderer3d.active = true;
    renderer3d.camera = camera.position;
    NcVec3 forward = nc_vec3_normalize(nc_vec3_sub(camera.target, camera.position));
    renderer3d.billboard_right = nc_vec3_normalize(nc_vec3_cross(forward, camera.up));
    renderer3d.billboard_up = nc_vec3_cross(renderer3d.billboard_right, forward);

    // Aspect of whatever is being drawn to: the offscreen target when a
    // texture mode is active, else the window.
    int target_w = nc.window_width;
    int target_h = nc.window_height;
    if (nc__texture_mode_active())
        nc__target_size(&target_w, &target_h);
    float aspect = (target_h > 0) ? (float)target_w / (float)target_h : 1.0f;

    NcMat4 proj = nc__projection3d(camera, aspect);
    NcMat4 view = nc_mat4_look_at(camera.position, camera.target, camera.up);
    if (nc__texture_mode_active())
        proj.m[5] = -proj.m[5];
    renderer3d.viewproj = nc_mat4_multiply(proj, view);
    // Offscreen targets store bottom-up; negating NDC y keeps 3D content
    // upright when the target texture is drawn later (same flip the 2D
    // batch applies through its default projection).

    nc_gl.Enable(GL_DEPTH_TEST);
    nc_gl.UseProgram(renderer3d.shader);
    nc_set_fog(renderer3d.fog_color, renderer3d.fog_start, renderer3d.fog_end);
    nc_gl.UniformMatrix4fv(renderer3d.loc_viewproj, 1, GL_FALSE, renderer3d.viewproj.m);
    nc_gl.Uniform1i(renderer3d.loc_texture, 0);

    // Camera for specular highlights.
    nc_gl.Uniform3f(renderer3d.loc_camera, camera.position.x, camera.position.y, camera.position.z);

    nc__upload_scene_uniforms();
}

void nc__glop_end_mode3d(void)
{
    if (!nc.ready || !renderer3d.active)
        return;

    nc__flush_mesh_batch();
    renderer3d.wireframe = false;
    nc_gl.DepthMask(GL_TRUE);
    nc_gl.Disable(GL_CULL_FACE);
    renderer3d.active = false;
    nc_gl.Disable(GL_DEPTH_TEST);
    nc__bind_2d_attributes(); // back to the 2D pipeline layout
}

void nc__glop_set_depth_test(bool enabled)
{
    if (!renderer3d.active)
        return;
    nc__flush_mesh_batch();
    if (enabled)
        nc_gl.Enable(GL_DEPTH_TEST);
    else
        nc_gl.Disable(GL_DEPTH_TEST);
}

void nc__glop_set_depth_write(bool enabled)
{
    if (renderer3d.active)
    {
        nc__flush_mesh_batch();
        nc_gl.DepthMask(enabled ? GL_TRUE : GL_FALSE);
    }
}

void nc__glop_set_cull_mode(NcCullMode mode)
{
    if (!renderer3d.active || (unsigned)mode > NC_CULL_FRONT)
        return;
    nc__flush_mesh_batch();
    if (mode == NC_CULL_NONE)
        nc_gl.Disable(GL_CULL_FACE);
    else
    {
        // The offscreen projection reverses triangle winding.
        bool back = (mode == NC_CULL_BACK) != nc__texture_mode_active();
        nc_gl.CullFace(back ? GL_BACK : GL_FRONT);
        nc_gl.Enable(GL_CULL_FACE);
    }
}

void nc__glop_set_wireframe(bool enabled)
{
    if (renderer3d.active)
    {
        nc__flush_mesh_batch();
        renderer3d.wireframe = enabled;
    }
}


//----------------------------------------------------------------------------------
// Mesh drawing
//----------------------------------------------------------------------------------

void nc__glop_set_skin(unsigned int buffer, const NcMat4 *palette, int count)
{
    if (!renderer3d.active)
        return;
    nc__flush_mesh_batch();
    renderer3d.skinned = buffer && palette && count > 0 && count <= NC_SKIN_JOINTS;
    if (!renderer3d.skinned)
    {
        nc_gl.Uniform1i(renderer3d.loc_skinned, 0);
        nc_gl.DisableVertexAttribArray(8);
        nc_gl.DisableVertexAttribArray(9);
        return;
    }
    nc_gl.BindBuffer(GL_ARRAY_BUFFER, buffer);
    nc_gl.EnableVertexAttribArray(8);
    nc_gl.EnableVertexAttribArray(9);
    nc_gl.VertexAttribPointer(8, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), NULL);
    nc_gl.VertexAttribPointer(9, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void *)(4 * sizeof(float)));
    nc_gl.UniformMatrix4fv(renderer3d.loc_joint, count, GL_FALSE, palette[0].m);
    nc_gl.Uniform1i(renderer3d.loc_skinned, 1);
}

static void nc__bind_mesh(const NcMesh *mesh, unsigned int texture, NcColor tint, bool unlit)
{
    if (texture == 0)
        texture = nc__white_texture().id;

    nc_gl.BindTexture(GL_TEXTURE_2D, texture);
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
}

static void nc__draw_single(const NcMesh *mesh, NcMat4 model, unsigned int texture,
                            NcColor tint, bool unlit)
{
    if (!renderer3d.active || mesh == NULL || mesh->vbo == 0)
        return;
    nc__bind_mesh(mesh, texture, tint, unlit);
    nc_gl.UniformMatrix4fv(renderer3d.loc_model, 1, GL_FALSE, model.m);
    if (renderer3d.wireframe)
    {
        // A line loop per face works on GLES and WebGL without a second
        // index buffer. Count each call so debugging costs stay visible.
        for (int i = 0; i + 2 < mesh->index_count; i += 3)
        {
            nc_gl.DrawElements(GL_LINE_LOOP, 3, GL_UNSIGNED_INT,
                               (void *)((size_t)i * sizeof(unsigned int)));
            nc__stats.draw_calls++;
            nc__stats.vertices += 3;
        }
        return;
    }
    nc_gl.DrawElements(GL_TRIANGLES, mesh->index_count, GL_UNSIGNED_INT, NULL);

    // 3D draws bypass the 2D batch; count them in the render statistics.
    nc__stats.draw_calls++;
    nc__stats.triangles += mesh->index_count / 3;
    nc__stats.vertices += mesh->index_count;
}

//----------------------------------------------------------------------------------
// Primitives
//----------------------------------------------------------------------------------


bool nc__glop_is_instancing_supported(void)
{
    return nc.ready && renderer3d.instance_vbo != 0;
}

static void nc__draw_instances(NcMesh mesh, unsigned int texture, const NcMat4 *transforms,
                               int count, NcColor tint, bool unlit)
{
    nc__bind_mesh(&mesh, texture, tint, unlit);
    nc_gl.BindBuffer(GL_ARRAY_BUFFER, renderer3d.instance_vbo);
    nc_gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)count * sizeof(NcMat4)),
                     transforms, GL_STREAM_DRAW);
    // A column-major matrix spans four consecutive attribute slots.
    for (GLuint i = 0; i < 4; i++)
    {
        nc_gl.EnableVertexAttribArray(4 + i);
        nc_gl.VertexAttribPointer(4 + i, 4, GL_FLOAT, GL_FALSE, sizeof(NcMat4),
                                  (void *)(i * 4 * sizeof(float)));
        nc_gl.VertexAttribDivisor(4 + i, 1);
    }
    nc_gl.Uniform1i(renderer3d.loc_instanced, 1);
    nc_gl.DrawElementsInstanced(GL_TRIANGLES, mesh.index_count, GL_UNSIGNED_INT, NULL, count);
    nc_gl.Uniform1i(renderer3d.loc_instanced, 0);
    for (GLuint i = 4; i < 8; i++)
    {
        nc_gl.VertexAttribDivisor(i, 0);
        nc_gl.DisableVertexAttribArray(i);
    }
    nc__stats.draw_calls++;
    nc__stats.triangles += (mesh.index_count / 3) * count;
    nc__stats.vertices += mesh.index_count * count;
}

void nc__flush_mesh_batch(void)
{
    NcMeshBatch *b = &renderer3d.batch;
    if (!b->count)
        return;

    bool restore_cull = b->double_sided && nc_gl.IsEnabled(GL_CULL_FACE);
    if (restore_cull)
        nc_gl.Disable(GL_CULL_FACE);
    if (b->count == 1)
        nc__draw_single(&b->mesh, b->transforms[0], b->texture, b->tint, b->unlit);
    else
        nc__draw_instances(b->mesh, b->texture, b->transforms, b->count, b->tint, b->unlit);
    if (restore_cull)
        nc_gl.Enable(GL_CULL_FACE);
    b->count = 0;
}

static void nc__submit_mesh(const NcMesh *mesh, NcMat4 model, unsigned int texture,
                            NcColor tint, bool unlit, bool double_sided)
{
    if (!renderer3d.active || !mesh || !mesh->vbo || !mesh->ibo || mesh->index_count <= 0)
        return;

    // Copy handles and transforms, never pointers into a caller's model.
    NcMeshBatch *b = &renderer3d.batch;
    if (b->count && (b->count == NC_MESH_BATCH_SIZE ||
        b->mesh.vbo != mesh->vbo || b->mesh.ibo != mesh->ibo ||
        b->mesh.index_count != mesh->index_count || b->texture != texture ||
        b->double_sided != double_sided || b->unlit != unlit ||
        memcmp(&b->tint, &tint, sizeof(tint)) != 0))
        nc__flush_mesh_batch();

    if (!b->count)
    {
        b->mesh = *mesh;
        b->texture = texture;
        b->tint = tint;
        b->unlit = unlit;
        b->double_sided = double_sided;
    }
    b->transforms[b->count++] = model;
    // Skin palettes and wireframe line loops belong to a single draw.
    if (!renderer3d.instance_vbo || renderer3d.wireframe || renderer3d.skinned ||
        b->count >= INT_MAX / mesh->index_count)
        nc__flush_mesh_batch();
}

void nc__glop_draw_mesh(const NcMesh *mesh, NcMat4 model, unsigned int texture,
                   NcColor tint, bool unlit)
{
    nc__submit_mesh(mesh, model, texture, tint, unlit, false);
}

void nc__glop_draw_mesh_instanced(NcMesh mesh, NcTexture texture, const NcMat4 *transforms,
                            int count, NcColor tint)
{
    if (!renderer3d.active || !transforms || count <= 0 || !mesh.vbo || !mesh.ibo ||
        mesh.index_count <= 0 || count > INT_MAX / mesh.index_count ||
        (size_t)count > (size_t)PTRDIFF_MAX / sizeof(NcMat4))
        return;
    nc__flush_mesh_batch();
    if (!nc_is_instancing_supported() || renderer3d.wireframe)
    {
        for (int i = 0; i < count; i++)
            nc__draw_single(&mesh, transforms[i], texture.id, tint, false);
        return;
    }

    nc__draw_instances(mesh, texture.id, transforms, count, tint, false);
}

void nc__glop_draw_grid(int slices, float spacing)
{
    if (!renderer3d.active || slices <= 0 || slices >= INT_MAX / 4 ||
        (size_t)slices + 1 > (size_t)PTRDIFF_MAX / (4 * sizeof(NcVertex3D)) ||
        !(spacing > 0) || !isfinite(spacing))
        return;

    nc__flush_mesh_batch();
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
    nc_gl.BindTexture(GL_TEXTURE_2D, nc__white_texture().id);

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
    nc__stats.draw_calls++;
    nc__stats.vertices += renderer3d.grid_vertex_count;
}

//----------------------------------------------------------------------------------
// Lights
//----------------------------------------------------------------------------------

void nc__glop_set_ambient_light(NcColor color)
{
    if (renderer3d.active)
        nc__flush_mesh_batch();
    renderer3d.ambient = color;
    if (renderer3d.active && !renderer3d.in_shadow_pass)
        nc__upload_scene_uniforms();
}

void nc__glop_set_material(float metallic, float roughness, float specular)
{
    if (renderer3d.active)
        nc__flush_mesh_batch();
    if (!isfinite(metallic) || !isfinite(roughness) || !isfinite(specular))
        return;
    renderer3d.material_metallic = nc_clamp(metallic, 0.0f, 1.0f);
    renderer3d.material_roughness = nc_clamp(roughness, 0.0f, 1.0f);
    renderer3d.material_specular = nc_clamp(specular, 0.0f, 1.0f);
    if (renderer3d.active && !renderer3d.in_shadow_pass)
        nc__upload_scene_uniforms();
}

void nc__glop_set_material_maps(const NcMaterialMaps *maps)
{
    if (renderer3d.active)
        nc__flush_mesh_batch();
    renderer3d.maps = maps ? *maps : (NcMaterialMaps){0};
    if (renderer3d.active && !renderer3d.in_shadow_pass)
        nc__upload_scene_uniforms();
}

void nc__glop_set_ibl(NcCubemap environment, float strength)
{
    if (renderer3d.active)
        nc__flush_mesh_batch();
    if (strength < 0.0f || !isfinite(strength))
        strength = 0.0f;
    renderer3d.ibl = environment;
    renderer3d.ibl_strength = strength;
    if (renderer3d.active && !renderer3d.in_shadow_pass)
        nc__upload_scene_uniforms();
}

// Shadow pass: an orthographic depth-only render from the sun. The map is
// one cascade (2048x2048 if the context allows, else 1024), stored in the
// renderer state; nc_end_shadow_pass restores the camera view.
// Pick the shader light batch (see the upload comment). Returns the
// number of selected slots; `batch` receives slot indices. The first 8
// enabled directionals keep their order, so with <=8 lights the response
// is identical to the pre-culling behavior.
int nc__glop_light_count(void)
{
    int count = 0;
    for (int i = 0; i < NC_MAX_LIGHTS; i++)
        count += renderer3d.lights[i].enabled;
    return count;
}

// Create (or resize) the shadow atlas: `splits` square tiles side by side.
// A new split count resizes the texture, so resources rebuild lazily.
static bool ensure_shadow_resources(int splits)
{
    if (renderer3d.shadow_fbo && renderer3d.cascade_count == splits)
        return true;
    int size = 2048;
    GLint max = 0;
    nc_gl.GetIntegerv(GL_MAX_TEXTURE_SIZE, &max);
    if (max > 0 && size > max)
        size = max > 1024 ? 1024 : 256;
    // The atlas is splits tiles wide; clamp the width to the GPU's limit.
    while (max > 0 && size * splits > max && size > 256)
        size /= 2;
    if (renderer3d.shadow_fbo)
    {
        nc_gl.DeleteFramebuffers(1, &renderer3d.shadow_fbo);
        nc_gl.DeleteTextures(1, &renderer3d.shadow_texture);
        renderer3d.shadow_fbo = 0;
        renderer3d.shadow_texture = 0;
    }
    nc_gl.GenTextures(1, &renderer3d.shadow_texture);
    renderer3d.shadow_size = size;
    nc_gl.BindTexture(GL_TEXTURE_2D, renderer3d.shadow_texture);
    nc_gl.TexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, size * splits, size, 0,
                     GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    nc_gl.GenFramebuffers(1, &renderer3d.shadow_fbo);
    nc_gl.BindFramebuffer(GL_FRAMEBUFFER, renderer3d.shadow_fbo);
    nc_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                               GL_TEXTURE_2D, renderer3d.shadow_texture, 0);
    // Depth-only FBO: no color attachment, so the draw/read buffers must
    // be GL_NONE before the completeness check or real drivers report
    // FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER.
    if (nc_gl.DrawBuffer)
        nc_gl.DrawBuffer(GL_NONE);
    if (nc_gl.ReadBuffer)
        nc_gl.ReadBuffer(GL_NONE);
    GLenum status = nc_gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
    nc_gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != 0x8CD5) // GL_FRAMEBUFFER_COMPLETE
    {
        nc_log(NC_LOG_ERROR, "nc_begin_shadow_pass: incomplete shadow framebuffer (0x%x)", status);
        nc_gl.DeleteFramebuffers(1, &renderer3d.shadow_fbo);
        nc_gl.DeleteTextures(1, &renderer3d.shadow_texture);
        renderer3d.shadow_fbo = 0;
        renderer3d.shadow_texture = 0;
        return false;
    }
    renderer3d.cascade_count = splits;
    return true;
}

// Record one cascade tile: an ortho box of `extents` around `center`
// rendered into atlas tile `split`. Returns the (unbiased) view-proj.
static NcMat4 record_cascade_tile(NcVec3 dir, NcVec3 center, float extents)
{
    NcVec3 eye = nc_vec3_sub(center, nc_vec3_scale(dir, extents * 2.0f));
    NcMat4 view = nc_mat4_look_at(eye, center, nc_vec3(0, 1, 0));
    NcMat4 proj = nc_mat4_ortho(-extents, extents, -extents, extents,
                                 0.1f, extents * 4.0f);
    return nc_mat4_multiply(proj, view);
}

// The shader samples the map with the matrix's output directly as texture
// coordinates, so x, y and z must all arrive in 0..1: NDC is -1..1, hence
// the half-scale-and-offset on all three axes (the old version only biased
// z, so the lookup read NDC x in [-1,1] as a [0,1] u coordinate - the left
// half of the view never matched and the right half sampled mirrored).
static NcMat4 bias_light_matrix(NcMat4 viewproj)
{
    NcMat4 bias = nc_mat4_identity();
    bias.m[0] = 0.5f;
    bias.m[5] = 0.5f;
    bias.m[10] = 0.5f;
    bias.m[12] = 0.5f;
    bias.m[13] = 0.5f;
    bias.m[14] = 0.5f;
    return nc_mat4_multiply(bias, viewproj);
}

// ---- shadow-pass debug instrumentation -------------------------------
// Enabled when the log level is DEBUG or TRACE: checks glGetError and
// logs the GL state the shadow path touches (framebuffer binding, draw
// buffer, viewport, depth mask). Real-GPU shadow failures leave this
// trail in the log; state queries work on llvmpipe too.
static void nc__gl_check(const char *where)
{
    if (nc_get_log_level() < NC_LOG_DEBUG)
        return;
    GLenum err = nc_gl.GetError();
    if (err != GL_NO_ERROR)
        nc_log(NC_LOG_ERROR, "GL error 0x%x at %s", err, where);
    GLint fbo = 0, draw = 0, vp[4] = {0};
    GLboolean mask = 0;
    nc_gl.GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
    nc_gl.GetIntegerv(GL_DRAW_BUFFER, &draw);
    nc_gl.GetBooleanv(GL_DEPTH_WRITEMASK, &mask);
    nc_gl.GetIntegerv(GL_VIEWPORT, vp);
    nc_log(NC_LOG_DEBUG, "%s: fbo=%u drawbuf=0x%x depthmask=%d viewport=%d,%d %dx%d",
           where, fbo, draw, mask, vp[0], vp[1], vp[2], vp[3]);
}

static bool nc__shadow_framebuffer_ready(void)
{
    GLenum status = nc_gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status == 0x8CD5)
        return true;
    nc_log(NC_LOG_ERROR, "nc_begin_shadow_pass: shadow framebuffer incomplete (0x%x)", status);
    return false;
}

// Bind the shadow FBO for a depth-only pass: color outputs off
// (glDrawBuffer/glReadBuffer GL_NONE - without this a depth-only FBO is
// incomplete on real drivers and every subsequent draw errors out), then
// verify completeness. unbind_shadow_fbo() restores the drawing target
// (window or active render texture) and its color draw buffer.
static void bind_shadow_fbo(void)
{
    nc_gl.BindFramebuffer(GL_FRAMEBUFFER, renderer3d.shadow_fbo);
    if (nc_gl.DrawBuffer)
        nc_gl.DrawBuffer(GL_NONE);
    if (nc_gl.ReadBuffer)
        nc_gl.ReadBuffer(GL_NONE);
    nc__shadow_framebuffer_ready();
}

static void unbind_shadow_fbo(void)
{
    // The drawing target again: window or the active render texture. The
    // resolver re-binds the framebuffer; the viewport must come back to
    // the target's pixels (a 2048x2048 shadow viewport left on the window
    // clips every later draw into the bottom-left corner), and the color
    // draw buffer returns from GL_NONE to the target's color output.
    nc__restore_target();
    int width = nc.window_width, height = nc.window_height;
    if (nc__texture_mode_active())
    {
        nc__target_size(&width, &height);
        if (nc_gl.DrawBuffer)
            nc_gl.DrawBuffer(GL_COLOR_ATTACHMENT0);
        if (nc_gl.ReadBuffer)
            nc_gl.ReadBuffer(GL_COLOR_ATTACHMENT0);
    }
    else
    {
        if (nc_gl.DrawBuffer)
            nc_gl.DrawBuffer(GL_BACK);
        if (nc_gl.ReadBuffer)
            nc_gl.ReadBuffer(GL_BACK);
    }
    nc_gl.Viewport(0, 0, width, height);
}

bool nc__glop_begin_shadow_pass(NcVec3 light_direction, NcVec3 center, float extents)
{
    if (!renderer3d.active || extents <= 0.0f || !isfinite(extents) ||
        !(isfinite(light_direction.x) && isfinite(light_direction.y) && isfinite(light_direction.z)))
        return false;
    if (!ensure_shadow_resources(1))
        return false;

    // Orthographic light matrix: look at the center from the light direction.
    renderer3d.shadow_viewproj = record_cascade_tile(nc_vec3_normalize(light_direction),
                                                     center, extents);
    renderer3d.shadow_mvp = bias_light_matrix(renderer3d.shadow_viewproj);
    renderer3d.shadow_mvps[0] = renderer3d.shadow_mvp;
    renderer3d.cascade_ends[0] = 1e9f;
    renderer3d.cascade_count = 1;

    // Flush pending draws, then re-target the shadow framebuffer. The
    // shadow texture must not stay bound as a sampler while it is this
    // FBO's depth attachment (feedback loop): drop it from unit 2.
    nc__flush_mesh_batch();
    nc_gl.ActiveTexture(GL_TEXTURE2);
    nc_gl.BindTexture(GL_TEXTURE_2D, 0);
    bind_shadow_fbo();
    nc_gl.Viewport(0, 0, renderer3d.shadow_size, renderer3d.shadow_size);
    nc_gl.Clear(GL_DEPTH_BUFFER_BIT);
    // Draw with the light's view-projection for subsequent submissions.
    // The uViewProj uniform must switch NOW (see the comment in
    // begin_perspective_shadow): the shader still holds the camera matrix
    // from begin_mode3d, and the end-of-pass flush renders the queued
    // geometry with it - recording the camera's depth image instead of
    // the light's (identical coverage for every light type, ~0.99 depths,
    // shadows that barely darken: exactly what the real-GPU retest saw).
    renderer3d.saved_viewproj = renderer3d.viewproj;
    renderer3d.viewproj = renderer3d.shadow_viewproj;
    nc_gl.UniformMatrix4fv(renderer3d.loc_viewproj, 1, GL_FALSE, renderer3d.viewproj.m);
    renderer3d.in_shadow_pass = true;
    nc__gl_check("begin_shadow_pass: bound");
    // Flag the first enabled directional light as the map's owner so the
    // shader shades only that light against the depth.
    renderer3d.shadow_source = -1;
    for (int i = 0; i < NC_MAX_LIGHTS; i++)
        if (renderer3d.lights[i].enabled && renderer3d.lights[i].type == NC_LIGHT_DIRECTIONAL)
        {
            renderer3d.shadow_source = i;
            break;
        }
    renderer3d.shadow_position = nc_vec3(0, 0, 0);
    renderer3d.shadow_face = nc_vec3(0, 0, 0);
    return true;
}

// Cascaded directional pass: `splits` tiles in one atlas, each fitted to a
// slice of the camera's view depth. The first tile opens the pass; the
// scene then records once per cascade with nc_next_shadow_cascade().
bool nc__glop_begin_cascaded_shadow_pass(NcVec3 light_direction, NcVec3 center,
                                         float extents, const NcCamera3D *camera, int splits)
{
    if (!renderer3d.active || renderer3d.in_shadow_pass ||
        extents <= 0.0f || !isfinite(extents) || camera == NULL ||
        !(isfinite(light_direction.x) && isfinite(light_direction.y) && isfinite(light_direction.z)))
        return false;
    if (splits < 1 || splits > 4)
        splits = 1;
    if (!ensure_shadow_resources(splits))
        return false;

    // Split scheme: cascade i covers the camera-view depth slice
    // [d * (i/splits)^1.5, d * ((i+1)/splits)^1.5] where d is the camera
    // distance to the cascade center - near geometry gets tight extents,
    // far geometry still covered by the coarsest tile.
    float dist = nc_vec3_length(nc_vec3_sub(camera->position, center));
    if (!isfinite(dist) || dist < 0.25f)
        dist = extents * 4.0f;
    renderer3d.cascade_dir = nc_vec3_normalize(light_direction);
    renderer3d.cascade_center = center;
    renderer3d.cascade_base = extents;
    renderer3d.cascade_cursor = 0;

    // Tile extents shrink geometrically from the full extents.
    float tile_extents[4];
    for (int i = 0; i < splits; i++)
    {
        float f = (float)(i + 1) / splits;
        // The farthest cascade covers everything; nearer ones are fitted.
        tile_extents[i] = extents * (1.0f - 0.35f * (1.0f - f)) * (i == splits - 1 ? 1.0f : 1.0f);
        if (tile_extents[i] < 0.25f)
            tile_extents[i] = 0.25f;
        // Cascade far plane from the split fraction of the camera distance.
        float end = dist * powf(f, 1.5f);
        renderer3d.cascade_ends[i] = end < 1.0f ? 1.0f : end;
    }

    // Open tile 0 now (shared code path with the single cascade).
    float e0 = tile_extents[0];
    renderer3d.shadow_viewproj = record_cascade_tile(renderer3d.cascade_dir, center, e0);
    renderer3d.shadow_mvp = bias_light_matrix(renderer3d.shadow_viewproj);
    renderer3d.shadow_mvps[0] = renderer3d.shadow_mvp;
    renderer3d.cascade_count = splits;

    nc__flush_mesh_batch();
    nc_gl.ActiveTexture(GL_TEXTURE2);
    nc_gl.BindTexture(GL_TEXTURE_2D, 0);
    bind_shadow_fbo();
    nc_gl.Viewport(0, 0, renderer3d.shadow_size, renderer3d.shadow_size);
    nc_gl.Clear(GL_DEPTH_BUFFER_BIT);
    renderer3d.saved_viewproj = renderer3d.viewproj;
    renderer3d.viewproj = renderer3d.shadow_viewproj;
    nc_gl.UniformMatrix4fv(renderer3d.loc_viewproj, 1, GL_FALSE, renderer3d.viewproj.m);
    renderer3d.in_shadow_pass = true;
    renderer3d.shadow_source = -1;
    for (int i = 0; i < NC_MAX_LIGHTS; i++)
        if (renderer3d.lights[i].enabled && renderer3d.lights[i].type == NC_LIGHT_DIRECTIONAL)
        {
            renderer3d.shadow_source = i;
            break;
        }
    renderer3d.shadow_position = nc_vec3(0, 0, 0);
    renderer3d.shadow_face = nc_vec3(0, 0, 0);
    (void)tile_extents;
    nc__gl_check("begin_cascaded_shadow_pass: bound");
    return true;
}

// Advance to the next cascade tile: the current one is done, the next
// re-aims the depth pass at its (tighter) extents.
bool nc__glop_next_shadow_cascade(void)
{
    if (!renderer3d.in_shadow_pass || renderer3d.cascade_cursor < 0)
        return false;
    int next = renderer3d.cascade_cursor + 1;
    if (next >= renderer3d.cascade_count)
        return false;
    // Close the current tile's draws before re-aiming.
    nc__flush_mesh_batch();
    renderer3d.cascade_cursor = next;
    // Each next tile is tighter: halves toward the camera.
    float e = renderer3d.cascade_base * (1.0f - 0.30f * next / (float)renderer3d.cascade_count);
    if (e < 0.25f)
        e = 0.25f;
    // Tile center: the same center (the split fitting is by extents only,
    // keeping the tiles co-linear so the seams align).
    renderer3d.shadow_viewproj = record_cascade_tile(renderer3d.cascade_dir,
                                                     renderer3d.cascade_center, e);
    renderer3d.shadow_mvp = bias_light_matrix(renderer3d.shadow_viewproj);
    renderer3d.shadow_mvps[next] = renderer3d.shadow_mvp;
    renderer3d.viewproj = renderer3d.shadow_viewproj;
    // Same immediate upload as the pass begins: without it the tile renders
    // with the previous cascade's matrix on the shader and the atlas gets
    // wrong depths per tile (the CSM shadow lookup then never matches).
    nc_gl.UniformMatrix4fv(renderer3d.loc_viewproj, 1, GL_FALSE, renderer3d.viewproj.m);
    // Viewport onto this tile's slice of the atlas.
    nc_gl.Viewport(next * renderer3d.shadow_size, 0,
                   renderer3d.shadow_size, renderer3d.shadow_size);
    return true;
}

// Perspective depth pass for spot and point lights: rendered from
// `position` looking toward `direction`, fov from `angle` (or the point
// default), far plane `range`. Reuses the directional cascade's
// framebuffer and size.
static bool begin_perspective_shadow(NcVec3 position, NcVec3 direction, float fov_y, float range, NcLightType want_type)
{
    if (!renderer3d.active || renderer3d.in_shadow_pass)
        return false;
    if (!isfinite(direction.x) || !isfinite(direction.y) || !isfinite(direction.z) ||
        (direction.x == 0 && direction.y == 0 && direction.z == 0) ||
        !isfinite(position.x) || !isfinite(position.y) || !isfinite(position.z) ||
        !isfinite(range) || range <= 0 || !isfinite(fov_y) || fov_y <= 0.02f || fov_y >= 3.142f)
        return false;
    if (!ensure_shadow_resources(1))
        return false;

    NcVec3 dir = nc_vec3_normalize(direction);
    NcVec3 target = nc_vec3_add(position, nc_vec3_scale(dir, range * 0.5f));
    NcVec3 up = fabsf(dir.y) > 0.99f ? nc_vec3(0, 0, 1) : nc_vec3(0, 1, 0);
    NcMat4 view = nc_mat4_look_at(position, target, up);
    // A near plane of range/20 (not a fixed 0.05) keeps the depth range
    // spread over the light's reach: with 0.05 every occluder crushed
    // into the top ~1% of the depth range, which the tester saw as
    // near-identical ~0.999 coverage counts for every projection.
    NcMat4 proj = nc_mat4_perspective(fov_y * (180.0f / 3.14159265f), 1.0f, range * 0.05f, range);
    NcMat4 viewproj = nc_mat4_multiply(proj, view);
    renderer3d.shadow_viewproj = viewproj;
    // Same xyz 0..1 remap as bias_light_matrix (see its comment).
    NcMat4 bias = nc_mat4_identity();
    bias.m[0] = 0.5f; bias.m[5] = 0.5f; bias.m[10] = 0.5f;
    bias.m[12] = 0.5f; bias.m[13] = 0.5f; bias.m[14] = 0.5f;
    renderer3d.shadow_mvp = nc_mat4_multiply(bias, viewproj);
    renderer3d.shadow_mvps[0] = renderer3d.shadow_mvp;

    nc__flush_mesh_batch();
    nc_gl.ActiveTexture(GL_TEXTURE2);
    nc_gl.BindTexture(GL_TEXTURE_2D, 0);
    bind_shadow_fbo();
    nc_gl.Viewport(0, 0, renderer3d.shadow_size, renderer3d.shadow_size);
    nc_gl.Clear(GL_DEPTH_BUFFER_BIT);
    renderer3d.saved_viewproj = renderer3d.viewproj;
    renderer3d.viewproj = viewproj;
    nc_gl.UniformMatrix4fv(renderer3d.loc_viewproj, 1, GL_FALSE, renderer3d.viewproj.m);
    renderer3d.in_shadow_pass = true;
    nc__gl_check("begin_perspective_shadow: bound");
    // Flag the first enabled light of the wanted type near this position.
    renderer3d.shadow_source = -1;
    for (int i = 0; i < NC_MAX_LIGHTS; i++)
    {
        NcLight *l = &renderer3d.lights[i];
        if (!l->enabled || l->type != want_type)
            continue;
        if (nc_vec3_length(nc_vec3_sub(l->position, position)) > 0.05f)
            continue; // not this light
        renderer3d.shadow_source = i;
        break;
    }
    renderer3d.shadow_position = position;
    renderer3d.shadow_face = dir;
    return true;
}

bool nc__glop_begin_spot_shadow_pass(NcVec3 position, NcVec3 direction, float angle, float range)
{
    // Render the cone's full extent: fov = the half-angle doubled.
    return begin_perspective_shadow(position, direction, 2.0f * angle, range, NC_LIGHT_SPOT);
}

bool nc__glop_begin_point_shadow_pass(NcVec3 position, NcVec3 face, float range)
{
    // One face of the point light's surroundings: 90-degree fov.
    return begin_perspective_shadow(position, face, 1.5707963f, range, NC_LIGHT_POINT);
}

void nc__glop_end_shadow_pass(float strength)
{
    if (!renderer3d.in_shadow_pass)
        return;
    renderer3d.in_shadow_pass = false;
    nc__flush_mesh_batch();
    // Restore the camera view-projection and re-upload it.
    renderer3d.viewproj = renderer3d.saved_viewproj;
    nc_gl.UniformMatrix4fv(renderer3d.loc_viewproj, 1, GL_FALSE, renderer3d.viewproj.m);
    // Back to the drawing target (the active render texture or the window):
    // the target resolver re-binds the right framebuffer and viewport, and
    // the unbind helper restores the color draw buffer the depth-only pass
    // switched to GL_NONE (missing this is what blanked every draw after a
    // shadow pass on real GPUs).
    nc__resolve_target();
    unbind_shadow_fbo();
    renderer3d.shadow_strength = nc_clamp(strength, 0.0f, 1.0f);
    nc_gl.Uniform1f(renderer3d.loc_shadow_strength, renderer3d.shadow_strength);
    // Re-upload the per-light shadow flags and the light matrix: the pass
    // selected which light the map shades and its projection after
    // begin_mode3d already uploaded stale values.
    nc_gl.UniformMatrix4fv(renderer3d.loc_shadow_mvp, 1, GL_FALSE, renderer3d.shadow_mvp.m);
    nc_gl.UniformMatrix4fv(renderer3d.loc_shadow_mvps, 4, GL_FALSE, renderer3d.shadow_mvps[0].m);
    nc_gl.Uniform4fv(renderer3d.loc_cascade_ends, 1, renderer3d.cascade_ends);
    nc_gl.Uniform1i(renderer3d.loc_cascade_count, renderer3d.cascade_count);
    {
        float offset[4] = {renderer3d.cascade_count > 0 ? 1.0f / renderer3d.cascade_count : 1.0f, 0, 0, 0};
        nc_gl.Uniform4fv(renderer3d.loc_shadow_offset, 1, offset);
    }
    float shadowed[NC_LIGHT_BATCH];
    for (int i = 0; i < NC_LIGHT_BATCH; i++)
    {
        int slot = i < renderer3d.light_culled_count ? renderer3d.light_culled[i] : -1;
        shadowed[i] = slot >= 0 && slot == renderer3d.shadow_source ? 1.0f : 0.0f;
    }
    nc_gl.Uniform1fv(renderer3d.loc_light_shadow, NC_LIGHT_BATCH, shadowed);
    // The lit draws sample the fresh depth map on unit 2 again.
    nc_gl.ActiveTexture(GL_TEXTURE2);
    nc_gl.BindTexture(GL_TEXTURE_2D, renderer3d.shadow_texture);
    nc_gl.ActiveTexture(GL_TEXTURE0);
    nc__gl_check("end_shadow_pass: restored");
}

int nc__glop_read_shadow_depth(float *out, int count)
{
    if (out == NULL || count <= 0)
        return 0;
    if (!renderer3d.shadow_texture)
        return 0;
    // glGetTexImage always fills the WHOLE texture (atlas included), so
    // the readable count is the full atlas, staged internally.
    int splits = renderer3d.cascade_count > 0 ? renderer3d.cascade_count : 1;
    long total = (long)renderer3d.shadow_size * renderer3d.shadow_size * splits;
    if ((long)count > total)
        count = (int)total;
    nc_gl.BindTexture(GL_TEXTURE_2D, renderer3d.shadow_texture);
    if (nc_gl.GetTexImage == NULL)
    {
        nc_gl.BindTexture(GL_TEXTURE_2D, 0);
        return 0;
    }
    float *stage = malloc(sizeof(float) * total);
    if (stage == NULL)
    {
        nc_gl.BindTexture(GL_TEXTURE_2D, 0);
        return 0;
    }
    nc_gl.GetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, GL_FLOAT, stage);
    nc_gl.BindTexture(GL_TEXTURE_2D, 0);
    memcpy(out, stage, sizeof(float) * count);
    free(stage);
    return count;
}

int nc__glop_shadow_map_size(void)
{
    return renderer3d.shadow_size;
}

void nc__glop_set_light(int index, NcLight light)
{
    if (renderer3d.active)
        nc__flush_mesh_batch();
    if (index < 0 || index >= NC_MAX_LIGHTS)
        return;
    renderer3d.lights[index] = light;
    if (renderer3d.active && !renderer3d.in_shadow_pass)
        nc__upload_scene_uniforms();
}

#define NC_PRIMITIVE(name) void nc__glop_##name
#define NC_SURFACE(mesh,matrix,id,tint) nc__submit_mesh(mesh,matrix,id,tint,true,true)
#include "nc_primitives.h"
