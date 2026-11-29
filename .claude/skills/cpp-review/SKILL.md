---
name: cpp-review
description: Review C++ changes in Skeet-hook-source for correctness, resource management and maintainability (not style). Use for "review this change/diff".
---
# cpp-review
1. Scope: `git -C Skeet-hook-source diff --stat`, then `git diff -- <file>` only for the requested files (`2>$null` hides CRLF notes).
2. Per hunk check: ownership/lifetime (raw new/delete, dangling refs to temporaries, views over freed buffers), integer width/sign (32-bit x86 target), uninitialised members, fixed-array bounds, missing return paths, exceptions crossing noexcept or callback boundaries, shared-static thread safety, ODR issues (non-inline definitions in headers), `-Wall -Wextra -Werror` warnings.
3. Project-specific: new `.cpp` added to `cmake/client-sources.cmake`; new settings registered on the running path (`config-validation`); behaviour change has or needs a port test; LF endings per `.gitattributes`.
4. Report only findings with a concrete failure scenario; label uncertain ones. Verify by reading the specific range or compiling the target.
For deeper automated passes use the built-in `/code-review` or `/simplify`.
