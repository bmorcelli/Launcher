"""Patch pinned dependencies for the current ESP-IDF APIs."""

import glob
import os
import re


def patch_epd_painter():
    lib_path = ".pio/libdeps/lilygo-t5-epaper-s3-pro/EPD Painter/src/EPD_Painter.cpp"

    if not os.path.exists(lib_path):
        return

    with open(lib_path, "r", encoding="utf-8") as f:
        content = f.read()

    patched = content.replace(
        "#include <driver/periph_ctrl.h>",
        "#include <esp_private/periph_ctrl.h>",
    )
    patched = re.sub(
        r"""gdma_channel_alloc_config_t dma_chan_config = \{
\s*\.sibling_chan = NULL,
\s*\.direction = GDMA_CHANNEL_DIRECTION_TX,
\s*\.flags = \{ \.reserve_sibling = 0 \},
\s*\};
\s*gdma_new_channel\(&dma_chan_config, &dma_chan\);""",
        """gdma_channel_alloc_config_t dma_chan_config = {};
  gdma_new_ahb_channel(&dma_chan_config, &dma_chan, NULL);""",
        patched,
    )

    if patched != content:
        with open(lib_path, "w", encoding="utf-8") as f:
            f.write(patched)
        print("[PATCH] Patched EPD_Painter.cpp for current ESP-IDF APIs")


patch_epd_painter()

