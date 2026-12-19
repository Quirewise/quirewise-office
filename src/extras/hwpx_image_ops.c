/* HWPX drawing geometry: HWP unit conversion, cropping, rotation and
 * flipping of decoded images. */

#include <stdlib.h>
#include <string.h>

#include "hwpx_private.h"

static size_t hwpx_image_bytes_per_pixel(QwImagePixelFormat format)
{
    switch (format) {
    case QWIMAGE_PIXEL_GRAY8: return 1u;
    case QWIMAGE_PIXEL_RGB24: return 3u;
    case QWIMAGE_PIXEL_RGBA32: return 4u;
    default: return 0u;
    }
}

QW_OFFICE_LOCAL int hwpx_load_embedded_image(const uint8_t *media,
                                             size_t media_size,
                                             unsigned clip_left,
                                             unsigned clip_top,
                                             unsigned clip_right,
                                             unsigned clip_bottom,
                                             int rotation,
                                             int flip_horizontal,
                                             int flip_vertical,
                                             QwImagePixels *out,
                                             int *out_malloc_owned)
{
    QwImagePixels decoded;
    int needs_geometry;
    memset(out, 0, sizeof(*out));
    *out_malloc_owned = 0;
    if (!media || !media_size) return 0;
    memset(&decoded, 0, sizeof(decoded));
    if (qwimage_pixels_decode(media, media_size, &decoded) != QW_STATUS_OK ||
        !decoded.pixels || decoded.size == 0u || decoded.stride == 0u) {
        qwimage_pixels_release(&decoded);
        return 0;
    }
    needs_geometry = clip_left || clip_top || clip_right || clip_bottom ||
                     rotation || flip_horizontal || flip_vertical;
    if (!needs_geometry) {
        *out = decoded;
        return 1;
    }
    *out = decoded;
    out->pixels = (uint8_t *)malloc(decoded.size);
    if (!out->pixels) {
        memset(out, 0, sizeof(*out));
        qwimage_pixels_release(&decoded);
        return 0;
    }
    memcpy(out->pixels, decoded.pixels, decoded.size);
    qwimage_pixels_release(&decoded);
    *out_malloc_owned = 1;
    if (clip_left || clip_top || clip_right || clip_bottom)
        hwpx_crop_image(out, clip_left, clip_top, clip_right, clip_bottom);
    hwpx_rotate_image(out, rotation);
    hwpx_flip_image(out, flip_horizontal, flip_vertical);
    return 1;
}

QW_OFFICE_LOCAL unsigned hwpx_unit_pixels(const char *value)
{
    char *end = NULL;
    double number;
    if (!value || !value[0]) return 0u;
    number = strtod(value, &end);
    if (end == value || number <= 0.0) return 0u;
    number = number * 96.0 / 7200.0;
    if (number < 8.0) return 8u;
    if (number > 720.0) return 720u;
    return (unsigned)(number + 0.5);
}

QW_OFFICE_LOCAL unsigned hwpx_clip_pixels(const char *value)
{
    char *end = NULL;
    double number;
    if (!value || !value[0]) return 0u;
    number = strtod(value, &end);
    if (end == value || number <= 0.0) return 0u;
    number = number * 96.0 / 7200.0;
    if (number > 8192.0) number = 8192.0;
    return (unsigned)(number + 0.5);
}

QW_OFFICE_LOCAL void hwpx_crop_image(QwImagePixels *image, unsigned left, unsigned top,
                            unsigned right, unsigned bottom)
{
    uint32_t crop_x;
    uint32_t crop_y;
    uint32_t crop_width;
    uint32_t crop_height;
    size_t bytes_per_pixel;
    size_t new_stride;
    uint8_t *pixels;
    uint32_t row;
    if (!image || !image->pixels || !image->width || !image->height) return;
    bytes_per_pixel = hwpx_image_bytes_per_pixel(image->format);
    if (bytes_per_pixel == 0u) return;
    if (left >= image->width || top >= image->height) return;
    crop_x = left;
    crop_y = top;
    if (right >= image->width - crop_x) right = 0u;
    if (bottom >= image->height - crop_y) bottom = 0u;
    crop_width = image->width - crop_x - right;
    crop_height = image->height - crop_y - bottom;
    if (!crop_width || !crop_height) return;
    new_stride = (size_t)crop_width * bytes_per_pixel;
    if (new_stride / bytes_per_pixel != crop_width ||
        new_stride > SIZE_MAX / crop_height)
        return;
    pixels = (uint8_t *)malloc(new_stride * crop_height);
    if (!pixels) return;
    for (row = 0u; row < crop_height; ++row) {
        memcpy(pixels + (size_t)row * new_stride,
               image->pixels +
                   (size_t)(crop_y + row) * image->stride +
                   (size_t)crop_x * bytes_per_pixel,
               new_stride);
    }
    free(image->pixels);
    image->pixels = pixels;
    image->size = new_stride * crop_height;
    image->stride = new_stride;
    image->width = crop_width;
    image->height = crop_height;
}

QW_OFFICE_LOCAL void hwpx_rotate_image(QwImagePixels *image, int degrees)
{
    size_t bytes_per_pixel;
    uint32_t new_width;
    uint32_t new_height;
    size_t new_stride;
    uint8_t *pixels;
    uint32_t y;
    uint32_t x;
    if (!image || !image->pixels || !image->width || !image->height) return;
    degrees %= 360;
    if (degrees < 0) degrees += 360;
    if (degrees == 0) return;
    if (degrees != 90 && degrees != 180 && degrees != 270) return;
    bytes_per_pixel = hwpx_image_bytes_per_pixel(image->format);
    if (bytes_per_pixel == 0u) return;
    if (degrees == 180) {
        new_width = image->width;
        new_height = image->height;
    } else {
        new_width = image->height;
        new_height = image->width;
    }
    new_stride = (size_t)new_width * bytes_per_pixel;
    if (new_stride / bytes_per_pixel != new_width ||
        new_stride > SIZE_MAX / new_height)
        return;
    pixels = (uint8_t *)malloc(new_stride * new_height);
    if (!pixels) return;
    for (y = 0u; y < image->height; ++y) {
        for (x = 0u; x < image->width; ++x) {
            uint32_t dst_x;
            uint32_t dst_y;
            const uint8_t *source =
                image->pixels + (size_t)y * image->stride +
                (size_t)x * bytes_per_pixel;
            uint8_t *target;
            if (degrees == 90) {
                dst_x = image->height - 1u - y;
                dst_y = x;
            } else if (degrees == 180) {
                dst_x = image->width - 1u - x;
                dst_y = image->height - 1u - y;
            } else {
                dst_x = y;
                dst_y = image->width - 1u - x;
            }
            target = pixels + (size_t)dst_y * new_stride +
                     (size_t)dst_x * bytes_per_pixel;
            memcpy(target, source, bytes_per_pixel);
        }
    }
    free(image->pixels);
    image->pixels = pixels;
    image->size = new_stride * new_height;
    image->stride = new_stride;
    image->width = new_width;
    image->height = new_height;
}

QW_OFFICE_LOCAL void hwpx_flip_image(QwImagePixels *image, int horizontal, int vertical)
{
    size_t bytes_per_pixel;
    size_t stride;
    uint8_t *pixels;
    uint32_t y;
    uint32_t x;
    if (!image || !image->pixels || !image->width || !image->height) return;
    if (!horizontal && !vertical) return;
    bytes_per_pixel = hwpx_image_bytes_per_pixel(image->format);
    if (bytes_per_pixel == 0u) return;
    stride = (size_t)image->width * bytes_per_pixel;
    if (stride / bytes_per_pixel != image->width ||
        stride > SIZE_MAX / image->height)
        return;
    pixels = (uint8_t *)malloc(stride * image->height);
    if (!pixels) return;
    for (y = 0u; y < image->height; ++y) {
        for (x = 0u; x < image->width; ++x) {
            uint32_t src_x = horizontal ? image->width - 1u - x : x;
            uint32_t src_y = vertical ? image->height - 1u - y : y;
            memcpy(pixels + (size_t)y * stride + (size_t)x * bytes_per_pixel,
                   image->pixels + (size_t)src_y * image->stride +
                       (size_t)src_x * bytes_per_pixel,
                   bytes_per_pixel);
        }
    }
    free(image->pixels);
    image->pixels = pixels;
    image->size = stride * image->height;
    image->stride = stride;
}
