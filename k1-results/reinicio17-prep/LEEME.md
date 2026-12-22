# Reinicio posterior al 16: pantalla (preparado el 22-dic, nada instalado)

Punta probada en CPU: `claude/nvga-24H241` b19706f9. Recompilar **NVGDisplay** (parche 615) y **NVGFramebuffer**.

| Qué | Cómo se enciende (todo apagado) | Comprobar |
|---|---|---|
| Color (F13) | `nvgfbbpc=`, `nvgfbformat=`, `nvgfbvib=` | imagen |
| HiDPI (F7) | `nvgfbhidpi=1` | si macOS ofrece las resoluciones |
| HDR10 (F6) | `nvgfbhdr=1` | interruptor HDR en Pantallas; nombrar `rgb10a2-fourcc` (NVGA-A5 §3) |
| Gamma al iniciar sesión (F12) | ya activa | a la vista |
