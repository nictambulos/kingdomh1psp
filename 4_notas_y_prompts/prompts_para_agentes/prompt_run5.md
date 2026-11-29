INSTRUCCIONES PARA OPENCODE (RUN 5)

Trabaja 100% autonomo, sin confirmaciones. Este texto es una instruccion para ti, NO un comando de shell: no lo ejecutes en PowerShell. Estas en Windows/PowerShell: no uses printf, grep, sed ni cat; usa Select-String, Get-Content, Get-ChildItem o Python. Para escribir archivos usa la herramienta de escritura de archivos, no here-strings.
Anota todo en C:\PS2_Workspace\notes_run5.md con evidencia literal (comando y salida). Rutas con espacios ("lenovo 100") siempre entrecomilladas. No borres nada: renombra a .bak.
REGLA DURA: no marques nada como completado sin una salida de comando que lo pruebe. Un paso que no puedas hacer se reporta como BLOQUEADO con la causa. Si un build no produce un EBOOT con fecha posterior al inicio de ese build, el paso FALLA (no lo des por bueno).

LO QUE SE DESCUBRIO (verificalo, no lo asumas)
1. Los runs 2, 3 y 4 NO probaron codigo nuevo. Fechas reales: work\EBOOT.PBP (en C:\Users\lenovo 100\AppData\Local\PS2RC\work) = 26/11 00:57, mientras que Output\PS2RC_SLPS25105\EBOOT.PBP y C:\PS2_Workspace\test\EBOOT.PBP = 26/11 00:29. Los logs de PPSSPP del run 4 no contienen BUILD_ID, TRACE, SIF_HLE ni HACK. Ademas el comando "powershell -Command mk\build.sh ..." que reportaste en el run 4 no es un build valido (build.sh es un script bash que necesita bash y PSPDEV).
2. El flag 0x460000+21208 NO es lo que espera el bucle. En fn_002567f8 ese flag es solo una guarda de "ya inicializado": se lee al principio y se pone a 1 en L_00256838. Este codigo es casi seguro sceSifInitRpc (libsif / SifInitRpc de ps2sdk): registra con fn_0025cad0 los handlers de comandos SIF 0x80000008, 0x80000009, 0x8000000A y 0x8000000C (RPC_END, RPC_BIND, RPC_CALL, RPC_RDATA), envia con fn_0025cc60 el comando 0x80000002, y luego en L_00256950 llama a fn_0025c7a0(0) en bucle hasta que devuelve distinto de 0 (probablemente sceSifGetSreg(0): espera a que el IOP ponga el registro software 0 = RPC inicializado). Al salir llama fn_00254f20(0x80000002, 1) como tail call. El bypass "if (1) goto L_00256980" salta esa llamada final, asi que no es un arreglo valido.
3. Hipotesis H-SREG: como no hay IOP, nadie pone el sreg 0 y fn_0025c7a0(0) devuelve 0 para siempre.

PASO 1 - Averiguar el build correcto y probar el binario mas nuevo SIN cambiar codigo
- Lee el README del repo C:\PS2_Workspace\PS2RC, ejecuta "python -m ps2rc.convert --help" dentro del repo, y mira result.json, local.toml y stage_md5.json del directorio work, para saber con que comando se genero el work\EBOOT.PBP de las 00:57 y como se copia luego a Output (pkg_out en el pack.toml). Anota el comando exacto en C:\PS2_Workspace\build_cmd.txt. Descubre tambien por que Output\EBOOT.PBP no se actualizo desde las 00:29.
- Copia work\EBOOT.PBP (el de las 00:57) a C:\PS2_Workspace\test\EBOOT.PBP (haz antes un .bak del existente). Lanza PPSSPP (C:\Users\lenovo 100\Downloads\PPSSPP\PPSSPPWindows64.exe, Start-Process con rutas entrecomilladas), espera 60 s, obten el log de sesion como en el run 4 y copialo a C:\PS2_Workspace\Output\last_session5a.log. Reporta: BUILD_ID presente o no, y la linea "hot loops" (con vtime/frames).

PASO 2 - Confirmar H-SREG leyendo el codigo
- Imprime el codigo C de fn_0025c7a0, fn_0025cc60, fn_0025cad0, fn_00254f20, fn_00254f30, fn_0025be00 y fn_0025be48 (busca la definicion en los .c generados, por ejemplo con Select-String -Pattern "void fn_0025c7a0"). Para fn_0025c7a0 determina de donde lee el valor que devuelve (una tabla en memoria EE? una variable global? que direccion?).
- Busca en el codigo del juego y en el runtime/HLE de PS2RC (src, hle/core, hle/psp) como se implementan hoy los comandos SIF: SifSendCmd, SifAddCmdHandler, SET_SREG (0x80000001), y si alguna parte del HLE simula la respuesta del IOP.
- Concluye con evidencia si H-SREG es correcta.

PASO 3 - Arreglo (solo si H-SREG se confirma)
- Quita el bypass: restaura la condicion original (if (t_) goto L_00256950) en translate.py, build.py y textpatch.tsv, dejandolo desactivado detras de un define o flag (por ejemplo SIF_BYPASS) por si hace falta como respaldo.
- Implementa la respuesta del IOP en el HLE de la forma mas simple que cuadre con el codigo: preferiblemente un hook (hooks.def del pack; mira mk\build.sh y prepare_gen para el formato) para fn_0025c7a0 que devuelva 1 cuando el argumento (r4) sea 0 y, para otros indices, haga lo que haria la funcion original; o bien emula el SET_SREG que haria el IOP escribiendo sreg[0]=1 en la misma tabla que lee fn_0025c7a0 cuando el guest envia el comando 0x80000002 por fn_0025cc60. Anade un log unico: SIF_HLE: sreg0 set.
- Anade las trazas unicas: TRACE enter fn_002567f8 y TRACE exit fn_002567f8 (despues de la tail call), y log de las primeras 100 llamadas a syscalls/HLE con nombre y argumentos.
- Si despues de salir de este bucle aparece otro bucle caliente (la linea hot loops cambia de direccion), analiza ese bucle con el mismo metodo (que espera, a quien llama) y repite este paso como maximo 2 veces. Es esperable que el juego espere despues otras RPC al IOP (sceSifBindRpc, sceSifCallRpc, sceSifCheckStatRpc, cdvd); si es asi, lista que RPC espera y con que argumentos, pero no las implementes todas: reportalas.

PASO 4 - Build y verificacion estricta
- Anota la hora actual antes de compilar. Compila con el comando del paso 1. Despues imprime Name, Length y LastWriteTime de work\EBOOT.PBP, Output\PS2RC_SLPS25105\EBOOT.PBP y test\EBOOT.PBP: los tres deben ser posteriores a la hora anotada. Si no lo son, copia el nuevo a Output y test y explica por que no se copio solo.
- Antes de lanzar, renombra a .bak la captura y los last_session*.log anteriores. Lanza PPSSPP en primer plano (SetForegroundWindow), espera 60 s, captura a C:\PS2_Workspace\real_game_check.png (archivo nuevo), copia el log a Output\last_session5.log, cierra PPSSPP.
- Confirma en el log: BUILD_ID de este build, SIF_HLE, TRACE. Si BUILD_ID no coincide, el paso FALLA.

PASO 5 - Resumen (notes_run5.md y 12 lineas maximo en el chat)
(a) comando de build correcto y por que Output no se actualizaba, (b) resultado de probar el EBOOT de las 00:57 (hot loops), (c) evidencia a favor o en contra de H-SREG, (d) arreglo aplicado, (e) lineas del log que lo prueban (BUILD_ID, SIF_HLE, TRACE), (f) top de bucles calientes antes y despues, (g) gif packets tras el splash, (h) que muestra la captura, (i) pasos BLOQUEADOS con causa, (j) siguiente bloqueo y RPC que se esperan.

RESTRICCIONES
- No modifiques el ISO original ni el hardlink KINGDOM.IMG. No instales paquetes (no hay red). Reintenta un paso fallido con otro enfoque (max. 3) antes de marcarlo BLOQUEADO.
