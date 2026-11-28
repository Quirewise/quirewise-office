/*
 * The only translation unit that includes the restored v0.3 spreadsheet header.
 */

#include <string.h>

#include "quirewise/office/internal/spreadsheet.h"

#include "spreadsheet_reader.h"

static int qwspreadsheet_reader_format(const char *format) {
    if (format == NULL) {
        return QWOFFICE_FORMAT_INVALID;
    }
    if (strcmp(format, "csv") == 0) return QWOFFICE_FORMAT_CSV;
    if (strcmp(format, "tsv") == 0) return QWOFFICE_FORMAT_TSV;
    if (strcmp(format, "xls") == 0) return QWOFFICE_FORMAT_XLS;
    if (strcmp(format, "xlt") == 0) return QWOFFICE_FORMAT_XLT;
    return QWOFFICE_FORMAT_INVALID;
}

int qwspreadsheet_reader_parse(const void *data, size_t size, const char *format,
                         void **out_document) {
    QwOfficeDocument *document = NULL;
    QwOfficeStatus status;
    int input_format;

    if (data == NULL || size == 0u || format == NULL || out_document == NULL) {
        return QWSPREADSHEET_READER_INVALID_ARGUMENT;
    }
    input_format = qwspreadsheet_reader_format(format);
    if (input_format == QWOFFICE_FORMAT_INVALID) {
        return QWSPREADSHEET_READER_UNSUPPORTED;
    }
    status = qwoffice_parse((QwOfficeFormat)input_format, data, size,
                                  &document);
    if (status != QWOFFICE_OK) {
        return (int)status;
    }
    *out_document = document;
    return QWSPREADSHEET_READER_OK;
}

void qwspreadsheet_reader_close(void *document) {
    qwoffice_document_free((QwOfficeDocument *)document);
}

size_t qwspreadsheet_reader_count(const void *document) {
    return document != NULL
               ? qwoffice_sheet_count((const QwOfficeDocument *)document)
               : 0u;
}

int qwspreadsheet_reader_info(const void *document, size_t sheet_index,
                        const char **out_name, size_t *out_name_size,
                        size_t *out_cell_count, size_t *out_merge_count) {
    const QwOfficeSheet *sheet;
    if (document == NULL || out_name == NULL || out_name_size == NULL ||
        out_cell_count == NULL || out_merge_count == NULL) {
        return QWSPREADSHEET_READER_INVALID_ARGUMENT;
    }
    sheet = qwoffice_sheet_at((const QwOfficeDocument *)document,
                                    sheet_index);
    if (sheet == NULL) {
        return QWSPREADSHEET_READER_FORMAT;
    }
    *out_name = qwoffice_sheet_name(sheet, out_name_size);
    *out_cell_count = qwoffice_cell_count(sheet);
    *out_merge_count = qwoffice_sheet_merge_count(sheet);
    return QWSPREADSHEET_READER_OK;
}

int qwspreadsheet_reader_cell(const void *document, size_t sheet_index,
                        size_t cell_index, QwSpreadsheetReaderCell *out_cell) {
    const QwOfficeSheet *sheet;
    QwOfficeCellView cell;
    QwOfficeStatus status;
    if (document == NULL || out_cell == NULL) {
        return QWSPREADSHEET_READER_INVALID_ARGUMENT;
    }
    sheet = qwoffice_sheet_at((const QwOfficeDocument *)document,
                                    sheet_index);
    if (sheet == NULL) {
        return QWSPREADSHEET_READER_FORMAT;
    }
    memset(&cell, 0, sizeof(cell));
    status = qwoffice_cell_at(sheet, cell_index, &cell);
    if (status != QWOFFICE_OK) {
        return (int)status;
    }
    out_cell->row = cell.row;
    out_cell->column = cell.column;
    out_cell->kind = (int)cell.kind;
    out_cell->value = cell.value;
    out_cell->value_size = cell.value_size;
    out_cell->formula = cell.formula;
    out_cell->formula_size = cell.formula_size;
    return QWSPREADSHEET_READER_OK;
}

int qwspreadsheet_reader_merge(const void *document, size_t sheet_index,
                         size_t merge_index, size_t *row1, size_t *column1,
                         size_t *row2, size_t *column2) {
    const QwOfficeSheet *sheet;
    QwOfficeStatus status;
    if (document == NULL || row1 == NULL || column1 == NULL || row2 == NULL ||
        column2 == NULL) {
        return QWSPREADSHEET_READER_INVALID_ARGUMENT;
    }
    sheet = qwoffice_sheet_at((const QwOfficeDocument *)document,
                                    sheet_index);
    if (sheet == NULL) {
        return QWSPREADSHEET_READER_FORMAT;
    }
    status = qwoffice_sheet_merge_at(sheet, merge_index, row1, column1,
                                           row2, column2);
    return (int)status;
}


