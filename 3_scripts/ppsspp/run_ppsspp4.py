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
    
    # Try various screenshot shortcuts
    shortcuts = [
        (0x7C, "F12"),      # F12
        (0x2A, "PrtSc"),    # Print Screen
        (0xBD, "Minus"),    # - key
        (0xBB, "Equals"),   # = key
    ]
    
    for key_code, name in shortcuts:
        print(f"Trying {name}...")
        try:
            user32 = ctypes.windll.user32
            user32.keybd_event(key_code, 0, 0, 0)  # Key down
            time.sleep(0.1)
            user32.keybd_event(key_code, 0, 2, 0)  # Key up
            time.sleep(2)
            
            if os.path.exists(screenshot_path):
                size = os.path.getsize(screenshot_path)
                print(f"Screenshot saved with {name}: {screenshot_path} ({size} bytes)")
                return
        except Exception as e:
            print(f"{name} failed: {e}")
    
    # If no screenshot, list recent PNGs
    print("No screenshot captured. Recent PNG files:")
    current_time = time.time()
    for root, dirs, files in os.walk(r"C:\PS2_Workspace"):
        for f in files:
            if f.endswith('.png'):
                full = os.path.join(root, f)
                mtime = os.path.getmtime(full)
                if current_time - mtime < 300:  # Within 5 minutes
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