# raytracing-actor

The raytracer of [raytracing-c](https://github.com/aguspiza/raytracing-c), rewritten as
nodes that talk through message queues, to try out the "code pieces" idea
(`../code-pieces`): software built only from

1. data conversion (pure functions),
2. notification/output (fire and forget),
3. input/reception queues,
4. parallelization and coordination of results.

## Rules

- **Target: embedded Linux.** RAM use, CPU use and binary size matter. Measure all
  three for every change that can affect them, and compare with raytracing-c.
- **Language: C.** Reuse raytracing-c's render code as the conversion piece.
- **Architecture: x86 for now.** This is a test; no specific board yet. Build and
  measure on Linux (WSL).
- **libc: glibc, not musl** (for now).
- **No heap.** Queues are fixed-size ring buffers, node state is `static`, nothing
  calls `malloc` while running.
- **The program must be visible as a graph** of nodes and flows, to check that it
  does what is expected:
  - static view: the topology (nodes, queues, which signal goes where) is declared
    in code as `const` tables and printed as Mermaid; it is not drawn by hand;
  - dynamic view: a binary trace of every send and receive, off at compile time
    (`-DTRACE=0`), converted on the host to a Perfetto timeline with an arrow per
    message;
  - tests can check the trace against the expected behaviour.
- **Same image as raytracing-c**, byte for byte: the sha256 of `ray.tga` is the
  correctness test.

Follow the coding principles in `../../coding-principles/` (TDD, YAGNI, functions over objects).
