#!/bin/bash
# Separate Brave instance (temporary profile /tmp/brave-dbg) with Chromium GPU logging to stderr; prints its pid.
export NVG_LOG_STDERR=1
rm -rf /tmp/brave-dbg
"/Applications/Brave Browser.app/Contents/MacOS/Brave Browser" --user-data-dir=/tmp/brave-dbg --no-first-run \
  --enable-logging=stderr --v=1 --vmodule='*gpu*=2,*dawn*=2,*graphite*=2,*webgl*=2' \
  https://cznull.github.io/vsbm > ~/xnu-nvg-work/brave-dbg.log 2>&1 &
echo $!
