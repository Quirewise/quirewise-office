#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quirewise/office/office.h"
#include "office_internal.h"

/* ------------------------------------------------------------ constants -- */

static const char qw_ods_office_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:office:1.0";
static const char qw_ods_table_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:table:1.0";
static const char qw_ods_dc_ns[] = "http://purl.org/dc/elements/1.1/";
static const char qw_ods_meta_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:meta:1.0";

/* --------------------------------------------------------------- model --- */

typedef struct QwOds {
    QwArena *arena;
    QwDocumentBuilder *builder;
    QwReport *report;
    QwZip *zip;
    QwLimits limits;
    size_t block_count;
    int warned_print_layout;
    int warned_repeat;
} QwOds;

/* --------------------------------------------------------------- utils --- */

static char *qw_ods_strdup(QwOds *ods, const char *text) {
    return qw_arena_strdup(ods->arena, text);
}

static int qw_ods_set_error(QwOds *ods, QwStatus status, const char *code,
                            const char *message, const char *location) {
    QwError error;
    qw_error_set(&error, status, code, message);
    if (location != NULL) {
        qw_error_set_location(&error, location);
    }
    if (ods->report != NULL) {
        qw_report_set_error(ods->report, &error);
    }
    return status;
}

static void qw_ods_warn(QwOds *ods, const char *code, const char *message,
                        const char *location) {
    if (ods->report != NULL) {
        qw_report_add_warning(ods->report, code, message, location);
    }
}

static long long qw_ods_int(QwOds *ods, const QwXmlNode *node,
                            const char *ns, const char *local,
                            long long fallback) {
    const char *value = qw_xml_attr(node, ns, local);
    (void)ods;
    return value != NULL ? atoll(value) : fallback;
}

static char *qw_ods_cell_text(QwOds *ods, QwXmlDoc *doc,
                              const QwXmlNode *cell) {
    QwBuffer buffer;
    size_t i;
    int first = 1;
    qw_buffer_init(&buffer);
    for (i = 0; i < cell->child_count; i++) {
        const QwXmlNode *child = cell->children[i];
        const char *text;
        if (child->kind != QW_XML_ELEMENT || child->local == NULL ||
            strcmp(child->local, "p") != 0) {
            continue;
        }
        text = qw_xml_text(doc, child);
        if (text == NULL || text[0] == '\0') {
            continue;
        }
        if (!first) {
            qw_buffer_append_byte(&buffer, '\n');
        }
        qw_buffer_append(&buffer, text, strlen(text));
        first = 0;
    }
    if (qw_buffer_terminate(&buffer) != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        return NULL;
    }
    {
        char *result = qw_arena_strdup(ods->arena, (const char *)buffer.data);
        qw_buffer_free(&buffer);
        return result;
    }
}

static void qw_ods_emit_fixed_row(QwOds *ods, QwFixedPage *page, size_t row,
                                  double width, const QwBuffer *text) {
    QwFixedBlock *block;
    QwFixedTextRun *run;
    if (page == NULL || text == NULL || text->size == 0) {
        return;
    }
    if (ods->limits.max_blocks > 0 && ods->block_count >= ods->limits.max_blocks) {
        return;
    }
    block = qw_fixed_page_add_block(page, QW_FIXED_TEXT);
    if (block == NULL) {
        return;
    }
    block->bbox.x0 = 0;
    block->bbox.x1 = width;
    block->bbox.y0 = (double)row * 15.0;
    block->bbox.y1 = block->bbox.y0 + 3.0;
    block->has_confidence = 1;
    block->confidence = 0.8;
    run = qw_fixed_block_add_text_run(block);
    if (run == NULL) {
        return;
    }
    run->text =
        qw_arena_strndup(ods->arena, (const char *)text->data, text->size);
    run->bbox = block->bbox;
    run->font_size = 10.0;
    run->color = 0xFF000000u;
    ods->block_count++;
}

static void qw_ods_format_value(char *out, size_t capacity, double value) {
    double whole = (double)(long long)value;
    if (value == whole && value > -1e15 && value < 1e15) {
        snprintf(out, capacity, "%lld", (long long)value);
    } else {
        snprintf(out, capacity, "%.6f", value);
        {
            size_t length = strlen(out);
            while (length > 0 && out[length - 1u] == '0') {
                length--;
            }
            if (length > 0 && out[length - 1u] == '.') {
                length--;
            }
            out[length] = '\0';
        }
    }
}

static void qw_ods_metadata(QwOds *ods) {
    QwXmlDoc *doc = qw_office_load_xml(ods->zip, "meta.xml", ods->arena,
                                             ods->report, NULL);
    const QwXmlNode *root;
    const QwXmlNode *meta;
    QwMetadata *metadata;
    size_t i;
    int first_keyword = 1;
    QwBuffer keywords;
    if (doc == NULL) {
        qw_ods_warn(ods, "office/part_missing",
                    "the meta part is missing; metadata is empty", "meta.xml");
        return;
    }
    root = qw_xml_root(doc);
    meta = root != NULL ? qw_xml_child(root, qw_ods_office_ns, "meta")
                        : NULL;
    metadata = qw_document_builder_metadata(ods->builder);
    if (meta == NULL || metadata == NULL) {
        return;
    }
    {
        const QwXmlNode *node;
        node = qw_xml_child(meta, qw_ods_dc_ns, "title");
        if (node != NULL) {
            metadata->title = qw_ods_strdup(ods, qw_xml_text(doc, node));
        }
        node = qw_xml_child(meta, qw_ods_dc_ns, "creator");
        if (node != NULL) {
            metadata->author = qw_ods_strdup(ods, qw_xml_text(doc, node));
        }
        node = qw_xml_child(meta, qw_ods_dc_ns, "subject");
        if (node != NULL) {
            metadata->subject = qw_ods_strdup(ods, qw_xml_text(doc, node));
        }
        node = qw_xml_child(meta, qw_ods_meta_ns, "creation-date");
        if (node != NULL) {
            metadata->created = qw_ods_strdup(ods, qw_xml_text(doc, node));
        }
        node = qw_xml_child(meta, qw_ods_dc_ns, "date");
        if (node != NULL) {
            metadata->modified = qw_ods_strdup(ods, qw_xml_text(doc, node));
        }
    }
    qw_buffer_init(&keywords);
    for (i = 0; i < meta->child_count; i++) {
        const QwXmlNode *node = meta->children[i];
        const char *text;
        if (node->kind != QW_XML_ELEMENT || node->local == NULL ||
            strcmp(node->local, "keyword") != 0 || node->uri == NULL ||
            strcmp(node->uri, qw_ods_meta_ns) != 0) {
            continue;
        }
        text = qw_xml_text(doc, node);
        if (text == NULL || text[0] == '\0') {
            continue;
        }
        if (!first_keyword) {
            qw_buffer_append(&keywords, ", ", 2);
        }
        qw_buffer_append(&keywords, text, strlen(text));
        first_keyword = 0;
    }
    if (!first_keyword && qw_buffer_terminate(&keywords) == QW_STATUS_OK) {
        metadata->keywords =
            qw_arena_strdup(ods->arena, (const char *)keywords.data);
    }
    qw_buffer_free(&keywords);
}

/* --------------------------------------------------------------- table --- */

static int qw_ods_read_table(QwOds *ods, const QwXmlNode *table,
                             QwXmlDoc *doc, size_t *sheets_added) {
    const char *name = qw_xml_attr(table, qw_ods_table_ns, "name");
    QwWorksheet *worksheet;
    QwBuffer row_text;
    size_t row = 0;
    size_t max_column = 0;
    size_t i;
    QwFixedPage *fixed;
    double page_width;
    int added = 0;

    worksheet = qw_builder_add_worksheet(ods->builder,
                                         name != NULL ? name : "Sheet");
    if (worksheet == NULL) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    qw_buffer_init(&row_text);
    for (i = 0; i < table->child_count; i++) {
        const QwXmlNode *row_node = table->children[i];
        size_t row_repeat = 1;
        size_t k;
        if (row_node->kind != QW_XML_ELEMENT || row_node->local == NULL ||
            strcmp(row_node->local, "table-row") != 0) {
            continue;
        }
        row_repeat = (size_t)qw_ods_int(ods, row_node, qw_ods_table_ns,
                                        "number-rows-repeated", 1);
        if (row_repeat == 0) {
            row_repeat = 1;
        }
        if (row_repeat > 1000) {
            if (!ods->warned_repeat) {
                ods->warned_repeat = 1;
                qw_ods_warn(ods, "office/table_repeat_truncated",
                            "row or column repetitions beyond the limit were truncated",
                            "content.xml");
            }
            row_repeat = 1000;
        }
        {
            size_t repeat;
            for (repeat = 0; repeat < row_repeat; repeat++) {
                size_t column = 0;
                int row_added = 0;
                for (k = 0; k < row_node->child_count; k++) {
                    const QwXmlNode *cell = row_node->children[k];
                    size_t column_repeat = 1;
                    size_t column_span = 1;
                    size_t row_span = 1;
                    const char *type;
                    QwSheetCell *target;
                    size_t r;
                    if (cell->kind != QW_XML_ELEMENT || cell->local == NULL ||
                        (strcmp(cell->local, "table-cell") != 0 &&
                         strcmp(cell->local, "covered-table-cell") != 0)) {
                        continue;
                    }
                    column_repeat = (size_t)qw_ods_int(
                        ods, cell, qw_ods_table_ns, "number-columns-repeated", 1);
                    column_span = (size_t)qw_ods_int(
                        ods, cell, qw_ods_table_ns, "number-columns-spanned", 1);
                    row_span = (size_t)qw_ods_int(
                        ods, cell, qw_ods_table_ns, "number-rows-spanned", 1);
                    if (column_repeat == 0) {
                        column_repeat = 1;
                    }
                    if (column_repeat > 1024) {
                        column_repeat = 1024;
                    }
                    if (column_span == 0) {
                        column_span = 1;
                    }
                    if (row_span == 0) {
                        row_span = 1;
                    }
                    type = qw_xml_attr(cell, qw_ods_office_ns,
                                              "value-type");
                    for (r = 0; r < column_repeat && column < 16384; r++) {
                        QwSheetValueKind kind = QW_SHEET_VALUE_EMPTY;
                        double number = 0;
                        int boolean = 0;
                        char *text = NULL;
                        char *formula = NULL;
                        if (type != NULL && strcmp(type, "float") == 0) {
                            kind = QW_SHEET_VALUE_NUMBER;
                            number = atof(qw_xml_attr(
                                cell, qw_ods_office_ns, "value"));
                            text = qw_ods_cell_text(ods, doc, cell);
                        } else if (type != NULL &&
                                   (strcmp(type, "percentage") == 0 ||
                                    strcmp(type, "currency") == 0)) {
                            kind = QW_SHEET_VALUE_NUMBER;
                            number = atof(qw_xml_attr(
                                cell, qw_ods_office_ns, "value"));
                            text = qw_ods_cell_text(ods, doc, cell);
                        } else if (type != NULL && strcmp(type, "boolean") == 0) {
                            const char *value = qw_xml_attr(
                                cell, qw_ods_office_ns, "boolean-value");
                            kind = QW_SHEET_VALUE_BOOLEAN;
                            boolean = value != NULL && value[0] == 't';
                            text = qw_ods_cell_text(ods, doc, cell);
                        } else if (type != NULL && strcmp(type, "date") == 0) {
                            const char *value = qw_xml_attr(
                                cell, qw_ods_office_ns, "date-value");
                            kind = QW_SHEET_VALUE_DATE;
                            if (value != NULL) {
                                char buffer[64];
                                size_t length = strlen(value);
                                if (length >= 10) {
                                    memcpy(buffer, value, 10);
                                    buffer[10] = '\0';
                                    if (length > 10) {
                                        size_t j;
                                        size_t used = 10;
                                        buffer[used++] = ' ';
                                        for (j = 11;
                                             j < length && used + 1u < sizeof(buffer);
                                             j++) {
                                            buffer[used++] = value[j];
                                        }
                                        buffer[used] = '\0';
                                    }
                                    text = qw_ods_strdup(ods, buffer);
                                } else {
                                    text = qw_ods_strdup(ods, value);
                                }
                            } else {
                                text = qw_ods_cell_text(ods, doc, cell);
                            }
                        } else if (type != NULL && strcmp(type, "time") == 0) {
                            kind = QW_SHEET_VALUE_TEXT;
                            text = qw_ods_strdup(
                                ods, qw_xml_attr(cell, qw_ods_office_ns,
                                                        "time-value"));
                        } else {
                            const char *value = qw_xml_attr(
                                cell, qw_ods_office_ns, "string-value");
                            kind = QW_SHEET_VALUE_TEXT;
                            text = value != NULL
                                       ? qw_ods_strdup(ods, value)
                                       : qw_ods_cell_text(ods, doc, cell);
                        }
                        {
                            const char *value = qw_xml_attr(
                                cell, qw_ods_table_ns, "formula");
                            if (value != NULL && value[0] != '\0') {
                                formula = qw_ods_strdup(ods, value);
                            }
                        }
                        if (kind == QW_SHEET_VALUE_EMPTY) {
                            column += column_span;
                            continue;
                        }
                        target = qw_worksheet_add_cell(worksheet, row, column);
                        if (target == NULL) {
                            return QW_STATUS_ERR_OUT_OF_MEMORY;
                        }
                        target->kind = kind;
                        target->text = text;
                        target->number = number;
                        target->boolean = boolean;
                        target->formula = formula;
                        target->column_span = column_span;
                        target->row_span = row_span;
                        if (column_span > 1 || row_span > 1) {
                            QwCellRange range;
                            range.first_row = row;
                            range.last_row = row + row_span - 1;
                            range.first_column = column;
                            range.last_column = column + column_span - 1;
                            qw_worksheet_add_merge(worksheet, range);
                        }
                        row_added = 1;
                        if (row_text.size > 0) {
                            qw_buffer_append_byte(&row_text, '\t');
                        }
                        if (kind == QW_SHEET_VALUE_NUMBER) {
                            char number_text[64];
                            qw_ods_format_value(number_text,
                                                sizeof(number_text), number);
                            qw_buffer_append(&row_text, number_text,
                                             strlen(number_text));
                        } else if (kind == QW_SHEET_VALUE_BOOLEAN) {
                            const char *value = boolean ? "TRUE" : "FALSE";
                            qw_buffer_append(&row_text, value, strlen(value));
                        } else if (text != NULL) {
                            qw_buffer_append(&row_text, text, strlen(text));
                        }
                        column += column_span;
                    }
                    if (column > max_column) {
                        max_column = column;
                    }
                }
                if (row_added) {
                    added = 1;
                }
                row++;
            }
        }
    }
    if (!ods->warned_print_layout) {
        ods->warned_print_layout = 1;
        qw_ods_warn(ods, "office/print_layout_approximated",
                    "fixed pages use an approximate print layout (15pt rows, 64pt columns)",
                    NULL);
    }
    page_width = max_column > 0 ? (double)max_column * 64.0 : 160.0;
    if (page_width > 1600.0) {
        page_width = 1600.0;
    }
    fixed = qw_builder_add_fixed_page(ods->builder, page_width,
                                      (double)row * 15.0, 0);
    if (fixed == NULL) {
        qw_buffer_free(&row_text);
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    /* The fixed projection is produced from the worksheet cells after sorting. */
    {
        size_t cells;
        size_t current_row = (size_t)-1;
        QwBuffer current;
        qw_buffer_init(&current);
        for (cells = 0; cells < worksheet->cell_count; cells++) {
            const QwSheetCell *value = &worksheet->cells[cells];
            if (value->row != current_row) {
                if (current_row != (size_t)-1) {
                    qw_ods_emit_fixed_row(ods, fixed, current_row, page_width,
                                          &current);
                    current.size = 0;
                    if (current.data != NULL) {
                        current.data[0] = '\0';
                    }
                }
                current_row = value->row;
            }
            if (current.size > 0) {
                qw_buffer_append_byte(&current, '\t');
            }
            if (value->kind == QW_SHEET_VALUE_NUMBER) {
                char number_text[64];
                qw_ods_format_value(number_text, sizeof(number_text),
                                    value->number);
                qw_buffer_append(&current, number_text, strlen(number_text));
            } else if (value->kind == QW_SHEET_VALUE_BOOLEAN) {
                const char *flag = value->boolean ? "TRUE" : "FALSE";
                qw_buffer_append(&current, flag, strlen(flag));
            } else if (value->text != NULL) {
                qw_buffer_append(&current, value->text, strlen(value->text));
            }
        }
        if (current_row != (size_t)-1) {
            qw_ods_emit_fixed_row(ods, fixed, current_row, page_width, &current);
        }
        qw_buffer_free(&current);
    }
    qw_buffer_free(&row_text);
    if (added) {
        (*sheets_added)++;
    }
    (void)doc;
    return QW_STATUS_OK;
}

/* ---------------------------------------------------------------- read --- */

static int qw_ods_check_mimetype(QwOds *ods) {
    const QwZipEntry *entry = qw_zip_find(ods->zip, "mimetype");
    QwBuffer buffer;
    int status;
    static const char expected[] =
        "application/vnd.oasis.opendocument.spreadsheet";
    size_t expected_length = sizeof(expected) - 1u;
    if (entry == NULL) {
        return QW_STATUS_OK;
    }
    qw_buffer_init(&buffer);
    status = qw_zip_read(ods->zip, entry, &buffer, NULL);
    if (status != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        return status;
    }
    if (buffer.size < expected_length ||
        memcmp(buffer.data, expected, expected_length) != 0) {
        qw_buffer_free(&buffer);
        return qw_ods_set_error(ods, QW_STATUS_ERR_FORMAT, "office/not_ods",
                                "the package mimetype is not an ODS spreadsheet",
                                "mimetype");
    }
    qw_buffer_free(&buffer);
    return QW_STATUS_OK;
}

static int qw_ods_read(const QwProvider *provider, QwSource *source,
                       const QwReadOptions *options, QwDocumentBuilder *builder,
                       QwReport *report) {
    QwOds ods;
    QwLimits limits;
    QwBuffer buffer;
    QwError error;
    const QwZipEntry *content_entry = NULL;
    QwXmlDoc *content;
    const QwXmlNode *root;
    const QwXmlNode *body;
    const QwXmlNode *spreadsheet;
    size_t sheets_added = 0;
    int repair_level = QW_REPAIR_NONE;
    int status;
    size_t i;

    (void)provider;
    memset(&ods, 0, sizeof(ods));
    ods.arena = qw_document_builder_arena(builder);
    ods.builder = builder;
    ods.report = report;
    qw_limits_init(&limits);
    if (options != NULL) {
        limits = options->limits;
        repair_level = options->repair_level;
    }
    qw_limits_apply_defaults(&limits);
    ods.limits = limits;
    qw_error_clear(&error);
    qw_buffer_init(&buffer);
    status = qw_source_read_all(source, &buffer, &limits, &error);
    if (status != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        if (report != NULL) {
            qw_report_set_error(report, &error);
        }
        return status;
    }
    ods.zip = qw_zip_open(ods.arena, buffer.data, buffer.size, &limits,
                                 &error);
    if (ods.zip == NULL) {
        qw_buffer_free(&buffer);
        if (report != NULL) {
            qw_report_set_error(report, &error);
        }
        return qw_error_is_set(&error) ? (QwStatus)error.status
                                       : QW_STATUS_ERR_FORMAT;
    }
    status = qw_ods_check_mimetype(&ods);
    if (status != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        return status;
    }
    content_entry = qw_zip_find(ods.zip, "content.xml");
    if (content_entry == NULL && repair_level >= QW_REPAIR_R1) {
        for (i = 0; i < qw_zip_entry_count(ods.zip); i++) {
            const QwZipEntry *entry = qw_zip_entry_at(ods.zip, i);
            size_t length;
            if (entry == NULL || entry->name == NULL) {
                continue;
            }
            length = strlen(entry->name);
            if (length >= 11 &&
                strcmp(entry->name + length - 11, "content.xml") == 0) {
                content_entry = entry;
                qw_ods_warn(&ods, "office/part_relocated",
                            "the content part was found by scanning the package",
                            entry->name);
                if (report != NULL) {
                    qw_report_add_repair_action(
                        report, QW_REPAIR_R1, QW_DAMAGE_STRUCTURE,
                        "office/recover_document",
                        "recovered the content part by scanning the package", 0.8,
                        1);
                }
                break;
            }
        }
    }
    if (content_entry == NULL) {
if (repair_level >= QW_REPAIR_R2 &&
        qw_office_salvage_text(ods.zip, ods.arena, builder, report,
                                "ods")) {
        qw_buffer_free(&buffer);
        return QW_STATUS_OK;
    }
            qw_buffer_free(&buffer);
        return qw_ods_set_error(&ods, QW_STATUS_ERR_FORMAT, "office/not_ods",
                                "the package has no content.xml part",
                                "content.xml");
    }
    {
        QwBuffer part;
        qw_buffer_init(&part);
        status = qw_zip_read(ods.zip, content_entry, &part, &error);
        if (status != QW_STATUS_OK) {
            qw_buffer_free(&part);
            qw_buffer_free(&buffer);
            if (report != NULL) {
                qw_report_set_error(report, &error);
            }
            return status;
        }
        content =
            qw_xml_parse(ods.arena, part.data, part.size, &limits, &error);
        qw_buffer_free(&part);
        if (content == NULL) {
            if (repair_level >= QW_REPAIR_R2 &&
                qw_office_salvage_text(ods.zip, ods.arena, builder, report,
                                       "ods")) {
                qw_buffer_free(&buffer);
                return QW_STATUS_OK;
            }
            qw_buffer_free(&buffer);
            if (report != NULL) {
                qw_report_set_error(report, &error);
            }
            return qw_error_is_set(&error) ? (QwStatus)error.status
                                           : QW_STATUS_ERR_FORMAT;
        }
    }
    qw_ods_metadata(&ods);
    qw_document_builder_set_provenance_confidence(builder, 0.9, 1);
    root = qw_xml_root(content);
    body = root != NULL ? qw_xml_child(root, qw_ods_office_ns, "body")
                        : NULL;
    spreadsheet = body != NULL
                      ? qw_xml_child(body, qw_ods_office_ns, "spreadsheet")
                      : NULL;
    if (spreadsheet == NULL) {
        qw_buffer_free(&buffer);
        return qw_ods_set_error(&ods, QW_STATUS_ERR_FORMAT,
                                "office/ods_malformed",
                                "the content part has no spreadsheet body", NULL);
    }
    for (i = 0; i < spreadsheet->child_count; i++) {
        const QwXmlNode *table = spreadsheet->children[i];
        if (table->kind != QW_XML_ELEMENT || table->local == NULL ||
            strcmp(table->local, "table") != 0 || table->uri == NULL ||
            strcmp(table->uri, qw_ods_table_ns) != 0) {
            continue;
        }
        if (limits.max_pages > 0 && sheets_added >= limits.max_pages) {
            qw_ods_warn(&ods, "office/sheet_budget",
                        "sheets beyond the page budget were skipped", NULL);
            break;
        }
        status = qw_ods_read_table(&ods, table, content, &sheets_added);
        if (status != QW_STATUS_OK) {
            qw_buffer_free(&buffer);
            return status;
        }
    }
    qw_buffer_free(&buffer);
    if (sheets_added == 0) {
        return qw_ods_set_error(&ods, QW_STATUS_ERR_FORMAT,
                                "office/ods_no_sheets",
                                "the spreadsheet has no readable sheets", NULL);
    }
    return QW_STATUS_OK;
}

/* ------------------------------------------------------------ provider --- */

static const char *const qw_ods_formats[] = {"ods"};
static const QwExtension qw_ods_extensions[] = {{".ods", "ods"}};
static const char *const qw_ods_oracles[] = {"libreoffice", "odfpy"};

static const QwProvider qw_ods_provider_descriptor = {
    "ods",
    "1",
    qw_ods_formats,
    1,
    qw_ods_extensions,
    1,
    {QW_VIEW_MASK(QW_VIEW_SHEET) | QW_VIEW_MASK(QW_VIEW_FIXED), QW_TIER_T1,
     QW_QUALITY_A, QW_REPAIR_MASK_R1 | QW_REPAIR_MASK_R2, qw_ods_read},
    {NULL, 0, 0, 0, 0, QW_TIER_T3, QW_QUALITY_C, NULL},
    {0, 0, 0, 0, 0, 0, 0},
    {"corpus/quirewise-office/ods@1.0", qw_ods_oracles, 2, "reports/quirewise-office/ods.json"},
    NULL,
    0};

const QwProvider *quirewise_ods_provider(void) {
    return &qw_ods_provider_descriptor;
}
