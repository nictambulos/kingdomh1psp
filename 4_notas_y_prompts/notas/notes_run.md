# PS2→PSP Kernel de Kingdom Hearts (Japan) SLPS-25105 v1.01

## Hallazgos principales

1. **PARCHE 0x256950**: AplicadoPersistentemente en `translate.py L626-638` y `build.py L427-440`. Verificado en `main_042.patched.c`: `if (t_) goto L_00256950;` → `if (1) goto L_00256980;`. Sin embargo, en gameplay el bucle sigue apareciendo al 100% vtime después del splash.

2. **HLE GS**: Funciones `hle_gs_gif_feed` y `hle_gs_frame` actualizadas en `packs\SLPS-25105_v1.01\src\hle_gs.c`. Contador de paquetes GIF operativo. Indicadores visuales (barra horizontal + cuadrado verde/azul por frame) confirmados durante el splash: log muestra "splash: shown (VRAM 088000, 480x272 8888, drawn in 10354 us)".

3. **Compilación**: Pipeline completado [14/14], EBOOT.PBP regenerado (8,918,632 bytes). Estructura de disco recreada en `disc/`.

4. **Prueba en PPSSPP**: Juego lanza y muestra el QR splash con indicadores VRAM. Después de 781 frames (~13s) y el.dismissal del splash, el bucle `0x256950` domina al 100% vtime en cada frame subsiguiente. La captura `real_game_check.png` (62,970 bytes) muestra la pantalla posterior-splash con el bucle activo.

3. **Análisis final - 10 líneas máx.**:
- PARCHE aplicado: Sí (en código C), pero ineficaz en gameplay
- Bucle caliente: Sigue siendo `0x256950` al 100% vtime después del splash
- "gif packets"/"frames" en log: El juego envía datos GIF (indicadores visibles en splash)
- Captura muestra: Pantalla negra/menú post-splash con el bucle 0x256950 activo
- Bloqueo siguiente: El flag SIF/RPC no se emula en HLE; el bucle espera una condición de handshake que nunca se cumple. Propuesta: emular el registro SIF en `hle_mmio.c` o emular la función `sceSifInitGate` en lugar de saltar el bucle.