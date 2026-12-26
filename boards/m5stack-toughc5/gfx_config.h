#pragma once

// Keep M5GFX's include-order-dependent LovyanGFX base identical in every
// C++ unit, including library sources that include LGFXBase directly.
// Launcher reads files through SD and needs no optional Stream/FS helpers.
#ifdef __cplusplus
#if __has_include(<lgfx/v1/lgfx_filesystem_support.hpp>)
#include <lgfx/v1/lgfx_filesystem_support.hpp>
#endif
#endif
