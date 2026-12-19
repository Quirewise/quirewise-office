#ifndef HWPX_PRIVATE_H
#define HWPX_PRIVATE_H

/* Shared HWPX rendering state plus the image-geometry and style-resolution
 * contracts used across the reader's units. Provider-internal, not installed. */

#include <stddef.h>
#include <stdint.h>

#include "quirewise/hwpx.h"
#include "zip_native.h"

/* The XML DOM and codec image types stay behind the office adapters so that
 * this header does not add new private cross-package include edges. */
#include "xml_parser.h"
#include "image_adapter.h"

#if defined(__GNUC__) && !defined(_WIN32)
#define QW_OFFICE_LOCAL __attribute__((visibility("hidden")))
#else
#define QW_OFFICE_LOCAL
#endif

enum {
    HWPX_XML_LIMIT = 16 * 1024 * 1024,
    HWPX_TOTAL_XML_LIMIT = 64 * 1024 * 1024,
    HWPX_HTML_LIMIT = 64 * 1024 * 1024,
    HWPX_MAX_MANIFEST_ITEMS = 512,
    HWPX_MAX_SECTIONS = 128,
    HWPX_MAX_XML_DEPTH = 128,
    HWPX_MAX_XML_NODES = 500000
};

typedef struct HwpxHtml {
    char *data;
    size_t size;
    size_t capacity;
} HwpxHtml;

struct QwHwpxDocument {
    HwpxHtml html;
    size_t section_count;
    size_t omitted_object_count;
};

typedef QwHwpxDocument HwpxOwner;

typedef struct HwpxManifestItem {
    char id[128];
    char href[1024];
    int is_section;
} HwpxManifestItem;

#define HWPX_MAX_CHAR_STYLES 128u

typedef struct HwpxBorderFill {
    int used;
    char color[8];
    char border_color[8];
    unsigned border_px;
} HwpxBorderFill;

typedef struct HwpxCharStyle {
    int used;
    int bold;
    int italic;
    int underline;
    int strikeout;
    int superscript;
    int subscript;
    int spacing_percent;
    unsigned rel_size;
    char color[8];
    char background[8];
} HwpxCharStyle;

typedef struct HwpxParaStyle {
    int used;
    char align[8];
    unsigned intent;
    unsigned left;
    unsigned prev;
    unsigned next;
    unsigned line_percent;
    int page_break;
} HwpxParaStyle;

typedef struct HwpxRenderContext {
    QwZipArchive *zip;
    const HwpxManifestItem *items;
    size_t item_count;
    size_t image_count;
    size_t image_bytes;
    HwpxCharStyle char_styles[HWPX_MAX_CHAR_STYLES];
    HwpxParaStyle para_styles[HWPX_MAX_CHAR_STYLES];
    HwpxBorderFill border_fills[HWPX_MAX_CHAR_STYLES];
} HwpxRenderContext;

QW_OFFICE_LOCAL const char *hwpx_local_name(const char *qualified_name);
QW_OFFICE_LOCAL void *hwpx_extract_entry(QwZipArchive *zip, const char *name, size_t max_size, size_t *out_size);
QW_OFFICE_LOCAL QwXmlNode *hwpx_find_descendant(QwXmlNode *node, const char *local_name, size_t depth, size_t *visited);
QW_OFFICE_LOCAL unsigned hwpx_unit_pixels(const char *value);
QW_OFFICE_LOCAL unsigned hwpx_clip_pixels(const char *value);
/* Image-geometry helpers take a caller-owned, C-heap-backed QwImagePixels and
 * replace its pixels with malloc-owned storage. */
QW_OFFICE_LOCAL void hwpx_crop_image(QwImagePixels *image, unsigned left, unsigned top, unsigned right, unsigned bottom);
QW_OFFICE_LOCAL void hwpx_rotate_image(QwImagePixels *image, int degrees);
QW_OFFICE_LOCAL void hwpx_flip_image(QwImagePixels *image, int horizontal, int vertical);
/* Decode an embedded image and apply crop/rotate/flip geometry. Returns 1 and
 * fills `out` on success; *out_malloc_owned is 1 when the caller must free()
 * out->pixels (geometry applied), 0 when it must call qwimage_pixels_release. */
QW_OFFICE_LOCAL int hwpx_load_embedded_image(const uint8_t *media, size_t media_size,
                                             unsigned clip_left, unsigned clip_top,
                                             unsigned clip_right, unsigned clip_bottom,
                                             int rotation, int flip_horizontal,
                                             int flip_vertical,
                                             QwImagePixels *out, int *out_malloc_owned);
QW_OFFICE_LOCAL int hwpx_flag_value(const char *value);
QW_OFFICE_LOCAL void hwpx_load_char_styles(HwpxRenderContext *context);
QW_OFFICE_LOCAL void hwpx_load_para_styles(HwpxRenderContext *context);
QW_OFFICE_LOCAL void hwpx_load_border_fills(HwpxRenderContext *context);

#endif /* HWPX_PRIVATE_H */
