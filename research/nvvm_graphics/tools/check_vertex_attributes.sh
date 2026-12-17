#!/bin/sh
# air2nvvm_vertex_attributes (MTLFunction vertexAttributes / stageInputAttributes, SEL-001): libair2nvvm built here and
# air2nvvm/test_vertex_attrs.c run on the fixtures. Cloud only; no NVIDIA library.
# usage: check_vertex_attributes.sh [llvm-config]
set -eu
LC=${1:-${LLVM_CONFIG:-llvm-config-18}}
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
LLVM_CONFIG=$LC sh "$R/air2nvvm/build.sh" --lib "$t"
cc -std=c11 -O1 -Wall -Wextra -Werror -I"$R/air2nvvm" -c "$R/air2nvvm/test_vertex_attrs.c" -o "$t/t.o"
c++ "$t/t.o" "$t/libair2nvvm.a" -o "$t/t" $($LC --ldflags) -lLLVM-$($LC --version | cut -d. -f1)
"$t/t" "$R/air2nvvm/fixtures"
