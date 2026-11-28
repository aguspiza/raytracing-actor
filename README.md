# raytracing-actor

The raytracer of [raytracing-c](https://github.com/aguspiza/raytracing-c), rewritten as
nodes that only talk through message queues, and drawn as a graph so you can see
that it does what it should. It writes the same `ray.tga` as raytracing-c, byte for byte.

The target is embedded Linux, so RAM, CPU and binary size count (rules in
[AGENTS.md](AGENTS.md)).

## The graph

`./ray --graph` prints the topology declared in `main.c`:

```mermaid
flowchart LR
  worker -->|READY| scheduler
  scheduler -->|ROW| worker
  scheduler -->|STOP| worker
  worker -->|DONE| collector
  collector -->|FRAME| writer
```

- **worker** (one per CPU): asks for a row (`READY`), renders it straight into the
  image and reports it (`DONE y`).
- **scheduler**: hands out rows on request (`ROW y`), then `STOP`. Pulling balances
  the load the way OpenMP's `schedule(dynamic, 1)` does in raytracing-c.
- **collector**: counts rows; once all are in it sends `FRAME`.
- **writer**: writes `ray.tga`.

The image is the only shared buffer: `ROW y` hands row y to one worker, `DONE y`
hands it to the collector, and the writer reads it after `FRAME`.

## Pieces

| Piece (code-pieces) | Here |
| --- | --- |
| conversion | `render.h`: raytracing-c's render code, unchanged |
| notification | `actor_send`: puts a 12-byte message in a mailbox and returns |
| reception queue | one fixed-size mailbox per node (64 messages, mutex and condvar); a send to a full one waits |
| parallelization and coordination | one thread per node; the scheduler and collector coordinate |
| state (not in the list) | `static` variables inside each node's function |

## Run

```
gcc -O3 -march=native -ffp-contract=off main.c actor.c -o ray -lm -lpthread
./ray                  # 64 samples per pixel -> ray.tga and trace.bin
./ray 4 --workers 2    # 4 spp, 2 workers
./ray --graph          # the topology as Mermaid
./test.sh              # mailbox tests, image sha256, trace checks
./bench.sh             # time, peak RAM, binary size against ../raytracing-c
```

`-DTRACE=0` takes the trace and the topology check out of the binary.

## Seeing what it did

With tracing on (the default), every send, and the start and end of handling every
message, are 24-byte records in a static buffer, written to `trace.bin` at the end.
On the host:

```
python3 trace.py perfetto   # trace.bin -> trace.json
```

Open `trace.json` at <https://ui.perfetto.dev>: one row per node, one slice per
handled message (`ROW 17`, `DONE 17`...) and an arrow from each send to where it
is handled.

Two checks run on every traced run:

- **in the program**: a send that is not an edge of the declared topology aborts
  (`undeclared send: ...`);
- **on the trace** (`trace.py check`, run by `test.sh`): every message handled once,
  `ROW` and `DONE` once per row, `STOP` once per worker, `FRAME` once and after the
  last `DONE`, and no worker gets a row before reporting the previous one. Dropping
  or duplicating a `DONE` in a trace makes it fail.

## Cost

WSL2 (Ubuntu 24.04, gcc 13.3, glibc) on a 16-thread Ryzen 7 5700U, median of 3, peak
RSS from `/usr/bin/time`. raytracing-c is built with `-fopenmp`.

| | raytracing-c | actors, `TRACE=0` | actors, traced |
| --- | --- | --- | --- |
| Binary, stripped | 22.7 KB | 22.7 KB | 26.8 KB |
| Peak RAM | 6.3-6.8 MB | 5.6-6.6 MB | 6.2-6.5 MB |
| 4 spp, 1 thread/worker | 2.95-3.55 s | 3.04-3.60 s | 3.68-3.82 s |
| 4 spp, 16 | 0.42-0.67 s | 0.68-0.70 s | 0.39-0.64 s |
| 64 spp, 16 | 7.04-8.39 s | 9.19-10.51 s | 7.55-7.85 s |

The ranges are two runs of `bench.sh`. This machine is noisy (up to 30% between
runs), so the time gaps are not settled yet. What holds: the runtime adds under
100 bytes of code, tracing adds 4 KB of code plus a 768 KB trace buffer (32768
events) that only takes RAM as it fills, and RAM stays where raytracing-c's is.
A full run at 4 spp makes about 5,500 events.
