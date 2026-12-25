# Piranha (vendored)

The compiler of the engine scripts' language, [ange-yaghi/piranha](https://github.com/ange-yaghi/piranha) (MIT,
Copyright Ange Yaghi; see `LICENSE`), copied from commit `432f0b1`: `src/`,
`include/` and `flex-bison/`. It was a submodule until this project had to change it.

## What was changed

- **Lookups by hash.** Every node made was looked for among all the nodes made before it, and every reference among all
  the expansions of its definition, so that the time to compile grew with the square of the script's size. Each
  `IrContextTree` now keeps a hash of itself and its parents, and `NodeProgram::getCachedInstance` and
  `PKeyValueLookup` use it as an index. What they find is the same, the first match included.
- `unsigned long long` for MSVC's `unsigned __int64`, and `<stdlib.h>` for `<malloc.h>`: it compiles on macOS and Linux
  without help from the build.
