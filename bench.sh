#!/usr/bin/env bash
# Time, peak RAM and stripped binary size, against raytracing-c (next to this
# repo, in ../raytracing-c). Median of 3 runs. Linux only (/usr/bin/time).
set -euo pipefail
cd "$(dirname "$0")"
flags="-O3 -march=native -ffp-contract=off"
gcc $flags main.c actor.c -o /tmp/ray-trace -lm -lpthread
gcc $flags -DTRACE=0 main.c actor.c -o /tmp/ray-notrace -lm -lpthread
gcc $flags -fopenmp ../raytracing-c/main.c -o /tmp/ray-c -lm

size() { strip -o /tmp/stripped "$1"; stat -c %s /tmp/stripped; }

# prints "<median seconds> <max KB>" for a command
measure() {
  local dir; dir=$(mktemp -d)
  for _ in 1 2 3; do
    ( cd "$dir" && /usr/bin/time -f '%e %M' "$@" >/dev/null ) 2>>"$dir/t"
  done
  sort -n "$dir/t" | sed -n 2p
  rm -r "$dir"
}

printf '%-12s %8s\n' build "binary"
for b in c notrace trace; do printf '%-12s %7s B\n' "$b" "$(size /tmp/ray-$b)"; done
echo
printf '%-26s %-12s %s\n' run build "seconds KB"
for args in "4 1" "4 16" "64 16"; do
  set -- $args
  printf '%-26s %-12s %s\n' "$1 spp, $2 threads" c "$(measure /tmp/ray-c "$1" --threads "$2")"
  for b in notrace trace; do
    printf '%-26s %-12s %s\n' "$1 spp, $2 workers" "$b" "$(measure /tmp/ray-$b "$1" --workers "$2")"
  done
done
