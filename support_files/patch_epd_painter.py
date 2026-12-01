"""
PlatformIO pre-build script to patch incompatible library headers.
Removes driver/periph_ctrl.h includes from EPD_Painter for ESP-IDF v5.3+ compatibility.
"""
import os
import re

def patch_epd_painter():
    lib_path = ".pio/libdeps/lilygo-t5-epaper-s3-pro/EPD Painter/src/EPD_Painter.cpp"
    
    if not os.path.exists(lib_path):
        return
    
    with open(lib_path, 'r') as f:
        content = f.read()
    
    # Remove problematic include
    patched = re.sub(
        r'#include\s+<driver/periph_ctrl\.h>\s*\n',
        '',
        content
    )
    
    if patched != content:
        with open(lib_path, 'w') as f:
            f.write(patched)
        print(f"[PATCH] Patched EPD_Painter.cpp: removed driver/periph_ctrl.h include")

# Run the patch
patch_epd_painter()
