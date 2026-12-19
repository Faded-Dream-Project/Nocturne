/*
    nc_gltf.c - glTF 2.0 scenes. cgltf owns parsed data and buffers.
    Mesh instances reference nodes, so posing a scene also moves cameras.
*/

#include "nc_internal.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>

#define CGLTF_IMPLEMENTATION
#include "../third_party/cgltf/cgltf.h"
#undef CGLTF_IMPLEMENTATION

typedef struct NcGltfPose {
    float translation[3], rotation[4], scale[3];
} NcGltfPose;

typedef struct NcGltfPart {
    cgltf_node *node;
    NcTexture texture;
    unsigned int weights;
    bool unlit;
    float metallic, roughness; // PBR factors from the glTF material
    NcMaterialMaps maps;       // normal/ORM/emissive imported from the material
} NcGltfPart;

typedef struct NcGltfScene {
    cgltf_data *data;
    void *source;
    NcGltfPart *parts;
    NcTexture *textures;
    cgltf_node **cameras;
    int camera_count;
    NcGltfPose *bind, *scratch;
} NcGltfScene;

static NcImage nc__gltf_image(const char *path, const cgltf_image *image)
{
    NcImage result = {0};
    if (!image)
        return result;
    if (image->buffer_view)
    {
        const cgltf_buffer_view *view = image->buffer_view;
        if (view->size <= INT_MAX)
            result = nc_load_image_from_memory(cgltf_buffer_view_data(view), (int)view->size);
        return result;
    }

    const char *uri = image->uri;
    if (!uri)
        return result;
    if (strncmp(uri, "data:", 5) == 0)
    {
        const char *encoded = strstr(uri, ";base64,");
        if (!encoded)
            return result;
        encoded += 8;
        size_t length = strlen(encoded);
        if (!length || length % 4 || length > INT_MAX)
            return result;
        size_t bytes = length / 4 * 3 - (encoded[length-1] == '=') - (encoded[length-2] == '=');
        void *decoded = NULL;
        cgltf_options options = {0};
        if (cgltf_load_buffer_base64(&options, bytes, encoded, &decoded) == cgltf_result_success)
        {
            result = nc_load_image_from_memory(decoded, (int)bytes);
            free(decoded);
        }
        return result;
    }

    size_t dir = strlen(path), len = strlen(uri);
    while (dir && path[dir-1] != '/' && path[dir-1] != '\\')
        dir--;
    if (strstr(uri, "://") || dir > SIZE_MAX - len - 1)
        return result;
    char *file = malloc(dir + len + 1);
    if (file)
    {
        memcpy(file, path, dir);
        memcpy(file + dir, uri, len + 1);
        cgltf_decode_uri(file + dir);
        result = nc_load_image(file);
        free(file);
    }
    return result;
}

static NcTexture nc__gltf_texture(NcGltfScene *scene, const char *path, cgltf_texture *source)
{
    if (!source)
        return (NcTexture){0};
    NcTexture *tex = &scene->textures[cgltf_texture_index(scene->data, source)];
    if (tex->id)
        return *tex;
    NcImage image = nc__gltf_image(path, source->image);
    *tex = nc_load_texture_from_image(image);
    nc_unload_image(image);
    if (!tex->id)
        return *tex;
    const cgltf_sampler *sampler = source->sampler;
    // glTF defines numeric sampler values, including repeat (10497).
    nc__gfx_sampler(*tex, sampler ? sampler->wrap_s : 10497, sampler ? sampler->wrap_t : 10497,
                    sampler ? sampler->min_filter : 0, sampler ? sampler->mag_filter : 0);
    return *tex;
}

// Convert all triangle topologies into one indexed list.
static bool nc__gltf_indices(NcMeshBuilder *b, const cgltf_primitive *p)
{
    size_t count = p->indices ? p->indices->count : (size_t)b->vertex_count;
    if (count < 3 || count > INT_MAX / 3 || (p->indices && p->indices->is_sparse))
        return false;
    bool list = p->type == cgltf_primitive_type_triangles;
    if (list && count % 3)
        return false;
    b->index_count = list ? (int)count : (int)(count - 2) * 3;
    b->indices = calloc((size_t)b->index_count, sizeof(*b->indices));
    if (!b->indices)
        return false;
    unsigned int first = 0, prev = 0, last = 0;
    for (size_t i = 0; i < count; i++)
    {
        size_t index = p->indices ? cgltf_accessor_read_index(p->indices, i) : i;
        if (index >= (size_t)b->vertex_count)
            return false;
        unsigned int next = (unsigned int)index;
        if (!i)
            first = next;
        if (list)
            b->indices[i] = next;
        else if (i >= 2)
        {
            unsigned int *tri = b->indices + (i - 2) * 3;
            bool fan = p->type == cgltf_primitive_type_triangle_fan;
            tri[0] = fan ? first : (i & 1) ? last : prev;
            tri[1] = !fan && (i & 1) ? prev : last;
            tri[2] = next;
        }
        prev = last;
        last = next;
    }
    return true;
}

static bool nc__gltf_weights(NcGltfPart *part, const cgltf_primitive *p, int count)
{
    const cgltf_skin *skin = part->node->skin;
    if (!skin)
        return true;
    const cgltf_accessor *joints = cgltf_find_accessor(p, cgltf_attribute_type_joints, 0);
    const cgltf_accessor *weights = cgltf_find_accessor(p, cgltf_attribute_type_weights, 0);
    if (!joints || !weights || !skin->joints_count || skin->joints_count > NC_SKIN_JOINTS ||
        joints->type != cgltf_type_vec4 || weights->type != cgltf_type_vec4 ||
        (skin->inverse_bind_matrices && (skin->inverse_bind_matrices->type != cgltf_type_mat4 ||
         skin->inverse_bind_matrices->count < skin->joints_count)))
        return false;
    float *attributes = calloc((size_t)count, 8 * sizeof(float));
    if (!attributes)
        return false;
    for (int i = 0; i < count; i++)
    {
        float *a = attributes + (size_t)i * 8;
        if (!cgltf_accessor_read_float(joints, i, a, 4) ||
            !cgltf_accessor_read_float(weights, i, a + 4, 4))
            goto fail;
        float sum = 0;
        for (int j = 0; j < 4; j++)
        {
            if (!(a[j] >= 0 && a[j] < skin->joints_count) || !(a[4+j] >= 0))
                goto fail;
            sum += a[4+j];
        }
        if (!(sum > 0))
            goto fail;
        for (int j = 0; j < 4; j++)
            a[4+j] /= sum;
    }
    part->weights = nc__gfx_buffer(attributes, (size_t)count * 8 * sizeof(float), false);
    if (!part->weights)
        goto fail;
    free(attributes);
    return true;
fail:
    free(attributes);
    return false;
}

static NcMesh nc__gltf_primitive(NcGltfScene *scene, const char *path, NcGltfPart *part,
                                 const cgltf_primitive *p)
{
    NcMesh mesh = {0};
    NcMeshBuilder b = {0};
    const cgltf_accessor *position = cgltf_find_accessor(p, cgltf_attribute_type_position, 0);
    const cgltf_accessor *normal = cgltf_find_accessor(p, cgltf_attribute_type_normal, 0);
    const cgltf_accessor *color = cgltf_find_accessor(p, cgltf_attribute_type_color, 0);
    if (!position || position->type != cgltf_type_vec3 || !position->count ||
        position->count > INT_MAX || position->count > PTRDIFF_MAX / sizeof(NcVertex3D))
        return mesh;
    b.vertex_count = (int)position->count;
    b.vertices = calloc(position->count, sizeof(*b.vertices));
    if (!b.vertices || !nc__gltf_indices(&b, p))
        goto done;

    int uv_set = 0;
    float tint[4] = {1, 1, 1, 1};
    if (p->material)
    {
        part->unlit = p->material->unlit;
        const cgltf_pbr_metallic_roughness *mat = &p->material->pbr_metallic_roughness;
        if (p->material->has_pbr_metallic_roughness)
        {
            memcpy(tint, mat->base_color_factor, sizeof(tint));
            uv_set = mat->base_color_texture.texcoord;
            part->texture = nc__gltf_texture(scene, path, mat->base_color_texture.texture);
            part->metallic = nc_clamp(mat->metallic_factor, 0.0f, 1.0f);
            part->roughness = nc_clamp(mat->roughness_factor, 0.0f, 1.0f);
            // Metallic-roughness texture doubles as the ORM map (glTF
            // packs R=occlusion in a separate view; the ORM sampler reads
            // G=roughness, B=metallic from this one).
            part->maps.orm = nc__gltf_texture(scene, path, mat->metallic_roughness_texture.texture);
            part->maps.normal = nc__gltf_texture(scene, path, p->material->normal_texture.texture);
            part->maps.emissive = nc__gltf_texture(scene, path, p->material->emissive_texture.texture);
            for (int c = 0; c < 3; c++)
                (&part->maps.emissive_factor.r)[c] =
                    (unsigned char)(nc_clamp(p->material->emissive_factor[c], 0.0f, 1.0f) * 255.0f);
            part->maps.emissive_factor.a = 255;
        }
    }
    const cgltf_accessor *uv = cgltf_find_accessor(p, cgltf_attribute_type_texcoord, uv_set);
    for (int i = 0; i < b.vertex_count; i++)
    {
        float pos[3], n[3] = {0}, tex[2] = {0}, c[4] = {1, 1, 1, 1};
        if (!cgltf_accessor_read_float(position, i, pos, 3) ||
            (normal && !cgltf_accessor_read_float(normal, i, n, 3)) ||
            (uv && !cgltf_accessor_read_float(uv, i, tex, 2)) ||
            (color && !cgltf_accessor_read_float(color, i, c, 4)))
            goto done;
        b.vertices[i] = (NcVertex3D){ pos[0], pos[1], pos[2], n[0], n[1], n[2], tex[0], tex[1],
                                      c[0]*tint[0], c[1]*tint[1], c[2]*tint[2], c[3]*tint[3] };
    }
    if (!normal && !nc_generate_normals(b.vertices, b.vertex_count, b.indices, b.index_count))
        goto done;
    if (nc__gltf_weights(part, p, b.vertex_count))
        mesh = nc__mesh_upload(&b);
done:
    nc__mesh_builder_free(&b);
    return mesh;
}

static bool nc__gltf_visible(const cgltf_data *data, const cgltf_node *node)
{
    if (!data->scenes_count)
        return true;
    const cgltf_scene *active = data->scene ? data->scene : data->scenes;
    while (node->parent)
        node = node->parent;
    for (size_t i = 0; i < active->nodes_count; i++)
        if (active->nodes[i] == node)
            return true;
    return false;
}

static void nc__save_pose(const cgltf_node *node, NcGltfPose *pose)
{
    memcpy(pose->translation, node->translation, sizeof(pose->translation));
    memcpy(pose->rotation, node->rotation, sizeof(pose->rotation));
    memcpy(pose->scale, node->scale, sizeof(pose->scale));
}

void nc__free_gltf(NcModel model)
{
    NcGltfScene *scene = model.scene;
    if (scene->textures)
        for (size_t i = 0; i < scene->data->textures_count; i++)
            nc_unload_texture(scene->textures[i]);
    if (nc.ready)
        for (int i = 0; i < model.mesh_count; i++)
            if (scene->parts[i].weights)
                nc__gfx_free_buffer(scene->parts[i].weights);
    free(scene->textures);
    free(scene->parts);
    free(scene->cameras);
    free(scene->bind);
    free(scene->scratch);
    if (scene->data)
        cgltf_free(scene->data);
    free(scene->source);
    free(scene);
}

static NcModel nc__parse_gltf(const char *path, const void *input, int bytes)
{
    NcModel model = {0};
    cgltf_options options = {0};
    NcGltfScene *scene = calloc(1, sizeof(*scene));
    if (!scene)
        return model;
    model.scene = scene;
    if (input)
    {
        // cgltf leaves GLB buffer views pointing into its input.
        scene->source = malloc((size_t)bytes);
        if (!scene->source)
            goto fail;
        memcpy(scene->source, input, (size_t)bytes);
        if (cgltf_parse(&options, scene->source, (size_t)bytes, &scene->data) != cgltf_result_success)
            goto fail;
        for (size_t i = 0; i < scene->data->images_count; i++)
        {
            const char *uri = scene->data->images[i].uri;
            if (uri && strncmp(uri, "data:", 5))
                goto fail;
        }
    }
    else if (cgltf_parse_file(&options, path, &scene->data) != cgltf_result_success)
        goto fail;
    cgltf_data *data = scene->data;
    if (data->nodes_count > INT_MAX || data->animations_count > INT_MAX ||
        cgltf_load_buffers(&options, data, path) != cgltf_result_success ||
        cgltf_validate(data) != cgltf_result_success)
        goto fail;

    for (size_t i = 0; i < data->buffers_count; i++)
        if (!data->buffers[i].data)
            goto fail;

    size_t parts = 0;
    for (size_t i = 0; i < data->nodes_count; i++)
    {
        cgltf_node *node = data->nodes + i;
        if (!node->mesh || !nc__gltf_visible(data, node))
            continue;
        if (node->mesh->primitives_count > INT_MAX - parts)
            goto fail;
        parts += node->mesh->primitives_count;
    }
    if (!parts)
        goto fail;
    model.meshes = calloc(parts, sizeof(*model.meshes));
    scene->parts = calloc(parts, sizeof(*scene->parts));
    scene->textures = calloc(data->textures_count, sizeof(*scene->textures));
    scene->cameras = calloc(data->nodes_count, sizeof(*scene->cameras));
    scene->bind = calloc(data->nodes_count, sizeof(*scene->bind));
    scene->scratch = calloc(data->nodes_count, sizeof(*scene->scratch));
    if (!model.meshes || !scene->parts || (!scene->textures && data->textures_count) ||
        !scene->cameras || !scene->bind || !scene->scratch)
        goto fail;

    for (size_t i = 0; i < data->nodes_count; i++)
    {
        cgltf_node *node = data->nodes + i;
        nc__save_pose(node, &scene->bind[i]);
        if (!nc__gltf_visible(data, node))
            continue;
        if (node->camera)
            scene->cameras[scene->camera_count++] = node;
        if (!node->mesh)
            continue;
        for (size_t j = 0; j < node->mesh->primitives_count; j++)
        {
            const cgltf_primitive *p = &node->mesh->primitives[j];
            if (p->type != cgltf_primitive_type_triangles &&
                p->type != cgltf_primitive_type_triangle_strip &&
                p->type != cgltf_primitive_type_triangle_fan)
                continue;
            int index = model.mesh_count++;
            scene->parts[index].node = node;
            model.meshes[index] = nc__gltf_primitive(scene, path, scene->parts + index, p);
            if (!model.meshes[index].vbo)
                goto fail;
        }
    }
    if (model.mesh_count)
    {
        return nc__model_mint_token(model);
    }
fail:
    nc_log(NC_LOG_ERROR, "Could not load glTF scene %s", path ? path : "from memory");
    nc_unload_model(model);
    return (NcModel){0};
}

static cgltf_node *nc__gltf_node(NcModel model, int index)
{
    NcGltfScene *scene = model.scene;
    if (!scene || index < 0 || (size_t)index >= scene->data->nodes_count)
        return NULL;
    return scene->data->nodes + index;
}

int nc_get_model_node_count(NcModel model)
{
    NcGltfScene *scene = model.scene;
    return scene ? (int)scene->data->nodes_count : 0;
}

const char *nc_get_model_node_name(NcModel model, int index)
{
    cgltf_node *node = nc__gltf_node(model, index);
    return node && node->name ? node->name : "";
}

int nc_get_model_node_parent(NcModel model, int index)
{
    NcGltfScene *scene = model.scene;
    cgltf_node *node = nc__gltf_node(model, index);
    return node && node->parent ? (int)cgltf_node_index(scene->data, node->parent) : -1;
}

NcMat4 nc_get_model_node_transform(NcModel model, int index)
{
    cgltf_node *node = nc__gltf_node(model, index);
    NcMat4 world = nc_mat4_identity();
    if (node)
        cgltf_node_transform_world(node, world.m);
    return world;
}

int nc_get_model_camera_count(NcModel model)
{
    NcGltfScene *scene = model.scene;
    return scene ? scene->camera_count : 0;
}

bool nc_get_model_camera(NcModel model, int index, NcCamera3D *camera)
{
    if (!camera || index < 0 || index >= nc_get_model_camera_count(model))
        return false;
    NcGltfScene *scene = model.scene;
    cgltf_node *node = scene->cameras[index];
    float m[16];
    cgltf_node_transform_world(node, m);
    camera->position = nc_vec3(m[12], m[13], m[14]);
    camera->up = nc_vec3_normalize(nc_vec3(m[4], m[5], m[6]));
    NcVec3 direction = nc_vec3_normalize(nc_vec3(-m[8], -m[9], -m[10]));
    float distance = 1.0f;
    if (node->camera->type == cgltf_camera_type_orthographic)
    {
        camera->projection = NC_CAMERA_ORTHOGRAPHIC;
        camera->fov_y = 0;
        distance = node->camera->data.orthographic.ymag;
    }
    else
    {
        camera->projection = NC_CAMERA_PERSPECTIVE;
        camera->fov_y = node->camera->data.perspective.yfov * (180.0f / (float)NC_PI_INTERNAL);
    }
    camera->target = nc_vec3_add(camera->position, nc_vec3_scale(direction, distance));
    return true;
}

void nc__draw_gltf(NcModel model, NcMat4 transform, NcColor tint)
{
    if (!nc__mode3d_active())
        return;
    NcGltfScene *scene = model.scene;
    for (int i = 0; i < model.mesh_count; i++)
    {
        NcGltfPart *part = scene->parts + i;
        NcMat4 world = transform;
        const cgltf_skin *skin = part->node->skin;
        if (skin)
        {
            // Joint matrices are already in scene space. Applying the mesh
            // node transform again here would move the skin twice.
            NcMat4 joints[NC_SKIN_JOINTS];
            for (size_t j = 0; j < skin->joints_count; j++)
            {
                NcMat4 inverse = nc_mat4_identity();
                if (skin->inverse_bind_matrices)
                    cgltf_accessor_read_float(skin->inverse_bind_matrices, j, inverse.m, 16);
                cgltf_node_transform_world(skin->joints[j], joints[j].m);
                joints[j] = nc_mat4_multiply(joints[j], inverse);
            }
            nc__set_skin(part->weights, joints, (int)skin->joints_count);
        }
        else
        {
            NcMat4 node;
            cgltf_node_transform_world(part->node, node.m);
            world = nc_mat4_multiply(transform, node);
        }
        unsigned int texture = part->texture.id ? part->texture.id : model.material.id;
        nc_set_material(part->metallic, part->roughness, 1.0f);
        nc_set_material_maps(&part->maps);
        nc__draw_mesh(&model.meshes[i], world, texture, tint, part->unlit);
        nc_set_material_maps(NULL);
        nc_set_material(0.0f, 0.5f, 1.0f); // restore the classic defaults
        if (skin)
            nc__set_skin(0, NULL, 0);
    }
}

static const cgltf_animation *nc__clip(NcModel model, int clip)
{
    NcGltfScene *scene = model.scene;
    if (!scene || clip < 0 || (size_t)clip >= scene->data->animations_count)
        return NULL;
    return scene->data->animations + clip;
}

int nc_get_model_animation_count(NcModel model)
{
    NcGltfScene *scene = model.scene;
    return scene ? (int)scene->data->animations_count : 0;
}

const char *nc_get_model_animation_name(NcModel model, int clip)
{
    const cgltf_animation *a = nc__clip(model, clip);
    return a && a->name ? a->name : "";
}

float nc_get_model_animation_duration(NcModel model, int clip)
{
    const cgltf_animation *a = nc__clip(model, clip);
    float duration = 0;
    if (a)
        for (size_t i = 0; i < a->samplers_count; i++)
        {
            const cgltf_accessor *times = a->samplers[i].input;
            float last = 0;
            if (times && times->count &&
                cgltf_accessor_read_float(times, times->count - 1, &last, 1))
                duration = fmaxf(duration, last);
        }
    return duration;
}

void nc_reset_model_pose(NcModel model)
{
    NcGltfScene *scene = model.scene;
    if (!scene)
        return;
    for (size_t i = 0; i < scene->data->nodes_count; i++)
    {
        cgltf_node *node = scene->data->nodes + i;
        NcGltfPose *bind = scene->bind + i;
        memcpy(node->translation, bind->translation, sizeof(bind->translation));
        memcpy(node->rotation, bind->rotation, sizeof(bind->rotation));
        memcpy(node->scale, bind->scale, sizeof(bind->scale));
    }
}

static void nc__normalize_quat(float *q)
{
    float length = sqrtf(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]);
    if (length > 1e-8f)
        for (int j = 0; j < 4; j++)
            q[j] /= length;
    else
    {
        q[0] = q[1] = q[2] = 0;
        q[3] = 1;
    }
}

static void nc__slerp(float *dst, const float *a, const float *b, float t)
{
    float dot = a[0]*b[0] + a[1]*b[1] + a[2]*b[2] + a[3]*b[3];
    float left = 1 - t, right = t;
    if (fabsf(dot) < 0.9995f)
    {
        float angle = acosf(fabsf(dot));
        left = sinf((1-t)*angle) / sinf(angle);
        right = sinf(t*angle) / sinf(angle);
    }
    if (dot < 0)
        right = -right;
    for (int j = 0; j < 4; j++)
        dst[j] = left*a[j] + right*b[j];
    nc__normalize_quat(dst);
}

static bool nc__sample_channel(const cgltf_animation_channel *channel, float time)
{
    cgltf_node *node = channel->target_node;
    if (!node || channel->target_path == cgltf_animation_path_type_weights)
        return true;
    const cgltf_animation_sampler *s = channel->sampler;
    if (!s || !s->input || !s->output || !s->input->count)
        return false;
    bool rotation = channel->target_path == cgltf_animation_path_type_rotation;
    bool cubic = s->interpolation == cgltf_interpolation_type_cubic_spline;
    size_t count = s->input->count;
    if (s->output->count / (cubic ? 3 : 1) < count ||
        s->output->type != (rotation ? cgltf_type_vec4 : cgltf_type_vec3))
        return false;

    // Upper bound gives an exact step transition at the next key.
    size_t lo = 0, hi = count;
    while (lo < hi)
    {
        size_t mid = lo + (hi - lo) / 2;
        float key;
        if (!cgltf_accessor_read_float(s->input, mid, &key, 1))
            return false;
        if (key <= time)
            lo = mid + 1;
        else
            hi = mid;
    }
    size_t a = lo ? lo - 1 : 0, b = lo < count ? lo : count - 1;
    float start, end;
    if (!cgltf_accessor_read_float(s->input, a, &start, 1) ||
        !cgltf_accessor_read_float(s->input, b, &end, 1))
        return false;
    float dt = end - start;
    float t = dt > 0 ? nc_clamp((time - start) / dt, 0, 1) : 0;
    if (s->interpolation == cgltf_interpolation_type_step)
        t = 0;
    float x[4] = {0}, y[4] = {0};
    if (!cgltf_accessor_read_float(s->output, cubic ? 3*a+1 : a, x, 4) ||
        !cgltf_accessor_read_float(s->output, cubic ? 3*b+1 : b, y, 4))
        return false;
    float *dst = rotation ? node->rotation :
                 channel->target_path == cgltf_animation_path_type_scale ? node->scale : node->translation;
    if (cubic)
    {
        float outgoing[4] = {0}, incoming[4] = {0};
        if (!cgltf_accessor_read_float(s->output, 3*a+2, outgoing, 4) ||
            !cgltf_accessor_read_float(s->output, 3*b, incoming, 4))
            return false;
        float t2 = t*t, t3 = t2*t;
        for (int j = 0; j < (rotation ? 4 : 3); j++)
            dst[j] = (2*t3-3*t2+1)*x[j] + (t3-2*t2+t)*dt*outgoing[j] +
                     (3*t2-2*t3)*y[j] + (t3-t2)*dt*incoming[j];
        if (rotation)
            nc__normalize_quat(dst);
    }
    else if (rotation)
        nc__slerp(dst, x, y, t);
    else
        for (int j = 0; j < 3; j++)
            dst[j] = nc_lerp(x[j], y[j], t);
    return true;
}

bool nc_sample_model_animation(NcModel model, int clip, float seconds, bool loop)
{
    const cgltf_animation *a = nc__clip(model, clip);
    if (!a || !isfinite(seconds))
        return false;
    float duration = nc_get_model_animation_duration(model, clip);
    if (loop && duration > 0)
    {
        seconds = fmodf(seconds, duration);
        if (seconds < 0)
            seconds += duration;
    }
    nc_reset_model_pose(model);
    for (size_t i = 0; i < a->channels_count; i++)
        if (!nc__sample_channel(&a->channels[i], seconds))
        {
            nc_reset_model_pose(model);
            return false;
        }
    return true;
}

bool nc_blend_model_animations(NcModel model, int first, float first_time,
                               int second, float second_time, float weight, bool loop)
{
    NcGltfScene *scene = model.scene;
    if (!nc__clip(model, second) || !isfinite(weight) || !isfinite(second_time) ||
        !nc_sample_model_animation(model, first, first_time, loop))
        return false;
    weight = nc_clamp(weight, 0, 1);
    for (size_t i = 0; i < scene->data->nodes_count; i++)
        nc__save_pose(scene->data->nodes + i, scene->scratch + i);
    if (!nc_sample_model_animation(model, second, second_time, loop))
        return false;
    for (size_t i = 0; i < scene->data->nodes_count; i++)
    {
        NcGltfPose *a = scene->scratch + i;
        cgltf_node *b = scene->data->nodes + i;
        for (int j = 0; j < 3; j++)
        {
            b->translation[j] = nc_lerp(a->translation[j], b->translation[j], weight);
            b->scale[j] = nc_lerp(a->scale[j], b->scale[j], weight);
        }
        nc__slerp(b->rotation, a->rotation, b->rotation, weight);
    }
    return true;
}

bool nc_play_model_clip(NcModel model, NcModelPlayer *p, int clip,
                        bool loop, float fade_seconds, int root_node)
{
    if (!p || !nc__clip(model, clip) || root_node < -1 ||
        root_node >= nc_get_model_node_count(model) || !isfinite(fade_seconds))
        return false;
    bool fade = p->playing && fade_seconds > 0 && nc__clip(model, p->clip);
    p->previous = fade ? p->clip : -1;
    p->previous_time = fade ? p->time : 0;
    p->previous_loop = p->loop;
    p->fade_time = 0;
    p->fade_duration = fade ? fade_seconds : 0;
    p->clip = clip;
    p->time = 0;
    p->loop = loop;
    p->playing = true;
    p->finished = false;
    p->root_node = root_node;
    p->root_delta = nc_vec3(0, 0, 0);
    return true;
}

// Evaluate just the translation track for motion extraction, including
// the displacement across the wrap when a step spans one or more loops.
static NcVec3 nc__root_position(NcModel model, int clip, int root, float time)
{
    NcGltfScene *scene = model.scene;
    cgltf_node copy = scene->data->nodes[root];
    memcpy(copy.translation, scene->bind[root].translation, sizeof(copy.translation));
    const cgltf_animation *a = nc__clip(model, clip);
    if (a)
        for (size_t i = 0; i < a->channels_count; i++)
        {
            cgltf_animation_channel channel = a->channels[i];
            if (channel.target_node != scene->data->nodes + root ||
                channel.target_path != cgltf_animation_path_type_translation)
                continue;
            channel.target_node = &copy;
            nc__sample_channel(&channel, time);
            break;
        }
    return nc_vec3(copy.translation[0], copy.translation[1], copy.translation[2]);
}

static NcVec3 nc__advance_clip(NcModel model, int clip, int root, float *time, bool loop, float dt)
{
    float duration = nc_get_model_animation_duration(model, clip);
    float start = *time, end = start + dt, wraps = 0;
    if (loop && duration > 0)
    {
        wraps = floorf(end / duration);
        end = fmodf(end, duration);
    }
    else
        end = fminf(end, duration);
    *time = end;
    if (root < 0)
        return nc_vec3(0, 0, 0);
    NcVec3 delta = nc_vec3_sub(nc__root_position(model, clip, root, end),
                               nc__root_position(model, clip, root, start));
    if (wraps > 0)
    {
        NcVec3 stride = nc_vec3_sub(nc__root_position(model, clip, root, duration),
                                    nc__root_position(model, clip, root, 0));
        delta = nc_vec3_add(delta, nc_vec3_scale(stride, wraps));
    }
    return delta;
}

bool nc_update_model_player(NcModel model, NcModelPlayer *p, float dt)
{
    if (!p || !p->playing || !nc__clip(model, p->clip) || !isfinite(dt) || dt < 0 ||
        p->root_node < -1 || p->root_node >= nc_get_model_node_count(model))
        return false;
    int root = p->root_node;
    p->root_delta = nc__advance_clip(model, p->clip, root, &p->time, p->loop, dt);
    if (p->previous >= 0 && p->fade_duration > 0)
    {
        NcVec3 old = nc__advance_clip(model, p->previous, root, &p->previous_time,
                                      p->previous_loop, dt);
        p->fade_time += dt;
        float weight = nc_clamp(p->fade_time / p->fade_duration, 0, 1);
        p->root_delta = nc_vec3_lerp(old, p->root_delta, weight);
        if (!nc_blend_model_animations(model, p->previous, p->previous_time,
                                       p->clip, p->time, weight, false))
            return false;
        if (weight >= 1)
            p->previous = -1;
    }
    else if (!nc_sample_model_animation(model, p->clip, p->time, false))
        return false;
    if (root >= 0)
    {
        NcGltfScene *scene = model.scene;
        memcpy(scene->data->nodes[root].translation, scene->bind[root].translation,
               sizeof(scene->bind[root].translation));
    }
    p->finished = !p->loop && p->time >= nc_get_model_animation_duration(model, p->clip);
    return true;
}

NcModel nc__load_gltf(const char *path)
{
    return nc__parse_gltf(path, NULL, 0);
}

NcModel nc_load_gltf_from_memory(const void *data, int bytes)
{
    if (!nc.ready || !data || bytes <= 0)
        return (NcModel){0};
    return nc__parse_gltf(NULL, data, bytes);
}

bool nc_start_model_machine(NcModel model, NcModelMachine *machine,
                            const NcModelState *states, int state_count,
                            const NcModelTransition *rules, int rule_count,
                            int initial, int root_node)
{
    if (!machine || !model.scene || !states || state_count < 1 ||
        initial < 0 || initial >= state_count || rule_count < 0 || (rule_count && !rules))
        return false;
    for (int i = 0; i < state_count; i++)
        if (!nc__clip(model, states[i].clip))
            return false;
    for (int i = 0; i < rule_count; i++)
    {
        const NcModelTransition *r = rules + i;
        if (r->from < NC_MODEL_ANY_STATE || r->from >= state_count ||
            r->to < 0 || r->to >= state_count || r->from == r->to ||
            (r->required & r->forbidden) || !isfinite(r->minimum_time) ||
            r->minimum_time < 0 || !isfinite(r->fade_seconds) || r->fade_seconds < 0 ||
            (r->on_finish && r->from >= 0 && states[r->from].loop))
            return false;
    }

    NcModelMachine next = {0};
    next.scene = model.scene;
    next.states = states;
    next.rules = rules;
    next.state_count = state_count;
    next.rule_count = rule_count;
    next.state = initial;
    if (!nc_play_model_clip(model, &next.player, states[initial].clip,
                            states[initial].loop, 0, root_node) ||
        !nc_update_model_player(model, &next.player, 0))
        return false;
    *machine = next;
    return true;
}

bool nc_update_model_machine(NcModel model, NcModelMachine *machine,
                             uint32_t inputs, float dt)
{
    if (!machine || !model.scene || machine->scene != model.scene ||
        !machine->states || machine->state < 0 || machine->state >= machine->state_count ||
        (machine->rule_count && !machine->rules) || !isfinite(dt) || dt < 0)
        return false;

    NcModelMachine next = *machine;
    for (int i = 0; i < next.rule_count; i++)
    {
        const NcModelTransition *r = next.rules + i;
        if ((r->from != NC_MODEL_ANY_STATE && r->from != next.state) ||
            r->to == next.state || next.elapsed < r->minimum_time ||
            (inputs & r->required) != r->required || (inputs & r->forbidden) ||
            (r->on_finish && !next.player.finished))
            continue;
        if (r->to < 0 || r->to >= next.state_count)
            return false;
        const NcModelState *dest = next.states + r->to;
        if (!nc_play_model_clip(model, &next.player, dest->clip, dest->loop,
                                r->fade_seconds, next.player.root_node))
            return false;
        next.state = r->to;
        next.elapsed = 0;
        break;
    }
    next.elapsed += dt;
    if (!isfinite(next.elapsed) || !nc_update_model_player(model, &next.player, dt))
        return false;
    *machine = next;
    return true;
}
