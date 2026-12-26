#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# What E4b-1 needs from an NVGGL run, short enough to paste: the call summary, and the first two calls (with what the
# pointers held and what changed) of the setup, dispatch, drawable and present entry points.
#   gl/gld/nvggl/nvggl_digest.sh [RUN_DIR]     default: the newest ~/xnu-nvg-work/nvggl-k1-*
set -uo pipefail
D=${1:-$(ls -d "$HOME"/xnu-nvg-work/nvggl-k1-* | tail -n 1)}
sed -n 's/^.*\[com\.theformidable\.xnu-nvg\.gl:nvggl\] //p' "$D/5-nvggl.log" | awk '
  /^NVGGL / { print substr($0, 1, 400); next }
  /^#[0-9]+ / {
    n = substr($1, 2) + 0; name = $2
    keep = n <= 2 && name ~ /^gld(InitializeLibrary|GetVersion|PopulateRendererInfo|ChoosePixelFormat|CreateDevice|CreateShareGroup|CreateContext|PopulateContextDispatch|UpdateDispatch|AttachDrawable|CreateFramebuffer|PresentFramebufferData|FlushContext|UpdateDrawFramebuffer|ReadFramebufferData|SetInteger|GetInteger|DestroyContext)$/
    if (keep) print substr($0, 1, 300)
    next
  }
  keep { print substr($0, 1, 300) }'
