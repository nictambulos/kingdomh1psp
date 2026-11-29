#!/usr/bin/env python3
import subprocess
import time
import os
import sys
import win32gui
import win32con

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
    
    # Bring PPSSPP to foreground
    def enum_handler(hwnd, lparam):
        if win32gui.IsWindowVisible(hwnd):
            title = win32gui.GetWindowText(hwnd)
            if 'PPSSPP' in title.upper():
                win32gui.SetForegroundWindow(hwnd)
                print(f"Bringed to foreground: {title}")
                return False  # Stop enumeration
        return True  # Continue enumeration
    
    win32gui.EnumWindows(enum_handler, None)
    
    # Try to take screenshot - try F12 first
    print("Taking screenshot attempt 1: F12")
    try:
        import ctypes
        user32 = ctypes.windll.user32
        user32.keybd_event(0x7C, 0, 0, 0)  # Key down
        time.sleep(0.1)
        user32.keybd_event(0x7C, 0, 2, 0)  # Key up
    except Exception as e:
        print(f"F12 failed: {e}")
    
    time.sleep(3)
    
    # Try second method - use PrintScreen or menu
    print("Taking screenshot attempt 2: PrintScreen")
    try:
        user32.keybd_event(0x2A, 0, 0, 0)  # PrtSc key down
        time.sleep(0.1)
        user32.keybd_event(0x2A, 0, 2, 0)  # PrtSc key up
    except Exception as e:
        print(f"PrtSc failed: {e}")
    
    time.sleep(3)
    
    # Check if screenshot was created
    if os.path.exists(screenshot_path):
        size = os.path.getsize(screenshot_path)
        print(f"Screenshot saved: {screenshot_path} ({size} bytes)")
    else:
        print("Screenshot not found at expected path")
        # List all PNG files and their timestamps
        for root, dirs, files in os.walk(r"C:\PS2_Workspace"):
            for f in files:
                if f.endswith('.png') and 'real_game' not in f.lower():
                    full = os.path.join(root, f)
                    mtime = os.path.getmtime(full)
                    print(f"  PNG: {full} ({os.path.getsize(full)} bytes) - {time.ctime(mtime)}")
    
    # Kill PPSSPP
    proc.terminate()
    try:
        proc.wait(timeout=5)
    except:
        proc.kill()
    
    print("Done")

if __name__ == "__main__":
    main()