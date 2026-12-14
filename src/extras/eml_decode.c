/* EML header/body decoding: RFC 2231 parameters, RFC 2047 encoded words,
 * charset mapping and transfer-encoding (base64, quoted-printable). */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "text_buffer.h"
#include "eml_decode.h"

QW_OFFICE_LOCAL int eml_percent_decode_append(const char *value, size_t size,
                                     char *out, size_t out_capacity,
                                     size_t *used)
{
    size_t i = 0u;
    size_t written = *used;
    while (i < size) {
        unsigned char chr;
        if (value[i] == '%' && i + 2u < size) {
            int high = eml_hex((unsigned char)value[i + 1u]);
            int low = eml_hex((unsigned char)value[i + 2u]);
            if (high < 0 || low < 0) return 0;
            chr = (unsigned char)((high << 4) | low);
            i += 3u;
        } else {
            chr = (unsigned char)value[i++];
        }
        if (written + 1u >= out_capacity) return 0;
        out[written++] = (char)chr;
    }
    out[written] = '\0';
    *used = written;
    return 1;
}

QW_OFFICE_LOCAL int eml_rfc2231_decode(const char *value, size_t size, char *out,
                              size_t out_capacity)
{
    size_t i = 0u;
    size_t written = 0u;
    if (!value || !out || out_capacity == 0u) return 0;
    while (i < size && value[i] != '\'') ++i;
    if (i >= size) return 0;
    ++i;
    while (i < size && value[i] != '\'') ++i;
    if (i >= size) return 0;
    ++i;
    while (i < size) {
        unsigned char chr;
        if (value[i] == '%' && i + 2u < size) {
            int high = eml_hex((unsigned char)value[i + 1u]);
            int low = eml_hex((unsigned char)value[i + 2u]);
            if (high < 0 || low < 0) return 0;
            chr = (unsigned char)((high << 4) | low);
            i += 3u;
        } else {
            chr = (unsigned char)value[i++];
        }
        if (written + 1u >= out_capacity) return 0;
        out[written++] = (char)chr;
    }
    out[written] = '\0';
    return 1;
}

QW_OFFICE_LOCAL int eml_parameter(const char *value,
                         const char *wanted,
                         char *out,
                         size_t out_capacity,
                         int *out_extended)
{
    const char *cursor = strchr(value, ';');
    const char *part_start[32];
    size_t part_size[32];
    int part_index[32];
    int part_extended[32];
    size_t part_count = 0u;
    size_t wanted_size = strlen(wanted);
    if (out_capacity) out[0] = '\0';
    if (out_extended) *out_extended = 0;
    while (cursor && *cursor) {
        const char *name;
        const char *name_end;
        const char *value_start;
        const char *value_end;
        size_t name_size;
        size_t value_size;
        size_t copied;
        ++cursor;
        while (*cursor == ' ' || *cursor == '\t' || *cursor == ';') ++cursor;
        name = cursor;
        while (*cursor && *cursor != '=' && *cursor != ';') ++cursor;
        name_end = cursor;
        while (name_end > name &&
               (name_end[-1] == ' ' || name_end[-1] == '\t')) --name_end;
        if (*cursor != '=') {
            cursor = strchr(cursor, ';');
            continue;
        }
        ++cursor;
        while (*cursor == ' ' || *cursor == '\t') ++cursor;
        value_start = cursor;
        if (*cursor == '"') {
            value_start = ++cursor;
            while (*cursor && (*cursor != '"' || cursor[-1] == '\\')) ++cursor;
            value_end = cursor;
            if (*cursor == '"') ++cursor;
            while (*cursor && *cursor != ';') ++cursor;
        } else {
            while (*cursor && *cursor != ';') ++cursor;
            value_end = cursor;
            while (value_end > value_start &&
                   (value_end[-1] == ' ' || value_end[-1] == '\t')) --value_end;
        }
        name_size = (size_t)(name_end - name);
        value_size = (size_t)(value_end - value_start);
        if (name_size == strlen(wanted) + 1u && name_end[-1] == '*' &&
            eml_span_equal((const uint8_t *)name, name_size - 1u, wanted)) {
            if (eml_rfc2231_decode(value_start, value_size, out,
                                   out_capacity)) {
                if (out_extended) *out_extended = 0;
                return 1;
            }
            if (out_extended) *out_extended = 1;
            return 0;
        }
        if (name_size == strlen(wanted) &&
            eml_span_equal((const uint8_t *)name, name_size, wanted)) {
            copied = value_size < out_capacity - 1u
                ? value_size : out_capacity - 1u;
            if (copied) memcpy(out, value_start, copied);
            out[copied] = '\0';
            if (out_extended && value_size >= copied &&
                (name_end > name && name_end[-1] == '*')) *out_extended = 1;
            return value_size < out_capacity;
        }
        if (name_size > wanted_size + 1u &&
            eml_span_equal((const uint8_t *)name, wanted_size, wanted) &&
            name[wanted_size] == '*') {
            size_t digit = wanted_size + 1u;
            int index = 0;
            int digits = 0;
            int extended = 0;
            while (digit < name_size && name[digit] >= '0' &&
                   name[digit] <= '9' && digits < 2) {
                index = index * 10 + (name[digit] - '0');
                ++digit;
                ++digits;
            }
            if (digits > 0 && digit < name_size && name[digit] == '*') {
                extended = 1;
                ++digit;
            }
            if (digits > 0 && digit == name_size &&
                part_count < sizeof(part_index) / sizeof(part_index[0])) {
                part_start[part_count] = value_start;
                part_size[part_count] = value_size;
                part_index[part_count] = index;
                part_extended[part_count] = extended;
                ++part_count;
            }
        }
    }
    if (part_count > 0u) {
        size_t used = 0u;
        int index;
        for (index = 0; index < 32; ++index) {
            size_t part;
            int found = 0;
            for (part = 0u; part < part_count; ++part) {
                if (part_index[part] != index) continue;
                found = 1;
                if (index == 0 && part_extended[part]) {
                    if (!eml_rfc2231_decode(part_start[part],
                                            part_size[part], out,
                                            out_capacity))
                        return 0;
                    used = strlen(out);
                } else if (!eml_percent_decode_append(
                               part_start[part], part_size[part], out,
                               out_capacity, &used)) {
                    return 0;
                }
                break;
            }
            if (!found) break;
        }
        if (out_extended) *out_extended = 0;
        return used > 0u;
    }
    return 0;
}

QW_OFFICE_LOCAL int eml_hex(unsigned char ch)
{
    if (ch >= '0' && ch <= '9') return (int)(ch - '0');
    ch = (unsigned char)tolower(ch);
    if (ch >= 'a' && ch <= 'f') return (int)(ch - 'a') + 10;
    return -1;
}

QW_OFFICE_LOCAL int eml_base64_value(unsigned char ch)
{
    if (ch >= 'A' && ch <= 'Z') return (int)(ch - 'A');
    if (ch >= 'a' && ch <= 'z') return (int)(ch - 'a') + 26;
    if (ch >= '0' && ch <= '9') return (int)(ch - '0') + 52;
    if (ch == '+') return 62;
    if (ch == '/') return 63;
    return -1;
}

QW_OFFICE_LOCAL int eml_decode_transfer(const uint8_t *data,
                               size_t size,
                               const char *encoding,
                               uint8_t **out_data,
                               size_t *out_size)
{
    uint8_t *decoded;
    size_t output_size = 0u;
    size_t i;
    if (!out_data || !out_size || (!data && size)) return 0;
    *out_data = NULL;
    *out_size = 0u;
    decoded = (uint8_t *)malloc(size ? size : 1u);
    if (!decoded) return -1;
    if (eml_ascii_equal(encoding, "base64")) {
        int quartet[4];
        size_t quartet_size = 0u;
        int saw_padding = 0;
        for (i = 0u; i < size; ++i) {
            unsigned char ch = data[i];
            int value;
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') continue;
            if (saw_padding) { free(decoded); return 0; }
            if (ch == '=') value = -2;
            else value = eml_base64_value(ch);
            if (value < 0 && value != -2) { free(decoded); return 0; }
            quartet[quartet_size++] = value;
            if (quartet_size == 4u) {
                if (quartet[0] < 0 || quartet[1] < 0 ||
                    (quartet[2] == -2 && quartet[3] != -2) ||
                    quartet[2] < -2 || quartet[3] < -2) {
                    free(decoded); return 0;
                }
                decoded[output_size++] = (uint8_t)((quartet[0] << 2) |
                                                    (quartet[1] >> 4));
                if (quartet[2] != -2) {
                    decoded[output_size++] = (uint8_t)((quartet[1] << 4) |
                                                        (quartet[2] >> 2));
                    if (quartet[3] != -2) {
                        decoded[output_size++] = (uint8_t)((quartet[2] << 6) |
                                                            quartet[3]);
                    } else {
                        saw_padding = 1;
                    }
                } else {
                    saw_padding = 1;
                }
                quartet_size = 0u;
            }
        }
        if (quartet_size) {
            free(decoded);
            return 0;
        }
    } else if (eml_ascii_equal(encoding, "quoted-printable")) {
        for (i = 0u; i < size; ++i) {
            if (data[i] != '=') {
                decoded[output_size++] = data[i];
            } else if (i + 1u < size && data[i + 1u] == '\n') {
                ++i;
            } else if (i + 2u < size && data[i + 1u] == '\r' &&
                       data[i + 2u] == '\n') {
                i += 2u;
            } else if (i + 2u < size && eml_hex(data[i + 1u]) >= 0 &&
                       eml_hex(data[i + 2u]) >= 0) {
                decoded[output_size++] = (uint8_t)(
                    (eml_hex(data[i + 1u]) << 4) | eml_hex(data[i + 2u]));
                i += 2u;
            } else {
                decoded[output_size++] = '=';
            }
        }
    } else if (!encoding[0] || eml_ascii_equal(encoding, "7bit") ||
               eml_ascii_equal(encoding, "8bit") ||
               eml_ascii_equal(encoding, "binary")) {
        if (size) memcpy(decoded, data, size);
        output_size = size;
    } else {
        free(decoded);
        return 0;
    }
    *out_data = decoded;
    *out_size = output_size;
    return 1;
}

QW_OFFICE_LOCAL unsigned long eml_read_u16(const uint8_t *data, int big_endian)
{
    return big_endian ? ((unsigned long)data[0] << 8) | data[1]
                      : ((unsigned long)data[1] << 8) | data[0];
}

QW_OFFICE_LOCAL unsigned long eml_cp1252(unsigned char value)
{
    static const unsigned short map[32] = {
        0x20acu, 0x0081u, 0x201au, 0x0192u, 0x201eu, 0x2026u, 0x2020u, 0x2021u,
        0x02c6u, 0x2030u, 0x0160u, 0x2039u, 0x0152u, 0x008du, 0x017du, 0x008fu,
        0x0090u, 0x2018u, 0x2019u, 0x201cu, 0x201du, 0x2022u, 0x2013u, 0x2014u,
        0x02dcu, 0x2122u, 0x0161u, 0x203au, 0x0153u, 0x009du, 0x017eu, 0x0178u
    };
    return value >= 0x80u && value <= 0x9fu ? map[value - 0x80u] : value;
}

QW_OFFICE_LOCAL int eml_append_decoded_text(EmlOwner *owner,
                                   QwTextBuffer *buffer,
                                   const uint8_t *data,
                                   size_t size,
                                   const char *charset)
{
    size_t i = 0u;
    int latin1 = eml_ascii_equal(charset, "iso-8859-1") ||
                 eml_ascii_equal(charset, "latin1") ||
                 eml_ascii_equal(charset, "latin-1");
    int cp1252 = eml_ascii_equal(charset, "windows-1252") ||
                 eml_ascii_equal(charset, "cp1252");
    int utf16 = eml_ascii_equal(charset, "utf-16") ||
                eml_ascii_equal(charset, "utf-16le") ||
                eml_ascii_equal(charset, "utf-16be") ||
                (size >= 2u && ((data[0] == 0xffu && data[1] == 0xfeu) ||
                                (data[0] == 0xfeu && data[1] == 0xffu)));
    int big_endian = eml_ascii_equal(charset, "utf-16be");
    if (!charset[0])
        owner->had_charset_fallback = 1;
    if (charset[0] && !latin1 && !cp1252 && !utf16 &&
        !eml_ascii_equal(charset, "utf-8") &&
        !eml_ascii_equal(charset, "utf8") &&
        !eml_ascii_equal(charset, "us-ascii") &&
        !eml_ascii_equal(charset, "ascii"))
        owner->had_charset_fallback = 1;
    if (utf16) {
        if (size >= 2u && data[0] == 0xffu && data[1] == 0xfeu) {
            big_endian = 0;
            i = 2u;
        } else if (size >= 2u && data[0] == 0xfeu && data[1] == 0xffu) {
            big_endian = 1;
            i = 2u;
        }
        while (i + 1u < size) {
            unsigned long cp = eml_read_u16(data + i, big_endian);
            i += 2u;
            if (cp >= 0xd800u && cp <= 0xdbffu) {
                if (i + 1u < size) {
                    unsigned long low = eml_read_u16(data + i, big_endian);
                    if (low >= 0xdc00u && low <= 0xdfffu) {
                        cp = 0x10000u + ((cp - 0xd800u) << 10) + low - 0xdc00u;
                        i += 2u;
                    } else {
                        cp = 0xfffdu;
                        owner->had_charset_fallback = 1;
                    }
                } else {
                    cp = 0xfffdu;
                    owner->had_charset_fallback = 1;
                }
            } else if (cp >= 0xdc00u && cp <= 0xdfffu) {
                cp = 0xfffdu;
                owner->had_charset_fallback = 1;
            }
            if ((cp < 0x20u && cp != '\n' && cp != '\r' && cp != '\t') ||
                cp == 0x7fu) cp = ' ';
            if (!eml_append_codepoint(buffer, cp)) goto out_of_memory;
        }
        if (i < size) {
            owner->had_charset_fallback = 1;
            if (!eml_append_literal(buffer, "\xef\xbf\xbd")) goto out_of_memory;
        }
        return 1;
    }
    while (i < size) {
        unsigned long cp;
        unsigned char first = data[i];
        if (latin1 || cp1252) {
            cp = cp1252 ? eml_cp1252(first) : first;
            ++i;
        } else if (first < 0x80u) {
            cp = first;
            ++i;
        } else {
            size_t count;
            if (first >= 0xc2u && first <= 0xdfu) count = 2u;
            else if (first >= 0xe0u && first <= 0xefu) count = 3u;
            else if (first >= 0xf0u && first <= 0xf4u) count = 4u;
            else count = 0u;
            if (!count || count > size - i) {
                cp = 0xfffdu;
                ++i;
                owner->had_charset_fallback = 1;
            } else {
                size_t j;
                cp = first & (count == 2u ? 0x1fu :
                              count == 3u ? 0x0fu : 0x07u);
                for (j = 1u; j < count; ++j) {
                    if ((data[i + j] & 0xc0u) != 0x80u) break;
                    cp = (cp << 6) | (data[i + j] & 0x3fu);
                }
                if (j != count || (count == 2u && cp < 0x80u) ||
                    (count == 3u && cp < 0x800u) ||
                    (count == 4u && cp < 0x10000u) ||
                    cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu)) {
                    cp = 0xfffdu;
                    ++i;
                    owner->had_charset_fallback = 1;
                } else {
                    i += count;
                }
            }
        }
        if ((cp < 0x20u && cp != '\n' && cp != '\r' && cp != '\t') ||
            cp == 0x7fu) cp = ' ';
        if (!eml_append_codepoint(buffer, cp)) goto out_of_memory;
    }
    return 1;

out_of_memory:
    owner->fatal_error = QW_STATUS_ERR_OUT_OF_MEMORY;
    return 0;
}

QW_OFFICE_LOCAL int eml_append_decoded_header(EmlOwner *owner,
                                     QwTextBuffer *buffer,
                                     const char *header)
{
    size_t size = strlen(header);
    size_t cursor = 0u;
    while (cursor < size) {
        if (cursor + 2u < size && header[cursor] == '=' &&
            header[cursor + 1u] == '?') {
            const char *charset_start = header + cursor + 2u;
            const char *charset_end = strchr(charset_start, '?');
            const char *encoding_start;
            const char *encoding_end;
            const char *payload_start;
            const char *end_word;
            char charset[128];
            char encoding[16];
            uint8_t *decoded = NULL;
            size_t decoded_size = 0u;
            int decode_rc;
            size_t charset_size;
            size_t encoding_size;
            if (!charset_end || !(encoding_start = charset_end + 1) ||
                !(encoding_end = strchr(encoding_start, '?')) ||
                !(end_word = strstr(encoding_end + 1, "?="))) goto plain_char;
            payload_start = encoding_end + 1;
            charset_size = (size_t)(charset_end - charset_start);
            encoding_size = (size_t)(encoding_end - encoding_start);
            if (!charset_size || charset_size >= sizeof(charset) ||
                !encoding_size || encoding_size >= sizeof(encoding)) goto plain_char;
            memcpy(charset, charset_start, charset_size);
            charset[charset_size] = '\0';
            memcpy(encoding, encoding_start, encoding_size);
            encoding[encoding_size] = '\0';
            if (eml_ascii_equal(encoding, "B")) {
                decode_rc = eml_decode_transfer((const uint8_t *)payload_start,
                    (size_t)(end_word - payload_start), "base64",
                    &decoded, &decoded_size);
            } else if (eml_ascii_equal(encoding, "Q")) {
                decode_rc = eml_decode_transfer((const uint8_t *)payload_start,
                    (size_t)(end_word - payload_start), "quoted-printable",
                    &decoded, &decoded_size);
                if (decode_rc == 1) {
                    size_t i;
                    for (i = 0u; i < decoded_size; ++i) {
                        if (decoded[i] == '_') decoded[i] = ' ';
                    }
                }
            } else {
                decode_rc = 0;
            }
            if (decode_rc == -1) {
                owner->fatal_error = QW_STATUS_ERR_OUT_OF_MEMORY;
                return 0;
            }
            if (decode_rc == 1) {
                if (!eml_append_decoded_text(owner, buffer, decoded,
                                             decoded_size, charset)) {
                    free(decoded);
                    return 0;
                }
                free(decoded);
                owner->had_encoded_header = 1;
                cursor = (size_t)(end_word + 2 - header);
                {
                    size_t next_word = cursor;
                    while (next_word < size &&
                           (header[next_word] == ' ' ||
                            header[next_word] == '\t' ||
                            header[next_word] == '\r' ||
                            header[next_word] == '\n')) ++next_word;
                    if (next_word + 1u < size && header[next_word] == '=' &&
                        header[next_word + 1u] == '?') cursor = next_word;
                }
                continue;
            }
            owner->had_encoded_header = 1;
            owner->had_unsupported_part = 1;
        }
plain_char:
        {
            size_t next = cursor + 1u;
            while (next < size &&
                   !(header[next] == '=' && next + 1u < size &&
                     header[next + 1u] == '?')) ++next;
            if (!eml_append_decoded_text(owner, buffer,
                    (const uint8_t *)header + cursor, next - cursor, "utf-8"))
                return 0;
            cursor = next;
        }
    }
    return 1;
}

QW_OFFICE_LOCAL char *eml_copy_header_utf8(EmlOwner *owner, const char *value)
{
    QwTextBuffer decoded = {0};
    char *copy;
    decoded.limit = EML_MAX_HEADER_VALUE * 4u;
    if (!eml_append_decoded_header(owner, &decoded, value)) {
        free(decoded.data);
        return NULL;
    }
    copy = (char *)malloc(decoded.size + 1u);
    if (!copy) {
        free(decoded.data);
        owner->fatal_error = QW_STATUS_ERR_OUT_OF_MEMORY;
        return NULL;
    }
    if (decoded.size) memcpy(copy, decoded.data, decoded.size);
    copy[decoded.size] = '\0';
    free(decoded.data);
    return copy;
}
