# kernel/nvgfb/include/nvrm_audio_match.h

## Para qué
Decidir qué pin de audio del códec HDA corresponde a la pantalla que el driver está usando, comparando el ELD de la
pantalla (lo da NVKMS a partir del EDID) con los ELD que informa cada pin.

## Interfaz (la usa `src/nvgfb_audio.inc`; mantener estos nombres)
C y C++ (lo incluye un .cpp de kext), solo cabecera, sin memoria dinámica, sin estado, sin llamadas a biblioteca.

- `struct nvrm_audio_identity`: identidad comparable de un ELD. Debe poder iniciarse con `{}` y tener el campo
  `sad_count` (número de descriptores de audio distintos). El resto de campos es libre.
- `int nvrm_audio_identity_parse(const uint8_t *eld, size_t size, struct nvrm_audio_identity *out)`: 1 si el ELD vale.
- `int nvrm_audio_identity_equal(const struct nvrm_audio_identity *a, const struct nvrm_audio_identity *b)`.
- `int nvrm_audio_presence_pin(const uint32_t *sense, size_t count)`: índice del único pin cuyo «pin sense» tiene el
  bit 31 (presencia); -1 si no hay ninguno, hay más de uno o `sense` es nulo.
- `int nvrm_audio_snapshot_current(uint32_t version, uint64_t sampled, uint64_t current, unsigned unavailable,
  unsigned truncated, unsigned count)`: la lista de pines sirve si es de versión 1, su generación es la actual, no le
  falta nada ni está truncada y tiene como mucho 64 pines.
- `int nvrm_audio_fallback_allowed(unsigned external, int mst, int config_error)`: se puede usar el pin por omisión
  solo con exactamente una pantalla externa, sin MST y sin error de configuración.
- `int nvrm_audio_port_number(uint8_t pin, unsigned external, uint8_t *port)`: número de puerto del par
  pin/pantalla. Con una pantalla externa o ninguna es 0; con varias es el pin menos 4, y falla si el pin es menor
  que 4. Devuelve 1 y escribe `port`, o 0 (también si `port` es nulo).

## Identidad de un ELD (formato público: HDA, «EDID-Like Data», versión 2)
Campos usados: versión (bits 7:3 del byte 0, debe ser 2); longitud base en palabras de 4 bytes (byte 2; el total es
4 más esa longitud); longitud del nombre (bits 4:0 del byte 4); número de descriptores de audio (bits 7:4 del byte 5);
tipo de conexión (bits 3:2 del byte 5: 0 HDMI, 1 DisplayPort); fabricante y producto (bytes 16 a 19); nombre desde el
byte 20 y, detrás, los descriptores de 3 bytes.

Se rechaza: puntero nulo, menos de 20 bytes, otra versión, total mayor que `size`, total que no alcanza para nombre
más descriptores, cero descriptores, o conexión distinta de 0 y 1. Caben hasta 15 descriptores y 31 bytes de nombre.

Dos ELD son la misma pantalla si coinciden fabricante y producto, tipo de conexión, nombre y conjunto de
descriptores. El nombre acaba en el primer byte 0 o salto de línea y no deben contar los espacios finales (la versión
actual sí los distingue: es un defecto, la nueva lo corrige y la prueba no lo cubre). El orden y las repeticiones de los
descriptores no cuentan.

## Pruebas
`kernel/nvgfb/host/test_audio_match.c` (`host/run_host_tests.sh`). El audio HDMI real solo se comprueba en la tarjeta.

## Nota
Las funciones de la versión actual que `nvgfb_audio.inc` no usa no forman parte de la interfaz: no hace falta
escribirlas.
