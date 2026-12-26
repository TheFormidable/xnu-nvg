# SPDX-License-Identifier: GPL-3.0-only
# CMake toolchain file of the xnu-nvg CUDA toolkit tree (CUDA on macOS for Intel, on NVIDIA cards through xnu-nvg):
#
#   cmake -B build -DCMAKE_TOOLCHAIN_FILE=<tree>/toolchain.cmake        (tools/xnvg-cuda cmake -B build adds it)
#
# With it a CMake project that asks for CUDA the usual way (project(... LANGUAGES CUDA), enable_language(CUDA),
# find_package(CUDAToolkit)) configures and builds as it is. Each line below is something such a project would
# otherwise have to be told on the command line; docs/OTROS-MOTORES.md says what each one answers. Every value is a
# default: what you pass with -D wins.
get_filename_component(_nvg_tree "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)

# NVIDIA ships no nvcc for macOS: the CUDA compiler is clang, through the tree's driver (see its header).
if(NOT DEFINED CMAKE_CUDA_COMPILER)
  set(CMAKE_CUDA_COMPILER "${_nvg_tree}/bin/nvg-cuda-clang++")
endif()
set(CUDAToolkit_ROOT "${_nvg_tree}" CACHE PATH "The xnu-nvg CUDA toolkit tree")
# The newest architecture the default clang (LLVM 19.1.7) writes. A newer card runs it: the driver compiles the PTX for
# the card on load. With a newer clang, which setup brings when asked (NVG_CUDA_LLVM=20.1.7 or 23.1.7),
# -DCMAKE_CUDA_ARCHITECTURES=120 (or 120a) packs code for the RTX 50 series itself.
set(CMAKE_CUDA_ARCHITECTURES 90 CACHE STRING "CUDA device architectures")
# What "native" means here. CMake would find it out by running a CUDA program on the card while it configures, and
# that program links the static runtime, which the tree does not have.
set(CMAKE_CUDA_ARCHITECTURES_NATIVE 90)
# The tree has the shared CUDA runtime only (no libcudart_static.a, which CMake picks for clang).
set(CMAKE_CUDA_RUNTIME_LIBRARY Shared CACHE STRING "CUDA runtime library")

if(CMAKE_HOST_APPLE)
  set(CMAKE_OSX_ARCHITECTURES x86_64 CACHE STRING "Mach-O architecture")
  # CMake's macOS settings give C and C++ shared libraries an install name, and CUDA ones none: without this a library
  # of .cu files is recorded by its build path in whatever links it.
  set(CMAKE_SHARED_LIBRARY_SONAME_CUDA_FLAG "-Wl,-install_name,@rpath/" CACHE STRING "Install name of CUDA shared libraries")
  # What every link needs, also the ones the C++ compiler does: the tree's libraries, the directory they are really in
  # as rpath (they look for their runtime next to themselves; lib/ holds links), and no chained fixups (Apple's ld
  # fails on objects that carry device code).
  get_filename_component(_nvg_libs "${_nvg_tree}/lib/libcudart.dylib" REALPATH)
  get_filename_component(_nvg_libs "${_nvg_libs}" DIRECTORY)
  foreach(_nvg_kind EXE SHARED MODULE)
    set(CMAKE_${_nvg_kind}_LINKER_FLAGS_INIT "-L${_nvg_tree}/lib -Wl,-rpath,${_nvg_libs} -Wl,-no_fixup_chains")
  endforeach()
endif()
