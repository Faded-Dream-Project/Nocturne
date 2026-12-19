// Included by each renderer with its primitive entry points and plane submission.
NC_PRIMITIVE(draw_cube)(NcVec3 center, NcVec3 size, NcColor color)
{
    NcMat4 model = nc_mat4_multiply(nc_mat4_translate(center.x, center.y, center.z),
                                    nc_mat4_scale(size.x, size.y, size.z));
    nc__draw_mesh(&renderer3d.cube, model, 0, color, false);
}

NC_PRIMITIVE(draw_sphere)(NcVec3 center, float radius, NcColor color)
{
    NcMat4 model = nc_mat4_multiply(nc_mat4_translate(center.x, center.y, center.z),
                                    nc_mat4_scale(radius, radius, radius));
    nc__draw_mesh(&renderer3d.sphere, model, 0, color, false);
}

NC_PRIMITIVE(draw_cylinder)(NcVec3 center, float radius, float height, NcColor color)
{
    NcMat4 model = nc_mat4_multiply(nc_mat4_translate(center.x, center.y, center.z),
                                    nc_mat4_scale(radius, height, radius));
    nc__draw_mesh(&renderer3d.cylinder, model, 0, color, false);
}

NC_PRIMITIVE(draw_plane)(NcVec3 center, NcVec2 size, NcColor color)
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

NC_PRIMITIVE(draw_line3d)(NcVec3 start, NcVec3 end, float thickness, NcColor color)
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

// The shared plane spans [-1,1] in XZ. Its Z direction is texture down.
static void nc__surface_quad(NcTexture texture, NcVec3 center, NcVec3 right, NcVec3 up,
                             NcVec2 size, NcColor tint)
{
    if (!renderer3d.active || !texture.id || size.x <= 0 || size.y <= 0)
        return;
    NcVec3 normal = nc_vec3_cross(right, up);
    if (nc_vec3_length(normal) < 1e-6f)
        return;
    right = nc_vec3_scale(right, 0.5f * size.x);
    NcVec3 down = nc_vec3_scale(up, -0.5f * size.y);
    NcMat4 model = {{ right.x, right.y, right.z, 0,
                      normal.x, normal.y, normal.z, 0,
                      down.x, down.y, down.z, 0,
                      center.x, center.y, center.z, 1 }};
    NC_SURFACE(&renderer3d.plane, model, texture.id, tint);
}

NC_PRIMITIVE(draw_billboard)(NcTexture texture, NcVec3 center, NcVec2 size, NcColor tint)
{
    nc__surface_quad(texture, center, renderer3d.billboard_right, renderer3d.billboard_up,
                     size, tint);
}

NC_PRIMITIVE(draw_decal)(NcTexture texture, NcVec3 center, NcVec3 normal, NcVec2 size,
                   float rotation_deg, NcColor tint)
{
    normal = nc_vec3_normalize(normal);
    NcVec3 ref = fabsf(normal.y) > 0.99f ? nc_vec3(0, 0, -1) : nc_vec3(0, 1, 0);
    NcVec3 right = nc_vec3_normalize(nc_vec3_cross(ref, normal));
    NcVec3 up = nc_vec3_cross(normal, right);
    float rad = rotation_deg * ((float)NC_PI_INTERNAL / 180.0f);
    right = nc_vec3_add(nc_vec3_scale(right, cosf(rad)), nc_vec3_scale(up, sinf(rad)));
    center = nc_vec3_add(center, nc_vec3_scale(normal, 0.001f));
    nc__surface_quad(texture, center, right, nc_vec3_cross(normal, right), size, tint);
}

#undef NC_PRIMITIVE
#undef NC_SURFACE
