"""Enable the pinned Arduino_GFX QSPI bus on ESP32-S31 for Mosaico.

The same driver is already used by supported chips. Keep this patch scoped to
the Mosaico env so other board builds retain the pinned submodule verbatim.
"""

from pathlib import Path

Import("env")  # type: ignore[name-defined]


root = Path(env.subst("$PROJECT_DIR"))
for name in ("Arduino_ESP32QSPI.h", "Arduino_ESP32QSPI.cpp"):
    path = root / "lib" / "Arduino_GFX" / "src" / "databus" / name
    content = path.read_text(encoding="utf-8")
    old = "CONFIG_IDF_TARGET_ESP32C5)"
    new = "CONFIG_IDF_TARGET_ESP32C5 || CONFIG_IDF_TARGET_ESP32S31)"
    if old not in content and new not in content:
        raise RuntimeError(f"Arduino_GFX QSPI target guard changed: {path}")
    patched = content.replace(old, new)
    if patched != content:
        path.write_text(patched, encoding="utf-8")
        print(f"[PATCH] S31 QSPI support: {name}")

# The generic CO5300 table omits the Mosaico panel's page-20 power setup and
# longer wake timings. Match the Espressif BSP's v1.2 cold-start sequence.
panel = root / "lib" / "Arduino_GFX" / "src" / "display" / "Arduino_CO5300.h"
content = panel.read_text(encoding="utf-8")
old_delay = "    DELAY, CO5300_SLPOUT_DELAY,"
new_delay = """#if defined(ESP_MOSAICO_V12)
    DELAY, 255, DELAY, 255, DELAY, 90,
#else
    DELAY, CO5300_SLPOUT_DELAY,
#endif"""
old_page = "    WRITE_C8_D8, 0xFE, 0x00,"
new_page = """#if defined(ESP_MOSAICO_V12)
    WRITE_C8_D8, 0xFE, 0x20,
    WRITE_C8_D8, 0x19, 0x10,
    WRITE_C8_D8, 0x1C, 0xA0,
#endif
    WRITE_C8_D8, 0xFE, 0x00,"""
old_end = "    DELAY, 10};"
new_end = """#if defined(ESP_MOSAICO_V12)
    DELAY, 255, DELAY, 255, DELAY, 90};
#else
    DELAY, 10};
#endif"""
# Set the normal brightness and full 480 x 480 window before turning the
# panel on. 0x01df is the inclusive last column/row in the Mosaico BSP.
old_on = """    WRITE_C8_D8, CO5300_W_WDBRIGHTNESSVALHBM, 0xFF,
    WRITE_COMMAND_8, CO5300_C_DISPON, // Display ON
    WRITE_C8_D8, CO5300_W_WDBRIGHTNESSVALNOR, 0xBF, // Brightness adjustment"""
new_on = """#if defined(ESP_MOSAICO_V12)
    WRITE_C8_D8, CO5300_W_WDBRIGHTNESSVALNOR, 0xFF,
    WRITE_C8_D8, CO5300_W_WDBRIGHTNESSVALHBM, 0xFF,
    WRITE_C8_BYTES, CO5300_W_CASET, 4, 0x00, 0x00, 0x01, 0xDF,
    WRITE_C8_BYTES, CO5300_W_PASET, 4, 0x00, 0x00, 0x01, 0xDF,
    WRITE_COMMAND_8, CO5300_C_DISPON,
#else
""" + old_on + """
#endif"""
for old, new in ((old_delay, new_delay), (old_page, new_page), (old_on, new_on), (old_end, new_end)):
    # Each replacement retains the original line for other boards. Replacing
    # that line again would duplicate the power commands on every rebuild.
    if new in content:
        continue
    if content.count(old) != 1:
        raise RuntimeError(f"Arduino_GFX CO5300 init table changed: {old}")
    content = content.replace(old, new)
if content != panel.read_text(encoding="utf-8"):
    panel.write_text(content, encoding="utf-8")
    print("[PATCH] Mosaico CO5300 cold-start commands")
