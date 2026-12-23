# A CUDA project written as for any system with CUDA: nothing here knows about macOS or xnu-nvg, and with NVIDIA's own
# toolkit on Linux it builds the same. It has the two shapes an inference engine has: device code in a shared library
# of .cu files (linked by the CUDA compiler) and a C++ program that uses it (linked by the C++ compiler).
#   tools/xnvg-cuda cmake -S native/cuda/example -B /tmp/example && tools/xnvg-cuda cmake --build /tmp/example
cmake_minimum_required(VERSION 3.18)
project(xnvg_cuda_example LANGUAGES CXX CUDA)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CUDA_STANDARD 17)
find_package(CUDAToolkit REQUIRED)

add_library(kernels SHARED kernels.cu)
# nvcc's own options, as projects pass them to whatever compiles CUDA
target_compile_options(kernels PRIVATE $<$<COMPILE_LANGUAGE:CUDA>:-use_fast_math --extended-lambda>)
target_link_libraries(kernels PRIVATE CUDA::cudart)

add_executable(example main.cpp)
target_link_libraries(example PRIVATE kernels)
