#!/usr/bin/env bash
# Builds and checks, on Linux:
#   - the mailbox (test_mailbox.c);
#   - ray.tga byte-identical to raytracing-c's, at 1 and 4 samples per pixel,
#     on 1 worker and on all;
#   - the trace of each run against the expected behaviour (trace.py check).
set -euo pipefail
cd "$(dirname "$0")"
${CC:-gcc} -O2 test_mailbox.c -o test_mailbox -lpthread
${CC:-gcc} -O3 -march=native -ffp-contract=off -Wall -Wextra main.c actor.c -o ray -lm -lpthread

fail=0
./test_mailbox || fail=1

expect() {
  local got
  got=$(sha256sum ray.tga | cut -d' ' -f1)
  if [[ $got == "$1" ]]; then echo "ok   $2"; else echo "FAIL $2"; fail=1; fi
  python3 trace.py check || fail=1
}

./ray 1 --workers 1 >/dev/null
expect b5fac3add377b40d3be30b5faf42446996ad6ff0e6438455323400c991cae5fe "1 spp, 1 worker"
./ray 4 >/dev/null
expect 0ebc7bc784ecd46fd0034b1fb26c51fc1842aa085eab967d6a8e06fef7d37f00 "4 spp, all workers"
exit $fail
