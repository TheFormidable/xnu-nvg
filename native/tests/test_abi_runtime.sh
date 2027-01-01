#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p ../build
case "$(uname -s)" in
 Darwin) compiler=(xcrun --sdk macosx clang -arch x86_64); iconv_lib=(-liconv);;
 Linux) compiler=(cc); iconv_lib=();;
 *) echo "Unsupported host" >&2; exit 2;;
esac
"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c tests/test_abi_runtime.c -o ../build/test_abi_runtime
../build/test_abi_runtime

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread pthread_bridge.c tests/test_pthread_bridge.c -o ../build/test_pthread_bridge
../build/test_pthread_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread pthread_bridge.c tests/test_cond_rw.c -o ../build/test_cond_rw
../build/test_cond_rw

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread thread_bridge.c tests/test_thread_bridge.c -o ../build/test_thread_bridge
../build/test_thread_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -fno-builtin -fno-fast-math -frounding-math -ftrapping-math -pthread linux_runtime.c numeric_bridge.c tests/test_numeric_bridge.c -lm -o ../build/test_numeric_bridge
../build/test_numeric_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c path_bridge.c fs_bridge.c tests/test_fs_bridge.c -o ../build/test_fs_bridge
../build/test_fs_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c stdio_bridge.c tests/test_stdio_bridge.c -o ../build/test_stdio_bridge
../build/test_stdio_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread link_bridge.c tests/test_link_bridge.c -o ../build/test_link_bridge
../build/test_link_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c fd_vm_bridge.c tests/test_fd_vm_bridge.c -o ../build/test_fd_vm_bridge
# again with the Darwin MAP_JIT branch compiled in (K1 14-dic: a dangling else there refused every anonymous mapping)
"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread -DMAP_JIT=0 linux_runtime.c fd_vm_bridge.c tests/test_fd_vm_bridge.c -o ../build/test_fd_vm_bridge_jit
../build/test_fd_vm_bridge_jit
../build/test_fd_vm_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread vfd.c uvm_fd.c tests/test_vfd.c -o ../build/test_vfd
../build/test_vfd

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread vfd.c uvm_fd.c tests/test_cpu_hold.c -o ../build/test_cpu_hold
../build/test_cpu_hold

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread fs_guard.c tests/test_fs_guard.c -o ../build/test_fs_guard
../build/test_fs_guard

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c tests/test_guest_fd.c -o ../build/test_guest_fd
../build/test_guest_fd

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c tests/test_guest_fd_io.c -o ../build/test_guest_fd_io
../build/test_guest_fd_io

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c uvm_fd.c fs_bridge.c stdio_bridge.c fd_vm_bridge.c guest_consumers.c tests/test_guest_consumers.c -o ../build/test_guest_consumers
../build/test_guest_consumers

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_events.c tests/test_guest_events.c -o ../build/test_guest_events
../build/test_guest_events
"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_events.c tests/test_guest_eventfd.c -o ../build/test_guest_eventfd
../build/test_guest_eventfd

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_events.c tests/test_guest_messages.c -o ../build/test_guest_messages
../build/test_guest_messages
# Darwin only: the abstract names it checks live as files under the Darwin user temp dir (CommonCrypto names them)
if [ "$(uname -s)" = Darwin ]; then
  "${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_events.c tests/test_guest_seqpacket.c -o ../build/test_guest_seqpacket
  ../build/test_guest_seqpacket
fi

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_events.c signal_bridge.c tests/test_signal_bridge.c -o ../build/test_signal_bridge
../build/test_signal_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c sem_bridge.c tests/test_sem_bridge.c -o ../build/test_sem_bridge
../build/test_sem_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c text_time_bridge.c tests/test_text_time_bridge.c -o ../build/test_text_time_bridge
../build/test_text_time_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c path_bridge.c tests/test_path_bridge.c -o ../build/test_path_bridge
../build/test_path_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c system_bridge.c tests/test_system_bridge.c -o ../build/test_system_bridge
../build/test_system_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c locale_bridge.c tests/test_locale_bridge.c "${iconv_lib[@]}" -o ../build/test_locale_bridge
../build/test_locale_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c locale_bridge.c tests/test_calendar_abi.c "${iconv_lib[@]}" -o ../build/test_calendar_abi
../build/test_calendar_abi

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread random_bridge.c tests/test_random_bridge.c -o ../build/test_random_bridge
../build/test_random_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread link_bridge.c tests/test_link_introspection.c -o ../build/test_link_introspection
../build/test_link_introspection

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_rm_version.c -o ../build/test_rm_version
../build/test_rm_version

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_uvm_fd.c -o ../build/test_uvm_fd
../build/test_uvm_fd
if [ "$(uname -s)" = Linux ]; then   # its IOKit half, over the stand-ins of Apple's headers
  "${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread -DNVG_UVM_IOKIT -I ../kernel/accel/host/ctl/sys uvm_fd.c tests/test_uvm_door.c -o ../build/test_uvm_door
  ../build/test_uvm_door
fi

# libgcc_s unwinder bridge against a real x86-64 ELF (needs ld.lld; macOS host unwinder).
LLD=$(command -v ld.lld || ls /opt/local/bin/ld.lld-mp-* 2>/dev/null | head -1 || true)
if [[ $(uname -s) == Darwin && -n "$LLD" ]]; then
  xcrun clang -target x86_64-linux-gnu -O1 -fPIC -fno-omit-frame-pointer -fasynchronous-unwind-tables -ffreestanding -fno-stack-protector -c unwind_fixture_elf.c -o ../build/unwind_fixture_elf.o
  "$LLD" -shared --eh-frame-hdr -e nvg_fixture_entry ../build/unwind_fixture_elf.o -o ../build/unwind_fixture.so
  "${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -c unwind_bridge.c -o ../build/unwind_bridge.o
  xcrun clang++ -arch x86_64 -std=c++17 -Wall -Wextra -Werror -O1 tests/test_unwind_bridge.cpp ../build/unwind_bridge.o -o ../build/test_unwind_bridge
  ../build/test_unwind_bridge ../build/unwind_fixture.so
else
  echo "UNWIND_BRIDGE SKIP: needs macOS and ld.lld for the ELF fixture"
fi

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 tests/test_heap_profile.c -o ../build/test_heap_profile
../build/test_heap_profile

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_rm_card.c -o ../build/test_rm_card
../build/test_rm_card

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_rm_device.c -o ../build/test_rm_device
../build/test_rm_device

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c guest_events.c tests/test_rm_register.c -o ../build/test_rm_register
../build/test_rm_register

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_rm_root.c -o ../build/test_rm_root
../build/test_rm_root

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_rm_hierarchy.c -o ../build/test_rm_hierarchy
../build/test_rm_hierarchy

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_rm_memory.c -o ../build/test_rm_memory
../build/test_rm_memory

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_rm_dma.c -o ../build/test_rm_dma
../build/test_rm_dma

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_rm_channel_prep.c -o ../build/test_rm_channel_prep
../build/test_rm_channel_prep

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_rm_gpfifo.c -o ../build/test_rm_gpfifo
../build/test_rm_gpfifo

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c tests/test_rm_channel_control.c -o ../build/test_rm_channel_control
../build/test_rm_channel_control

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 tests/test_blackwell_packet.c -o ../build/test_blackwell_packet
../build/test_blackwell_packet

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 jump_bridge.c tests/test_jump_bridge.c -o ../build/test_jump_bridge
../build/test_jump_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c spawn_bridge.c tests/test_spawn_bridge.c -o ../build/test_spawn_bridge
../build/test_spawn_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c guest_entry.c guest_events.c signal_bridge.c system_bridge.c text_time_bridge.c syscall_bridge.c fs_bridge.c fs_guard.c tests/test_syscall_bridge.c -o ../build/test_syscall_bridge
../build/test_syscall_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -fno-omit-frame-pointer -pthread backtrace_bridge.c tests/test_backtrace_bridge.c -o ../build/test_backtrace_bridge
../build/test_backtrace_bridge

"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c fork_bridge.c tests/test_fork_bridge.c -o ../build/test_fork_bridge
../build/test_fork_bridge

# Stage 149: LaunchNGXUpdater's fork-for-exec gets a real child (nvg-exec-child) and closes its pipe.
"${compiler[@]}" -std=c11 -O2 -Wall -Wextra -Werror nvg_exec_child.c -o ../build/nvg-exec-child
"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c vfd.c guest_fd.c stdio_bridge.c uvm_fd.c fork_bridge.c fork_exec_bridge.c tests/test_fork_exec_bridge.c -o ../build/test_fork_exec_bridge
../build/test_fork_exec_bridge 2>/dev/null

# Stage 146: deferred optional module in the link namespace; ABI adapters of the optional libcuda module.
"${compiler[@]}" -std=c11 -Wall -Wextra -Werror -O2 -pthread link_bridge.c tests/test_link_defer.c -o ../build/test_link_defer
../build/test_link_defer
if [ "$(uname -s)" = Darwin ]; then
  "${compiler[@]}" -std=c11 -O2 -fno-builtin -Wall -Wextra -Werror -pthread linux_runtime.c pthread_bridge.c thread_bridge.c numeric_bridge.c fs_bridge.c stdio_bridge.c link_bridge.c fd_vm_bridge.c vfd.c guest_fd.c uvm_fd.c guest_consumers.c guest_events.c guest_entry.c signal_bridge.c sem_bridge.c text_time_bridge.c path_bridge.c system_bridge.c locale_bridge.c random_bridge.c process_bridge.c jump_bridge.c spawn_bridge.c syscall_bridge.c fault_bridge.c pending_guard.c backtrace_bridge.c fork_bridge.c fork_exec_bridge.c optional_bridge.c nvrm_backend.c rmt_xnvg.c rmt_table.c tests/test_optional_bridge.c -lm "${iconv_lib[@]}" -framework IOKit -framework CoreFoundation -o ../build/test_optional_bridge
  ../build/test_optional_bridge 2>/dev/null
fi
