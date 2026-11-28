/*
 * The only translation unit that includes the restored v0.3 email/HWPX headers.
 */

#include <stdlib.h>
#include <string.h>

#include "quirewise/email.h"
#include "quirewise/hwpx.h"

#include "office_extras_reader.h"

static int qwoffice_extras_reader_copy(QwOfficeExtrasReaderResult *out,
                                      const uint8_t *html, size_t html_size) {
    memset(out, 0, sizeof(*out));
    if (html == NULL || html_size == 0u) {
        return QWOFFICE_EXTRAS_READER_FORMAT;
    }
    out->html = (uint8_t *)malloc(html_size);
    if (out->html == NULL) {
        return QWOFFICE_EXTRAS_READER_OUT_OF_MEMORY;
    }
    memcpy(out->html, html, html_size);
    out->html_size = html_size;
    return QWOFFICE_EXTRAS_READER_OK;
}

int qwoffice_extras_reader_extract(const void *data, size_t size,
                                  const char *format,
                                  QwOfficeExtrasReaderResult *out_result) {
    if (data == NULL || size == 0u || format == NULL || out_result == NULL) {
        return QWOFFICE_EXTRAS_READER_INVALID_ARGUMENT;
    }
    memset(out_result, 0, sizeof(*out_result));
    if (strcmp(format, "eml") == 0) {
        QwEmailDocument *document = NULL;
        const uint8_t *html = NULL;
        size_t html_size = 0u;
        int status = (int)qwoffice_extra_email_parse(data, size, &document);
        if (status != QW_EMAIL_OK) {
            qwoffice_extra_email_document_free(document);
            if (status == QW_EMAIL_ERROR_OUT_OF_MEMORY) {
                return QWOFFICE_EXTRAS_READER_OUT_OF_MEMORY;
            }
            if (status == QW_EMAIL_ERROR_UNSUPPORTED) {
                return QWOFFICE_EXTRAS_READER_UNSUPPORTED;
            }
            if (status == QW_EMAIL_ERROR_RESOURCE_LIMIT) {
                return QWOFFICE_EXTRAS_READER_RESOURCE_LIMIT;
            }
            if (status == QW_EMAIL_ERROR_DECODE) {
                return QWOFFICE_EXTRAS_READER_DECODE;
            }
            return QWOFFICE_EXTRAS_READER_FORMAT;
        }
        html = qwoffice_extra_email_document_html(document, &html_size);
        status = qwoffice_extras_reader_copy(out_result, html, html_size);
        out_result->attachments =
            qwoffice_extra_email_document_attachment_count(document);
        qwoffice_extra_email_document_free(document);
        return status;
    }
    if (strcmp(format, "hwpx") == 0) {
        QwHwpxDocument *document = NULL;
        const uint8_t *html = NULL;
        size_t html_size = 0u;
        int status = (int)qwoffice_extra_hwpx_parse(data, size, &document);
        if (status != QW_HWPX_OK) {
            qwoffice_extra_hwpx_document_free(document);
            if (status == QW_HWPX_ERR_OUT_OF_MEMORY) {
                return QWOFFICE_EXTRAS_READER_OUT_OF_MEMORY;
            }
            if (status == QW_HWPX_ERR_UNSUPPORTED) {
                return QWOFFICE_EXTRAS_READER_UNSUPPORTED;
            }
            if (status == QW_HWPX_ERR_RESOURCE_LIMIT) {
                return QWOFFICE_EXTRAS_READER_RESOURCE_LIMIT;
            }
            if (status == QW_HWPX_ERR_DECODE) {
                return QWOFFICE_EXTRAS_READER_DECODE;
            }
            return QWOFFICE_EXTRAS_READER_FORMAT;
        }
        html = qwoffice_extra_hwpx_document_html(document, &html_size);
        status = qwoffice_extras_reader_copy(out_result, html, html_size);
        out_result->omitted_objects =
            qwoffice_extra_hwpx_document_omitted_object_count(document);
        qwoffice_extra_hwpx_document_free(document);
        return status;
    }
    return QWOFFICE_EXTRAS_READER_UNSUPPORTED;
}

void qwoffice_extras_reader_result_free(QwOfficeExtrasReaderResult *result) {
    if (result == NULL) {
        return;
    }
    free(result->html);
    memset(result, 0, sizeof(*result));
}


