#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quirewise/core/core.h"
#include "quirewise/spreadsheet/spreadsheet.h"

#include "spreadsheet_reader.h"

static const char *const qw_sheet_formats[] = {"xls", "xlt", "csv", "tsv"};

static const QwExtension qw_sheet_extensions[] = {
    {".xls", "xls"}, {".xlt", "xlt"}, {".csv", "csv"}, {".tsv", "tsv"}};

static const uint8_t qw_magic_ole[] = {0xD0u, 0xCFu, 0x11u, 0xE0u,
                                       0xA1u, 0xB1u, 0x1Au, 0xE1u};
static const QwMagic qw_sheet_magic[] = {
    {qw_magic_ole, sizeof(qw_magic_ole), 0, "xls", 95}};

static const char *qw_sheet_basename(const char *path) {
    const char *slash;
    const char *backslash;
    const char *base;
    if (path == NULL) {
        return "spreadsheet";
    }
    slash = strrchr(path, '/');
    backslash = strrchr(path, '\\');
    base = path;
    if (slash != NULL && slash + 1 > base) {
        base = slash + 1;
    }
    if (backslash != NULL && backslash + 1 > base) {
        base = backslash + 1;
    }
    return base[0] != '\0' ? base : "spreadsheet";
}

static int qw_sheet_status_to_core(int reader_status, QwReport *report,
                                   const char *code) {
    QwStatus status;
    switch (reader_status) {
    case QWSPREADSHEET_READER_INVALID_ARGUMENT:
        status = QW_STATUS_ERR_INVALID_ARGUMENT;
        break;
    case QWSPREADSHEET_READER_OUT_OF_MEMORY:
        status = QW_STATUS_ERR_OUT_OF_MEMORY;
        break;
    case QWSPREADSHEET_READER_FORMAT:
        status = QW_STATUS_ERR_FORMAT;
        break;
    case QWSPREADSHEET_READER_UNSUPPORTED:
        status = QW_STATUS_ERR_UNSUPPORTED;
        break;
    case QWSPREADSHEET_READER_RESOURCE_LIMIT:
        status = QW_STATUS_ERR_RESOURCE_LIMIT;
        break;
    case QWSPREADSHEET_READER_DECODE:
        status = QW_STATUS_ERR_DECODE;
        break;
    default:
        status = QW_STATUS_ERR_INTERNAL;
        break;
    }
    if (report != NULL) {
        qw_report_add_error(report, status, code,
                            "the spreadsheet reader rejected the input");
    }
    return status;
}

static char *qw_sheet_text(QwArena *arena, const uint8_t *data, size_t size) {
    char *text;
    if (size == (size_t)-1) {
        return NULL;
    }
    text = (char *)qw_arena_alloc(arena, size + 1u, 1);
    if (text == NULL) {
        return NULL;
    }
    if (size > 0u && data != NULL) {
        memcpy(text, data, size);
    }
    text[size] = '\0';
    return text;
}

static int qw_sheet_read(const QwProvider *provider, QwSource *source,
                         const QwReadOptions *options,
                         QwDocumentBuilder *builder, QwReport *report) {
    QwBuffer raw;
    QwLimits limits;
    QwError error;
    void *document = NULL;
    QwArena *arena;
    QwMetadata *metadata;
    size_t sheet_count;
    size_t sheet_index;
    const char *format;
    const char *path;
    int status;

    (void)provider;
    if (options != NULL && options->has_page_range) {
        if (report != NULL) {
            qw_report_add_error(report, QW_STATUS_ERR_UNSUPPORTED,
                                "spreadsheet/page_range_unsupported",
                                "spreadsheets have sheets, not pages");
        }
        return QW_STATUS_ERR_UNSUPPORTED;
    }
    format = options != NULL && options->format_hint != NULL
                 ? options->format_hint
                 : "csv";
    path = options != NULL ? options->source_path : NULL;
    qw_limits_init(&limits);
    if (options != NULL) {
        limits = options->limits;
    }
    qw_limits_apply_defaults(&limits);
    qw_buffer_init(&raw);
    qw_error_clear(&error);
    status = qw_source_read_all(source, &raw, &limits, &error);
    if (status != QW_STATUS_OK) {
        if (report != NULL) {
            qw_report_set_error(report, &error);
        }
        qw_buffer_free(&raw);
        return status;
    }
    status = qwspreadsheet_reader_parse(raw.data, raw.size, format, &document);
    if (status != QWSPREADSHEET_READER_OK) {
        qw_buffer_free(&raw);
        return qw_sheet_status_to_core(status, report,
                                       "spreadsheet/parse_failed");
    }
    status = qw_document_builder_set_source(builder, format, raw.size, path);
    if (status == QW_STATUS_OK) {
        status = qw_document_builder_enable_view(builder, QW_VIEW_SHEET);
    }
    if (status != QW_STATUS_OK) {
        qwspreadsheet_reader_close(document);
        qw_buffer_free(&raw);
        return status;
    }
    arena = qw_document_builder_arena(builder);
    metadata = qw_document_builder_metadata(builder);
    if (metadata != NULL) {
        metadata->title = qw_arena_strdup(arena, qw_sheet_basename(path));
    }
    sheet_count = qwspreadsheet_reader_count(document);
    for (sheet_index = 0; sheet_index < sheet_count; sheet_index++) {
        const char *name = NULL;
        size_t name_size = 0u;
        size_t cell_count = 0u;
        size_t merge_count = 0u;
        QwWorksheet *worksheet;
        size_t cell_index;
        size_t max_row = 0u;
        size_t max_column = 0u;

        status = qwspreadsheet_reader_info(document, sheet_index, &name, &name_size,
                                     &cell_count, &merge_count);
        if (status != QWSPREADSHEET_READER_OK) {
            qwspreadsheet_reader_close(document);
            qw_buffer_free(&raw);
            return qw_sheet_status_to_core(status, report,
                                           "spreadsheet/sheet_info_failed");
        }
        worksheet = qw_builder_add_worksheet(
            builder, name != NULL && name_size > 0u ? name : "Sheet1");
        if (worksheet == NULL) {
            qwspreadsheet_reader_close(document);
            qw_buffer_free(&raw);
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
        for (cell_index = 0; cell_index < cell_count; cell_index++) {
            QwSpreadsheetReaderCell source_cell;
            QwSheetCell *target_cell;
            char *text = NULL;
            memset(&source_cell, 0, sizeof(source_cell));
            status = qwspreadsheet_reader_cell(document, sheet_index, cell_index,
                                         &source_cell);
            if (status != QWSPREADSHEET_READER_OK) {
                qwspreadsheet_reader_close(document);
                qw_buffer_free(&raw);
                return qw_sheet_status_to_core(
                    status, report, "spreadsheet/cell_failed");
            }
            target_cell = qw_worksheet_add_cell(worksheet, source_cell.row,
                                                source_cell.column);
            if (target_cell == NULL) {
                qwspreadsheet_reader_close(document);
                qw_buffer_free(&raw);
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            if (source_cell.value_size > 0u) {
                text = qw_sheet_text(arena, source_cell.value,
                                     source_cell.value_size);
                if (text == NULL) {
                    qwspreadsheet_reader_close(document);
                    qw_buffer_free(&raw);
                    return QW_STATUS_ERR_OUT_OF_MEMORY;
                }
            }
            switch (source_cell.kind) {
            case 1:
                target_cell->kind = QW_SHEET_VALUE_TEXT;
                target_cell->text = text;
                break;
            case 2:
                target_cell->kind = QW_SHEET_VALUE_NUMBER;
                target_cell->text = text;
                target_cell->number = text != NULL ? strtod(text, NULL) : 0.0;
                break;
            case 3:
                target_cell->kind = QW_SHEET_VALUE_BOOLEAN;
                target_cell->text = text;
                target_cell->boolean =
                    text != NULL && (text[0] == '1' || text[0] == 'T' ||
                                     text[0] == 't');
                break;
            case 4:
                target_cell->kind = QW_SHEET_VALUE_ERROR;
                target_cell->text = text;
                break;
            case 5:
                target_cell->kind = QW_SHEET_VALUE_DATE;
                target_cell->text = text;
                break;
            default:
                target_cell->kind = QW_SHEET_VALUE_EMPTY;
                break;
            }
            if (source_cell.formula_size > 0u) {
                target_cell->formula = qw_sheet_text(
                    arena, source_cell.formula, source_cell.formula_size);
                if (target_cell->formula == NULL) {
                    qwspreadsheet_reader_close(document);
                    qw_buffer_free(&raw);
                    return QW_STATUS_ERR_OUT_OF_MEMORY;
                }
            }
            if (source_cell.row + 1u > max_row) {
                max_row = source_cell.row + 1u;
            }
            if (source_cell.column + 1u > max_column) {
                max_column = source_cell.column + 1u;
            }
        }
        worksheet->row_count = max_row;
        worksheet->column_count = max_column;
        for (cell_index = 0; cell_index < merge_count; cell_index++) {
            QwCellRange range;
            memset(&range, 0, sizeof(range));
            status = qwspreadsheet_reader_merge(document, sheet_index, cell_index,
                                          &range.first_row,
                                          &range.first_column,
                                          &range.last_row,
                                          &range.last_column);
            if (status != QWSPREADSHEET_READER_OK) {
                qwspreadsheet_reader_close(document);
                qw_buffer_free(&raw);
                return qw_sheet_status_to_core(
                    status, report, "spreadsheet/merge_failed");
            }
            (void)qw_worksheet_add_merge(worksheet, range);
        }
    }
    if (report != NULL) {
        QwMetrics *metrics = qw_report_metrics(report);
        metrics->bytes_read = raw.size;
        metrics->blocks = sheet_count;
    }
    qwspreadsheet_reader_close(document);
    qw_buffer_free(&raw);
    return QW_STATUS_OK;
}

static const QwSheetCell *qw_sheet_find_cell(const QwWorksheet *worksheet,
                                             size_t row, size_t column) {
    size_t index;
    for (index = 0; index < worksheet->cell_count; index++) {
        if (worksheet->cells[index].row == row &&
            worksheet->cells[index].column == column) {
            return &worksheet->cells[index];
        }
    }
    return NULL;
}

static int qw_sheet_append_field(QwBuffer *out, const char *text,
                                 size_t text_size, char delimiter) {
    size_t index;
    int quote = 0;
    for (index = 0; index < text_size; index++) {
        if (text[index] == delimiter || text[index] == '"' ||
            text[index] == '\n' || text[index] == '\r') {
            quote = 1;
            break;
        }
    }
    if (quote) {
        (void)qw_buffer_append_byte(out, '"');
    }
    for (index = 0; index < text_size; index++) {
        char byte = text[index];
        if (byte == '"') {
            (void)qw_buffer_append_byte(out, '"');
        }
        (void)qw_buffer_append_byte(out, (uint8_t)byte);
    }
    if (quote) {
        (void)qw_buffer_append_byte(out, '"');
    }
    return QW_STATUS_OK;
}

static int qw_sheet_write_as(const QwDocument *document,
                             const QwWriteOptions *options, QwSink *sink,
                             QwReport *report, const char *target) {
    const QwSheetView *sheet;
    const QwWorksheet *worksheet;
    QwBuffer out;
    char delimiter;
    size_t row;
    size_t column;
    int status;

    if (document == NULL || sink == NULL || target == NULL) {
        return QW_STATUS_ERR_INVALID_ARGUMENT;
    }
    if (options != NULL && options->profile != NULL) {
        if (report != NULL) {
            qw_report_add_error(report, QW_STATUS_ERR_UNSUPPORTED,
                                "spreadsheet/profile_unsupported",
                                "spreadsheet targets do not support writer profiles");
        }
        return QW_STATUS_ERR_UNSUPPORTED;
    }
    if (strcmp(target, "csv") != 0 && strcmp(target, "tsv") != 0) {
        if (report != NULL) {
            qw_report_add_error(report, QW_STATUS_ERR_UNSUPPORTED,
                                "spreadsheet/unsupported_target",
                                "the spreadsheet provider cannot write this target");
        }
        return QW_STATUS_ERR_UNSUPPORTED;
    }
    sheet = qw_document_sheet(document);
    if (sheet == NULL || sheet->worksheet_count == 0u) {
        if (report != NULL) {
            qw_report_add_error(report, QW_STATUS_ERR_UNSUPPORTED,
                                "spreadsheet/no_sheet",
                                "the document has no Sheet view");
        }
        return QW_STATUS_ERR_UNSUPPORTED;
    }
    if (sheet->worksheet_count > 1u && report != NULL) {
        (void)qw_report_add_warning(
            report, "spreadsheet/extra_sheets_skipped",
            "CSV/TSV writes only the first worksheet", NULL);
    }
    worksheet = &sheet->worksheets[0];
    delimiter = strcmp(target, "tsv") == 0 ? '\t' : ',';
    qw_buffer_init(&out);
    for (row = 0; row < worksheet->row_count; row++) {
        for (column = 0; column < worksheet->column_count; column++) {
            const QwSheetCell *cell = qw_sheet_find_cell(worksheet, row,
                                                        column);
            char number[64];
            const char *text = "";
            if (cell != NULL) {
                if (cell->kind == QW_SHEET_VALUE_NUMBER) {
                    (void)snprintf(number, sizeof(number), "%.15g",
                                   cell->number);
                    text = number;
                } else if (cell->kind == QW_SHEET_VALUE_BOOLEAN) {
                    text = cell->boolean ? "TRUE" : "FALSE";
                } else if (cell->text != NULL) {
                    text = cell->text;
                }
            }
            status = qw_sheet_append_field(&out, text, strlen(text),
                                           delimiter);
            if (status != QW_STATUS_OK) {
                qw_buffer_free(&out);
                return status;
            }
            if (column + 1u < worksheet->column_count) {
                (void)qw_buffer_append_byte(&out, (uint8_t)delimiter);
            }
        }
        (void)qw_buffer_append_byte(&out, '\n');
    }
    {
        size_t out_size = out.size;
        status = qw_sink_write_all(sink, out.data, out_size);
        qw_buffer_free(&out);
        if (status == QW_STATUS_OK && report != NULL) {
            qw_report_metrics(report)->bytes_written = out_size;
        }
    }
    return status;
}

#define QW_SHEET_WRITE_PROVIDER(name, target_id, target_text)                  \
    static const char *const qw_sheet_##name##_formats[] = {target_text};     \
    static const char *const qw_sheet_##name##_targets[] = {target_text};     \
    static int qw_sheet_write_##name(const QwProvider *provider,              \
                                     const QwDocument *document,              \
                                     const QwWriteOptions *options,           \
                                     QwSink *sink, QwReport *report) {        \
        (void)provider;                                                       \
        return qw_sheet_write_as(document, options, sink, report,             \
                                 target_text);                                \
    }                                                                         \
    static const QwProvider qw_sheet_##name##_provider = {                    \
        "spreadsheet-" target_id, "1", qw_sheet_##name##_formats, 1, NULL, 0, \
        {0, QW_TIER_T3, QW_QUALITY_C, 0, NULL},                               \
        {qw_sheet_##name##_targets, 1, QW_VIEW_MASK(QW_VIEW_SHEET),           \
         QW_VIEW_MASK(QW_VIEW_SHEET), QW_FEATURE_TABLE, QW_TIER_T2,           \
         QW_QUALITY_B, qw_sheet_write_##name},                                \
        {0, 0, 0, 0, 0, 0, 0},                                                \
        {"corpus/quirewise-office/spreadsheet@1.0", NULL, 0, "reports/quirewise-office/spreadsheet.json"},     \
        NULL, 0};

QW_SHEET_WRITE_PROVIDER(csv, "csv", "csv")
QW_SHEET_WRITE_PROVIDER(tsv, "tsv", "tsv")

static const QwProvider qw_sheet_provider_descriptor = {
    "spreadsheet",
    "1",
    qw_sheet_formats,
    sizeof(qw_sheet_formats) / sizeof(qw_sheet_formats[0]),
    qw_sheet_extensions,
    sizeof(qw_sheet_extensions) / sizeof(qw_sheet_extensions[0]),
    {QW_VIEW_MASK(QW_VIEW_SHEET), QW_TIER_T2, QW_QUALITY_B, 0, qw_sheet_read},
    {NULL, 0, QW_VIEW_MASK(QW_VIEW_SHEET), QW_VIEW_MASK(QW_VIEW_SHEET), 0,
     QW_TIER_T3, QW_QUALITY_C, NULL},
    {0, 0, 0, 0, 0, 0, 0},
    {"corpus/quirewise-office/spreadsheet@1.0", NULL, 0, "reports/quirewise-office/spreadsheet.json"},
    qw_sheet_magic,
    sizeof(qw_sheet_magic) / sizeof(qw_sheet_magic[0])};

const QwProvider *quirewise_spreadsheet_provider(void) {
    return &qw_sheet_provider_descriptor;
}

QwStatus quirewise_spreadsheet_register(QwError *error) {
    size_t index;
    int status = qw_registry_register(&qw_sheet_provider_descriptor, error);
    if (status != QW_STATUS_OK) {
        return status;
    }
    {
        const QwProvider *writers[] = {&qw_sheet_csv_provider,
                                       &qw_sheet_tsv_provider};
        for (index = 0; index < sizeof(writers) / sizeof(writers[0]); index++) {
            status = qw_registry_register(writers[index], error);
            if (status != QW_STATUS_OK) {
                return status;
            }
        }
    }
    return QW_STATUS_OK;
}


