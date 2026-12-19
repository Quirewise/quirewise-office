#ifndef EML_DECODE_H
#define EML_DECODE_H

/* Shared EML reader state and the RFC 2047/2231 decoding entry points. These
 * are provider-internal contracts, not installed API. */

#include <stddef.h>
#include <stdint.h>

#include "eml_format.h"
#include "text_buffer.h"

#if defined(__GNUC__) && !defined(_WIN32)
#define QW_OFFICE_LOCAL __attribute__((visibility("hidden")))
#else
#define QW_OFFICE_LOCAL
#endif

enum {
    EML_MAX_INPUT_BYTES = 64 * 1024 * 1024,
    EML_MAX_HEADER_BYTES = 256 * 1024,
    EML_MAX_HEADER_VALUE = 4096,
    EML_MAX_BOUNDARY = 256,
    EML_MAX_PARTS = 512,
    EML_MAX_DEPTH = 16,
    EML_MAX_ATTACHMENTS = 128,
    EML_MAX_ATTACHMENT_BYTES = 64 * 1024 * 1024,
    EML_MAX_TEXT_BYTES = 16 * 1024 * 1024,
    EML_MAX_HTML_BYTES = 20 * 1024 * 1024,
    EML_MAX_OUTPUT_BYTES = 128 * 1024 * 1024
};

typedef struct EmlHeaders {
    char from[EML_MAX_HEADER_VALUE];
    char to[EML_MAX_HEADER_VALUE];
    char cc[EML_MAX_HEADER_VALUE];
    char reply_to[EML_MAX_HEADER_VALUE];
    char date[EML_MAX_HEADER_VALUE];
    char subject[EML_MAX_HEADER_VALUE];
    char message_id[EML_MAX_HEADER_VALUE];
    char content_type[EML_MAX_HEADER_VALUE];
    char transfer_encoding[128];
    char disposition[EML_MAX_HEADER_VALUE];
    char content_id[1024];
} EmlHeaders;

typedef struct EmlOwner {
    char *html;
    QwTextBuffer body;
    QwAttachment attachments[EML_MAX_ATTACHMENTS];
    size_t attachment_count;
    size_t attachment_bytes;
    size_t part_count;
    int body_priority;
    int has_body;
    int had_unsupported_part;
    int had_charset_fallback;
    int had_encoded_header;
    int had_resource_skip;
    int had_malformed_header;
    int fatal_error;
    QwAttachmentSet attachment_set;
} EmlOwner;

QW_OFFICE_LOCAL int eml_append_literal(QwTextBuffer *buffer, const char *text);
QW_OFFICE_LOCAL int eml_append_codepoint(QwTextBuffer *buffer, unsigned long cp);
QW_OFFICE_LOCAL int eml_ascii_equal(const char *left, const char *right);
QW_OFFICE_LOCAL int eml_span_equal(const uint8_t *data, size_t size, const char *text);
QW_OFFICE_LOCAL int eml_append_decoded_header(EmlOwner *owner, QwTextBuffer *buffer, const char *header);
QW_OFFICE_LOCAL int eml_append_decoded_text(EmlOwner *owner, QwTextBuffer *buffer, const uint8_t *data, size_t size, const char *charset);
QW_OFFICE_LOCAL int eml_base64_value(unsigned char ch);
QW_OFFICE_LOCAL char *eml_copy_header_utf8(EmlOwner *owner, const char *value);
QW_OFFICE_LOCAL unsigned long eml_cp1252(unsigned char value);
QW_OFFICE_LOCAL int eml_decode_transfer(const uint8_t *data, size_t size, const char *encoding, uint8_t **out_data, size_t *out_size);
QW_OFFICE_LOCAL int eml_hex(unsigned char ch);
QW_OFFICE_LOCAL int eml_parameter(const char *value, const char *wanted, char *out, size_t out_capacity, int *out_extended);
QW_OFFICE_LOCAL int eml_percent_decode_append(const char *value, size_t size, char *out, size_t out_capacity, size_t *used);
QW_OFFICE_LOCAL unsigned long eml_read_u16(const uint8_t *data, int big_endian);
QW_OFFICE_LOCAL int eml_rfc2231_decode(const char *value, size_t size, char *out, size_t out_capacity);

#endif /* EML_DECODE_H */
