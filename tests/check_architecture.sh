#!/usr/bin/env bash
# Architecture tripwire: core/, ports/ and app/ may include the standard
# library and each other, nothing else. depthai is allowed in exactly one
# file. Fails the build's test step on any violation.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
rc=0

# Any include that is not <standard-header> (no dot, no slash) or "opalctl/...".
bad=$(grep -rnE '^\s*#\s*include' "$ROOT/core" "$ROOT/ports" "$ROOT/app" |
      grep -vE '#\s*include\s*<[a-z_]+>' |
      grep -vE '#\s*include\s*"opalctl/(core|ports|app)/' || true)
if [ -n "$bad" ]; then
  echo "inner layers include something outside the standard library:"
  echo "$bad"
  rc=1
fi

# core must not look outward, ports must not see app.
if grep -rnE '"opalctl/(ports|app|adapters)/' "$ROOT/core"; then echo "core depends outward"; rc=1; fi
if grep -rnE '"opalctl/(app|adapters)/' "$ROOT/ports"; then echo "ports depend outward"; rc=1; fi
if grep -rnE '"opalctl/adapters/' "$ROOT/app"; then echo "app depends on adapters"; rc=1; fi

# depthai lives behind one adapter.
others=$(grep -rlE '#\s*include\s*<depthai' "$ROOT/core" "$ROOT/ports" "$ROOT/app" "$ROOT/adapters" "$ROOT/cmd" "$ROOT/tests" |
         grep -v 'adapters/src/depthai_camera.cpp' || true)
if [ -n "$others" ]; then
  echo "depthai included outside its adapter:"
  echo "$others"
  rc=1
fi

[ $rc -eq 0 ] && echo "architecture ok"
exit $rc
