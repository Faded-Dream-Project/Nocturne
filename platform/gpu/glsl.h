// Adapt Nocturne's 2D GLSL interface to the native vertex and uniform layout.
// Included by renderer.c only when the Vulkan SDK shader compiler is present.
#include <shaderc/shaderc.h>
#include <ctype.h>

static const char *skip_space(const char *p)
{
    while (isspace((unsigned char)*p))
        p++;
    return p;
}

static const char *identifier(const char *p, char word[64])
{
    p = skip_space(p);
    size_t n = 0;
    while (isalnum((unsigned char)p[n]) || p[n] == '_')
        n++;
    if (!n || n >= 64)
        return NULL;
    memcpy(word, p, n);
    word[n] = 0;
    return p + n;
}

static const char *declaration(const char *p, bool vertex, Program *layout, char *out, size_t capacity)
{
    char kind[64], type[64], name[64];
    if (!(p = identifier(p, kind)) || !(p = identifier(p, type)) || !(p = identifier(p, name)))
        return NULL;
    p = skip_space(p);
    if (*p != ';')
        return NULL;
    int n = -1;
    if (!strcmp(kind, "attribute") && vertex)
    {
        int loc = !strcmp(name, "aPos") ? 0 : !strcmp(name, "aUV") ? 2 : !strcmp(name, "aColor") ? 3 : -1;
        if (loc >= 0)
            n = snprintf(out, capacity, "layout(location=%d) in %s %s;\n", loc, type, name);
    }
    else if (!strcmp(kind, "varying"))
    {
        int loc = !strcmp(name, "vUV") ? 0 : !strcmp(name, "vColor") ? 1 : -1;
        if (loc >= 0)
            n = snprintf(out, capacity, "layout(location=%d) %s %s %s;\n", loc, vertex ? "out" : "in", type, name);
    }
    else if (!strcmp(kind, "uniform"))
    {
        if (vertex && !strcmp(type, "mat4") && !strcmp(name, "uMvp"))
            n = snprintf(out, capacity, "layout(set=0,binding=0) uniform Camera {mat4 uMvp;};\n");
        else if (!vertex && !strcmp(type, "sampler2D"))
            n = snprintf(out, capacity, "#define %s sampler2D(ncTexture,ncSampler)\n", name);
        else if (!vertex)
        {
            int slot = layout->slots;
            int width = !strcmp(type, "mat4") ? 4 : 1;
            if (slot + width > 21)
                return NULL;
            const char *cast = type[0] == 'i' ? "floatBitsToInt" : "";
            const char *swizzle = !strcmp(type,"float") || !strcmp(type,"int") ? ".x" :
                                  !strcmp(type,"vec2") || !strcmp(type,"ivec2") ? ".xy" :
                                  !strcmp(type,"vec3") || !strcmp(type,"ivec3") ? ".xyz" :
                                  !strcmp(type,"vec4") || !strcmp(type,"ivec4") ? "" : NULL;
            if (width == 4)
                n = snprintf(out, capacity, "#define %s mat4(ncU[%d],ncU[%d],ncU[%d],ncU[%d])\n",
                             name, slot, slot+1, slot+2, slot+3);
            else if (swizzle)
                n = snprintf(out, capacity, "#define %s %s(ncU[%d]%s)\n", name, cast, slot, swizzle);
            strcpy(layout->names[slot], name);
            layout->slots += width;
        }
    }
    return n >= 0 && (size_t)n < capacity ? p + 1 : NULL;
}

static char *translate_stage(const char *src, bool vertex, Program *layout)
{
    size_t len = strlen(src);
    if (len > 1024 * 1024)
        return NULL;
    size_t cap = len * 8 + 4096;
    char *text = malloc(cap);
    if (!text)
        return NULL;
    strcpy(text, "#version 450\n");
    if (!vertex)
        strcat(text, "layout(location=0) out vec4 ncResult;\n#define gl_FragColor ncResult\n"
                     "layout(set=0,binding=1,std140) uniform Params {vec4 ncU[21];};\n"
                     "layout(set=1,binding=0) uniform texture2D ncTexture;\n"
                     "layout(set=1,binding=32) uniform sampler ncSampler;\n#define texture2D texture\n");
    size_t used = strlen(text);
    const char *p = src;
    for (;;)
    {
        p = skip_space(p);
        if (!strncmp(p, "//", 2) || !strncmp(p, "#version", 8))
            p += strcspn(p, "\n");
        else if (!strncmp(p, "/*", 2))
        {
            p = strstr(p+2, "*/");
            if (!p)
                goto fail;
            p += 2;
        }
        else
        {
            char word[64];
            if (!identifier(p, word) || (strcmp(word,"uniform") && strcmp(word,"attribute") && strcmp(word,"varying")))
                break;
            p = declaration(p, vertex, layout, text + used, cap - used);
            if (!p)
                goto fail;
            used += strlen(text + used);
        }
    }
    if (strlen(p) >= cap - used)
        goto fail;
    strcpy(text + used, p);
    return text;
fail:
    free(text);
    return NULL;
}

static sg_shader compile_glsl(const char *vs, const char *fs, Program *layout)
{
    shaderc_compiler_t compiler = shaderc_compiler_initialize();
    shaderc_compilation_result_t results[2] = {0};
    const char *stages[] = {vs, fs};
    const char *code[2] = {0};
    size_t size[2] = {0};
    sg_shader handle = {0};
    if (!compiler)
        return handle;
    for (int i = 0; i < 2; i++)
    {
        if (!stages[i])
            continue;
        char *source = translate_stage(stages[i], i == 0, layout);
        if (!source)
            goto done;
        results[i] = shaderc_compile_into_spv(compiler, source, strlen(source),
            i ? shaderc_fragment_shader : shaderc_vertex_shader, i ? "fragment" : "vertex", "main", NULL);
        free(source);
        if (!results[i])
            goto done;
        if (shaderc_result_get_compilation_status(results[i]) != shaderc_compilation_status_success)
        {
            nc_log(NC_LOG_ERROR, "%s", shaderc_result_get_error_message(results[i]));
            goto done;
        }
        code[i] = shaderc_result_get_bytes(results[i]);
        size[i] = shaderc_result_get_length(results[i]);
    }
    handle = compile_native(code[0], size[0], code[1], size[1]);
done:
    for (int i = 0; i < 2; i++)
        if (results[i])
            shaderc_result_release(results[i]);
    shaderc_compiler_release(compiler);
    return handle;
}
