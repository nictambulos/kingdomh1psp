INSTRUCCIONES PARA OPENCODE (RUN 4)

Trabaja 100% autonomo, sin confirmaciones. Este texto es una instruccion para ti, NO un comando de shell: no lo ejecutes en PowerShell. Para escribir archivos multilinea usa la herramienta de escritura de archivos (no here-strings, no printf, no echo con comillas invertidas). Estas en PowerShell/Windows: no uses printf, grep ni sed; usa Select-String, Get-Content, Get-ChildItem o Python.
Anota todo en C:\PS2_Workspace\notes_run4.md con evidencia literal (comando y salida). Rutas con espacios ("lenovo 100") siempre entrecomilladas. No borres nada: renombra a .bak.
REGLA DURA: no marques ningun paso como completado ni lo des por bueno si no hay salida de comando que lo pruebe. Un paso bloqueado se reporta como BLOQUEADO con la causa y lo que probaste, y se intenta otra via (max. 3 intentos distintos) antes de rendirte.

CONTEXTO
Port PS2 a PSP de Kingdom Hearts (Japan) SLPS-25105 v1.01 con PS2RC, probado en PPSSPP 1.20.4.
- Repo: C:\PS2_Workspace\PS2RC
- Pack: C:\PS2_Workspace\packs\SLPS-25105_v1.01
- Salida: C:\PS2_Workspace\Output\PS2RC_SLPS25105
- Codigo traducido: C:\Users\lenovo 100\AppData\Local\PS2RC\work\trans\main_042.c
Ya hecho en el run 3 (aceptado): ISO = 3,111,092,224 bytes, hardlink disc\KINGDOM.IMG creado; BUILD_ID en hle_splash.c; trazas "enter fn_002567f8" y "reached L_00256980" anadidas; solo 1 coincidencia del parche en fn_002567f8 (sin parches espurios).
Hallazgo del run 3: en fn_002567f8 el bucle es while (r2 == 0), y r2 viene de una lectura de MEMORIA via rt_lw en 0x460000 + 21208 (el run 3 anoto dos direcciones distintas: 0x465380 y 0x460000+21208; recalcula con Python: 21208 decimal = 0x52D8, es decir 0x4652D8. Verifica cual es la correcta mirando el codigo C). Es un flag en memoria del EE, no un registro MMIO. Por eso emular SIF_MSCOM/SMCOM/MSFLG/SMFLG/CTRL en eereg_read probablemente NO desbloquea el bucle.
Fallos del run 3 que debes corregir: (1) dijo que no habia psp-gcc ni PPSSPP, pero en runs anteriores el pipeline llego a [14/14], genero EBOOT.PBP y PPSSPP se lanzo y se capturo pantalla; (2) uso printf en PowerShell y fallo; (3) marco todos los pasos como completados sin compilar ni ejecutar.

PASO A - Recuperar la toolchain y el comando de build que SI funcionaron
- Busca como se compilo antes: lee notes_run.md, notes_run2.md, notes_run3.md, summary.txt, el historial de PowerShell (C:\Users\lenovo 100\AppData\Roaming\Microsoft\Windows\PowerShell\PSReadLine\ConsoleHost_history.txt), los archivos de configuracion y README del repo PS2RC y de ps2rc\convert\build.py (donde se invoca el compilador y que variable de entorno o ruta usa, por ejemplo PSPDEV o una ruta de toolchain).
- Localiza el compilador real: Get-ChildItem limitado a C:\PS2_Workspace, C:\pspdev, C:\msys64, C:\Program Files, C:\Users\lenovo 100 buscando psp-gcc*, mipsallegrex-psp-elf-gcc*, pspsdk*; prueba tambien WSL (wsl -l -v y wsl which psp-gcc). Comprueba las variables de entorno del proceso (PSPDEV, PATH).
- Reproduce el build completo hasta [14/14] con el mismo comando que funciono y confirma que el EBOOT.PBP se regenera (fecha, tamano, SHA256). Guarda el comando exacto en notes_run4.md y en C:\PS2_Workspace\build_cmd.txt para reutilizarlo.

PASO B - Localizar PPSSPP
- Busca PPSSPPWindows64.exe o PPSSPPWindows.exe (Downloads, Desktop, Program Files, C:\PS2_Workspace, y la ruta del acceso directo o proceso si esta abierto: Get-Process PPSSPP*). Anota la ruta. Para lanzar: Start-Process con -FilePath entre comillas y -ArgumentList con la ruta del EBOOT entre comillas (copia el EBOOT a C:\PS2_Workspace\test\ sin espacios).

PASO C - Encontrar quien escribe el flag que desbloquea el bucle
- Con Select-String o Python busca en TODOS los .c generados y en las fuentes HLE (src\*.c, el runtime de PS2RC) otras referencias al mismo offset 21208 con base 0x460000 (lecturas y escrituras: rt_sw, rt_sh, rt_sb, rt_sd). Lista funcion y linea de cada una. Quien lo ESCRIBE en el codigo del juego es candidato a rutina de callback/handler.
- Anade en las funciones de escritura de memoria del runtime (rt_sb, rt_sh, rt_sw, rt_sd) un watchpoint de depuracion: si la direccion cae en [flag-8, flag+8) registra en el log (solo las primeras 20 veces) direccion, valor y funcion/PC actual. Anade tambien log de las primeras 5 lecturas (rt_lw) de esa direccion con su valor.
- Anade log de las primeras 150 llamadas a syscalls/HLE (numero, nombre, argumentos clave) hasta que se entra al bucle. Busca en particular: AddIntcHandler, AddDmacHandler, EnableIntc, EnableDmac, SetVSyncFlag, sceSifSetDmaCallback, sceSifBindRpc, sceSifCallRpc, sceSifCheckStatRpc, CreateThread, StartThread, WakeupThread, iWakeupThread, SetAlarm, WaitSema/SignalSema/iSignalSema.
- Revisa como el HLE de PS2RC trata esos syscalls: en especial si los handlers de interrupcion registrados (VBLANK, DMA de SIF) se invocan alguna vez (por ejemplo por frame en hle_gs_frame) y si los hilos creados con StartThread se ejecutan. Anota que hace hoy cada uno.

PASO D - Hipotesis a decidir con evidencia
Con los logs del paso C decide cual es la causa y registralo:
 H1: el flag lo pone un handler de VBLANK/DMA registrado por el juego que el HLE nunca invoca.
 H2: el flag lo escribe el IOP via DMA SIF como respuesta a una llamada RPC (el HLE tiene que escribir la respuesta en memoria EE).
 H3: lo escribe otro hilo del EE que no se planifica.
 H4: otra causa (describela).

PASO E - Arreglo minimo
- Implementa el arreglo segun la hipotesis confirmada (por ejemplo: invocar el handler registrado en cada frame; escribir la respuesta RPC al completar la llamada; planificar el hilo). Evita escribir valores en la direccion a ciegas. Solo como ultimo recurso, un HACK temporal que escriba un valor distinto de 0 en el flag, claramente marcado en el codigo y en el log como HACK.
- Manten el parche if (1) goto L_00256980 solo como respaldo y registra en el log por cual via sale el flujo (HLE real o parche).
- Si al salir del bucle aparece otro bucle caliente, repite C-E una vez con ese bucle.

PASO F - Compilar, ejecutar, capturar
- Compila con el comando del paso A. Renombra a .bak la captura y los last_session*.log anteriores. Copia el EBOOT a C:\PS2_Workspace\test\, lanza PPSSPP en primer plano (SetForegroundWindow), espera ~30 s, captura a C:\PS2_Workspace\real_game_check.png (debe ser un archivo nuevo: fecha y hash distintos), copia el log a C:\PS2_Workspace\Output\last_session4.log y cierra PPSSPP.
- Confirma en el log que BUILD_ID coincide con la compilacion.

PASO G - Resumen (notes_run4.md y 12 lineas maximo en el chat)
(a) comando de build y toolchain encontrados, (b) ruta de PPSSPP, (c) direccion exacta del flag y quien lo escribe/lee, (d) hipotesis confirmada y evidencia, (e) arreglo aplicado, (f) si se alcanzo L_00256980 y por que via, (g) top de bucles calientes antes y despues, (h) gif packets tras el splash, (i) que muestra la captura, (j) pasos BLOQUEADOS con causa, (k) siguiente bloqueo.

RESTRICCIONES
- No modifiques el ISO original ni el hardlink. No instales paquetes (no hay red). Si un paso falla, reintentalo con otro enfoque (max. 3) antes de marcarlo BLOQUEADO.
