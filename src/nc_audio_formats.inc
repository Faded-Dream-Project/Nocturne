// Optional native codecs. Only the load thread touches these libraries;
// decoded frames have the same lifetime as ordinary PCM sound buffers.
#include <ctype.h>

typedef enum { NC_STANDARD_AUDIO, NC_MODULE_AUDIO, NC_OPUS_AUDIO } NcFileAudio;

static NcFileAudio nc__audio_format(const char *path)
{
    const char *ext = strrchr(path, '.');
    char suffix[6] = {0};
    if (!ext || strlen(ext) >= sizeof suffix)
        return NC_STANDARD_AUDIO;
    for (int i = 0; ext[i]; ++i)
        suffix[i] = (char)tolower((unsigned char)ext[i]);
    if (!strcmp(suffix, ".mod") || !strcmp(suffix, ".xm"))
        return NC_MODULE_AUDIO;
    return !strcmp(suffix, ".opus") ? NC_OPUS_AUDIO : NC_STANDARD_AUDIO;
}

#ifndef __EMSCRIPTEN__
#ifdef _WIN32
typedef HMODULE NcCodecLib;
typedef FARPROC NcCodecSymbol;
#define NC_CODEC_SYMBOL GetProcAddress
#define NC_CODEC_CLOSE FreeLibrary
#else
#include <dlfcn.h>
typedef void *NcCodecLib;
typedef void *NcCodecSymbol;
#define NC_CODEC_SYMBOL dlsym
#define NC_CODEC_CLOSE dlclose
#endif

// Stable C ABI subset of libopenmpt and libopusfile.
typedef struct openmpt_module NcModule;
typedef struct openmpt_module_initial_ctl NcModuleCtl;
typedef struct OggOpusFile NcOpus;
static bool nc__decode_optional(const char *path, NcFileAudio format, int16_t **out,
                                uint64_t *frames)
{
    bool opus = format == NC_OPUS_AUDIO;
#ifdef _WIN32
    NcCodecLib lib = LoadLibraryExA(opus ? "libopusfile-0.dll" : "libopenmpt.dll", NULL,
                                  LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
#elif defined(__APPLE__)
    NcCodecLib lib = dlopen(opus ? "libopusfile.0.dylib" : "libopenmpt.0.dylib", RTLD_NOW | RTLD_LOCAL);
#else
    NcCodecLib lib = dlopen(opus ? "libopusfile.so.0" : "libopenmpt.so.0", RTLD_NOW | RTLD_LOCAL);
#endif
    if (!lib)
    {
        nc_log(NC_LOG_ERROR, "cannot load %s for %s", opus ? "libopusfile" : "libopenmpt", path);
        return false;
    }
    NcOpus *(*open_opus)(const char *, int *) = NULL;
    int (*read_opus)(NcOpus *, int16_t *, int) = NULL;
    void (*free_opus)(NcOpus *) = NULL;
    NcModule *(*open_mod)(const void *, size_t, void (*)(const char *, void *), void *, const NcModuleCtl *) = NULL;
    size_t (*read_mod)(NcModule *, int32_t, size_t, int16_t *) = NULL;
    void (*free_mod)(NcModule *) = NULL;
    NcOpus *file = NULL;
    NcModule *mod = NULL;
    int16_t *pcm = NULL;
    size_t used = 0, capacity = 0;
    bool ok = false;
#define NC_BIND(fn, name) do { \
    NcCodecSymbol symbol = NC_CODEC_SYMBOL(lib, name); \
    if (!symbol) goto done; \
    memcpy(&fn, &symbol, sizeof fn); \
} while (0)
    if (opus)
    {
        NC_BIND(open_opus, "op_open_file");
        NC_BIND(read_opus, "op_read_stereo");
        NC_BIND(free_opus, "op_free");
        file = open_opus(path, NULL);
        if (!file)
            goto done;
    }
    else
    {
        NC_BIND(open_mod, "openmpt_module_create_from_memory");
        NC_BIND(read_mod, "openmpt_module_read_interleaved_stereo");
        NC_BIND(free_mod, "openmpt_module_destroy");
        int bytes = 0;
        unsigned char *data = nc__read_file(path, &bytes);
        if (!data || bytes <= 0)
        {
            free(data);
            goto done;
        }
        mod = open_mod(data, (size_t)bytes, NULL, NULL, NULL);
        free(data);
        if (!mod)
            goto done;
    }
#undef NC_BIND
    for (;;)
    {
        // Bound memory even for a module with a non-terminating pattern.
        if (capacity - used < 4096)
        {
            if (capacity >= 1u << 26)
                goto done;
            capacity = capacity ? capacity * 2 : 8192;
            int16_t *next = realloc(pcm, capacity * 2 * sizeof *pcm);
            if (!next)
                goto done;
            pcm = next;
        }
        int n = opus ? read_opus(file, pcm + used * 2, 8192)
                     : (int)read_mod(mod, 48000, 4096, pcm + used * 2);
        if (n < 0)
            goto done;
        if (!n)
            break;
        used += (size_t)n;
    }
    if (used)
    {
        int16_t *trimmed = realloc(pcm, used * 2 * sizeof *pcm);
        *out = trimmed ? trimmed : pcm;
        *frames = used;
        ok = true;
    }
done:
    if (!ok)
        free(pcm);
    if (file)
        free_opus(file);
    if (mod)
        free_mod(mod);
    NC_CODEC_CLOSE(lib);
    return ok;
}
#undef NC_CODEC_SYMBOL
#undef NC_CODEC_CLOSE
#endif
