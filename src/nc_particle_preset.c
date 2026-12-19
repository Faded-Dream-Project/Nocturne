/* Text particle presets. Parse a complete candidate before replacing settings. */
#include "nc_internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static bool nc__preset_vector(NcVec3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static bool nc__preset_valid(NcParticleSettings s)
{
    return nc__preset_vector(s.velocity) && nc__preset_vector(s.acceleration) &&
           nc__preset_vector(s.spread) && s.spread.x >= 0 && s.spread.y >= 0 && s.spread.z >= 0 &&
           isfinite(s.rate) && s.rate >= 0 && isfinite(s.lifetime) && s.lifetime > 0 &&
           isfinite(s.start_size) && s.start_size >= 0 && isfinite(s.end_size) && s.end_size >= 0;
}

bool nc_save_particle_settings(const char *path, NcParticleSettings s)
{
    if (!path || !*path || !nc__preset_valid(s))
        return false;
    FILE *file = fopen(path, "wb");
    if (!file)
        return false;
    int written = fprintf(file,
        "# Nocturne particle settings\n"
        "velocity = %.9g %.9g %.9g\nspread = %.9g %.9g %.9g\n"
        "acceleration = %.9g %.9g %.9g\nrate = %.9g\nlifetime = %.9g\n"
        "start_size = %.9g\nend_size = %.9g\ntint = %d %d %d %d\n",
        s.velocity.x, s.velocity.y, s.velocity.z, s.spread.x, s.spread.y, s.spread.z,
        s.acceleration.x, s.acceleration.y, s.acceleration.z, s.rate, s.lifetime,
        s.start_size, s.end_size, s.tint.r, s.tint.g, s.tint.b, s.tint.a);
    return fclose(file) == 0 && written > 0;
}

static bool nc__preset_line(char *line, NcParticleSettings *s, unsigned *seen)
{
    static const char *keys[] = {
        "velocity", "spread", "acceleration", "rate", "lifetime", "start_size", "end_size", "tint"
    };
    static const int sizes[] = { 3, 3, 3, 1, 1, 1, 1, 4 };
    const char *space = " \t\r";
    line[strcspn(line, "#")] = 0;
    line += strspn(line, space);
    if (!*line)
        return true;
    size_t len = strcspn(line, " \t\r=");
    int key = 0;
    while (key < 8 && (strlen(keys[key]) != len || strncmp(keys[key], line, len)))
        key++;
    if (key == 8 || (*seen & (1u << key)))
        return false;
    line += len;
    line += strspn(line, space);
    if (*line++ != '=')
        return false;
    float v[4] = {0};
    for (int i = 0; i < sizes[key]; i++)
    {
        char *end;
        v[i] = strtof(line, &end);
        if (end == line || !isfinite(v[i]) || (*end && !strchr(space, *end)))
            return false;
        line = end;
    }
    if (line[strspn(line, space)])
        return false;
    switch (key)
    {
    case 0: s->velocity = nc_vec3(v[0], v[1], v[2]); break;
    case 1: s->spread = nc_vec3(v[0], v[1], v[2]); break;
    case 2: s->acceleration = nc_vec3(v[0], v[1], v[2]); break;
    case 3: s->rate = v[0]; break;
    case 4: s->lifetime = v[0]; break;
    case 5: s->start_size = v[0]; break;
    case 6: s->end_size = v[0]; break;
    case 7:
        for (int i = 0; i < 4; i++)
            if (v[i] < 0 || v[i] > 255 || floorf(v[i]) != v[i])
                return false;
        s->tint = (NcColor){ (uint8_t)v[0], (uint8_t)v[1], (uint8_t)v[2], (uint8_t)v[3] };
        break;
    }
    *seen |= 1u << key;
    return true;
}

bool nc_load_particle_settings(const char *path, NcParticleSettings *out)
{
    if (!path || !*path || !out)
        return false;
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    NcParticleSettings s = {0};
    unsigned seen = 0;
    char line[512];
    size_t n = 0;
    bool ok = true;
    int c;
    while ((c = fgetc(file)) != EOF)
    {
        if (c == '\n')
        {
            line[n] = 0;
            if (!nc__preset_line(line, &s, &seen))
            {
                ok = false;
                break;
            }
            n = 0;
        }
        else if (!c || n == sizeof(line) - 1)
        {
            ok = false;
            break;
        }
        else
            line[n++] = (char)c;
    }
    line[n] = 0;
    ok = ok && !ferror(file) && nc__preset_line(line, &s, &seen);
    if (fclose(file) || !ok || seen != 255 || !nc__preset_valid(s))
        return false;
    *out = s;
    return true;
}
