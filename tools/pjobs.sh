# SPDX-License-Identifier: GPL-3.0-only
# tools/pjobs.sh: sourced by the build scripts to compile several files at once. bash 3.2 (macOS): no wait -n.
#   par CMD ARGS...   run CMD in the background, at most NVG_JOBS at a time (default: one per CPU)
#   par_wait          wait for all of them; status 1 if any failed since the last par_wait
NVG_JOBS=${NVG_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)}
PAR_PIDS=(); PAR_RC=0
par() {
  while [ "${#PAR_PIDS[@]}" -ge "$NVG_JOBS" ]; do
    wait "${PAR_PIDS[0]}" || PAR_RC=1
    PAR_PIDS=(${PAR_PIDS[@]+"${PAR_PIDS[@]:1}"})
  done
  "$@" &
  PAR_PIDS+=("$!")
}
par_wait() {
  local p rc
  for p in ${PAR_PIDS[@]+"${PAR_PIDS[@]}"}; do wait "$p" || PAR_RC=1; done
  rc=$PAR_RC; PAR_PIDS=(); PAR_RC=0
  return "$rc"
}
