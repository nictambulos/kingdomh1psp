@echo off
cd "C:\PS2_Workspace\PS2RC"
python -m ps2rc.convert "C:\Users\lenovo 100\Downloads\Kingdom Hearts (Japan)\Kingdom Hearts (Japan).iso" --pack SLPS-25105_v1.01 --out "C:\PS2_Workspace\Output" --jobs 8 > "C:\PS2_Workspace\build.log" 2>&1
echo Build completed at %time% >> "C:\PS2_Workspace\build.log"