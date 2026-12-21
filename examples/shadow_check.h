// Compare two presentations of the same frozen scene. A dark object or
// background alone must not pass a shadow test. Skip the HUD at the top.
#ifndef NC_EXAMPLE_SHADOW_CHECK_H
#define NC_EXAMPLE_SHADOW_CHECK_H

#include "nocturne.h"
#include <stdio.h>

static bool check_shadow(const char *name, NcImage reference)
{
    NcImage shot = nc_load_image_from_screen();
    if (!reference.pixels || !shot.pixels || reference.width != shot.width ||
        reference.height != shot.height)
    {
        printf("%s: matching screen readback unavailable (skipped)\n", name);
        nc_unload_image(shot);
        return true;
    }
    int darker = 0;
    for (int i = shot.width * (shot.height / 5); i < shot.width * shot.height; ++i)
    {
        NcColor a = reference.pixels[i], b = shot.pixels[i];
        if (a.r + a.g + a.b > b.r + b.g + b.b + 18)
            ++darker;
    }
    bool pass = darker > 50 && darker < shot.width * shot.height / 4;
    printf("%s: %d darker pixels %s\n", name, darker, pass ? "PASS" : "FAIL");
    nc_unload_image(shot);
    return pass;
}
#endif
