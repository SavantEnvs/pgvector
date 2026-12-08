#!/usr/bin/env bash
#
# mayhem/build.sh — build the pgvector fuzz targets and the known-answer test runner.
#
# Upstream builds vector.so with PGXS against a PostgreSQL server; outside a server we compile the
# extension's type sources (src/vector.c, halfvec.c, sparsevec.c, bitvec.c and the *utils.c
# distance kernels) against the server headers (postgresql-server-dev-17, installed in the
# Dockerfile) and link them with a small backend shim (mayhem/harnesses/pg_shim.c) that provides
# palloc, ereport, StringInfo/pqformat, the array helpers and the fmgr call helpers. The drivers
# call the extension's exported SQL functions the way the executor does. The index access methods
# (hnsw*.c, ivf*.c) need a real backend (buffer manager, WAL, relcache) and are not linked.
#
#  * fuzz targets: AFL file-input targets (ereport(ERROR) ends the process, one input per exec),
#    built with afl-clang-fast + $SANITIZER_FLAGS + $DEBUG_FLAGS, the extension included.
#  * /mayhem/pgv_selftest: the same sources with normal flags, run by mayhem/test.sh.
#  * the real extension: upstream's PGXS `make && make install` (all of OBJS, hnsw*/ivf* included)
#    with upstream's normal flags, installed into PostgreSQL 17, which mayhem/test.sh starts to run
#    upstream's regression (test/sql) and TAP (test/t) suites.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}"
: "${AFL_CC:=afl-clang-fast}" ; : "${AFL_CXX:=afl-clang-fast++}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
export AFL_QUIET=1

cd "$SRC"
PGINC="$(pg_config --includedir-server)"
H="$SRC/mayhem/harnesses"
# PostgreSQL's own required code-generation flags (pg_config --cflags) for extension code.
PGFLAGS="-fwrapv -fno-strict-aliasing -fexcess-precision=standard -Wno-ignored-attributes"
INC="-I$PGINC -I$SRC/src -I$H"
PGV_SRCS="vector halfvec sparsevec bitvec bitutils halfutils sparseutils vecutils"
TARGETS="fuzz_vector_in fuzz_halfvec_in fuzz_sparsevec_in fuzz_vector_recv fuzz_halfvec_recv
  fuzz_sparsevec_recv fuzz_vector_ops fuzz_array_to_vector"

# --- 1) fuzz build: project + shim + harnesses, AFL-instrumented and sanitized ---------------
F="$SRC/mayhem/build/fuzz"
mkdir -p "$F"
# shellcheck disable=SC2086
{
  for s in $PGV_SRCS; do
    $AFL_CC $SANITIZER_FLAGS $DEBUG_FLAGS -O1 $PGFLAGS $INC -w -c "src/$s.c" -o "$F/$s.o"
  done
  $AFL_CC $SANITIZER_FLAGS $DEBUG_FLAGS -O1 $PGFLAGS $INC -c "$H/pg_shim.c" -o "$F/pg_shim.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$F/lsan_off.o"
  OBJS=""
  for s in $PGV_SRCS pg_shim lsan_off; do OBJS="$OBJS $F/$s.o"; done
  for t in $TARGETS; do
    $AFL_CC $SANITIZER_FLAGS $DEBUG_FLAGS -O1 $PGFLAGS $INC -c "$H/$t.c" -o "$F/$t.o"
    $AFL_CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$F/$t.o" $OBJS -lm -o "$SRC/$t"
  done
}

# --- 2) test build: same sources, normal flags (no sanitizers), the known-answer runner --------
T="$SRC/mayhem/build/test"
mkdir -p "$T"
# shellcheck disable=SC2086
{
  for s in $PGV_SRCS; do
    $CC -O2 $PGFLAGS $COVERAGE_FLAGS $INC -w -c "src/$s.c" -o "$T/$s.o"
  done
  $CC -O2 $PGFLAGS $COVERAGE_FLAGS $INC -c "$H/pg_shim.c" -o "$T/pg_shim.o"
  $CC -O2 $PGFLAGS $COVERAGE_FLAGS $INC -c "$H/pgv_selftest.c" -o "$T/pgv_selftest.o"
  TOBJS=""
  for s in $PGV_SRCS pg_shim pgv_selftest; do TOBJS="$TOBJS $T/$s.o"; done
  $CC $COVERAGE_FLAGS $TOBJS -lm -o "$SRC/pgv_selftest"
}
# --- 3) the real extension, upstream's PGXS build with its normal flags -----------------------
# In-tree outputs (src/*.o, vector.so, sql/vector--*.sql) are covered by upstream's .gitignore.
make -j"$MAYHEM_JOBS" COPT="$COVERAGE_FLAGS"
make install
echo "built:" $TARGETS pgv_selftest vector.so
