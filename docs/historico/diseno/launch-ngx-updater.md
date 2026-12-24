# LaunchNGXUpdater (libnvidia-ngx.so.620.70.06) y su fork para exec

> **Histórico** (archivado el 24-dic-2026, antes en `native/ngx/launch-ngx-updater.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

Fuente: `NVIDIA-Linux-x86_64-620.70.06.run` público (sha256 `29118e3a…afd4b1`), extraído con `--extract-only`.
`libnvidia-ngx.so.620.70.06` sha256 `68ac7184bfc27f6b6fef1080a2054ae9919ef8c825421b4722d517c789e88942` (la misma que
fija el manifiesto opcional `ngx`, id 35). El binario está despojado de símbolos; la función se identifica por sus
cadenas (`LaunchNGXUpdater`, `nvidia-ngx-updater`, los mensajes de error en `.rodata` 0x3a4868–0x3a49f0).

## Secuencia (offsets del módulo)

`LaunchNGXUpdater(std::wstring *cmdline)` empieza en **0xaa450**. La llaman 0xaaaa6 (archivos independientes de la app)
y 0xcc6a1 (snippets genéricos).

| Offset | Qué hace |
|---|---|
| 0xaa45b–0xaa4cc | `*cmdline += L" -gpuarch "` y `swprintf(L"%d", arch)` |
| 0xaa511 | log «starting nvidia-ngx-updater with command line "%ls"» |
| 0xaa51b | `pipe(p)` con `int p[2]` en `[rsp+0x8]`, `[rsp+0xc]` (el `NVG_FD op=pipe2 caller=…aa520` de los logs) |
| 0xaa533 / 0xaa550 | `fcntl(p[1], F_GETFD)` y `fcntl(p[1], F_SETFD, fl \| FD_CLOEXEC)` (solo el extremo de escritura) |
| 0xaa55d | `fork()`; vuelve a **0xaa562** |
| 0xaa6f6 | `fork < 0`: log «failed to fork process…», devuelve 0xBAD00002 **sin cerrar p[0] ni p[1]** (la fuga) |

**Hijo** (0xaa72d): `close(p[0])`; convierte `cmdline` a `std::string`, le antepone `"nvidia-ngx-updater"`, cuenta
espacios, `calloc` del vector argv y lo llena con `strdup` de cada palabra (`istringstream >> string`);
`execvp("nvidia-ngx-updater", argv)` (0xaa840); si vuelve: `free(argv)`, `write(p[1], &errno, 4)` (0xaa859),
`_exit(1)` (0xaa863).

**Padre** (0xaa57e): `close(p[1])`; `read(p[0], &e, 4)` repetido mientras devuelva -1 con `errno` EINTR o EAGAIN;
`close(p[0])`. Si `e != 0`: log «child failed to exec nvidia-ngx-updater, errno=%d» y 0xBAD00002. Si no (EOF, el exec
cerró el extremo CLOEXEC): «successfully launched nvidia-ngx-updater!» y 1.

**No hay `waitpid`** en la función ni en NGX (no importa `waitpid`/`wait`; su único `signal` es `SIGWINCH`): en Linux
el hijo queda zombi hasta que el proceso lo recoja o termine. Tampoco se usa el PID más allá de su signo.

## atfork en el hijo

Entre los módulos que carga xnu-nvg solo libcuda registra manejadores (`pthread_atfork` → `__register_atfork`,
libcuda+0x198bc40). Los tres registros (0x2c626b, 0x3887e1, 0x388dcf) pasan `prepare = parent = NULL` y solo un
manejador de hijo: 0x3532b0 limpia dos variables privadas; 0x2c5b30 reinicia los cerrojos y la lista interna de
libcuda en el hijo. Todo eso vive en la memoria privada del hijo y desaparece con el `execvp` o con `_exit(1)`.

## Conclusión: se puede sin ejecutar código del invitado en el hijo

Lo que el hijo de Linux hace y alguien puede observar se reduce a: intentar `execvp("nvidia-ngx-updater")` con las
reglas de búsqueda de glibc y, si falla, escribir el errno de Linux en `p[1]` y salir con estado 1. El argv solo
importa si el exec tiene éxito.

`native/fork_exec_bridge.c` atiende **solo** el `fork` cuya dirección de retorno es `base + 0xaa562` de un módulo
armado por el cargador con esa SHA-256 verificada. Lee `p` del marco del llamador (`rsp + 8`), comprueba que son
extremos de pipe vivos (lectura O_RDONLY; escritura O_WRONLY y CLOEXEC en el invitado) y que no existe ningún
candidato a `nvidia-ngx-updater` en la ruta de búsqueda (PATH, o `/bin:/usr/bin` como glibc). Entonces ejecuta los
manejadores atfork `prepare` (orden inverso) y `parent` (orden de registro) en el padre, como glibc, y hace
`posix_spawn` de `nvg-exec-child` (junto a `libnvg_abi`) con el extremo de escritura como fd 3. Ese proceso real
repite la búsqueda de glibc con `execve`, y al fallar escribe el errno de Linux en el fd 3 y sale con 1.

El padre invitado recibe el PID real, cierra `p[1]`, lee 4 bytes (`errno=2`, ENOENT), cierra `p[0]` y devuelve
0xBAD00002 por el camino normal: el mismo código de retorno que antes y que en Linux sin el actualizador, pero sin
fuga. El hijo queda zombi como en Linux.

Fuera de ese subconjunto (otro llamador, otra SHA, descriptores que no encajan, un candidato existente en PATH, falta
el ayudante) el `fork` se rechaza exactamente como antes: `NVG_OPTIONAL_REFUSED fork`, ENOSYS (38). Con un candidato
existente se rechaza a propósito: un `nvidia-ngx-updater` ELF no puede ejecutarse en macOS y el argv real sería otro.

Diferencias conocidas con el hijo de Linux, ninguna visible para NGX en el subconjunto:
- El hijo no hereda los demás descriptores del invitado (solo stdio y el fd 3); el de Linux los tiene hasta `_exit`.
- Los manejadores atfork de hijo (solo libcuda) no se ejecutan: su efecto muere con el hijo.
- Si un candidato apareciera entre la comprobación y el exec (carrera), se ejecutaría con argv `{nvidia-ngx-updater}`;
  glibc probaría `/bin/sh` ante ENOEXEC y aquí se informa ENOEXEC.

## Pruebas

`native/tests/test_fork_exec_bridge.c` (en `native/tests/test_abi_runtime.sh`) simula el padre de `LaunchNGXUpdater` sobre los
puentes de descriptores del invitado y hace el `fork` desde un marco con la misma forma. Sin armar: ENOSYS y la fuga
de 2 fds (el problema conocido). Armado: 16 Init con 16 hijos reales (estado 1), `errno=2` leído y los fds del
invitado y del host sin cambios; atfork `prepare`/`parent` 16 veces y `child` 0. Rechazos sin hijo: candidato
existente, extremo sin CLOEXEC, cualquier otro llamador de `fork` y un sitio no armado.
