#ifndef QUIREWISE_OFFICE_EXTRAS_READER_H
#define QUIREWISE_OFFICE_EXTRAS_READER_H

#include <stddef.h>
#include <stdint.h>

#define QWOFFICE_EXTRAS_READER_OK 0
#define QWOFFICE_EXTRAS_READER_INVALID_ARGUMENT (-1)
#define QWOFFICE_EXTRAS_READER_OUT_OF_MEMORY (-2)
#define QWOFFICE_EXTRAS_READER_FORMAT (-3)
#define QWOFFICE_EXTRAS_READER_UNSUPPORTED (-4)
#define QWOFFICE_EXTRAS_READER_DECODE (-5)
#define QWOFFICE_EXTRAS_READER_RESOURCE_LIMIT (-6)

typedef struct QwOfficeExtrasReaderResult {
    uint8_t *html;
    size_t html_size;
    size_t attachments;
    size_t omitted_objects;
} QwOfficeExtrasReaderResult;

int qwoffice_extras_reader_extract(const void *data, size_t size,
                                  const char *format,
                                  QwOfficeExtrasReaderResult *out_result);
void qwoffice_extras_reader_result_free(QwOfficeExtrasReaderResult *result);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_OFFICE_EXTRAS_READER_H */


