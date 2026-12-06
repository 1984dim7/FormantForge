#!/usr/bin/env bash
# Round trip: site-worker signs, the plugin's LicenseVerify.cpp checks.
# macOS builds the verifier here. Elsewhere (Windows CI) build it with the CMakeLists.txt next to this
# script and pass it in: VERIFY_BIN=<path to verify(.exe)> bash run.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$(mktemp -d)"; trap 'rm -rf "$OUT"' EXIT
if [[ -n "${VERIFY_BIN:-}" ]]; then
  VERIFY="$VERIFY_BIN"
else
  clang++ -std=c++20 -Wall -Wextra -Werror -O1 "$HERE/verify_main.cpp" "$HERE/../../../packages/plugin-juce/src/LicenseVerify.cpp" \
    -framework Security -framework CoreFoundation -o "$OUT/verify"
  VERIFY="$OUT/verify"
fi
node "$HERE/make_keys.mjs" > "$OUT/keys.json"
get() { node -e 'const k=JSON.parse(require("fs").readFileSync(process.argv[1]));const v=k[process.argv[2]];console.log(Array.isArray(v)?v.join("\n"):v)' "$OUT/keys.json" "$1"; }
PUB="$(get pubA)"; fail=0
expect() { # name want_exit key
  set +e; out="$("$VERIFY" "$PUB" "$3")"; code=$?; set -e
  if [[ "$code" == "$2" ]]; then echo "ok   $1: $out"; else echo "FAIL $1 (exit $code): $out"; fail=1; fi
}
expect "valid key"            0 "$(get good)"
expect "key with line breaks" 0 "$(get wrapped)"
expect "edited email"         1 "$(get forged)"
expect "signed by other key"  1 "$(get otherKey)"
expect "garbage"              1 "FF1-hello.world"
expect "not a key"            1 "LS-1234-5678"
n=0; while IFS= read -r k; do "$VERIFY" "$PUB" "$k" >/dev/null || { echo "FAIL batch key $n"; fail=1; }; n=$((n+1)); done < <(get many)
echo "ok   $n more valid keys (covers r/s with leading zero bytes and high bits)"
node "$HERE/worker_test.mjs" || fail=1
node --no-warnings "$HERE/stats_test.mjs" || fail=1
exit $fail
