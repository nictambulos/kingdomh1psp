@echo off
setlocal EnableExtensions EnableDelayedExpansion
rem ===========================================================================
rem  REGENERAR_C_Y_EBOOT.bat  -  paso 1 en la PC nueva (lo puede correr Claude o tu)
rem
rem  Le pasa TU ISO de Kingdom Hearts (Japan) SLPS-25105 al conversor de PS2RC,
rem  que regenera el C (main_000..045.c en %%LOCALAPPDATA%%\PS2RC\work\trans),
rem  lo compila y crea Output\PS2RC_SLPS25105\EBOOT.PBP. Despues rehace el
rem  hardlink disc\KINGDOM.IMG al ISO. No borra nada.
rem
rem  Uso:   REGENERAR_C_Y_EBOOT.bat "C:\KH\king.iso"  [C:\PS2_Workspace]
rem         (sin argumentos pregunta la ruta del ISO)
rem  Opcional: set NOSPLASH=1 -> sin la pantalla de creditos (pruebas automaticas sin pulsar teclas)
rem  Opcional: set PPSSPP_EXE=C:\ruta\PPSSPPWindows64.exe  -> lo abre al final
rem ===========================================================================

set "ISO=%~1"
set "WS=%~2"
if "%WS%"=="" set "WS=C:\PS2_Workspace"
set "PACK=SLPS-25105_v1.01"
set "OUT=%WS%\Output"
set "DEST=%OUT%\PS2RC_SLPS25105"
set "LOG=%WS%\regenerar_%RANDOM%.log"
set "ISO_BYTES=3111092224"

echo.
echo === [0/6] Comprobaciones ===
if "%ISO%"=="" set /p "ISO=Ruta completa del ISO (ej. C:\KH\king.iso): "
set "ISO=%ISO:"=%"
if not exist "%ISO%" ( echo ERROR: no existe el ISO "%ISO%" & goto :fin_error )
for %%I in ("%ISO%") do set "SIZE=%%~zI"
echo ISO: "%ISO%"  tamano=!SIZE! bytes
if not "!SIZE!"=="%ISO_BYTES%" ( echo AVISO: se esperaban %ISO_BYTES% bytes. Sigue solo si sabes que es tu ISO correcto. & pause )

if not exist "%WS%\PS2RC\ps2rc\convert" ( echo ERROR: falta PS2RC en "%WS%\PS2RC". Instala PS2RC v0.2.1 y aplica el parche: ver RESTAURAR.md & goto :fin_error )
if not exist "%WS%\PS2RC\toolchain\bin\psp-gcc.exe" echo AVISO: no veo la toolchain empaquetada en "%WS%\PS2RC\toolchain" (psp-gcc 15.2.0)
where python >nul 2>nul || ( echo ERROR: no encuentro python en el PATH & goto :fin_error )
python --version

if not exist "%WS%\PS2RC\games\%PACK%\pack.toml" (
  echo AVISO: "%WS%\PS2RC\games\%PACK%" no existe; intento enlazar el pack...
  if not exist "%WS%\packs\%PACK%\pack.toml" ( echo ERROR: falta el pack en "%WS%\packs\%PACK%" ^(copialo desde 1_pack del repo^) & goto :fin_error )
  if not exist "%WS%\PS2RC\games" mkdir "%WS%\PS2RC\games"
  mklink /J "%WS%\PS2RC\games\%PACK%" "%WS%\packs\%PACK%"
)
if exist "%WS%\local.toml" if not exist "%WS%\PS2RC\local.toml" copy /Y "%WS%\local.toml" "%WS%\PS2RC\local.toml" >nul

echo.
echo === [1/6] Sintaxis de translate.py (el parche dejo un IndentationError conocido) ===
python -c "import ast,sys;ast.parse(open(r'%WS%\PS2RC\ps2rc\pipeline\translate.py',encoding='utf-8').read());print('translate.py OK')"
if errorlevel 1 (
  echo ERROR: translate.py no compila. Arreglalo antes ^(ver 2_ps2rc_cambios\README.md, punto "translate.py"^).
  goto :fin_error
)

echo.
echo === [2/6] Conversion PS2RC: ISO -^> C -^> EBOOT (unos 20 min). Log: "%LOG%" ===
set "EXTRA="
if "%NOSPLASH%"=="1" set "EXTRA=--no-splash"
set /a JOBS=%NUMBER_OF_PROCESSORS%
if %JOBS% GTR 8 set JOBS=8
if %JOBS% LSS 1 set JOBS=2
pushd "%WS%\PS2RC"
python -m ps2rc.convert "%ISO%" --pack %PACK% --out "%OUT%" --jobs %JOBS% --restart %EXTRA% > "%LOG%" 2>&1
set "RC=%ERRORLEVEL%"
popd
echo DONE_EXIT=%RC%>> "%LOG%"
powershell -NoProfile -Command "Get-Content -LiteralPath '%LOG%' -Tail 25"
if not "%RC%"=="0" ( echo ERROR: ps2rc.convert termino con codigo %RC%. Mira "%LOG%". & goto :fin_error )

echo.
echo === [3/6] Resultado ===
if not exist "%DEST%\EBOOT.PBP" ( echo ERROR: no se creo "%DEST%\EBOOT.PBP" & goto :fin_error )
for %%E in ("%DEST%\EBOOT.PBP") do echo EBOOT.PBP  %%~zE bytes  fecha %%~tE
set "CJ=%LOCALAPPDATA%\PS2RC\work\steps\compile.json"
if exist "%CJ%" powershell -NoProfile -Command "$u=(Get-Content -Raw -LiteralPath '%CJ%' | ConvertFrom-Json).compile.units; Write-Output ('unidades compiladas: ' + $u); if ($u -eq 0) { Write-Output 'AVISO: 0 unidades compiladas = se reutilizo la cache; renombra %%LOCALAPPDATA%%\PS2RC\work\build\obj y repite' }"
if exist "%LOCALAPPDATA%\PS2RC\work\trans\main_042.c" ( echo C regenerado: "%LOCALAPPDATA%\PS2RC\work\trans\main_042.c" ) else ( echo AVISO: no veo main_042.c en %%LOCALAPPDATA%%\PS2RC\work\trans )

echo.
echo === [4/6] Hardlink disc\KINGDOM.IMG -^> ISO ===
if not exist "%DEST%\disc" mkdir "%DEST%\disc"
if exist "%DEST%\disc\KINGDOM.IMG" (
  echo Ya existe "%DEST%\disc\KINGDOM.IMG" - no se toca.
) else (
  mklink /H "%DEST%\disc\KINGDOM.IMG" "%ISO%"
  if errorlevel 1 echo AVISO: no se pudo crear el hardlink ^(el ISO debe estar en la misma unidad NTFS^). Copia el ISO como "%DEST%\disc\KINGDOM.IMG" a mano.
)
for %%K in ("%DEST%\disc\KINGDOM.IMG") do echo KINGDOM.IMG %%~zK bytes

echo.
echo === [5/6] discmap.txt ===
if exist "%DEST%\discmap.txt" ( type "%DEST%\discmap.txt" ) else ( echo AVISO: no hay discmap.txt )
findstr /C:"KINGDOM.IMG" "%DEST%\discmap.txt" >nul 2>nul || echo NOTA: discmap.txt no tiene entrada RAW de KINGDOM.IMG ^(lsn 0^). El cambio de hle_disc.c la usa para sectores fuera del arbol ISO9660: ver HANDOFF.md / FUNCIONES_A_REVISAR.md.

echo.
echo === [6/6] Copia de prueba en "%WS%\test" (sin espacios en la ruta) ===
if not exist "%WS%\test" mkdir "%WS%\test"
copy /Y "%DEST%\EBOOT.PBP" "%WS%\test\EBOOT.PBP" >nul && echo Copiado a "%WS%\test\EBOOT.PBP"
if defined PPSSPP_EXE if exist "%PPSSPP_EXE%" ( echo Abriendo PPSSPP... & start "" "%PPSSPP_EXE%" "%DEST%\EBOOT.PBP" )

echo.
echo LISTO. Siguiente: abrir "%DEST%\EBOOT.PBP" en PPSSPP v1.20.4 y comparar el log con 6_logs\ppsspp.
echo Busca en el log "TRACE: BUILD_ID=" para confirmar que corre este build.
endlocal & exit /b 0

:fin_error
echo.
echo FALLO. Nada se borro. Revisa el mensaje de arriba.
endlocal & exit /b 1
