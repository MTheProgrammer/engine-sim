# What a change here is judged by

Read by `mr-review` (as reviewer) and `mr-address` (on its own fixes). Severities are defaults; say why when you
depart from one.

## Blockers

- **Correctness of the physics.** Gas, energy and momentum are conserved across every transfer. Units go through
  `units::`; a bare number with a dimension is a finding. Nothing divides by a volume, mass, speed or `dt` that can be
  zero (engine at rest, first step, one cylinder, no exhaust system). Results stay finite at idle, at the redline, on
  the overrun and while cranking.
- **Real-time audio.** No allocation, file access, logging or unbounded loop per sample or in
  `Synthesizer::renderAudio`. What the simulation thread and the audio thread share is guarded by the synthesizer's
  lock or atomic; rendering stays outside the lock.
- **Determinism.** The same script, build and seed give the same samples. So no `rand()`, no clock, and no order taken
  from pointer addresses (`std::set<T *>`): keep insertion order.
- **An option that is off changes nothing.** A new effect that is off by default leaves existing engines' output byte
  for byte the same, and the PR says how that was checked.
- **Hosts still build.** Games embed this as a library. A changed or removed public function in `include/`, a script
  node or parameter in `es/` or `scripting/`, or a source missing from `cmake/Sources.cmake` breaks them. A break has
  to be meant, and named in the PR description.
- **Licences.** This ships inside games sold on Steam: no GPL, LGPL or other copyleft. Every new component, font or
  sound has an entry in `dependencies/licenses.toml`. Recordings taken from videos never enter the repo, not even as
  test data.
- **Ownership.** Objects made by a script belong to the engine (`Engine::own`); solvers belong to the simulator. A
  `new` with no owner fails under LeakSanitizer on Linux only, so a pass on macOS proves nothing.
- **Tests that prove the behaviour.** New behaviour has a test of its outcome (torque, pressure, a level in the
  audio), not only that it ran. A bug fix has a test that fails without the fix. Thresholds are tested inside the
  range as well as at its ends.
- **Private data.** No home folders, user names or e-mail addresses in files, logs or generated output.

## Style

- Match the neighbouring files: C++17, `m_` members, comments that say why and give units.
- A constant tuned by ear or taken from a real engine says which, and names its source.
- One job per commit; its message is a plain sentence about what is now true. This repo does not use Conventional
  Commits.
- The README's "About this fork" covers a new feature, tool or script parameter; its key table covers a new key, which
  must not already be taken in `src/engine_sim_application.cpp`.

## Traps

- Upstream is inactive and its changes are not merged here, so "keep the diff to upstream small" is not an argument.
- `clang` only: the script compiler does not build with GCC, but the standalone tests must (CI runs both).
- MSVC finds what clang forgives: include `<algorithm>`, `<array>`, `<string>` where they are used.
- Sound cannot be judged from the code. `engine_render` measures peak, clipping and level; whether it sounds right is
  for a person with the application open. Say which of the two was done.
- The macOS jobs in CI can stay queued, or be cancelled for want of a runner, which marks the whole run failed. That does
  not block: go by the jobs. Linux and Windows must pass.
