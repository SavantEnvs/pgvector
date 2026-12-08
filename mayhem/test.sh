#!/usr/bin/env bash
#
# mayhem/test.sh — upstream's functional tests for pgvector, plus known-answer checks.
#
#  1. upstream's regression suite (`make installcheck`: test/sql vs test/expected) against a
#     throwaway PostgreSQL 17 cluster started here (initdb into a temp dir, Unix socket only), with
#     the vector.so that mayhem/build.sh built and installed (PGXS, all of upstream's OBJS);
#  2. upstream's TAP suite (`make prove_installcheck`, test/t/*.pl; each test makes its own cluster);
#  3. extra known-answer cases: /mayhem/pgv_selftest (the fuzz targets' type sources + backend shim,
#     normal flags) compared to the values upstream's test/expected/*.out record.
# The CTRF counts are the regression tests, TAP test files and known-answer cases together.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SRC:=/mayhem}"
cd "$SRC"

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

ST="$SRC/pgv_selftest"
if [ ! -x "$ST" ]; then
  echo "pgv_selftest missing — run mayhem/build.sh first" >&2
  emit_ctrf "pgv-known-answer" 0 1
  exit 1
fi

passed=0 failed=0
# check <expected stdout | ERROR> <pgv_selftest args...>
check() {
  local want="$1" got rc; shift
  got="$("$ST" "$@" 2>/dev/null)"; rc=$?
  if [ "$want" = ERROR ]; then
    [ $rc -eq 1 ] && [ -z "$got" ] && { passed=$((passed+1)); return; }
  else
    [ $rc -eq 0 ] && [ "$got" = "$want" ] && { passed=$((passed+1)); return; }
  fi
  failed=$((failed+1))
  echo "FAIL: pgv_selftest $* -> rc=$rc '$got' (want '$want')" >&2
}

# vector text I/O (test/expected/vector_type.out, input.out)
check '[1,2,3]'            in vector '[1,2,3]'
check '[-1,-2,-3]'         in vector '[-1,-2,-3]'
check '[1,2,3]'            in vector ' [ 1,  2 ,    3  ] '
check '[1.23456]'          in vector '[1.23456]'
check '[1.5,2.25e+10,-3]'  in vector '[1.5, 2.25e10 ,-3]'
check '[0.0001,123456,1.234567e+06,1e+06,100000,-0.5]' in vector '[1e-4,123456,1234567,1e6,1e5,-0.5]'
check '[1.2345679e+08,1e-05]' in vector '[123456789,0.00001]'
check '[1e-37]'            in vector '[1e-37]'
check ERROR                in vector '[hello,1]'
check ERROR                in vector '[NaN,1]'
check ERROR                in vector '[Infinity,1]'
check ERROR                in vector '[4e38,1]'
check ERROR                in vector '[1,2,3'
check ERROR                in vector '[1,2,3]9'
check ERROR                in vector '1,2,3'
check ERROR                in vector ''
check ERROR                in vector '['
check ERROR                in vector '[,'
check ERROR                in vector '[]'
check ERROR                in vector '[1,]'
check ERROR                in vector '[1a]'
check '[1,2,3]'            in vector '[1,2,3]' 3
check ERROR                in vector '[1,2]' 3
check '[1,2,3]'            recv vector '[1,2,3]'
# halfvec
check '[1,2,3]'            in halfvec '[1,2,3]'
check '[1.5,-2,0.33325195]' in halfvec '[1.5,-2,0.3333]'
check '[65504]'            in halfvec '[65504]'
check ERROR                in halfvec '[65520]'
check ERROR                in halfvec '[1e-8,]'
check ERROR                in halfvec '[NaN]'
check '[1,2,3]'            recv halfvec '[1,2,3]'
# sparsevec (test/expected/sparsevec.out)
check '{1:1.5,3:2}/5'      in sparsevec '{1:1.5,3:2}/5'
check '{1:-2,3:-4}/5'      in sparsevec '{1:-2,3:-4}/5'
check '{}/1'               in sparsevec '{}/1'
check '{3:2}/5'            in sparsevec '{1:0,3:2}/5'
check ERROR                in sparsevec '{1:1,1:2}/5'
check '{1:2,2:1}/5'        in sparsevec '{2:1,1:2}/5'
check ERROR                in sparsevec '{1:1}/0'
check ERROR                in sparsevec '{0:1}/5'
check ERROR                in sparsevec '{6:1}/5'
check ERROR                in sparsevec '{1:1}'
check ERROR                in sparsevec '{1:1}/5x'
check ERROR                in sparsevec '{1:1,}/5'
check '{}/1000000000'      in sparsevec '{}/1000000000'
check ERROR                in sparsevec '{}/1000000001'
check '{1:1.5,3:2}/5'      recv sparsevec '{1:1.5,3:2}/5'
# functions and operators (test/expected/functions.out, operators.out)
check '5'                  fn l2_distance vector '[0,0]' '[3,4]'
check '0'                  fn l2_distance vector '[1,2]' '[1,2]'
check ERROR                fn l2_distance vector '[0,0]' '[0,1,2]'
check '32'                 fn inner_product vector '[1,2,3]' '[4,5,6]'
check '1'                  fn cosine_distance vector '[1,0]' '[0,1]'
check '2'                  fn cosine_distance vector '[1,1]' '[-1,-1]'
check '7'                  fn l1_distance vector '[0,0]' '[3,4]'
check '5'                  fn vector_norm vector '[3,4]'
check '3'                  fn vector_dims vector '[1,2,3]'
check '[5,7,9]'            fn add vector '[1,2,3]' '[4,5,6]'
check '[-3,-3,-3]'         fn sub vector '[1,2,3]' '[4,5,6]'
check '[4,10,18]'          fn mul vector '[1,2,3]' '[4,5,6]'
check ERROR                fn add vector '[3e38]' '[3e38]'
check '[1,2,3,4,5]'        fn concat vector '[1,2,3]' '[4,5]'
check '[0.6,0.8]'          fn l2_normalize vector '[3,4]'
check '-1'                 fn cmp vector '[1,2]' '[1,3]'
check '1'                  fn cmp vector '[1,2,3]' '[1,2]'
check '5'                  fn l2_distance halfvec '[0,0]' '[3,4]'
check '32'                 fn inner_product halfvec '[1,2,3]' '[4,5,6]'
check '7'                  fn l1_distance halfvec '[0,0]' '[3,4]'
check '[5,7,9]'            fn add halfvec '[1,2,3]' '[4,5,6]'
check '[1,2,3]'            fn concat halfvec '[1,2]' '[3]'
check '5'                  fn l2_distance sparsevec '{}/2' '{1:3,2:4}/2'
check '18'                 fn inner_product sparsevec '{1:1,2:2,3:3}/3' '{2:3,3:4}/3'
check '7'                  fn l1_distance sparsevec '{}/2' '{1:3,2:4}/2'
check '5'                  fn l2_norm sparsevec '{1:3,2:4}/2'
check '{1:0.6,2:0.8}/2'    fn l2_normalize sparsevec '{1:3,2:4}/2'
check ERROR                fn l2_distance sparsevec '{}/2' '{}/3'

ka_passed=$passed ka_failed=$failed
echo "known-answer: $ka_passed passed, $ka_failed failed"

# --- upstream's suites against a throwaway PostgreSQL 17 cluster ------------------------------
BINDIR="$(pg_config --bindir)"
if [ ! -x "$BINDIR/initdb" ] || [ ! -f "$(pg_config --pkglibdir)/vector.so" ]; then
  echo "PostgreSQL 17 server or installed vector.so missing — run mayhem/build.sh first" >&2
  emit_ctrf "pg_regress+prove" "$ka_passed" "$((ka_failed + 1))"
  exit 1
fi
export PATH="$BINDIR:$PATH"
PGTMP="$(mktemp -d "${TMPDIR:-/tmp}/pgvector-test.XXXXXX")"
cleanup() { pg_ctl -D "$PGTMP/data" -m immediate stop >/dev/null 2>&1; rm -rf "$PGTMP"; }
trap cleanup EXIT
initdb -D "$PGTMP/data" -U postgres -A trust --no-sync >"$PGTMP/initdb.log" 2>&1 \
  || { cat "$PGTMP/initdb.log" >&2; emit_ctrf "pg_regress+prove" "$ka_passed" "$((ka_failed + 1))"; exit 1; }
pg_ctl -D "$PGTMP/data" -l "$PGTMP/server.log" -w \
  -o "-k $PGTMP -c listen_addresses='' -c fsync=off" start >/dev/null \
  || { cat "$PGTMP/server.log" >&2; emit_ctrf "pg_regress+prove" "$ka_passed" "$((ka_failed + 1))"; exit 1; }
export PGHOST="$PGTMP" PGUSER=postgres PGPORT=5432

# pg_regress prints one "ok N - name" / "not ok N - name" line per test.
make installcheck >"$PGTMP/regress.log" 2>&1; regress_rc=$?
cat "$PGTMP/regress.log"
r_passed=$(grep -cE '^ok [0-9]+ ' "$PGTMP/regress.log")
r_failed=$(grep -cE '^not ok [0-9]+ ' "$PGTMP/regress.log")
if [ "$regress_rc" -ne 0 ] && [ "$r_failed" -eq 0 ]; then r_failed=1; fi
[ "$r_failed" -eq 0 ] || cat regression.diffs >&2 2>/dev/null

# prove prints one "test/t/NAME.pl .. ok" line per passing test file.
make prove_installcheck >"$PGTMP/prove.log" 2>&1; prove_rc=$?
cat "$PGTMP/prove.log"
t_total=$(find test/t -name '*.pl' | wc -l)
t_passed=$(grep -cE '^test/t/[^ ]+\.pl \.+ ok' "$PGTMP/prove.log")
t_failed=$(( t_total - t_passed ))
if [ "$prove_rc" -ne 0 ] && [ "$t_failed" -eq 0 ]; then t_failed=1; fi

echo "regression: $r_passed passed, $r_failed failed; TAP files: $t_passed passed, $t_failed failed"
emit_ctrf "pg_regress+prove" "$((r_passed + t_passed + ka_passed))" "$((r_failed + t_failed + ka_failed))"
