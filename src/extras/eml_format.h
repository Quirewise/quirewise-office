#ifndef QUIREWISE_EML_FORMAT_H
#define QUIREWISE_EML_FORMAT_H

#include "format_registry.h"

int qwoffice_extra_eml_probe(const void *data, size_t size);
int qwoffice_extra_eml_native_open_layout(const void *data,
                              size_t size,
                              QwInputFormat input_format,
                              const QwLegacyConvertOptions *options,
                              QwLayoutDocument *out_document,
                              QwConvertReport *report);

#endif



