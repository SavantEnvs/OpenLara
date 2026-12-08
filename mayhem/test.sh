#!/usr/bin/env bash
# mayhem/test.sh — run OpenLara's known-answer decoder tests (built by mayhem/build.sh from
# mayhem/tests/ol_selftest.cpp with normal flags). OpenLara ships no test suite of its own; these
# decode the glyph sheets in src/lang (PNG, BMP) and synthetic PCM WAVs through the engine's own
# Texture::Load / Sound::play+fill and compare the decoded pixels and mixer output with recorded
# values. Each "PASS"/"FAIL" line is one test.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${MAYHEM_JOBS:=$(nproc)}"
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

EXPECTED=10   # checks in ol_selftest.cpp; fewer PASS lines than this is a failure
runner="$SRC/mayhem/obj/ol_selftest"
if [ ! -x "$runner" ]; then
  echo "test runner $runner missing: run mayhem/build.sh first" >&2
  emit_ctrf "ol_selftest" 0 "$EXPECTED"
  exit 1
fi

out="$("$runner" 2>&1)"; rc=$?
echo "$out"
passed=$(grep -c '^PASS ' <<<"$out" || true)
failed=$(grep -c '^FAIL ' <<<"$out" || true)
grep -q '^DONE failures=0$' <<<"$out" || failed=$(( failed > 0 ? failed : 1 ))
missing=$(( EXPECTED - passed - failed ))
[ "$missing" -gt 0 ] && failed=$(( failed + missing ))
[ "$rc" -ne 0 ] && [ "$failed" -eq 0 ] && failed=1
emit_ctrf "ol_selftest" "$passed" "$failed"
