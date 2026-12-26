#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# K-UVM U2: the symbol check of build_kext.sh --uvm, without linking (so it runs in the cloud too). Takes the objects
# the kext would link with --uvm and reports
#   - globals defined twice where one copy comes from nvidia-uvm, nv_uvm_interface.c, ukc or the glue (a link error);
#   - what is still undefined after all of them: it must be only what the XNU side of the layer defines
#     (kernel/xnu/kpi: nvxnu_kpi_*, ukc_kpi_*) and what the kernel exports (libkern), never an NVIDIA or ukc name.
#
#   kernel/uvm/check_u2_link.sh K0C_OUT LAYER_OUT UVM_OUT [XNU_EXPORTS]
#
# K0C_OUT is kernel/k0c/build_rm_macho.sh's output, LAYER_OUT kernel/xnu/build_layer.sh's, UVM_OUT
# kernel/uvm/ukc/build_uvm_ukc.sh's. XNU_EXPORTS: a file of the names the kernel exports (no leading '_'); without
# it the libkern names the RM and ukc are known to use are accepted.
set -euo pipefail
K=$(cd "$1" && pwd); L=$(cd "$2" && pwd); U=$(cd "$3" && pwd); EXP=${4:-}
if [ "$(uname -s)" = Darwin ]; then NM=(xcrun nm); else NM=(llvm-nm); command -v llvm-nm >/dev/null || NM=($(ls /usr/bin/llvm-nm-* | tail -1)); fi
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
rm_objs=(); for o in "$K"/obj/*.o; do case "$(basename "$o")" in *_gcc_helper.o) ;; *) rm_objs+=("$o");; esac; done
layer=(); for o in "$L"/obj/*.o; do [ "$(basename "$o")" = nvxnu_uvm_absent.o ] || layer+=("$o"); done
uvm=(); for o in "$U"/obj/*.o "$U"/ukc/*.o; do [ "$(basename "$o")" = nvstatus.o ] || uvm+=("$o"); done  # = the RM's
defs() { "${NM[@]}" -g --defined-only "$@" 2>/dev/null | awk 'NF==3{print $3}' | sed 's/^_//'; }
defs "${uvm[@]}" | sort -u > "$W/uvm-defs"
defs "${rm_objs[@]}" "${layer[@]}" | sort > "$W/rm-defs-all"
sort -u "$W/rm-defs-all" > "$W/rm-defs"
{ defs "${uvm[@]}" | sort | uniq -d; comm -12 "$W/uvm-defs" "$W/rm-defs"; } | sort -u > "$W/dups"
"${NM[@]}" -u "${rm_objs[@]}" "${layer[@]}" "${uvm[@]}" 2>/dev/null | awk 'NF==2{print $2} NF==1&&$1!~/:$/{print $1}' \
  | sed 's/^_//' | sort -u > "$W/und"
sort -u "$W/uvm-defs" "$W/rm-defs" > "$W/defs"
comm -23 "$W/und" "$W/defs" | grep -vE '^(nvxnu_kpi_|ukc_kpi_)' > "$W/need" || true
if [ -n "$EXP" ]; then sort -u "$EXP" > "$W/exp"
else printf '%s\n' __bzero __stack_chk_fail __stack_chk_guard bzero memcmp memcpy memmove memset | sort -u > "$W/exp"; fi
comm -23 "$W/need" "$W/exp" > "$W/unresolved"
echo "U2 link: $(( ${#rm_objs[@]} + ${#layer[@]} )) RM and layer objects, ${#uvm[@]} UVM objects"
echo "U2 link: duplicate globals with UVM/ukc/glue: $(wc -l < "$W/dups") $(head -8 "$W/dups" | tr '\n' ' ')"
echo "U2 link: undefined besides nvxnu_kpi_*/ukc_kpi_* (kpi side): $(wc -l < "$W/need") ($(tr '\n' ' ' < "$W/need"))"
echo "U2 link: of those, not exported by the kernel: $(wc -l < "$W/unresolved") $(head -8 "$W/unresolved" | tr '\n' ' ')"
[ ! -s "$W/dups" ] && [ ! -s "$W/unresolved" ]
