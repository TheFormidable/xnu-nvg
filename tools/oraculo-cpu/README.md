# Oráculo CPU de kernels

Ejecuta en la CPU el NVVM que produce air2nvvm (un hilo = una fibra, un threadgroup cada vez) para separar fallos del
traductor de fallos del compilador de NVIDIA o del runtime, sin Mac ni GPU.

```
c++ -O1 $(llvm-config --cxxflags) pasar.cpp -o pasar $(llvm-config --ldflags) -lLLVM-20
air2nvvm x.air --entry K -o K.bc --reflect K.json --local-size X,1,1 --heap-index raw --fc-default
./pasar K.bc K.x.bc K && llc -O1 -filetype=obj -relocation-model=pic K.x.bc -o K.o
c++ -O1 main.cpp runtime.cpp K.o -o t
```

`main.cpp` declara `void K()` y `o_table_K[31]` (una dirección por índice de buffer) y llama `run(K, hilos, grupos)`.
Límites: una dimensión, sin texturas ni atómicas; las intrínsecas sin caso en `pasar.cpp` dan error al enlazar.
