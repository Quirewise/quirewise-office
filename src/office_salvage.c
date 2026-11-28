#include <ctype.h>
#include <string.h>

#include "quirewise/office/office.h"
#include "office_internal.h"

/*
 * R2 content salvage for the Office package family.
 *
 * When the main part is missing or unparsable, the surviving XML parts are
 * scanned for run/paragraph text elements (w:t, a:t, text:p, text:h, t) and the
 * text is projected into the Flow view as paragraphs. This never fabricates
 * content: only bytes that are already present in the package are emitted, and
 * the recovery is recorded as an R2 repair action.
 */

static int qw_salvage_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static int qw_salvage_tag_matches(const char *data, size_t size, size_t pos,
                                  const char *tag, int closing) {
    size_t length = strlen(tag);
    if (closing) {
        if (pos + 2u + length > size || data[pos] != '<' || data[pos + 1] != '/') {
            return 0;
        }
        pos += 2;
    } else {
        if (pos + 1u + length > size || data[pos] != '<') {
            return 0;
        }
        pos += 1;
    }
    if (memcmp(data + pos, tag, length) != 0) {
        return 0;
    }
    pos += length;
    return pos < size &&
           (data[pos] == '>' || data[pos] == ' ' || data[pos] == '\t' ||
            data[pos] == '\r' || data[pos] == '\n' || data[pos] == '/');
}

/* Finds the first occurrence of `tag` at or after `from`. */
static size_t qw_salvage_find_tag(const char *data, size_t size, size_t from,
                                  const char *tag, int closing) {
    size_t i;
    for (i = from; i < size; i++) {
        if (data[i] == '<' && qw_salvage_tag_matches(data, size, i, tag, closing)) {
            return i;
        }
    }
    return (size_t)-1;
}

static void qw_salvage_append_text(QwBuffer *out, const char *start,
                                   size_t size) {
    size_t i = 0;
    int pending_space = 0;
    while (i < size) {
        unsigned char c = (unsigned char)start[i];
        if (c == '<') {
            while (i < size && start[i] != '>') {
                i++;
            }
            if (i < size) {
                i++;
            }
            pending_space = out->size > 0;
            continue;
        }
        if (qw_salvage_is_space(c)) {
            pending_space = out->size > 0;
            i++;
            continue;
        }
        if (pending_space) {
            qw_buffer_append_byte(out, ' ');
            pending_space = 0;
        }
        if (c == '&') {
            if (i + 5u <= size && memcmp(start + i, "&amp;", 5) == 0) {
                qw_buffer_append_byte(out, '&');
                i += 5;
                continue;
            }
            if (i + 4u <= size && memcmp(start + i, "&lt;", 4) == 0) {
                qw_buffer_append_byte(out, '<');
                i += 4;
                continue;
            }
            if (i + 4u <= size && memcmp(start + i, "&gt;", 4) == 0) {
                qw_buffer_append_byte(out, '>');
                i += 4;
                continue;
            }
            if (i + 6u <= size && memcmp(start + i, "&quot;", 6) == 0) {
                qw_buffer_append_byte(out, '"');
                i += 6;
                continue;
            }
        }
        qw_buffer_append_byte(out, (char)c);
        i++;
    }
}

int qw_office_salvage_text(QwZip *zip, QwArena *arena,
                           QwDocumentBuilder *builder, QwReport *report,
                           const char *domain) {
    static const char *const tags[] = {"w:t", "a:t", "text:p", "text:h", "t"};
    QwSection *section = NULL;
    size_t entry_index;
    size_t blocks = 0;
    for (entry_index = 0; entry_index < qw_zip_entry_count(zip); entry_index++) {
        const QwZipEntry *entry = qw_zip_entry_at(zip, entry_index);
        size_t name_length;
        QwBuffer part;
        size_t tag_index;
        if (entry == NULL || entry->name == NULL) {
            continue;
        }
        name_length = strlen(entry->name);
        if (name_length < 5 || strcmp(entry->name + name_length - 4, ".xml") != 0) {
            continue;
        }
        if (strstr(entry->name, "_rels") != NULL ||
            strstr(entry->name, "[Content_Types]") != NULL ||
            strstr(entry->name, "docProps") != NULL) {
            continue;
        }
        qw_buffer_init(&part);
        if (qw_zip_read(zip, entry, &part, NULL) != QW_STATUS_OK) {
            qw_buffer_free(&part);
            continue;
        }
        if (qw_buffer_terminate(&part) != QW_STATUS_OK) {
            qw_buffer_free(&part);
            continue;
        }
        for (tag_index = 0; tag_index < sizeof(tags) / sizeof(tags[0]);
             tag_index++) {
            const char *tag = tags[tag_index];
            size_t cursor = 0;
            while (cursor < part.size) {
                size_t open = qw_salvage_find_tag((const char *)part.data,
                                                  part.size, cursor, tag, 0);
                size_t close;
                size_t open_end;
                size_t close_start;
                QwBuffer text;
                QwBlock *block;
                if (open == (size_t)-1) {
                    break;
                }
                open_end = open;
                while (open_end < part.size && part.data[open_end] != '>') {
                    open_end++;
                }
                if (open_end >= part.size) {
                    break;
                }
                close_start = qw_salvage_find_tag(
                    (const char *)part.data, part.size, open_end + 1u, tag, 1);
                if (close_start == (size_t)-1) {
                    break;
                }
                close = close_start;
                qw_buffer_init(&text);
                qw_salvage_append_text(&text,
                                       (const char *)part.data + open_end + 1u,
                                       close - (open_end + 1u));
                cursor = close + strlen(tag) + 3u;
                if (qw_buffer_terminate(&text) != QW_STATUS_OK ||
                    text.size == 0) {
                    qw_buffer_free(&text);
                    continue;
                }
                if (section == NULL) {
                    section = qw_builder_add_flow_section(builder);
                    if (section == NULL) {
                        qw_buffer_free(&text);
                        qw_buffer_free(&part);
                        return 0;
                    }
                }
                block = qw_flow_section_add_block(
                    section, strcmp(tag, "text:h") == 0 ? QW_BLOCK_HEADING
                                                        : QW_BLOCK_PARAGRAPH);
                if (block != NULL) {
                    QwRun *run;
                    if (strcmp(tag, "text:h") == 0) {
                        block->heading_level = 2;
                    }
                    run = qw_block_add_run(block);
                    if (run != NULL) {
                        run->text = qw_arena_strndup(
                            arena, (const char *)text.data, text.size);
                        run->has_confidence = 1;
                        run->confidence = 0.5;
                    }
                    block->has_confidence = 1;
                    block->confidence = 0.5;
                    blocks++;
                }
                qw_buffer_free(&text);
            }
        }
        qw_buffer_free(&part);
    }
    if (blocks == 0) {
        return 0;
    }
    if (report != NULL) {
        qw_report_add_warning(report, "office/salvage_text",
                              "salvaged text from the remaining XML parts",
                              domain);
        qw_report_add_repair_action(
            report, QW_REPAIR_R2, QW_DAMAGE_STRUCTURE, "office/salvage_text",
            "salvaged text from the remaining XML parts", 0.5, 1);
    }
    qw_document_builder_set_provenance_confidence(builder, 0.5, 1);
    return 1;
}
