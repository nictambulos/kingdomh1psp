@echo off
setlocal
rem ===========================================================================
rem  SUBIR_A_GITHUB.bat - sube este repo a https://github.com/nictambulos/kingdomh1psp
rem  Ejecutalo desde la carpeta del repo descomprimida (la que tiene la carpeta .git).
rem  Necesita Git for Windows. Si no lo tienes:  winget install --id Git.Git -e
rem  La primera vez Git abre una ventana para iniciar sesion en GitHub: acepta ahi.
rem ===========================================================================
cd /d "%~dp0.."
where git >nul 2>nul || ( echo Falta Git. Instala con:  winget install --id Git.Git -e   y vuelve a ejecutar. & pause & exit /b 1 )
if not exist ".git" ( echo No veo la carpeta .git aqui: "%CD%" & pause & exit /b 1 )
git remote get-url origin >nul 2>nul || git remote add origin https://github.com/nictambulos/kingdomh1psp.git
git branch -M main
git log --oneline -3
git push -u origin main
if errorlevel 1 ( echo FALLO el push. Copia el mensaje de arriba. & pause & exit /b 1 )
git ls-remote origin main
echo LISTO: https://github.com/nictambulos/kingdomh1psp
pause
