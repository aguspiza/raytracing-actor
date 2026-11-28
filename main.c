// raytracing-c's raytracer as nodes that only talk by messages.
//
//   gcc -O2 -march=native -ffp-contract=off main.c actor.c -o ray -lm -lpthread
//   ./ray [samples] [--workers n] [--graph]
//
// worker  -READY-> scheduler   "give me a row"
// scheduler -ROW y-> worker    the worker renders row y into the image
// scheduler -STOP-> worker     no rows left
// worker  -DONE y-> collector  row y is in the image
// collector -FRAME-> writer    every row is in: write ray.tga
//
// The image is the one shared buffer: a ROW y message hands row y to one
// worker, its DONE y hands it on to the collector, and the writer reads it
// only after FRAME. No two nodes own the same row at the same time.

#include <unistd.h>

#include "actor.h"
#include "render.h"

enum { SCHEDULER, WORKER, COLLECTOR, WRITER };                 // roles
enum { START = SIG_START, READY, ROW, STOP, DONE, FRAME, NSIGS }; // signals

static const char *const role_names[] = {"scheduler", "worker", "collector", "writer"};
static const char *const sig_names[] = {"START", "READY", "ROW", "STOP", "DONE", "FRAME"};
static const Edge edges[] = {
    {WORKER, SCHEDULER, READY}, {SCHEDULER, WORKER, ROW},  {SCHEDULER, WORKER, STOP},
    {WORKER, COLLECTOR, DONE},  {COLLECTOR, WRITER, FRAME},
};
static const Topology topology = {role_names, sig_names, NSIGS, edges, sizeof edges / sizeof *edges};

// read-only once the nodes run
static int scheduler, collector, writer, workers, ns;
static Cam cam;
static uint8_t img[W * H * 3];

// Nodes
// -----

static int scheduler_node(int self, Msg m) {
    static int next_row, stopped;
    if (m.sig != READY) return 0;
    if (next_row < H) {
        actor_send(self, m.from, ROW, (uint32_t)next_row++);
        return 0;
    }
    actor_send(self, m.from, STOP, 0);
    return ++stopped == workers;
}

static int worker_node(int self, Msg m) {
    switch (m.sig) {
    case START:
        actor_send(self, scheduler, READY, 0);
        return 0;
    case ROW:
        render_row(&cam, (int)m.arg, ns, img + m.arg * W * 3);
        actor_send(self, collector, DONE, m.arg);
        actor_send(self, scheduler, READY, 0);
        return 0;
    case STOP:
        return 1;
    }
    return 0;
}

static int collector_node(int self, Msg m) {
    static int rows;
    if (m.sig != DONE || ++rows < H) return 0;
    actor_send(self, writer, FRAME, 0);
    return 1;
}

static int writer_node(int self, Msg m) {
    (void)self;
    if (m.sig != FRAME) return 0;
    write_tga(img);
    return 1;
}

// Main
// ----

int main(int argc, char **argv) {
    ns = 64;
    workers = (int)sysconf(_SC_NPROCESSORS_ONLN);
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--graph") == 0) {
            actor_print_mermaid(&topology);
            return 0;
        } else if (strcmp(argv[i], "--workers") == 0 && i + 1 < argc) {
            int k = atoi(argv[++i]);
            if (k > 0) workers = k;
        } else {
            int k = atoi(argv[i]);
            if (k > 0) ns = k;
        }
    }
    if (workers > MAX_NODES - 3) workers = MAX_NODES - 3;
    printf("rendering %dx%d at %d samples per pixel, %d workers\n", W, H, ns, workers);
    build_scene();
    cam = new_cam(vec(-1.0f, 1.0f, 18.0f), vec(0.0f, 1.0f, -1.0f));

    actor_init(&topology);
    scheduler = actor_add("scheduler", SCHEDULER, scheduler_node);
    collector = actor_add("collector", COLLECTOR, collector_node);
    writer = actor_add("writer", WRITER, writer_node);
    static char names[MAX_NODES][20];
    for (int i = 0; i < workers; i++) {
        snprintf(names[i], sizeof names[i], "worker %d", i);
        actor_add(names[i], WORKER, worker_node);
    }
    actor_run();
    return 0;
}
