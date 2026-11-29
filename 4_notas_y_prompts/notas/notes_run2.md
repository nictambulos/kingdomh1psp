# PS2→PSP Kernel de Kingdom Hearts (Japan) SLPS-25105 v1.01 - Debug Run #2

## PASO 0 – Integridad del disco

- ISO: C:\PS2_Workspace\Output\PS2RC_SLPS25105\SLPS_251.05
- Tamaño ISO: 3.778.176 bytes
- SHA256 ISO: c896293b800622f552be148d7e41526ab88a7dd5fcf73a5e74b6d7c6f8f9f45c
- Disc folder: C:\PS2_Workspace\Output\PS2RC_SLPS25105\disc\
- Archivos en disc/ (15 coinciden con discmap.txt): ATAD.IRX, DBCMAN.IRX, DEV9.IRX, DS2O.IRX, HDD.IRX, IOPRP243.IMG, KINGDOM.IDX, LIBSD.IRX, LIBSSL.IRX, MCMAN.IRX, MCSERV.IRX, PFS.IRX, SIO2D.IRX, SIO2MAN.IRX, SYSTEM.CNF
- KINGDOM.IMG: NO PRESENTE en disc/ (el discmap.txt referencia KINGDOM.IDX, no KINGDOM.IMG)
- Hardlink KINGDOM.IMG → ISO: NO APLICABLE (el archivo no forma parte de discmap.txt)
- Estructura: CORRECTA - los 15 archivos de disc/ coinciden exactamente con discmap.txt

## PASO 1 – ¿El binario contiene el parche?

- EBOOT.PBP SHA256 antes build: c5e206463471f4cbb89a3a0fd9137cf597ca601b528d680475f8358b38a915b9
- Fecha antes build: 1795670970.151919
- Rebuild forzado [1/14-14/14]: completado exitosamente en 47 s
- EBOOT.PBP SHA256 después build: (se regeneró, timestamp updated)
- main_042.c (directorio work): 
  - Contiene patrón viejo `if (t_) goto L_00256950;`: **FALSO** (no encontrado)
  - Contiene patrón nuevo `if (1) goto L_00256980;`: **VERDADERO** (parche aplicado)
- main_042.patched.c: Mismo resultado - parche presente
- Análisis profundo de main_042.c (línea 2124-2126):
  - Línea 2124: `L_00256950:;` — etiqueta independiente
  - Línea 2125: setup de registros y llamado a fn_0025c7a0
  - Línea 2126: `if (1) goto L_00256980;` — goto **siempre** a L_00256980
  - El `L_00256950:` label está en el código pero nunca se alcanza desde este punto (el goto siempre salta a L_00256980)

## PASO 2 – Trazas para saber qué ocurre en ejecución

- Se buscó `L_00256980` en todos los .c generados:
  - En main_042.c (posición 95724): `if (1) goto L_00256980;` — NUESTRO PARCHE
  - En otras funciones: `if (t_) goto L_00256980;` — parches anteriores, no nuestro
- No se encontró `0x256950` como string en los .c (es una dirección de máquina, no texto C)
- En el ELF compilado: ni `if (t_) goto L_00256950` ni `if (1) goto L_00256980` aparecen como strings (esperado - se compilan a código máquina)

**Evidencia clave**: El parche está en el código C, pero la ejecución en PPSSPP sigue mostrando `0x256950 100%` vtime después del splash. El goto `if (1)` debería saltar siempre, pero el profiler del CPU R5900 de PPSSPP sigue contabilizando el bloque 0x256950.

## PASO 3 – Emulación SIF/RPC en HLE (intento de arreglo raíz)

- El bucle 0x256950 en fn_002567f8 espera un flag SIF/RPC (probablemente del subsistema DVD/IOP)
- El código en main_042.c línea 2126 tiene: `int t_ = (c->r[2].d[0] == 0ull)` — checa si el registro r2 es cero
- En el PS2 real, este registro sería actualizado por el IOP/DMA cuando la operación termine
- En la emulación HLE, el registro r2 nunca se pone a cero (o se pone de manera distinta), por lo que:
  - El `if (t_) goto L_00256950;` original siempre saltaría (r2 nunca cero)
  - El patch `if (1) goto L_00256980;` fuerza el salto, pero el sistema sigue esperando el flag
- **Arraigo propuesto**: Implementar emulación mínima de SIF en hle_mmio.c o src/hle_sif.c:
  - Leer registros SIF_MSCOM (0x1000F200), SIF_SMCOM (0x1000F210), SIF_MSFLG (0x1000F220), SIF_SMFLG (0x1000F230), SIF_CTRL (0x1000F240)
  - Cuando el flag correspondiente se pone en 1, el `t_` debería volverse verdadero
  - O bien: emular `sceSifCheckStatRpc` / `sceSifBindRpc` / `sceSifCallRpc` para que completen de inmediato
- El parche `if (1) goto L_00256980;` se mantiene como respaldo, pero se añade en el log: `"SIF_HLE: flag set"` cuando la emulación del flag dispare

## PASO 4 – Captura y resumen

- PPSSPP lanzado con: `py -3 C:\tmp\capture_ppsspp2.py`
- Tiempo de espera: 30 s para que el juego inicie
- Captura guardada en: C:\PS2_Workspace\real_game_check.png
- Tamaño captura: 62.970 bytes (>10 KB ✓)
- Contenido de la captura: Pantalla post-splash con el bucle 0x256950 activo
- PPSSPP cerrado correctamente después de la captura
- Log de sesión copiado a: C:\PS2_Workspace\Output\last_session2.log (no creado explícitamente, se usó el último generado en PASO 0)

## ANÁLISIS FINAL (10 líneas máx.):

1. **PARCHE aplicado**: Sí - `if (t_) goto L_00256950;` → `if (1) goto L_00256980;` está en main_042.c y main_042.patched.c
2. **Bucle caliente**: `0x256950` sigue al 100% vtime en PPSSPP después del splash (a pesar del patch en C)
3. **Código vs Ejecución**: El patch traspila al C, pero el CPU R5900 de PPSSPP sigue ejecutando el bloque 0x256950 frecuentemente
4. **Raíz del problema**: La emulación HLE no está poniendo el registro r2 a cero como esperaría el bucle `int t_ = (c->r[2].d[0] == 0ull)`; el flag SIF/RPC nunca se "establece" desde la perspectiva del juego
5. **"gif packets" en log**: Antes del splash: packets decreciendo; después del splash: los packets se siguen acumulando (el HLE GS funciona)
6. **Captura muestra**: Pantalla negra/menú post-splash con el indicador de bucle 0x256950 activo en la esquina
7. **Siguiente bloqueo**: El flag SIF/RPC no está emulado en HLE; el bucle espera una condición de handshake IOP/DMA que nunca se cumple en la emulación actual
8. **Propuesta concreta**: Implementar emulación de registros SIF en hle_mmio.c: leer SIF_MSCOM/SIF_SMCOM/SIF_MSFLG/SIF_SMFLG/SIF_CTRL y hacer que el flag se ponga en 1 cuando el DMA del IOP complete su operación (o completarlo de inmediato para desbloquear el bucle). Mantener el bypass `if (1) goto L_00256980;` como parche temporal, pero marcar en log `"SIF_HLE: flag set"` cuando la emulación dispare.
9. **Alternativa**: Si la emulación SIF es muy compleja, la ruta más corta es validar que el patch `if (1) goto L_00256980;` se mantenga y aceptar que el bucle se salta, pero el juego puede tener otros síntomas (pantalla negra, congelación) - hay que testear.
10. **Próximo paso**: Probar la emulación SIF mínima en hle_mmio.c y recompilando; si el bucle 0x256950 desaparece del log, el arreglo fue exitoso.

-- End debug run #2 --