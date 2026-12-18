# Nocturne code style

The style is "what the existing code does". Everything below is taken from
`src/` and `nocturne.h` as they are today. Match it; do not reformat code
you are not otherwise touching.

## Language and compilation

- **C99**, no GNU extensions. CI enforces `-std=c99 -Wall -Wextra
  -Wpedantic -Werror`, so the code must be clean under those flags.
- One public header (`nocturne.h`), everything internal stays in
  `src/nc_internal.h`.
- Public functions are safe against invalid handles, NULL and calls before
  init. Internal `nc__` helpers may assert their preconditions.

## Naming

| Thing | Convention | Examples |
|---|---|---|
| Public functions | `nc_` + verb/noun, snake_case | `nc_draw_circle`, `nc_load_texture` |
| Queries | `nc_get_` prefix | `nc_get_fps`, `nc_get_mouse_x` |
| Setters | `nc_set_` prefix | `nc_set_target_fps` |
| Predicates | plain `nc_` question phrasing | `nc_key_down`, `nc_is_audio_ready` |
| Types | `NcXxx`, PascalCase after prefix | `NcVec2`, `NcTexture`, `NcCamera3D` |
| Enums + constants | `NC_` + UPPER_SNAKE | `NC_KEY_A`, `NC_BLEND_ADD` |
| Enum values carry the type name | | `NC_PAD_BUTTON_A`, `NC_LIGHT_POINT` |
| Internal functions | `nc__` prefix | `nc__batch_quad`, `nc__vert` |
| File-scope statics | plain descriptive names, always `static` | `nc_audio_ready`, `scissor_on`, `warned_2d_in_3d` |

## Layout

- 4-space indentation, no tabs.
- K&R braces: opening brace on the same line, also for functions.
- Max line length ~100; break long parameter lists with the continuation
  aligned as in the existing code.
- `//` comments; the `//----` divider lines separate sections in a file,
  as in `nocturne.h`.
- Every source file starts with a comment block: what the module does,
  in plain language, including any design decision worth remembering
  (see the top of `src/nc_shapes2d.c`).

```c
// A comment explains why, not what.
static void nc__quad_xywh(float x, float y, float w, float h, NcColor color)
{
    NcVertex2D v[4] = { ... };
    nc__batch_quad(0, v);
}
```

## Types and expressions

- `float` everywhere in the public API; use the `f` suffix on float
  literals (`0.0f`, `2.0f * thickness`).
- Math goes through the helpers in `nc_math` (`nc_clamp`, `nc_lerp`), not
  hand-rolled copies.
- Angles are **degrees** in the public API, converted to radians internally
  at one place.
- Colors are `NcColor` (RGBA8); build them with `NC_COLOR(r, g, b, a)` or
  the named constants, never raw struct literals in user-facing code.
- Structs passed by value if small (`NcVec2`, `NcColor`), by pointer when
  they hold arrays or need to be modified in place.

## Error handling

- Failures log via `nc_log(NC_LOG_WARNING/NC_LOG_ERROR, ...)` with the
  reason, then return a zeroed/NULL handle — never crash.
- "Safe to call twice" for every unload/free.
- No `exit()` anywhere in library code.

## Tests and examples

- A new `nc_` function needs a test in `tests/test_*.c`; rendering output
  is verified by pixel readback, audio behavior by state machines.
- Examples live in `examples/NN_name.c`, one feature each, numbered, with
  a comment header and an on-screen hint if input is needed.
