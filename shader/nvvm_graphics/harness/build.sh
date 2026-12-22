#!/bin/sh
# Build the CPU-only harness (Linux x86-64). Needs the unmodified 620.70.06 libraries at run time.
set -eu
cd "$(dirname "$0")"
cc -O1 -g -Wall -o "${1:-probe_stages}" probe_stages.c -ldl
