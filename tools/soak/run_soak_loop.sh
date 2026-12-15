#!/usr/bin/env bash
# Continuous soak driver for database_system (Tier A CI diagnostic & Tier B 24h Docker soak).
# Cycles connection_pool_test, async_stress_test, and memory_stress_test until SIGTERM/SIGINT.
set -euo pipefail
trap '' PIPE

BUILD_DIR="${1:-build-soak}"

find_bin() {
  local name="$1"
  for candidate in "${BUILD_DIR}/bin/${name}" "${BUILD_DIR}/tests/${name}"; do
    if [[ -x "${candidate}" ]]; then
      echo "${candidate}"
      return 0
    fi
  done
  echo "Error: soak binary not found: ${name} in ${BUILD_DIR}" >&2
  return 2
}

BINS=(
  "$(find_bin connection_pool_test)"
  "$(find_bin async_stress_test)"
  "$(find_bin memory_stress_test)"
)

STOP=0
CHILD_PID=""
handle_stop() {
  STOP=1
  if [[ -n "${CHILD_PID}" ]]; then
    kill -TERM "${CHILD_PID}" 2>/dev/null || true
  fi
}
trap handle_stop TERM INT

run_step() {
  "$@" > /dev/null &
  CHILD_PID=$!
  local rc=0
  wait "${CHILD_PID}" || rc=$?
  CHILD_PID=""
  if [[ "${STOP}" -ne 0 ]]; then
    return 0
  fi
  return "${rc}"
}

ITER=0
while [[ "${STOP}" -eq 0 ]]; do
  ITER=$((ITER + 1))
  for bin in "${BINS[@]}"; do
    run_step "${bin}"
    [[ "${STOP}" -ne 0 ]] && break
  done
  if (( ITER % 10 == 0 )); then
    echo "[soak] completed ${ITER} iterations"
  fi
done

echo "[soak] clean shutdown after ${ITER} iterations"
exit 0
