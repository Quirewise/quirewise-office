#ifndef QUIREWISE_CONVERT_H
#define QUIREWISE_CONVERT_H

#include "quirewise/types/format.h"
#include "quirewise/types/status.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*! Shared conversion types.
 *
 * The function surface that used to live here was never implemented and is
 * removed; these are the types the extras headers still exchange.
 *
 * This header re-exports quirewise/types/format.h, including the legacy
 * conversion options type QwLegacyConvertOptions (the former QwConvertOptions
 * name; see the types package migration note). Core's QwConvertOptions from
 * quirewise/core/core.h is a separate type; this header and core/core.h can be
 * included together in either order. */

/*! A top-down 8-bit raster page: channels is 1 (gray) or 3 (RGB). */
typedef struct QwRasterPage {
    const uint8_t *pixels;
    size_t stride;
    uint32_t width;
    uint32_t height;
    int channels;
} QwRasterPage;

/*! Page box selection for raster PDF output. */
#define QW_RASTER_PAGE_MODE_A4 0
#define QW_RASTER_PAGE_MODE_IMAGE 1











#ifdef __cplusplus
}
#endif

#endif
