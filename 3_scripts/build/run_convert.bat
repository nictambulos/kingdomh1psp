@echo off
cd /d C:\PS2_Workspace\PS2RC
python -m ps2rc.convert "C:\Users\lenovo 100\Downloads\Kingdom Hearts (Japan)\Kingdom Hearts (Japan).iso" --pack SLPS-25105_v1.01 --out "C:\PS2_Workspace\Output" --jobs 8 --restart > "C:\PS2_Workspace\convert.log" 2>&1
echo DONE_EXIT=%ERRORLEVEL% >> "C:\PS2_Workspace\convert.log"
