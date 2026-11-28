#include "actor.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

// Mailbox
// -------
// A ring buffer for many senders and one receiver. A send to a full mailbox
// waits: that is the backpressure.

typedef struct {
    Msg buf[MAILBOX];
    unsigned head, tail; // head: next to read, tail: next to write
    pthread_mutex_t lock;
    pthread_cond_t not_empty, not_full;
} Mailbox;

static void mb_init(Mailbox *q) {
    q->head = q->tail = 0;
    pthread_mutex_init(&q->lock, NULL);
    pthread_cond_init(&q->not_empty, NULL);
    pthread_cond_init(&q->not_full, NULL);
}

static void mb_put(Mailbox *q, Msg m) {
    pthread_mutex_lock(&q->lock);
    while (q->tail - q->head == MAILBOX) pthread_cond_wait(&q->not_full, &q->lock);
    q->buf[q->tail++ % MAILBOX] = m;
    pthread_cond_signal(&q->not_empty);
    pthread_mutex_unlock(&q->lock);
}

static Msg mb_take(Mailbox *q) {
    pthread_mutex_lock(&q->lock);
    while (q->tail == q->head) pthread_cond_wait(&q->not_empty, &q->lock);
    Msg m = q->buf[q->head++ % MAILBOX];
    pthread_cond_signal(&q->not_full);
    pthread_mutex_unlock(&q->lock);
    return m;
}

// Nodes
// -----

typedef struct {
    const char *name;
    int role;
    Behaviour behave;
    Mailbox mailbox;
    pthread_t thread;
} Node;

static Node nodes[MAX_NODES];
static int nnodes;
static const Topology *topo;
static atomic_uint next_id;

// Trace
// -----
// Fixed-size records in one static buffer, written to trace.bin at the end.
// Layout (little endian): "ATR1", node count, then per node its role and a
// 32-byte name; signal count and 16-byte names; record count and records.

#if TRACE
enum { TRACE_CAP = 1 << 15 };
enum { EV_SEND = 0, EV_BEGIN = 1, EV_END = 2 };

typedef struct {
    uint64_t ns;
    uint32_t id, arg;
    uint16_t node, peer, sig;
    uint8_t kind, pad;
} Event; // 24 bytes

static Event events[TRACE_CAP];
static atomic_uint nevents;

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

static void record(int kind, int node, int peer, Msg m) {
    unsigned i = atomic_fetch_add(&nevents, 1);
    if (i < TRACE_CAP)
        events[i] = (Event){now_ns(), m.id, m.arg, (uint16_t)node, (uint16_t)peer, m.sig, (uint8_t)kind, 0};
}

static int edge_declared(int from, int to, uint16_t sig) {
    for (int i = 0; i < topo->nedges; i++) {
        const Edge *e = &topo->edges[i];
        if (e->from == nodes[from].role && e->to == nodes[to].role && e->sig == sig) return 1;
    }
    return 0;
}

static void write_trace(void) {
    unsigned n = atomic_load(&nevents);
    if (n > TRACE_CAP) {
        fprintf(stderr, "trace full: kept %d of %u events\n", TRACE_CAP, n);
        n = TRACE_CAP;
    }
    FILE *f = fopen("trace.bin", "wb");
    if (!f) {
        fprintf(stderr, "cannot write trace.bin\n");
        exit(1);
    }
    fwrite("ATR1", 1, 4, f);
    uint32_t k = (uint32_t)nnodes;
    fwrite(&k, 4, 1, f);
    for (int i = 0; i < nnodes; i++) {
        char name[32] = {0};
        snprintf(name, sizeof name, "%s", nodes[i].name);
        uint32_t role = (uint32_t)nodes[i].role;
        fwrite(&role, 4, 1, f);
        fwrite(name, 1, sizeof name, f);
    }
    k = (uint32_t)topo->nsigs;
    fwrite(&k, 4, 1, f);
    for (int i = 0; i < topo->nsigs; i++) {
        char name[16] = {0};
        snprintf(name, sizeof name, "%s", topo->sigs[i]);
        fwrite(name, 1, sizeof name, f);
    }
    fwrite(&n, 4, 1, f);
    fwrite(events, sizeof(Event), n, f);
    fclose(f);
    printf("wrote trace.bin (%u events)\n", n);
}
#endif

// Runtime
// -------

void actor_init(const Topology *t) { topo = t; }

int actor_add(const char *name, int role, Behaviour b) {
    if (nnodes == MAX_NODES) {
        fprintf(stderr, "more than %d nodes\n", MAX_NODES);
        exit(1);
    }
    Node *n = &nodes[nnodes];
    n->name = name;
    n->role = role;
    n->behave = b;
    mb_init(&n->mailbox);
    return nnodes++;
}

void actor_send(int from, int to, uint16_t sig, uint32_t arg) {
    Msg m = {sig, (uint16_t)from, arg, atomic_fetch_add(&next_id, 1)};
#if TRACE
    if (sig != SIG_START && !edge_declared(from, to, sig)) {
        fprintf(stderr, "undeclared send: %s -%s-> %s\n", nodes[from].name, topo->sigs[sig], nodes[to].name);
        abort();
    }
    record(EV_SEND, from, to, m);
#endif
    mb_put(&nodes[to].mailbox, m);
}

static void *node_loop(void *arg) {
    int self = (int)(intptr_t)arg;
    Node *n = &nodes[self];
    for (int done = 0; !done;) {
        Msg m = mb_take(&n->mailbox);
#if TRACE
        record(EV_BEGIN, self, m.from, m);
#endif
        done = n->behave(self, m);
#if TRACE
        record(EV_END, self, m.from, m);
#endif
    }
    return NULL;
}

void actor_run(void) {
    for (int i = 0; i < nnodes; i++) actor_send(i, i, SIG_START, 0);
    for (int i = 0; i < nnodes; i++) pthread_create(&nodes[i].thread, NULL, node_loop, (void *)(intptr_t)i);
    for (int i = 0; i < nnodes; i++) pthread_join(nodes[i].thread, NULL);
#if TRACE
    write_trace();
#endif
}

void actor_print_mermaid(const Topology *t) {
    printf("flowchart LR\n");
    for (int i = 0; i < t->nedges; i++) {
        const Edge *e = &t->edges[i];
        printf("  %s -->|%s| %s\n", t->roles[e->from], t->sigs[e->sig], t->roles[e->to]);
    }
}
