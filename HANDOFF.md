# HANDOFF: port PS2 -> PSP de Kingdom Hearts (Japan) con PS2RC

Lee este archivo completo antes de tocar nada. Viene de una sesion anterior con otro agente (OpenCode con modelos gratuitos) que dio varios resultados por buenos sin pruebas. Trata como NO verificado todo lo de la seccion 3.

## 1. Objetivo
Port estatico de "Kingdom Hearts (Japan)" (SLPS-25105 v1.01) de PS2 a PSP usando PS2RC (traduce el ELF a C y lo compila con un runtime HLE). Se prueba en PPSSPP v1.20.4 (Windows). Meta inmediata: que el juego pase del splash, enviando datos GIF y llegando al menu principal.

## 2. Rutas (PC anterior; ajusta a este PC)
- Repo PS2RC: C:\PS2_Workspace\PS2RC (toolchain psp-gcc 15.2.0 empaquetada en PS2RC\toolchain\psp; scripts de build en PS2RC\mk\ ; pipeline en PS2RC\ps2rc\pipeline\translate.py y PS2RC\ps2rc\convert\build.py)
- Pack del juego: C:\PS2_Workspace\packs\SLPS-25105_v1.01 (pack.toml con sources = ["src"]; src\hle_gs.c, src\pack_main.c; textpatch.tsv)
- Salida: C:\PS2_Workspace\Output\PS2RC_SLPS25105 (EBOOT.PBP, disc\KINGDOM.IMG hardlink al ISO, discmap.txt)
- Directorio de trabajo de PS2RC: C:\Users\lenovo 100\AppData\Local\PS2RC\work (trans\main_042.c se regenera en cada conversion; EBOOT.PBP, result.json, local.toml, stage_md5.json)
- ISO: Kingdom Hearts (Japan).iso, 3,111,092,224 bytes (hay que copiarlo a este PC; el hardlink y las rutas absolutas de local.toml/iso_meta.bin hay que regenerarlos)
- PPSSPP: PPSSPPWindows64.exe v1.20.4. La ruta de usuario anterior tenia un espacio ("lenovo 100"), lo que rompio lanzamientos desde cmd/Python: entrecomilla siempre.
- Archivos de notas/prompts de la sesion anterior (contexto, no fiables al 100%): notes_run*.md, prompt_run*.md, last_session*.log.

## 3. Lo que NO esta verificado (afirmado por el agente anterior sin pruebas)
- Que el parche del bucle sea persistente y efectivo.
- Que los cambios en hle_mmio.c (registros SIF), el BUILD_ID de hle_splash.c, las trazas TRACE o el "case 122" de hle_syscall.c esten compilados en algun EBOOT probado. En los logs de PPSSPP no aparece BUILD_ID, TRACE, SIF_HLE ni HACK.
- Cualquier "H4 confirmada" o "todo completado": no hay pruebas.
Revisa con git diff / git status lo que realmente cambio en el repo.

## 4. Lo que SI esta verificado
- El pipeline ps2rc.convert llega a [14/14] y produce EBOOT.PBP (8,918,632 bytes).
- Salida grafica: prueba de VRAM PSP (0x88000, 480x272, stride 512) funciona. hle_gs.c (gif_feed/frame) pinta una barra segun paquetes GIF y un cuadrado verde/azul por frame; se ven durante el splash.
- El ISO correcto mide 3,111,092,224 bytes; discmap.txt con 15 archivos ISO9660 + catch-all; disc\KINGDOM.IMG como hardlink al ISO.
- Tras el splash el juego avanza unos 781 frames (~13 s) y queda en un bucle: el log de PPSSPP muestra "hot loops: 00256950 100%", ~725 mil iteraciones por frame, 1 syscall por frame, hooks 0, 1 hilo guest.
- Las fechas de los EBOOT: work\EBOOT.PBP = 26/11 00:57; Output\...\EBOOT.PBP y test\EBOOT.PBP = 26/11 00:29 (obsoletos). Los runs anteriores probaron el viejo.

## 5. Analisis del bloqueo (hipotesis fuerte, no confirmada)
Codigo en fn_002567f8 (main_042.c):
- Lee al inicio el flag 0x460000+21208 (guarda de "ya inicializado") y lo pone a 1 en L_00256838. No es lo que espera el bucle.
- Registra con fn_0025cad0 los handlers de comando SIF 0x80000008, 0x80000009, 0x8000000A, 0x8000000C (RPC_END/BIND/CALL/RDATA), envia con fn_0025cc60 el comando 0x80000002, y en L_00256950 llama fn_0025c7a0(0) en bucle hasta que devuelve distinto de 0. Termina con tail call fn_00254f20(0x80000002, 1).
- Parece sceSifInitRpc (SifInitRpc de ps2sdk). fn_0025c7a0(0) seria sceSifGetSreg(0): espera a que el IOP ponga el registro software 0 (RPC inicializado). Sin IOP emulado, nunca ocurre. Hipotesis H-SREG.
- El bypass "if (1) goto L_00256980" salta la tail call fn_00254f20: no es un arreglo valido.
Verifica leyendo el C de fn_0025c7a0, fn_0025cc60, fn_0025cad0, fn_00254f20, fn_00254f30 y el HLE de SIF/syscalls del runtime antes de implementar.

## 6. Plan sugerido
1. Reproducir el build en este PC con el comando correcto de ps2rc.convert (mirar README, python -m ps2rc.convert --help, result.json). mk\build.sh es un script bash que usa PSPDEV y python3 ps2rc/pack.py; no se lanza con "powershell -Command". Despues de CADA build, comprobar que EBOOT.PBP tiene fecha nueva y copiarlo a donde se prueba.
2. Probar el binario mas nuevo sin cambiar codigo, anadir BUILD_ID al log para saber siempre que binario corre.
3. Confirmar H-SREG leyendo el codigo; si se confirma, restaurar la condicion original del bucle (quitar el bypass de translate.py, build.py y textpatch.tsv, dejandolo tras un flag) y emular la respuesta del IOP en el HLE (hook para fn_0025c7a0 con r4==0 -> 1, o escribir sreg[0]=1 en su tabla al enviar el comando 0x80000002).
4. Esperar mas esperas al IOP despues (sceSifBindRpc, sceSifCallRpc, sceSifCheckStatRpc, lecturas cdvd via KINGDOM.IDX/discmap). Atacarlas una a una con evidencia del log.
5. Captura real_game_check.png con PPSSPP en primer plano para validar visualmente.

## 7. Trampas conocidas
- Pegar prompts multilinea con comillas invertidas en PowerShell los ejecuta como codigo y falla.
- PPSSPP abierto bloquea el archivo test\EBOOT.PBP: cerrarlo antes de copiar.
- Los .c generados se borran al terminar el conversor; main_042.patched.c es una copia guardada a mano en Output.
- Modelos gratuitos de OpenCode tienden a declarar "completado" sin evidencia: exigir salida de comandos.
