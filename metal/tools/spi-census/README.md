# SPI census

Records which Objective-C messages Metal.framework, QuartzCore, MPS, CoreImage and MetalFX send to the Metal plugin in
real processes. The result (`metal/docs/spec/spi-census-*.json`, one per app) is the behaviour specification NVGMetal's
frontal is written from (design 01 §2.2). The reference driver's plugin is only the object being observed.

Status: written in the cloud; **not built or run yet**. It runs as an ordinary user process with the installed plugin,
so it belongs in a grouped physical window (WindowServer PID and NVRM counters checked before and after, as usual).

```sh
xcrun clang -arch x86_64 -dynamiclib -O2 -Wall -Wextra -Werror spi_census.c -lobjc -o libnvg_spi_census.dylib
NVG_SPI_CENSUS=1 NVG_SPI_CENSUS_SECONDS=60 DYLD_INSERT_LIBRARIES=$PWD/libnvg_spi_census.dylib \
  /Users/ike/nvg-metal/metaltest/build/MetalTest --suite tests
python3 -I aggregate.py --app MetalTest \
  --sdk-headers "$(xcrun --show-sdk-path)/System/Library/Frameworks/Metal.framework/Headers" \
  /tmp/msgSends-<pid> > census-MetalTest.json
```

Corpus to cover: MetalTest (all suites), a SwiftUI app, Safari (WebGL/WebGPU), one Metal game, MetalFX, MPS, Core
Image, Preview. Hardened-runtime apps ignore `DYLD_INSERT_LIBRARIES`; those are left for later and listed as not
covered, never guessed. WindowServer is refused by the library itself.
