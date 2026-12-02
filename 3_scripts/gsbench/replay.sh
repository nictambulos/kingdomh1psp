# replay.sh <tag> [skip-line]: plays gs_rec.khgs through the GE, saves frame 90 as <tag>.png
o=/c/PS2_Workspace/Output/PS2RC_SLPS25105; S="$TEMP/claude/29abb69cf93759cc/f3763c53-db95-428a-b925-4f8ebf6058a3/scratchpad"
rm -f $o/gs_*.bmp $o/ge_skip.txt; [ -n "$2" ] && echo "$2" > $o/ge_skip.txt
mv $o/gs_rec.off $o/gs_rec.off.hold
powershell -File "C:/Users/lenovo 100/Downloads/PS2_handoff_repo/PS2_handoff_repo/3_scripts/ppsspp/probar_eboot.ps1" -Segundos 70 > /dev/null 2>&1
mv $o/gs_rec.off.hold $o/gs_rec.off; rm -f $o/ge_skip.txt
grep -m1 GESKIP $o/session.log
python -c "from PIL import Image; Image.open(r'C:/PS2_Workspace/Output/PS2RC_SLPS25105/gs_frame_0090.bmp').save(r'$S/$1.png')"
