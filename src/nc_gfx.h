#ifndef NC_GFX_H
#define NC_GFX_H

typedef struct NcGfxDriver {
#define NC_QUERY(type, field, name, params, args) type (*field) params;
#define NC_CMD(field, name, params, args) NC_QUERY(void, field, name, params, args)
#include "nc_gfx_api.h"
#undef NC_CMD
#undef NC_QUERY
} NcGfxDriver;

#endif
