# NVG_DONE_SPIN_US y pasada completa (K1, RTX 5050, bundle 91707d8d inyectado, sin instalar)

```
ronda variante  CB vacio p50 us, 1 dispatch p50 us, cb/s, escena light 20 s FPS, p99 ms, %CPU MetalTest (user+sys/wall)
1 off vacio 96.0 1disp 107.4 cb/s 37738 PASS 156.36 p99 8.363 cpu 22.2%
1 50 vacio 91.5 1disp 88.9 cb/s 39584 PASS 157.13 p99 8.407 cpu 17.4%
1 100 vacio 90.3 1disp 82.8 cb/s 38940 PASS 156.68 p99 8.530 cpu 17.9%
1 200 vacio 106.5 1disp 86.9 cb/s 35144 PASS 167.00 p99 7.758 cpu 16.2%
2 off vacio 91.4 1disp 103.1 cb/s 31529 PASS 156.49 p99 8.376 cpu 17.1%
2 50 vacio 90.5 1disp 84.0 cb/s 38149 PASS 156.68 p99 8.368 cpu 17.5%
2 100 vacio 90.2 1disp 83.8 cb/s 37431 PASS 156.81 p99 8.369 cpu 17.4%
2 200 vacio 89.2 1disp 92.4 cb/s 42176 PASS 157.78 p99 8.295 cpu 17.7%
```

Ronda 2 en orden inverso (200,100,50,off).
Pasada completa (--only sin metalfx_spatial): normal 40 PASS, 1 FAIL, 7 UNSUPPORTED; NVG_TESSELLATION=1 41 PASS, 7 UNSUPPORTED.
FAIL normal: tessellation_quad: render pipeline tessVert/tessFrag: render pipeline : vertex buffer 0: step function perPatchControlPoint in a pipeline that is not tessellated (-1)
Con metalfx_spatial el proceso aborta (rc=134): "-[MTLComputePipelineDescriptorInternal setComputeFunction:withType:]:800: failed assertion `computeFunction must not be nil.'", tras "JIT session error: Operation not supported". Esos logs se sobrescribieron al repetir.
