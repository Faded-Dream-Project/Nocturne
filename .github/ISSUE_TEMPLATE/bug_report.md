---
name: Bug report
about: Something does not work the way it should
title: ''
labels: bug
assignees: ''
---

**What happened**

A clear description of the bug.

**Minimal repro**

The smallest program that shows the problem, if possible using an example
from `examples/` as the starting point:

```c
// paste code here
```

**What you expected**

What should have happened instead.

**Log output**

Nocturne logs the reason for every failed operation — paste it here,
with `nc_set_log_level(NC_LOG_DEBUG);` enabled if the bug is not obvious.

**Environment**

- Nocturne version (or git commit): 
- OS and version: 
- Compiler and version: 
- GPU / driver (for rendering bugs): 
- How you built (Makefile / CMake, flags): 

**Checklist**

- [ ] I checked the roadmap and this is not a known gap.
- [ ] I can reproduce it with the latest `main`.
