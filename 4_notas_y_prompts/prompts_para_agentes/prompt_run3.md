INSTRUCCIONES PARA OPENCODE (RUN 3)

Trabaja 100% autonomo, sin confirmaciones. Anota TODO en C:\PS2_Workspace\notes_run3.md con evidencia literal (comandos y salidas), no con conclusiones. Las rutas con espacios ("lenovo 100") siempre entrecomilladas. No borres nada: si algo estorba, renombralo a .bak.
IMPORTANTE: este texto es una instruccion para ti, NO un comando de shell. No lo ejecutes en PowerShell. Cuando escribas archivos con contenido multilinea, usa la herramienta de escritura de archivos, no here-strings ni comillas invertidas.

CONTEXTO
Port PS2 a PSP de Kingdom Hearts (Japan) SLPS-25105 v1.01 con PS2RC, probado en PPSSPP 1.20.4.
- Repo: C:\PS2_Workspace\PS2RC
- Pack: C:\PS2_Workspace\packs\SLPS-25105_v1.01
- Salida: C:\PS2_Workspace\Output\PS2RC_SLPS25105
- Codigo traducido: C:\Users\lenovo 100\AppData\Local\PS2RC\work\trans\main_042.c
- ISO origen: C:\Users\lenovo 100\Downloads\Kingdom Hearts (Japan)\Kingdom Hearts (Japan).iso (deberia ser ~3.11 GB)

Estado: en fn_002567f8 el bucle es: int t_ = (c->r[2].d[0] == 0ull); if (t_) goto L_00256950; (espera hasta que r2 != 0). El parche aplicado en main_042.c cambia eso por: if (1) goto L_00256980;. Aun asi el log de PPSSPP muestra "00256950 100%" tras ~781 frames, y real_game_check.png pesa 62,970 bytes tanto antes como ahora (sospechoso). Ademas hay lineas "if (t_) goto L_00256980;" en muchas otras funciones (posible parche global erroneo). Y disc\KINGDOM.IMG desaparecio.

PASO 0 - Restaurar el disco
- Muestra el tamano real en bytes del ISO origen (Get-Item). Si no es ~3.1 GB, busca en Downloads y en PS2_Workspace el ISO correcto (*.iso mayor de 2 GB) y reportalo.
- Recrea C:\PS2_Workspace\Output\PS2RC_SLPS25105\disc\KINGDOM.IMG como hardlink al ISO correcto (cmd /c mklink /H destino origen; mismo volumen C:). Conserva los 15 archivos y discmap.txt. Verifica con fsutil hardlink list y con el tamano.

PASO 1 - Probar que EBOOT ejecuta PPSSPP
- En hle_gs.c (o hle_splash.c) anade un log unico al arrancar: BUILD_ID=<timestamp de compilacion> (genera el timestamp en build, por ejemplo con __DATE__ y __TIME__ o una macro inyectada).
- Renombra a .bak C:\PS2_Workspace\real_game_check.png y los last_session*.log previos antes de ejecutar.
- Tras compilar, copia el EBOOT.PBP nuevo a C:\PS2_Workspace\test\ (sin espacios), renombra a .bak cualquier EBOOT viejo alli, y lanza PPSSPP con Start-Process y la ruta entrecomillada. Confirma en el log que BUILD_ID coincide con el de la compilacion. Si no coincide, PPSSPP corre otro EBOOT: averigua cual (busca EBOOT.PBP recientes y la ruta guardada en "recent" de PPSSPP) y corrigelo.
- Guarda el SHA256 del EBOOT antes y despues de compilar.

PASO 2 - Que espera realmente el bucle
- Imprime las lineas ~2100-2140 de main_042.c (alrededor de L_00256950 y L_00256980) ya parcheadas, y el mismo tramo SIN parchear (regenera en un directorio temporal sin aplicar parches y haz diff).
- Identifica que instruccion produce r2 justo antes de t_ = (r2 == 0): una llamada (jal o jalr a que direccion/funcion), un syscall (que numero) o una lectura de memoria (que direccion). Anota el objetivo y que funcion HLE/stub de PS2RC lo atiende hoy y que devuelve.
- Revisa el origen de las lineas "if (t_) goto L_00256980;" en otras funciones: cuenta cuantas hay, en que funciones, y confirma si las genero la herramienta o un reemplazo global anterior en translate.py, build.py o textpatch.tsv. Si son dano colateral, haz que el parche se aplique SOLO dentro de fn_002567f8 (funcion acotada) y compara con el original.

PASO 3 - Arreglo de raiz
- Si el bucle espera el retorno de una llamada o syscall HLE que devuelve 0: haz que ese HLE devuelva el valor de completado/listo (distinto de 0 segun corresponda). Si lee un flag en memoria o registro SIF (SIF_MSCOM 0x1000F200, SIF_SMCOM 0x1000F210, SIF_MSFLG 0x1000F220, SIF_SMFLG 0x1000F230, SIF_CTRL 0x1000F240), implementa solo ese en hle_mmio.c o en un nuevo hle_sif.c.
- Anade trazas unicas (no por iteracion): TRACE enter fn_002567f8, TRACE reached L_00256980, y los argumentos y valor de retorno de los primeros 5 calls al HLE implicado.
- Manten el parche if (1) goto L_00256980 solo como respaldo temporal y registra en el log cuando el flujo sale por HLE y cuando sale por el parche.
- Si tras salir del bucle aparece otro bucle caliente, repite el analisis del Paso 2 con el nuevo bucle (max. 2 iteraciones).

PASO 4 - Ejecutar y capturar
- Compila hasta [14/14], ejecuta PPSSPP en primer plano (SetForegroundWindow), espera ~30 s, captura a C:\PS2_Workspace\real_game_check.png y verifica que es un archivo NUEVO (fecha y hash distintos al anterior). Copia el log a C:\PS2_Workspace\Output\last_session3.log. Cierra PPSSPP.

PASO 5 - Resumen en notes_run3.md y 10 lineas maximo en el chat
(a) tamano del ISO y estado del hardlink, (b) si BUILD_ID coincide o no, (c) callee o syscall que devuelve r2 y que devolvia, (d) cuantos "if (t_) goto L_00256980;" espurios habia y si se corrigieron, (e) si se alcanzo L_00256980, (f) top de bucles calientes antes y despues, (g) "gif packets" tras el splash, (h) que muestra la captura, (i) siguiente bloqueo.

RESTRICCIONES
- No modifiques el ISO original. No instales paquetes (no hay red). Si un paso falla, reintenta max. 3 veces con otro enfoque antes de seguir.
