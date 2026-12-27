#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quirewise/office/office.h"
#include "office_internal.h"

/* ------------------------------------------------------------ constants -- */

static const char qw_xlsx_main_ns[] =
    "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
static const char qw_xlsx_r_ns[] =
    "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
static const char qw_xlsx_cp_ns[] =
    "http://schemas.openxmlformats.org/package/2006/metadata/core-properties";
static const char qw_xlsx_dc_ns[] = "http://purl.org/dc/elements/1.1/";
static const char qw_xlsx_dcterms_ns[] = "http://purl.org/dc/terms/";

/* --------------------------------------------------------------- model --- */

typedef struct QwXlsxRel {
    char *id;
    char *target;
} QwXlsxRel;

typedef struct QwXlsxCell {
    size_t row;
    size_t column;
    QwSheetValueKind kind;
    char *text;
    double number;
    int boolean;
    char *formula;
    const char *group, *group_range, *reference;
    int is_date;
} QwXlsxCell;

typedef struct QwXlsxSheet {
    char *name;
    char *path;
} QwXlsxSheet;

typedef struct QwXlsx {
    QwArena *arena;
    QwDocumentBuilder *builder;
    QwReport *report;
    QwZip *zip;
    QwLimits limits;

    char **shared;
    size_t shared_count;
    int *style_dates;
    size_t style_count;

    size_t block_count;
    int warned_print_layout;
    int warned_repeat;
} QwXlsx;

/* --------------------------------------------------------------- utils --- */

static char *qw_xlsx_strdup(QwXlsx *xlsx, const char *text) {
    return qw_arena_strdup(xlsx->arena, text);
}

static int qw_xlsx_set_error(QwXlsx *xlsx, QwStatus status, const char *code,
                             const char *message, const char *location) {
    QwError error;
    qw_error_set(&error, status, code, message);
    if (location != NULL) {
        qw_error_set_location(&error, location);
    }
    if (xlsx->report != NULL) {
        qw_report_set_error(xlsx->report, &error);
    }
    return status;
}

static void qw_xlsx_warn(QwXlsx *xlsx, const char *code, const char *message,
                         const char *location) {
    if (xlsx->report != NULL) {
        qw_report_add_warning(xlsx->report, code, message, location);
    }
}

static char *qw_xlsx_resolve_path(QwXlsx *xlsx, const char *base,
                                  const char *target) {
    char buffer[1024];
    size_t used = 0;
    const char *cursor;
    if (target == NULL) {
        return NULL;
    }
    if (target[0] == '/') {
        target++;
    } else if (base != NULL && base[0] != '\0') {
        size_t length = strlen(base);
        if (length >= sizeof(buffer)) {
            return NULL;
        }
        memcpy(buffer, base, length);
        used = length;
    }
    cursor = target;
    while (*cursor != '\0') {
        const char *slash = strchr(cursor, '/');
        size_t length = slash != NULL ? (size_t)(slash - cursor) : strlen(cursor);
        if (length == 2 && cursor[0] == '.' && cursor[1] == '.') {
            while (used > 0 && buffer[used - 1u] != '/') {
                used--;
            }
            if (used > 0) {
                used--;
            }
        } else if (length > 0 && !(length == 1 && cursor[0] == '.')) {
            if (used > 0 && buffer[used - 1u] != '/') {
                if (used + 1u >= sizeof(buffer)) {
                    return NULL;
                }
                buffer[used++] = '/';
            }
            if (used + length >= sizeof(buffer)) {
                return NULL;
            }
            memcpy(buffer + used, cursor, length);
            used += length;
        }
        if (slash == NULL) {
            break;
        }
        cursor = slash + 1;
    }
    buffer[used] = '\0';
    return qw_xlsx_strdup(xlsx, buffer);
}

static QwXlsxRel *qw_xlsx_load_rels(QwXlsx *xlsx, const char *path,
                                    size_t *count) {
    QwXmlDoc *doc =
        qw_office_load_xml(xlsx->zip, path, xlsx->arena, xlsx->report, NULL);
    const QwXmlNode *root;
    QwXlsxRel *rels = NULL;
    size_t i;
    *count = 0;
    if (doc == NULL) {
        return NULL;
    }
    root = qw_xml_root(doc);
    if (root == NULL) {
        return NULL;
    }
    for (i = 0; i < root->child_count; i++) {
        const QwXmlNode *rel = root->children[i];
        const char *id;
        const char *target;
        QwXlsxRel *grown;
        if (rel->kind != QW_XML_ELEMENT || rel->local == NULL ||
            strcmp(rel->local, "Relationship") != 0) {
            continue;
        }
        id = qw_xml_attr_any(rel, "Id");
        target = qw_xml_attr_any(rel, "Target");
        if (id == NULL || target == NULL) {
            continue;
        }
        grown = (QwXlsxRel *)qw_arena_alloc(
            xlsx->arena, (*count + 1u) * sizeof(QwXlsxRel), sizeof(void *));
        if (grown == NULL) {
            return rels;
        }
        if (rels != NULL && *count > 0) {
            memcpy(grown, rels, *count * sizeof(QwXlsxRel));
        }
        grown[*count].id = qw_xlsx_strdup(xlsx, id);
        grown[*count].target = qw_xlsx_strdup(xlsx, target);
        rels = grown;
        (*count)++;
    }
    return rels;
}

static const QwXlsxRel *qw_xlsx_find_rel(const QwXlsxRel *rels, size_t count,
                                         const char *id) {
    size_t i;
    if (id == NULL) {
        return NULL;
    }
    for (i = 0; i < count; i++) {
        if (strcmp(rels[i].id, id) == 0) {
            return &rels[i];
        }
    }
    return NULL;
}

/* ------------------------------------------------------- shared strings --- */

static void qw_xlsx_load_shared_strings(QwXlsx *xlsx) {
    QwXmlDoc *doc = qw_office_load_xml(xlsx->zip, "xl/sharedStrings.xml",
                                             xlsx->arena, xlsx->report, NULL);
    const QwXmlNode *root;
    size_t i;
    if (doc == NULL) {
        return;
    }
    root = qw_xml_root(doc);
    if (root == NULL) {
        return;
    }
    for (i = 0; i < root->child_count; i++) {
        const QwXmlNode *item = root->children[i];
        QwBuffer buffer;
        char *text;
        char **grown;
        if (item->kind != QW_XML_ELEMENT || item->local == NULL ||
            strcmp(item->local, "si") != 0) {
            continue;
        }
        qw_buffer_init(&buffer);
        {
            const char *value = qw_xml_text(doc, item);
            if (value != NULL) {
                qw_buffer_append(&buffer, value, strlen(value));
            }
        }
        if (qw_buffer_terminate(&buffer) != QW_STATUS_OK) {
            qw_buffer_free(&buffer);
            continue;
        }
        text = qw_xlsx_strdup(xlsx, (const char *)buffer.data);
        qw_buffer_free(&buffer);
        grown = (char **)qw_arena_alloc(
            xlsx->arena, (xlsx->shared_count + 1u) * sizeof(char *),
            sizeof(void *));
        if (grown == NULL) {
            return;
        }
        if (xlsx->shared != NULL && xlsx->shared_count > 0) {
            memcpy(grown, xlsx->shared, xlsx->shared_count * sizeof(char *));
        }
        grown[xlsx->shared_count] = text;
        xlsx->shared = grown;
        xlsx->shared_count++;
    }
}

/* --------------------------------------------------------------- styles -- */

static int qw_xlsx_format_is_date(const char *code) {
    size_t i;
    int saw_date = 0;
    if (code == NULL) {
        return 0;
    }
    for (i = 0; code[i] != '\0'; i++) {
        char c = (char)tolower((unsigned char)code[i]);
        if (c == 'y' || c == 'd') {
            saw_date = 1;
        }
        if (c == 'm' && !saw_date) {
            /* minutes are ambiguous; only with a preceding hour token */
            size_t k = i;
            while (k > 0) {
                k--;
                if ((char)tolower((unsigned char)code[k]) == 'h') {
                    saw_date = 0;
                    break;
                }
            }
        }
    }
    return saw_date;
}

static void qw_xlsx_load_styles(QwXlsx *xlsx) {
    QwXmlDoc *doc =
        qw_office_load_xml(xlsx->zip, "xl/styles.xml", xlsx->arena,
                           xlsx->report, NULL);
    const QwXmlNode *root;
    const QwXmlNode *num_fmts;
    const QwXmlNode *cell_xfs;
    size_t i;
    if (doc == NULL) {
        return;
    }
    root = qw_xml_root(doc);
    if (root == NULL) {
        return;
    }
    num_fmts = qw_xml_child(root, qw_xlsx_main_ns, "numFmts");
    cell_xfs = qw_xml_child(root, qw_xlsx_main_ns, "cellXfs");
    if (cell_xfs == NULL) {
        return;
    }
    for (i = 0; i < cell_xfs->child_count; i++) {
        const QwXmlNode *xf = cell_xfs->children[i];
        int is_date = 0;
        int *grown;
        if (xf->kind != QW_XML_ELEMENT || xf->local == NULL ||
            strcmp(xf->local, "xf") != 0) {
            continue;
        }
        {
            const char *num_fmt_id = qw_xml_attr_any(xf, "numFmtId");
            long long id = num_fmt_id != NULL ? atoll(num_fmt_id) : 0;
            if ((id >= 14 && id <= 22) || (id >= 45 && id <= 47)) {
                is_date = 1;
            } else if (id >= 164 && num_fmts != NULL) {
                size_t k;
                for (k = 0; k < num_fmts->child_count; k++) {
                    const QwXmlNode *fmt = num_fmts->children[k];
                    const char *fmt_id;
                    const char *code;
                    if (fmt->kind != QW_XML_ELEMENT || fmt->local == NULL ||
                        strcmp(fmt->local, "numFmt") != 0) {
                        continue;
                    }
                    fmt_id = qw_xml_attr_any(fmt, "numFmtId");
                    code = qw_xml_attr_any(fmt, "formatCode");
                    if (fmt_id != NULL && atoll(fmt_id) == id) {
                        is_date = qw_xlsx_format_is_date(code);
                        break;
                    }
                }
            }
        }
        grown = (int *)qw_arena_alloc(
            xlsx->arena, (xlsx->style_count + 1u) * sizeof(int), sizeof(int));
        if (grown == NULL) {
            return;
        }
        if (xlsx->style_dates != NULL && xlsx->style_count > 0) {
            memcpy(grown, xlsx->style_dates, xlsx->style_count * sizeof(int));
        }
        grown[xlsx->style_count] = is_date;
        xlsx->style_dates = grown;
        xlsx->style_count++;
    }
}

/* --------------------------------------------------------------- values -- */

static void qw_xlsx_parse_reference(const char *text, size_t *row,
                                    size_t *column) {
    size_t column_index = 0;
    const char *cursor = text;
    *row = 0;
    if (text == NULL) {
        *column = 0;
        return;
    }
    while (*cursor != '\0' && isalpha((unsigned char)*cursor)) {
        column_index = column_index * 26u +
                       (size_t)(toupper((unsigned char)*cursor) - 'A' + 1);
        cursor++;
    }
    *column = column_index > 0 ? column_index - 1u : 0;
    if (*cursor != '\0') {
        *row = (size_t)atoll(cursor);
        if (*row > 0) {
            (*row)--;
        }
    }
}

static void qw_xlsx_civil_from_days(long long days, int *year, int *month,
                                    int *day) {
    long long z = days + 719468;
    long long era;
    long long doe;
    long long yoe;
    long long y;
    long long doy;
    long long mp;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    *day = (int)(doy - (153 * mp + 2) / 5 + 1);
    *month = (int)(mp < 10 ? mp + 3 : mp - 9);
    *year = (int)(y + (*month <= 2 ? 1 : 0));
}

static void qw_xlsx_format_date(double serial, char *out, size_t capacity) {
    double whole = serial >= 0 ? (double)(long long)serial : 0;
    double fraction = serial - whole;
    long long days = (long long)whole;
    int year = 0;
    int month = 0;
    int day = 0;
    int hours = (int)(fraction * 24.0 + 0.5);
    if (hours >= 24) {
        hours = 23;
    }
    qw_xlsx_civil_from_days(days - 25569, &year, &month, &day);
    if (fraction > 1.0 / 86400.0) {
        int minutes = (int)((fraction * 24.0 - hours) * 60.0 + 0.5);
        int seconds =
            (int)(((fraction * 24.0 - hours) * 60.0 - minutes) * 60.0 + 0.5);
        if (minutes >= 60) {
            minutes = 59;
        }
        if (seconds >= 60) {
            seconds = 59;
        }
        snprintf(out, capacity, "%04d-%02d-%02d %02d:%02d:%02d", year, month,
                 day, hours, minutes, seconds);
    } else {
        snprintf(out, capacity, "%04d-%02d-%02d", year, month, day);
    }
}

static void qw_xlsx_format_number(double value, char *out, size_t capacity) {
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

static int qw_xlsx_cell_compare(const void *left, const void *right) {
    const QwXlsxCell *a = (const QwXlsxCell *)left;
    const QwXlsxCell *b = (const QwXlsxCell *)right;
    if (a->row != b->row) {
        return a->row < b->row ? -1 : 1;
    }
    if (a->column != b->column) {
        return a->column < b->column ? -1 : 1;
    }
    return 0;
}

/* -------------------------------------------------------------- fixed ----- */

static void qw_xlsx_emit_fixed_row(QwXlsx *xlsx, QwFixedPage *page, size_t row,
                                   double width, const QwBuffer *text,
                                   size_t index) {
    QwFixedBlock *block;
    QwFixedTextRun *run;
    if (page == NULL || text == NULL || text->size == 0) {
        return;
    }
    if (xlsx->limits.max_blocks > 0 &&
        xlsx->block_count >= xlsx->limits.max_blocks) {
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
    run->text = qw_arena_strndup(xlsx->arena, (const char *)text->data,
                                 text->size);
    run->bbox = block->bbox;
    run->font_size = 10.0;
    run->color = 0xFF000000u;
    xlsx->block_count++;
    (void)index;
}

/* --------------------------------------------------------------- sheet ---- */

#include "xlsx_shared.h"

static int qw_xlsx_read_sheet(QwXlsx *xlsx, const QwXlsxSheet *sheet,
                              size_t sheet_index, int *added) {
    QwXmlDoc *doc =
        qw_office_load_xml(xlsx->zip, sheet->path, xlsx->arena, xlsx->report,
                           NULL);
    const QwXmlNode *root;
    const QwXmlNode *sheet_data;
    const QwXmlNode *merge_cells;
    QwWorksheet *worksheet;
    QwXlsxCell *cells = NULL;
    size_t cell_count = 0, capacity = 0;
    size_t row_cursor = 0;
    size_t max_column = 0;
    size_t i;
    QwFixedPage *fixed;
    QwBuffer row_text;
    size_t current_row = (size_t)-1;
    double page_width;
    int status = QW_STATUS_OK;

    (void)sheet_index;
    *added = 0;
    if (doc == NULL) {
        qw_xlsx_warn(xlsx, "office/sheet_missing",
                     "a worksheet part could not be read and was skipped",
                     sheet->path);
        return QW_STATUS_OK;
    }
    root = qw_xml_root(doc);
    sheet_data = root != NULL
                     ? qw_xml_child(root, qw_xlsx_main_ns, "sheetData")
                     : NULL;
    if (sheet_data == NULL) {
        qw_xlsx_warn(xlsx, "office/sheet_malformed",
                     "a worksheet has no sheetData and was skipped", sheet->path);
        return QW_STATUS_OK;
    }
    for (i = 0; i < sheet_data->child_count; i++) {
        const QwXmlNode *row_node = sheet_data->children[i];
        size_t row_index;
        size_t column_cursor = 0;
        size_t k;
        if (row_node->kind != QW_XML_ELEMENT || row_node->local == NULL ||
            strcmp(row_node->local, "row") != 0) {
            continue;
        }
        {
            const char *value = qw_xml_attr_any(row_node, "r");
            row_index = value != NULL ? (size_t)atoll(value) : row_cursor + 1u;
            if (row_index > 0) {
                row_index--;
            }
        }
        row_cursor = row_index;
        for (k = 0; k < row_node->child_count; k++) {
            const QwXmlNode *cell = row_node->children[k];
            const char *reference;
            const char *type;
            const char *style_value;
            size_t cell_row = row_index;
            size_t cell_column = column_cursor;
            QwXlsxCell record;
            if (cell->kind != QW_XML_ELEMENT || cell->local == NULL ||
                strcmp(cell->local, "c") != 0) {
                continue;
            }
            reference = qw_xml_attr_any(cell, "r");
            if (reference != NULL) {
                qw_xlsx_parse_reference(reference, &cell_row, &cell_column);
            }
            column_cursor = cell_column + 1u;
            type = qw_xml_attr_any(cell, "t");
            style_value = qw_xml_attr_any(cell, "s");
            memset(&record, 0, sizeof(record));
            record.row = cell_row;
            record.column = cell_column;
            if (style_value != NULL &&
                (size_t)atoll(style_value) < xlsx->style_count) {
                record.is_date = xlsx->style_dates[atoll(style_value)];
            }
            {
                const QwXmlNode *value_node =
                    qw_xml_child(cell, qw_xlsx_main_ns, "v");
                const QwXmlNode *formula_node =
                    qw_xml_child(cell, qw_xlsx_main_ns, "f");
                const QwXmlNode *inline_node =
                    qw_xml_child(cell, qw_xlsx_main_ns, "is");
                const char *value_text =
                    value_node != NULL
                        ? qw_xml_text(doc, value_node)
                        : NULL;
                if (formula_node != NULL) {
                    const char *formula = qw_xml_text(doc, formula_node);
                    if (formula != NULL && formula[0] != '\0') {
                        record.formula = qw_xlsx_strdup(xlsx, formula);
                        if (!record.formula) return QW_STATUS_ERR_OUT_OF_MEMORY;
                    }
                    {
                        const char *mode = qw_xml_attr_any(formula_node, "t");
                        if (mode && !strcmp(mode, "shared")) {
                            record.group = qw_xml_attr_any(formula_node, "si");
                            if (!record.group) record.group = "";
                            record.reference = reference;
                            if (record.formula)
                                record.group_range = qw_xml_attr_any(formula_node, "ref");
                        }
                    }
                }
                if (value_text && (!type || strcmp(type, "str")) &&
                    !value_text[strspn(value_text, " \t\r\n")]) value_text = NULL;
                if (type != NULL && strcmp(type, "s") == 0) {
                    long long index =
                        value_text != NULL ? atoll(value_text) : -1;
                    if (index >= 0 && (size_t)index < xlsx->shared_count) {
                        record.kind = QW_SHEET_VALUE_TEXT;
                        record.text = qw_xlsx_strdup(xlsx,
                                                     xlsx->shared[index]);
                    }
                } else if (type != NULL && strcmp(type, "inlineStr") == 0) {
                    const char *text = inline_node != NULL
                                           ? qw_xml_text(doc, inline_node)
                                           : NULL;
                    if (text != NULL) {
                        record.kind = QW_SHEET_VALUE_TEXT;
                        record.text = qw_xlsx_strdup(xlsx, text);
                    }
                } else if (type != NULL && strcmp(type, "str") == 0) {
                    if (value_text != NULL) {
                        record.kind = QW_SHEET_VALUE_TEXT;
                        record.text = qw_xlsx_strdup(xlsx, value_text);
                    }
                } else if (type != NULL && strcmp(type, "b") == 0) {
                    if (value_text) {
                        record.kind = QW_SHEET_VALUE_BOOLEAN;
                        record.boolean = value_text[0] == '1' || !strcmp(value_text, "true");
                    }
                } else if (type != NULL && strcmp(type, "e") == 0) {
                    if (value_text != NULL) {
                        record.kind = QW_SHEET_VALUE_ERROR;
                        record.text = qw_xlsx_strdup(xlsx, value_text);
                    }
                } else if (value_text != NULL) {
                    record.kind = QW_SHEET_VALUE_NUMBER;
                    record.number = atof(value_text);
                    if (record.is_date) {
                        char formatted[64];
                        qw_xlsx_format_date(record.number, formatted,
                                            sizeof(formatted));
                        record.kind = QW_SHEET_VALUE_DATE;
                        record.text = qw_xlsx_strdup(xlsx, formatted);
                    }
                }
            }
            if (record.kind == QW_SHEET_VALUE_EMPTY && !record.formula && !record.group)
                continue;
            if (cell_count == capacity) {
                QwXlsxCell *grown;
                if (capacity > SIZE_MAX / 2 / sizeof(*grown))
                    return QW_STATUS_ERR_OUT_OF_MEMORY;
                capacity = capacity ? capacity * 2 : 32;
                grown = (QwXlsxCell *)qw_arena_alloc(
                    xlsx->arena, capacity * sizeof(*grown), _Alignof(QwXlsxCell));
                if (grown == NULL) {
                    status = QW_STATUS_ERR_OUT_OF_MEMORY;
                    break;
                }
                if (cells != NULL && cell_count > 0) {
                    memcpy(grown, cells, cell_count * sizeof(QwXlsxCell));
                }
                cells = grown;
            }
            cells[cell_count++] = record;
            if (cell_column + 1u > max_column) {
                max_column = cell_column + 1u;
            }
        }
        if (status != QW_STATUS_OK) {
            break;
        }
    }
    if (status != QW_STATUS_OK) {
        return status;
    }
    status = qw_xlsx_resolve_groups(xlsx, cells, cell_count);
    if (status != QW_STATUS_OK) return status;
    if (cell_count > 1) {
        qsort(cells, cell_count, sizeof(QwXlsxCell), qw_xlsx_cell_compare);
    }
    worksheet = qw_builder_add_worksheet(xlsx->builder, sheet->name);
    if (worksheet == NULL) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    *added = 1;
    for (i = 0; i < cell_count; i++) {
        QwSheetCell *target =
            qw_worksheet_add_cell(worksheet, cells[i].row, cells[i].column);
        if (target == NULL) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
        target->kind = cells[i].kind;
        target->text = cells[i].text;
        target->number = cells[i].number;
        target->boolean = cells[i].boolean;
        target->formula = cells[i].formula;
    }
    merge_cells = qw_xml_child(root, qw_xlsx_main_ns, "mergeCells");
    if (merge_cells != NULL) {
        size_t k;
        for (k = 0; k < merge_cells->child_count; k++) {
            const QwXmlNode *merge = merge_cells->children[k];
            const char *reference;
            const char *colon;
            QwCellRange range;
            if (merge->kind != QW_XML_ELEMENT || merge->local == NULL ||
                strcmp(merge->local, "mergeCell") != 0) {
                continue;
            }
            reference = qw_xml_attr_any(merge, "ref");
            if (reference == NULL) {
                continue;
            }
            colon = strchr(reference, ':');
            if (colon == NULL) {
                continue;
            }
            {
                char first[32];
                size_t length = (size_t)(colon - reference);
                if (length >= sizeof(first)) {
                    continue;
                }
                memcpy(first, reference, length);
                first[length] = '\0';
                qw_xlsx_parse_reference(first, &range.first_row,
                                        &range.first_column);
                qw_xlsx_parse_reference(colon + 1, &range.last_row,
                                        &range.last_column);
            }
            qw_worksheet_add_merge(worksheet, range);
        }
    }
    if (!xlsx->warned_print_layout) {
        xlsx->warned_print_layout = 1;
        qw_xlsx_warn(xlsx, "office/print_layout_approximated",
                     "fixed pages use an approximate print layout (15pt rows, 64pt columns)",
                     NULL);
    }
    page_width = max_column > 0 ? (double)max_column * 64.0 : 160.0;
    if (page_width > 1600.0) {
        page_width = 1600.0;
    }
    fixed = qw_builder_add_fixed_page(xlsx->builder, page_width,
                                      (double)(row_cursor + 1u) * 15.0, 0);
    if (fixed == NULL) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    qw_buffer_init(&row_text);
    for (i = 0; i < cell_count; i++) {
        if (cells[i].row != current_row) {
            if (current_row != (size_t)-1) {
                qw_xlsx_emit_fixed_row(xlsx, fixed, current_row, page_width,
                                       &row_text, i);
                row_text.size = 0;
                if (row_text.data != NULL) {
                    row_text.data[0] = '\0';
                }
            }
            current_row = cells[i].row;
        }
        if (row_text.size > 0) {
            qw_buffer_append_byte(&row_text, '\t');
        }
        if (cells[i].kind == QW_SHEET_VALUE_NUMBER) {
            char number[64];
            qw_xlsx_format_number(cells[i].number, number, sizeof(number));
            qw_buffer_append(&row_text, number, strlen(number));
        } else if (cells[i].kind == QW_SHEET_VALUE_BOOLEAN) {
            const char *value = cells[i].boolean ? "TRUE" : "FALSE";
            qw_buffer_append(&row_text, value, strlen(value));
        } else if (cells[i].text != NULL) {
            qw_buffer_append(&row_text, cells[i].text, strlen(cells[i].text));
        }
    }
    if (current_row != (size_t)-1) {
        qw_xlsx_emit_fixed_row(xlsx, fixed, current_row, page_width, &row_text,
                               cell_count);
    }
    qw_buffer_free(&row_text);
    return status;
}

/* ------------------------------------------------------------- metadata -- */

static void qw_xlsx_metadata(QwXlsx *xlsx) {
    QwXmlDoc *core = qw_office_load_xml(xlsx->zip, "docProps/core.xml",
                                              xlsx->arena, xlsx->report, NULL);
    const QwXmlNode *root;
    QwMetadata *metadata;
    const QwXmlNode *node;
    if (core == NULL) {
        qw_xlsx_warn(xlsx, "office/part_missing",
                     "the core properties part is missing; metadata is empty",
                     "docProps/core.xml");
        return;
    }
    root = qw_xml_root(core);
    metadata = qw_document_builder_metadata(xlsx->builder);
    if (root == NULL || metadata == NULL) {
        return;
    }
    node = qw_xml_child(root, qw_xlsx_dc_ns, "title");
    if (node != NULL) {
        metadata->title = qw_xlsx_strdup(xlsx, qw_xml_text(core, node));
    }
    node = qw_xml_child(root, qw_xlsx_dc_ns, "creator");
    if (node != NULL) {
        metadata->author = qw_xlsx_strdup(xlsx, qw_xml_text(core, node));
    }
    node = qw_xml_child(root, qw_xlsx_dc_ns, "subject");
    if (node != NULL) {
        metadata->subject = qw_xlsx_strdup(xlsx, qw_xml_text(core, node));
    }
    node = qw_xml_child(root, qw_xlsx_cp_ns, "keywords");
    if (node != NULL) {
        metadata->keywords = qw_xlsx_strdup(xlsx, qw_xml_text(core, node));
    }
    node = qw_xml_child(root, qw_xlsx_dcterms_ns, "created");
    if (node != NULL) {
        metadata->created = qw_xlsx_strdup(xlsx, qw_xml_text(core, node));
    }
    node = qw_xml_child(root, qw_xlsx_dcterms_ns, "modified");
    if (node != NULL) {
        metadata->modified = qw_xlsx_strdup(xlsx, qw_xml_text(core, node));
    }
}

/* ---------------------------------------------------------------- read --- */

static int qw_xlsx_read(const QwProvider *provider, QwSource *source,
                        const QwReadOptions *options,
                        QwDocumentBuilder *builder, QwReport *report) {
    QwXlsx xlsx;
    QwLimits limits;
    QwBuffer buffer;
    QwError error;
    QwXmlDoc *workbook;
    const QwXmlNode *root;
    const QwXmlNode *sheets;
    QwXlsxRel *rels = NULL;
    size_t rel_count = 0;
    QwXlsxSheet *sheet_list = NULL;
    size_t sheet_count = 0;
    int repair_level = QW_REPAIR_NONE;
    int status;
    size_t i;

    (void)provider;
    memset(&xlsx, 0, sizeof(xlsx));
    xlsx.arena = qw_document_builder_arena(builder);
    xlsx.builder = builder;
    xlsx.report = report;
    qw_limits_init(&limits);
    if (options != NULL) {
        limits = options->limits;
        repair_level = options->repair_level;
    }
    qw_limits_apply_defaults(&limits);
    xlsx.limits = limits;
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
    xlsx.zip = qw_zip_open(xlsx.arena, buffer.data, buffer.size, &limits,
                                  &error);
    if (xlsx.zip == NULL) {
        qw_buffer_free(&buffer);
        if (report != NULL) {
            qw_report_set_error(report, &error);
        }
        return qw_error_is_set(&error) ? (QwStatus)error.status
                                       : QW_STATUS_ERR_FORMAT;
    }
    workbook = qw_office_load_xml(xlsx.zip, "xl/workbook.xml", xlsx.arena,
                                  report, NULL);
    if (workbook == NULL && repair_level >= QW_REPAIR_R1) {
        for (i = 0; i < qw_zip_entry_count(xlsx.zip); i++) {
            const QwZipEntry *entry =
                qw_zip_entry_at(xlsx.zip, i);
            size_t length;
            if (entry == NULL || entry->name == NULL) {
                continue;
            }
            length = strlen(entry->name);
            if (length >= 12 &&
                strcmp(entry->name + length - 12, "workbook.xml") == 0) {
                workbook = qw_office_load_xml(xlsx.zip, entry->name,
                                              xlsx.arena, report, NULL);
                if (workbook != NULL) {
                    qw_xlsx_warn(&xlsx, "office/part_relocated",
                                 "the workbook part was found by scanning the package",
                                 entry->name);
                    if (report != NULL) {
                        qw_report_add_repair_action(
                            report, QW_REPAIR_R1, QW_DAMAGE_STRUCTURE,
                            "office/recover_document",
                            "recovered the workbook part by scanning the package",
                            0.8, 1);
                    }
                    break;
                }
            }
        }
    }
    if (workbook == NULL) {
if (repair_level >= QW_REPAIR_R2 &&
        qw_office_salvage_text(xlsx.zip, xlsx.arena, builder, report,
                                "xlsx")) {
        qw_buffer_free(&buffer);
        return QW_STATUS_OK;
    }
            qw_buffer_free(&buffer);
        return qw_xlsx_set_error(&xlsx, QW_STATUS_ERR_FORMAT, "office/not_xlsx",
                                 "the package has no xl/workbook.xml part",
                                 "xl/workbook.xml");
    }
    root = qw_xml_root(workbook);
    sheets = root != NULL ? qw_xml_child(root, qw_xlsx_main_ns, "sheets")
                          : NULL;
    if (sheets == NULL) {
        qw_buffer_free(&buffer);
        return qw_xlsx_set_error(&xlsx, QW_STATUS_ERR_FORMAT,
                                 "office/xlsx_malformed",
                                 "the workbook has no sheets element", NULL);
    }
    qw_xlsx_load_shared_strings(&xlsx);
    qw_xlsx_load_styles(&xlsx);
    qw_xlsx_metadata(&xlsx);
    qw_document_builder_set_provenance_confidence(builder, 0.9, 1);
    rels = qw_xlsx_load_rels(&xlsx, "xl/_rels/workbook.xml.rels", &rel_count);
    for (i = 0; i < sheets->child_count; i++) {
        const QwXmlNode *sheet = sheets->children[i];
        const char *name;
        const char *rid;
        const QwXlsxRel *rel;
        char *path;
        QwXlsxSheet *grown;
        if (sheet->kind != QW_XML_ELEMENT || sheet->local == NULL ||
            strcmp(sheet->local, "sheet") != 0) {
            continue;
        }
        name = qw_xml_attr_any(sheet, "name");
        rid = qw_xml_attr(sheet, qw_xlsx_r_ns, "id");
        rel = qw_xlsx_find_rel(rels, rel_count, rid);
        if (rel == NULL) {
            qw_xlsx_warn(&xlsx, "office/sheet_missing",
                         "a sheet relationship could not be resolved", NULL);
            continue;
        }
        path = qw_xlsx_resolve_path(&xlsx, "xl", rel->target);
        if (path == NULL) {
            continue;
        }
        grown = (QwXlsxSheet *)qw_arena_alloc(
            xlsx.arena, (sheet_count + 1u) * sizeof(QwXlsxSheet),
            sizeof(void *));
        if (grown == NULL) {
            qw_buffer_free(&buffer);
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
        if (sheet_list != NULL && sheet_count > 0) {
            memcpy(grown, sheet_list, sheet_count * sizeof(QwXlsxSheet));
        }
        grown[sheet_count].name =
            qw_xlsx_strdup(&xlsx, name != NULL ? name : "Sheet");
        grown[sheet_count].path = path;
        sheet_list = grown;
        sheet_count++;
    }
    {
        size_t readable = 0;
        for (i = 0; i < sheet_count; i++) {
            int added = 0;
            if (limits.max_pages > 0 && i >= limits.max_pages) {
                qw_xlsx_warn(&xlsx, "office/sheet_budget",
                             "sheets beyond the page budget were skipped", NULL);
                break;
            }
            status = qw_xlsx_read_sheet(&xlsx, &sheet_list[i], i, &added);
            if (status != QW_STATUS_OK) {
                qw_buffer_free(&buffer);
                return status;
            }
            if (added) {
                readable++;
            }
        }
        if (readable == 0) {
            if (repair_level >= QW_REPAIR_R2 &&
                qw_office_salvage_text(xlsx.zip, xlsx.arena, builder, report,
                                       "xlsx")) {
                qw_buffer_free(&buffer);
                return QW_STATUS_OK;
            }
            qw_buffer_free(&buffer);
            return qw_xlsx_set_error(&xlsx, QW_STATUS_ERR_FORMAT,
                                     "office/xlsx_no_sheets",
                                     "the workbook has no readable sheets", NULL);
        }
    }
    if (sheet_count == 0) {
        qw_buffer_free(&buffer);
        return qw_xlsx_set_error(&xlsx, QW_STATUS_ERR_FORMAT,
                                 "office/xlsx_no_sheets",
                                 "the workbook has no readable sheets", NULL);
    }
    qw_buffer_free(&buffer);
    return QW_STATUS_OK;
}

/* ------------------------------------------------------------ provider --- */

static const char *const qw_xlsx_formats[] = {"xlsx"};
static const QwExtension qw_xlsx_extensions[] = {{".xlsx", "xlsx"}};
static const char *const qw_xlsx_oracles[] = {"openpyxl", "libreoffice"};

static const QwProvider qw_xlsx_provider_descriptor = {
    "xlsx",
    "1",
    qw_xlsx_formats,
    1,
    qw_xlsx_extensions,
    1,
    {QW_VIEW_MASK(QW_VIEW_SHEET) | QW_VIEW_MASK(QW_VIEW_FIXED), QW_TIER_T1,
     QW_QUALITY_A, QW_REPAIR_MASK_R1 | QW_REPAIR_MASK_R2, qw_xlsx_read},
    {NULL, 0, 0, 0, 0, QW_TIER_T3, QW_QUALITY_C, NULL},
    {0, 0, 0, 0, 0, 0, 0},
    {"corpus/quirewise-office/xlsx@1.0", qw_xlsx_oracles, 2, "reports/quirewise-office/xlsx.json"},
    NULL,
    0};

const QwProvider *quirewise_xlsx_provider(void) {
    return &qw_xlsx_provider_descriptor;
}
