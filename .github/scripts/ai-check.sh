#!/usr/bin/env bash
# Build check for AI-generated changes (used by Aider as --test-cmd in
# .github/workflows/aider-gemini.yml). Prints ONLY the useful error lines so the
# model gets a short, precise error report. Exit code != 0 means "fix it".
#   HOST_TESTS_CMD   host-side configure/build/test command (set per repo below)
#   AI_CHECK_IMAGE   docker image with the BB10 toolchain + lrelease (built by the workflow);
#                    when unset, the .bar build is skipped.
set -u
: "${HOST_TESTS_CMD:=bash .github/scripts/host-tests.sh}"
cd "$(git rev-parse --show-toplevel)"
fail=0
log=$(mktemp)

section() { printf '\n=== %s ===\n' "$1"; }
errors() {  # print the interesting lines of a build log
  grep -nE '(error|Error|ERROR|undefined reference|No such file|cannot find|not declared|has no member|fatal)' "$1" \
    | grep -vE 'warning|-Werror=|Werror ' | head -40
  echo '--- last lines ---'
  tail -n 15 "$1"
}

section "Lint"
bad=$(git ls-files -co --exclude-standard -- '*.qml' | grep -v '^app/assets/' || true)
if [ -n "$bad" ]; then
  echo "ERROR: QML files must live in app/assets/ (use ComponentDefinition source \"asset:///Name.qml\"): $bad"
  fail=1
fi
badsrc=$(grep -nE 'source:\s*"[^"]*\.qml"' app/assets/*.qml 2>/dev/null | grep -v 'asset:///' || true)
if [ -n "$badsrc" ]; then
  echo "ERROR: QML sources must use the asset:/// prefix:"; echo "$badsrc"; fail=1
fi
bash .github/scripts/qml-lint.sh || fail=1
[ "$fail" -eq 0 ] && echo "ok"

section "Host tests"
if bash -c "$HOST_TESTS_CMD" >"$log" 2>&1; then echo "ok"; else echo "FAILED"; errors "$log"; fail=1; fi

section "BB10 build (compile only; CI packages with the 10.3.1 SDK)"
if [ -z "${AI_CHECK_IMAGE:-}" ]; then
  echo "skipped (AI_CHECK_IMAGE not set)"
else
  rm -rf app/build
  bash .github/scripts/fetch-mbedtls.sh >/dev/null 2>&1 || true
  if docker run --rm -v "$PWD":/src -w /src -e BB10_CONFIGURATION=Device-CMake \
       "$AI_CHECK_IMAGE" bb10-build --compile-only app >"$log" 2>&1; then
    echo "ok"
  else
    echo "FAILED"; errors "$log"; fail=1
  fi
  # the container runs as root; give the files back to the runner user
  docker run --rm -v "$PWD":/src "$AI_CHECK_IMAGE" chown -R "$(id -u):$(id -g)" /src/app >/dev/null 2>&1 || true
fi

rm -f "$log"
exit "$fail"
