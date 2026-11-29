# FUNCIONES_A_REVISAR (listado propio, sin código del juego)

Nombres `fn_XXXXXXXX` = dirección EE de la función en `SLPS_251.05` (así los nombra PS2RC en el C generado).
Están en `%LOCALAPPDATA%\PS2RC\work\trans\main_042.c` después de ejecutar `3_scripts/REGENERAR_C_Y_EBOOT.bat`
(fn_002567f8 empezaba en la línea ~2049 y el bucle estaba en la ~2125 de la última regeneración).
"Según el análisis" = HANDOFF.md, prompt_run5.md, notes_run3/4 y sesiones 08 y 13 de OpenCode. **No confirmado.**

| Función / dirección | Qué hace según el análisis | Qué comprobar |
|---|---|---|
| **fn_002567f8** | Casi seguro **sceSifInitRpc** (SifInitRpc de ps2sdk). Al entrar lee una guarda de "ya inicializado" en `0x460000 + 21208` (= **0x4652D8**; notes_run3/4 anotaron por error 0x465380) y la pone a 1 en `L_00256838`. Registra 4 manejadores de comandos SIF con fn_0025cad0 (0x80000008 RPC_END, 0x80000009 RPC_BIND, 0x8000000A RPC_CALL, 0x8000000C RPC_RDATA), envía el comando **0x80000002** (INIT_CMD) con fn_0025cc60 y luego espera en el bucle 0x256950. Sale por una tail call a fn_00254f20(0x80000002, 1). | Que la guarda no es lo que espera el bucle. Que el bypass `if (1) goto L_00256980` se salta la tail call (no es un arreglo válido). |
| **bucle 0x256950** (`L_00256950`) | Llama a fn_0025c7a0(0) una y otra vez hasta que devuelve ≠ 0. En PPSSPP: "hot loops: 00256950 100%", ~725 000 iteraciones por frame, pocas syscalls, 0 hooks, 1 hilo guest; domina desde el frame ~20 (86 %) y desde el 44 al 100 % (los 781 frames del HANDOFF son el tiempo que estuvo el splash, ver ESTADO_VERIFICADO.md). | Que la condición sea "repetir mientras r2 == 0" justo después de fn_0025c7a0. |
| **fn_0025c7a0** | Probablemente **sceSifGetSreg(n)**: devuelve el registro *software* SIF n. sreg[0] lo pondría el IOP al terminar de iniciar RPC; sin IOP emulado nunca pasa (**hipótesis H-SREG**). | **Ojo:** en ps2sdk, GetSreg lee un arreglo en memoria EE que rellena el manejador del comando 0x80000001 (SET_SREG). Puede que **no** use la syscall 122 (`SifGetReg`, registro hardware). Si es así, el fix de `hle_syscall.c case 122` no sirve: habría que escribir sreg[0]=1 en ese arreglo, o enganchar fn_0025c7a0 con r4==0 → 1. Lee su C para ver de dónde lee. |
| **fn_0025cc60** | Probablemente **sceSifSendCmd**: envía comandos SIF al IOP (aquí 0x80000002). Se llama 8 veces en main_042.c. | Qué espera de vuelta; si el HLE de DMA SIF (canal 5/6) lo completa al instante. |
| **fn_0025cad0** | Probablemente **sceSifAddCmdHandler**: registra un manejador para un id de comando SIF (4 llamadas seguidas en fn_002567f8). | Dónde guarda la tabla de manejadores; sirve para simular la respuesta del IOP llamando al manejador correcto. |
| **fn_00254f20** | Destino de la tail call al final de fn_002567f8, con argumentos (0x80000002, 1). Función corta (definida ~línea 437 de main_042.c). | Qué hace con (0x80000002, 1): ¿marca el comando como atendido o libera un semáforo? |
| **fn_00254f30** | Función vecina (~línea 444), pedida en prompt_run5 junto a fn_00254f20. | Si es el par set/clear de fn_00254f20. |
| fn_0025be00 / fn_0025be48 | Muy llamadas (21 y 24 veces) en main_042.c alrededor de las funciones SIF. Posible par DI/EI, o Wait/SignalSema. | Identificarlas antes de enganchar nada del SIF. |

## Siguientes esperas probables (HANDOFF §6.4)

Tras sceSifInitRpc: sceSifBindRpc → sceSifCallRpc → sceSifCheckStatRpc, y lecturas de CD/DVD
(KINGDOM.IDX + KINGDOM.IMG vía discmap). Atacarlas una a una, con evidencia del log.

## Herramientas propias para mirar estas direcciones

- `3_scripts/analisis/analyze_hotloop.py`: desensambla 0x256940–0x256a10, 0x25B790–0x25B800 y 0x257028–0x257090
  del ELF con el decodificador de PS2RC (cambia la ruta del ELF en la primera línea).
- `3_scripts/analisis/fix_sif.py`: prueba del reemplazo de `case 122` en hle_syscall.c.
