# SPDX-License-Identifier: GPL-3.0-only
# CMake toolchain file of the xnu-nvg CUDA toolkit tree (CUDA on macOS for Intel, on NVIDIA cards through xnu-nvg), for a
# tree that is not installed: tools/xnvg-cuda cmake -B build adds -DCMAKE_TOOLCHAIN_FILE=<tree>/toolchain.cmake.
# With CUDA installed (tools/xnvg-cuda instalar) CMake finds everything by itself and this file is not needed.
#
# A CMake project that asks for CUDA the usual way (project(... LANGUAGES CUDA), enable_language(CUDA),
# find_package(CUDAToolkit)) configures and builds with it as it is. Every value is a default: what you pass with -D wins.
get_filename_component(_nvg_tree "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)

# NVIDIA ships no nvcc for macOS: the CUDA compiler is clang, through the tree's driver (see its header).
if(NOT DEFINED CMAKE_CUDA_COMPILER)
  set(CMAKE_CUDA_COMPILER "${_nvg_tree}/bin/nvg-cuda-clang++")
endif()
set(CUDAToolkit_ROOT "${_nvg_tree}" CACHE PATH "The xnu-nvg CUDA toolkit tree")
# The card in this Mac says what to compile for: cards of 9.0 and newer take 90 (its PTX runs on a newer one too: the
# driver compiles it when it loads), an older card takes its own capability, and with no card it is 75, whose PTX
# every card runs, as for nvcc: what a Mac with no card builds (GitHub's, say) is for somebody else's.
# -DCMAKE_CUDA_ARCHITECTURES=120 packs code for the RTX 50 series itself.
set(_nvg_arch 75)
execute_process(COMMAND "${_nvg_tree}/bin/__nvcc_device_query" RESULT_VARIABLE _nvg_no_card OUTPUT_VARIABLE _nvg_cards ERROR_QUIET)
if(_nvg_no_card EQUAL 0 AND _nvg_cards MATCHES "^([0-9]+)")
  set(_nvg_arch ${CMAKE_MATCH_1})
  if(_nvg_arch GREATER 90)
    set(_nvg_arch 90)
  endif()
endif()
set(CMAKE_CUDA_ARCHITECTURES ${_nvg_arch} CACHE STRING "CUDA device architectures")
# "native" is what CMake finds in the card by running a program while it configures. With no card, CMake takes what that
# program complains of for the architecture ("No CUDA devices found."): there it is the default above.
if(CMAKE_CUDA_ARCHITECTURES STREQUAL "native" AND NOT _nvg_no_card EQUAL 0)
  set(CMAKE_CUDA_ARCHITECTURES ${_nvg_arch})
endif()
# CMake picks the static runtime for clang. Here its name leads to the shared one (the tree's lib/): this says it plainly.
set(CMAKE_CUDA_RUNTIME_LIBRARY Shared CACHE STRING "CUDA runtime library")

if(CMAKE_HOST_APPLE)
  set(CMAKE_OSX_ARCHITECTURES x86_64 CACHE STRING "Mach-O architecture")
  # CMake's macOS settings give C and C++ shared libraries an install name, and CUDA ones none: without this a library
  # of .cu files is recorded by its build path in whatever links it.
  set(CMAKE_SHARED_LIBRARY_SONAME_CUDA_FLAG "-Wl,-install_name,@rpath/" CACHE STRING "Install name of CUDA shared libraries")
  # What every link needs, also the ones the C++ compiler does: the tree's libraries, and the directory they are really in as
  # rpath: they look for their runtime next to themselves, and lib/ holds links.
  get_filename_component(_nvg_libs "${_nvg_tree}/lib/libcudart.dylib" REALPATH)
  get_filename_component(_nvg_libs "${_nvg_libs}" DIRECTORY)
  set(_nvg_link "-L${_nvg_tree}/lib -Wl,-rpath,${_nvg_libs}")
  foreach(_nvg_kind EXE SHARED MODULE)
    set(CMAKE_${_nvg_kind}_LINKER_FLAGS_INIT "${_nvg_link}")
  endforeach()
endif()
