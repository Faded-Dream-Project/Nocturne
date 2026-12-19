// Reserve a scratch file for generated example assets on Windows.
#ifdef _WIN32
#include <windows.h>

static bool temp_file(char path[MAX_PATH])
{
    char dir[MAX_PATH];
    DWORD len = GetTempPathA(MAX_PATH, dir);
    return len > 0 && len < MAX_PATH && GetTempFileNameA(dir, "nct", 0, path) != 0;
}
#endif
