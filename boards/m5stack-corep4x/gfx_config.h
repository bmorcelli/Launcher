#pragma once

// M5GFX 0.3.1 chooses the LovyanGFX base class by include order. The public
// M5GFX header loads this template before LGFXBase, but its own .cpp files
// can load LGFXBase directly. Give every C++ unit the same class layout for LTO.
// Launcher reads files via SD, so it needs no optional Stream/FS image helpers.
#ifdef __cplusplus
#if __has_include(<lgfx/v1/lgfx_filesystem_support.hpp>)
#include <lgfx/v1/lgfx_filesystem_support.hpp>
#endif
#endif
