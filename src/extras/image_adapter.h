#ifndef QUIREWISE_IMAGE_ADAPTER_H
#define QUIREWISE_IMAGE_ADAPTER_H

/* Single office-local entry point for the image package's public pixel type.
 *
 * Office adapters need mutable pixel buffers (crop/rotate/flip) from the
 * public image codecs, so they include the installed pixel interface through
 * this one header instead of reaching into the image package from every
 * translation unit. */

#include "quirewise/image/pixels.h"

#endif /* QUIREWISE_IMAGE_ADAPTER_H */
