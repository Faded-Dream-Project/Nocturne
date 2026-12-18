**What does this PR do?**

One or two sentences. Reference the issue it closes (`Closes #N`) if any.

**Checklist** — see `CONTRIBUTING.md` for the details behind each item.

- [ ] Public API changes are in `nocturne.h` only, follow `nc_`/`Nc`/`NC_` naming.
- [ ] Every new public function tolerates invalid handles / calls before init (tested).
- [ ] Tests added or updated (`tests/test_*.c`), `make check` passes.
- [ ] Example added or updated (`examples/`) if the change is visible.
- [ ] `CHANGELOG.md` updated under `Unreleased`; breaking changes called out.
- [ ] Builds clean with `-Wall -Wextra -Wpedantic -Werror` (gcc and clang if you have both).
- [ ] No new dependency, or `third_party/README.md` states the written reason.
- [ ] `docs/API.md` or header comments updated if the surface changed.
