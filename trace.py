#!/usr/bin/env python3
"""Reads trace.bin, written by ./ray built with TRACE on.

  trace.py perfetto [trace.bin] [trace.json]   timeline for ui.perfetto.dev
  trace.py check [trace.bin]                   checks the expected behaviour
"""
import json
import struct
import sys
from collections import Counter, defaultdict

EV_SEND, EV_BEGIN, EV_END = 0, 1, 2
ROWS = 600  # H in render.h


# Reading
# -------

def read_trace(path):
    data = open(path, "rb").read()
    if data[:4] != b"ATR1":
        sys.exit(f"{path}: not a trace")
    pos = 4

    def u32():
        nonlocal pos
        (v,) = struct.unpack_from("<I", data, pos)
        pos += 4
        return v

    def name(size):
        nonlocal pos
        s = data[pos:pos + size].split(b"\0")[0].decode()
        pos += size
        return s

    nodes = []
    for _ in range(u32()):
        role = u32()
        nodes.append((name(32), role))
    sigs = [name(16) for _ in range(u32())]
    events = []
    for _ in range(u32()):
        ns, mid, arg, node, peer, sig, kind, _pad = struct.unpack_from("<QIIHHHBB", data, pos)
        pos += 24
        events.append(dict(ns=ns, id=mid, arg=arg, node=node, peer=peer, sig=sig, kind=kind))
    events.sort(key=lambda e: e["ns"])
    return nodes, sigs, events


# Perfetto
# --------

def to_perfetto(nodes, sigs, events):
    t0 = events[0]["ns"]
    us = lambda e: (e["ns"] - t0) / 1000
    out = [
        {"ph": "M", "name": "thread_name", "pid": 1, "tid": i, "args": {"name": n}}
        for i, (n, _) in enumerate(nodes)
    ]
    begins = {}
    for e in events:
        label = sigs[e["sig"]] + (f" {e['arg']}" if sigs[e["sig"]] in ("ROW", "DONE") else "")
        if e["kind"] == EV_BEGIN:
            begins[(e["node"], e["id"])] = e
        elif e["kind"] == EV_END:
            b = begins.pop((e["node"], e["id"]))
            out.append({"ph": "X", "name": label, "pid": 1, "tid": e["node"], "ts": us(b),
                        "dur": us(e) - us(b), "args": {"from": nodes[e["peer"]][0]}})
        if sigs[e["sig"]] == "START":
            continue
        # an arrow from the send to the start of its handling
        if e["kind"] == EV_SEND:
            out.append({"ph": "s", "name": label, "cat": "msg", "id": e["id"], "pid": 1,
                        "tid": e["node"], "ts": us(e)})
        elif e["kind"] == EV_BEGIN:
            out.append({"ph": "f", "bp": "e", "name": label, "cat": "msg", "id": e["id"], "pid": 1,
                        "tid": e["node"], "ts": us(e)})
    return {"traceEvents": out, "displayTimeUnit": "ms"}


# Checks
# ------

def check(nodes, sigs, events):
    """The behaviour main.c promises, as a list of failures (empty: all good)."""
    sig = {s: i for i, s in enumerate(sigs)}
    role_of = lambda n: nodes[n][1]
    workers = [i for i, (n, _) in enumerate(nodes) if n.startswith("worker")]
    sends = [e for e in events if e["kind"] == EV_SEND]
    begins = Counter(e["id"] for e in events if e["kind"] == EV_BEGIN)
    fails = []

    lost = [e["id"] for e in sends if begins[e["id"]] != 1]
    if lost:
        fails.append(f"{len(lost)} messages not handled exactly once")

    rows = Counter(e["arg"] for e in sends if e["sig"] == sig["ROW"])
    done = Counter(e["arg"] for e in sends if e["sig"] == sig["DONE"])
    every = Counter(range(ROWS))
    if rows != every:
        fails.append("ROW not sent exactly once per row")
    if done != every:
        fails.append("DONE not sent exactly once per row")

    stops = Counter(e["peer"] for e in sends if e["sig"] == sig["STOP"])
    if stops != Counter(workers):
        fails.append("STOP not sent exactly once to each worker")

    frame = [e for e in sends if e["sig"] == sig["FRAME"]]
    last_done = max(e["ns"] for e in events if e["kind"] == EV_BEGIN and e["sig"] == sig["DONE"])
    if len(frame) != 1 or frame[0]["ns"] < last_done:
        fails.append("FRAME not sent once, after the last DONE was handled")

    # a worker renders one row at a time: no ROW handled before its DONE is out
    busy = defaultdict(lambda: None)
    for e in events:
        if e["node"] in workers and e["kind"] == EV_BEGIN and e["sig"] == sig["ROW"]:
            if busy[e["node"]] is not None:
                fails.append(f"{nodes[e['node']][0]} got row {e['arg']} before finishing {busy[e['node']]}")
            busy[e["node"]] = e["arg"]
        if e["node"] in workers and e["kind"] == EV_SEND and e["sig"] == sig["DONE"]:
            busy[e["node"]] = None
    return fails


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    path = sys.argv[2] if len(sys.argv) > 2 else "trace.bin"
    nodes, sigs, events = read_trace(path)
    if cmd == "perfetto":
        out = sys.argv[3] if len(sys.argv) > 3 else "trace.json"
        json.dump(to_perfetto(nodes, sigs, events), open(out, "w"))
        print(f"wrote {out}: open it at https://ui.perfetto.dev")
    elif cmd == "check":
        fails = check(nodes, sigs, events)
        for f in fails:
            print("FAIL", f)
        print("ok   trace" if not fails else "")
        sys.exit(1 if fails else 0)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
