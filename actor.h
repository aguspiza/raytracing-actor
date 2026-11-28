// A minimal actor runtime: nodes, each with a fixed-size mailbox and its own
// thread, that only talk by sending small messages. No heap: every buffer is
// static, sized by MAX_NODES and MAILBOX.
//
// The topology (which role sends which signal to which role) is declared as
// const tables. It is printed as Mermaid by actor_print_mermaid, and with
// TRACE on a send that is not in it aborts the program. With TRACE on, every
// send and every handled message is also recorded and written to trace.bin.
#pragma once

#include <stdint.h>

#ifndef TRACE
#define TRACE 1
#endif

enum { MAX_NODES = 40, MAILBOX = 64 }; // MAILBOX: a power of two

enum { SIG_START = 0 }; // sent by the runtime to every node before it runs

typedef struct {
    uint16_t sig;
    uint16_t from;
    uint32_t arg;
    uint32_t id; // unique per message: links a send to its receive in the trace
} Msg;

// A node's behaviour: handles one message, returns 1 when the node is done.
typedef int (*Behaviour)(int self, Msg m);

typedef struct {
    uint8_t from, to; // roles
    uint16_t sig;
} Edge;

typedef struct {
    const char *const *roles; // role names, by role
    const char *const *sigs;  // signal names, by signal; sigs[0] is START
    int nsigs;
    const Edge *edges;
    int nedges;
} Topology;

void actor_init(const Topology *t);
// node ids go 0, 1, 2.. in the order added
int actor_add(const char *name, int role, Behaviour b);
void actor_send(int from, int to, uint16_t sig, uint32_t arg);
// sends START to every node, runs each on its own thread until done
void actor_run(void);
void actor_print_mermaid(const Topology *t);
