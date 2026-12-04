#!/bin/bash
# lldb_wrap.sh PROBE ARGS... : run the probe under lldb with cuinit_rets.py (diagnostic, read-only breakpoints)
H=$(cd "$(dirname "$0")" && pwd)
exec /usr/bin/lldb --batch -o "settings set target.inherit-env true" -o "command script import \"$H/cuinit_rets.py\"" -o "process launch -X false" -k "thread backtrace all" -k "kill" -- "$@"
