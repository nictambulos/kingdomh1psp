# 00 · EMPIEZA AQUÍ (para ti y para cualquier IA que abra este repo)

Port PS2 → PSP de **Kingdom Hearts (Japan), SLPS-25105 v1.01** con el recompilador estático **PS2RC v0.2.1**
(SandstoneDev), probado en **PPSSPP v1.20.4** en Windows. Este repo es el respaldo del trabajo hecho en la PC
original hasta el **2026-11-26 16:40 (hora Colombia)**.

## Lo PRIMERO en la PC nueva: regenerar el C con PS2RC

El C traducido del juego **no está en el repo** (es derivado del juego). Se regenera desde tu ISO:

1. Copia tu ISO (3,111,092,224 bytes) a la PC nueva, por ejemplo `C:\KH\king.iso`.
2. Instala PS2RC v0.2.1 + toolchain, aplica el parche y copia el pack: **RESTAURAR.md** pasos 1–5.
3. Arregla el `IndentationError` de `translate.py` (ver `2_ps2rc_cambios/README.md`); el `.bat` lo comprueba.
4. Ejecuta (lo puedes correr tú o la IA):

   ```bat
   C:\PS2_handoff_repo\3_scripts\REGENERAR_C_Y_EBOOT.bat "C:\KH\king.iso" C:\PS2_Workspace
   ```

   Pasa el ISO al conversor, regenera `%LOCALAPPDATA%\PS2RC\work\trans\main_000..045.c`, compila,
   crea `C:\PS2_Workspace\Output\PS2RC_SLPS25105\EBOOT.PBP` y rehace el hardlink `disc\KINGDOM.IMG`.
   No borra nada.
5. Con el C regenerado, lee **FUNCIONES_A_REVISAR.md** y abre esas funciones en `main_042.c`.

## Orden de lectura para una IA

1. **ESTADO_VERIFICADO.md**: qué es cierto hoy (comprobado con archivos, no con promesas de agentes).
2. **HANDOFF.md**: el traspaso escrito antes (objetivo, hipótesis H-SREG, plan, trampas).
3. **FUNCIONES_A_REVISAR.md**: funciones y direcciones del bloqueo, sin código.
4. `2_ps2rc_cambios/README.md`: qué se cambió en PS2RC y qué versión entró de verdad en el último EBOOT.
5. (Las transcripciones de OpenCode no se publican: contenían datos personales.)
6. `README.md`: mapa completo de carpetas.

## Reglas de trabajo que ya costaron caro

- **No des nada por hecho sin salida de comando.** Los agentes anteriores (OpenCode, modelos gratuitos)
  marcaron cosas como "completado" que nunca se compilaron (ver ESTADO_VERIFICADO.md).
- Tras cada build, comprueba la **fecha del EBOOT** y busca `TRACE: BUILD_ID=` en el log de PPSSPP.
- Cierra PPSSPP antes de copiar un EBOOT (lo bloquea). Entrecomilla rutas con espacios.
- No subas al repo nada generado desde el juego: ISO, archivos del disco, C generado, `.o`, ELF/EBOOT.
