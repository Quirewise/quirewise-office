#ifndef QUIREWISE_HWPX_FORMAT_H
#define QUIREWISE_HWPX_FORMAT_H

#include "format_registry.h"

int qwoffice_extra_hwpx_native_open_layout(const void *data,
                               size_t size,
                               QwInputFormat input_format,
                               const QwLegacyConvertOptions *options,
                               QwLayoutDocument *out_document,
                               QwConvertReport *report);

#endif



