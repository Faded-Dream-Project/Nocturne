// Prefer the assets packaged next to a desktop example. A standalone
// compile run from the source tree and the web build use examples/assets/.
#ifndef NC_EXAMPLE_ASSETS_H
#define NC_EXAMPLE_ASSETS_H

#if defined(NC_PLATFORM_ANDROID) || defined(NC_PLATFORM_IOS) || defined(NC_PLATFORM_WEB)
// Mobile hosts call a main(void) entry point; WebAssembly uses embedded files.
#define EXAMPLE_ARGS void
#define EXAMPLE_ASSET(file) "examples/assets/" file
#else
#include <stdio.h>
#include <string.h>

static const char *example_asset_path(const char *program, const char *source, char *out, size_t capacity)
{
    const char *relative = source + sizeof("examples/") - 1;
    size_t dir = program ? strlen(program) : 0;
    while (dir && program[dir - 1] != '/' && program[dir - 1] != '\\')
        --dir;
    if (dir < capacity && strlen(relative) < capacity - dir)
    {
        if (dir)
            memcpy(out, program, dir);
        strcpy(out + dir, relative);
        FILE *file = fopen(out, "rb");
        if (file)
        {
            fclose(file);
            return out;
        }
    }
    return source;
}

// Give each path its own storage, including multiple arguments to one load.
#define EXAMPLE_ARGS int argc, char **argv
#define EXAMPLE_ASSET(file) \
    example_asset_path(argc ? argv[0] : NULL, "examples/assets/" file, (char[4096]){0}, 4096)
#endif

#endif
