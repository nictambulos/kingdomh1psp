#!/usr/bin/env python3
import subprocess
import time
import os
import sys
from PIL import ImageGrab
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
    
    # Try to bring window to foreground by sending Alt+Enter or clicking
    print("Trying to focus PPSSPP window...")
    time.sleep(5)
    
    # Try taking screenshot of the screen
    print("Capturing screen...")
    try:
        # Take screenshot of entire screen
        img = ImageGrab.grab()
        print(f"Captured image: {img.size}")
        
        # Save to target path
        img.save(screenshot_path)
        print(f"Saved to {screenshot_path} ({os.path.getsize(screenshot_path)} bytes)")
    except Exception as e:
        print(f"Screenshot failed: {e}")
    
    # Also try F12
    try:
        user32 = ctypes.windll.user32
        user32.keybd_event(0x7C, 0, 0, 0)
        time.sleep(0.1)
        user32.keybd_event(0x7C, 0, 2, 0)
        time.sleep(2)
        
        if os.path.exists(screenshot_path):
            print("F12 screenshot found!")
        else:
            print("F12 screenshot not found")
    except:
        pass
    
    time.sleep(5)
    
    # Kill PPSSPP
    proc.terminate()
    try:
        proc.wait(timeout=5)
    except:
        proc.kill()
    
    print("Done")

if __name__ == "__main__":
    main()