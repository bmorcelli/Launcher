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


def patch_arduino_gfx():
    pattern = os.path.join(
        ".pio",
        "libdeps",
        "*",
        "GFX Library for Arduino",
        "src",
        "databus",
        "Arduino_ESP32DSIPanel.cpp",
    )
    for path in glob.glob(pattern):
        with open(path, "r", encoding="utf-8") as f:
            content = f.read()

        patched = content.replace(
            "      .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB565,\n",
            "",
        )
        patched = patched.replace(
            "      .flags = {\n"
            "          .use_dma2d = true,\n"
            "      },\n",
            "",
        )
        if patched != content:
            with open(path, "w", encoding="utf-8") as f:
                f.write(patched)
            print(f"[PATCH] Patched {path} for current ESP-IDF APIs")

    pattern = pattern.replace(
        "Arduino_ESP32DSIPanel.cpp",
        "Arduino_ESP32RGBPanel.cpp",
    )
    for path in glob.glob(pattern):
        with open(path, "r", encoding="utf-8") as f:
            content = f.read()

        patched = content.replace(
            "      .bits_per_pixel = 16,\n",
            "      .in_color_format = LCD_COLOR_FMT_RGB565,\n",
        )
        patched = patched.replace(
            "      .sram_trans_align = 8,\n"
            "      .psram_trans_align = 64,\n",
            "      .dma_burst_size = 64,\n",
        )
        patched = re.sub(
            r"(      \.(?:hsync|vsync|de|pclk)_gpio_num = )(_\w+),",
            r"\1(gpio_num_t)\2,",
            patched,
        )
        patched = patched.replace(
            ".data_gpio_nums = {0},",
            ".data_gpio_nums = {(gpio_num_t)0},",
        )
        patched = re.sub(
            r"(panel_config\.data_gpio_nums\[\d+\] = )(_\w+);",
            r"\1(gpio_num_t)\2;",
            patched,
        )
        if patched != content:
            with open(path, "w", encoding="utf-8") as f:
                f.write(patched)
            print(f"[PATCH] Patched {path} for current ESP-IDF APIs")

    pattern = pattern.replace(
        "Arduino_ESP32RGBPanel.cpp",
        "Arduino_ESP32SPI.cpp",
    )
    for path in glob.glob(pattern):
        with open(path, "r", encoding="utf-8") as f:
            content = f.read()

        patched = re.sub(
            r"#elif CONFIG_IDF_TARGET_ESP32P4\n"
            r".*?"
            r"#pragma GCC diagnostic pop\n",
            """#elif CONFIG_IDF_TARGET_ESP32P4
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
  if (_spi_num == FSPI) {
    PERIPH_RCC_ATOMIC() {
      spi_ll_enable_bus_clock(SPI2_HOST, true);
      spi_ll_reset_register(SPI2_HOST);
      spi_ll_enable_clock(SPI2_HOST, true);
    }
  } else if (_spi_num == HSPI) {
    PERIPH_RCC_ATOMIC() {
      spi_ll_enable_bus_clock(SPI3_HOST, true);
      spi_ll_reset_register(SPI3_HOST);
      spi_ll_enable_clock(SPI3_HOST, true);
    }
  }
#else
  if (_spi_num == FSPI) {
    PERIPH_RCC_ACQUIRE_ATOMIC(PERIPH_GPSPI2_MODULE, ref_count) {
      if (ref_count == 0) {
        PERIPH_RCC_ATOMIC() {
          spi_ll_enable_bus_clock(SPI2_HOST, true);
          spi_ll_reset_register(SPI2_HOST);
          spi_ll_enable_clock(SPI2_HOST, true);
        }
      }
    }
  } else if (_spi_num == HSPI) {
    PERIPH_RCC_ACQUIRE_ATOMIC(PERIPH_GPSPI3_MODULE, ref_count) {
      if (ref_count == 0) {
        PERIPH_RCC_ATOMIC() {
          spi_ll_enable_bus_clock(SPI3_HOST, true);
          spi_ll_reset_register(SPI3_HOST);
          spi_ll_enable_clock(SPI3_HOST, true);
        }
      }
    }
  }
#endif
""",
            content,
            count=1,
            flags=re.DOTALL,
        )
        if patched != content:
            with open(path, "w", encoding="utf-8") as f:
                f.write(patched)
            print(f"[PATCH] Patched {path} for current ESP-IDF APIs")


patch_epd_painter()
patch_arduino_gfx()
