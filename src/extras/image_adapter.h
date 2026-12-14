#ifndef QUIREWISE_IMAGE_ADAPTER_H
#define QUIREWISE_IMAGE_ADAPTER_H

/* Single office-local entry point for the image package's codec image type.
 *
 * Office adapters need mutable pixel buffers (crop/rotate/flip) from the
 * absorbed codecs, so they include the codec type through this one header
 * instead of reaching into the image package from every translation unit. */

#include "quirewise/image/internal/image.h"

#endif /* QUIREWISE_IMAGE_ADAPTER_H */
