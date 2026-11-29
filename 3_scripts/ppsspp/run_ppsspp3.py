#!/usr/bin/env python3
import subprocess
import time
import os
import sys
import ctypes

def main():
    eboot_path = r"C:\PS2_Workspace\test\EBOOT.PBP"
    ppsspp_path = r"C:\Users\lenovo 100\Downloads\PPSSPP\PPSSPPWindows64.exe"
    screenshot_path = r"C:\PS2_Workspace\real_game_check.png"
    
    # Launch PPSSPP
    print(f"Launching PPSSPP with {eboot_path}")
    proc = subprocess.Popen([ppsspp_path, eboot_path], 
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    print(f"PPSSPP launched, PID: {proc.pid}")
    
    # Wait for game to start
    time.sleep(30)
    
    # Try to take screenshot using F12
    print("Taking screenshot (F12)")
    try:
        user32 = ctypes.windll.user32
        user32.keybd_event(0x7C, 0, 0, 0)  # Key down
        time.sleep(0.1)
        user32.keybd_event(0x7C, 0, 2, 0)  # Key up
    except Exception as e:
        print(f"F12 failed: {e}")
    
    time.sleep(5)
    
    # Check if screenshot was created
    if os.path.exists(screenshot_path):
        size = os.path.getsize(screenshot_path)
        print(f"Screenshot saved: {screenshot_path} ({size} bytes)")
    else:
        print("Screenshot not found at expected path")
        # List recent PNG files
        print("Recent PNG files:")
        for root, dirs, files in os.walk(r"C:\PS2_Workspace"):
            for f in files:
                if f.endswith('.png'):
                    full = os.path.join(root, f)
                    mtime = os.path.getmtime(full)
                    if mtime > time.time() - 120:  # Within last 2 minutes
                        print(f"  {full} ({os.path.getsize(full)} bytes) - {time.ctime(mtime)}")
    
    # Kill PPSSPP
    proc.terminate()
    try:
        proc.wait(timeout=5)
    except:
        proc.kill()
    
    print("Done")

if __name__ == "__main__":
    main()