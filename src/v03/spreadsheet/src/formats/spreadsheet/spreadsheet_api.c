#include "quirewise/office/internal/spreadsheet.h"

#include "quirewise/types/status.h"
#include "spreadsheet_parser_internal.h"

#include <stdlib.h>
#include <string.h>

static QwOfficeStatus spreadsheet_status_map(int status)
{
    switch (status) {
    case QW_STATUS_OK: return QWOFFICE_OK;
    case QW_STATUS_ERR_INVALID_ARGUMENT: return QWOFFICE_ERR_INVALID_ARGUMENT;
    case QW_STATUS_ERR_OUT_OF_MEMORY: return QWOFFICE_ERR_OUT_OF_MEMORY;
    case QW_STATUS_ERR_UNSUPPORTED: return QWOFFICE_ERR_UNSUPPORTED;
    case QW_STATUS_ERR_RESOURCE_LIMIT: return QWOFFICE_ERR_RESOURCE_LIMIT;
    case QW_STATUS_ERR_DECODE: return QWOFFICE_ERR_DECODE;
    default: return QWOFFICE_ERR_FORMAT;
    }
}

QwOfficeStatus qwoffice_parse(QwOfficeFormat format,
                                         const void *data, size_t size,
                                         QwOfficeDocument **out_document)
{
    QwOfficeDocument *document;
    int status;
    QwInputFormat internal_format;
    if (!out_document) return QWOFFICE_ERR_INVALID_ARGUMENT;
    *out_document = NULL;
    if (!data || !size) return QWOFFICE_ERR_INVALID_ARGUMENT;
    switch (format) {
    case QWOFFICE_FORMAT_CSV: internal_format = QW_FORMAT_CSV; break;
    case QWOFFICE_FORMAT_TSV: internal_format = QW_FORMAT_TSV; break;
    case QWOFFICE_FORMAT_XLS: internal_format = QW_FORMAT_XLS; break;
    case QWOFFICE_FORMAT_XLT: internal_format = QW_FORMAT_XLT; break;
    case QWOFFICE_FORMAT_XLSX: internal_format = QW_FORMAT_XLSX; break;
    case QWOFFICE_FORMAT_XLSM: internal_format = QW_FORMAT_XLSM; break;
    case QWOFFICE_FORMAT_XLTX: internal_format = QW_FORMAT_XLTX; break;
    case QWOFFICE_FORMAT_ODS: internal_format = QW_FORMAT_ODS; break;
    case QWOFFICE_FORMAT_OTS: internal_format = QW_FORMAT_OTS; break;
    case QWOFFICE_FORMAT_FODS: internal_format = QW_FORMAT_FODS; break;
    default: return QWOFFICE_ERR_UNSUPPORTED;
    }
    document = (QwOfficeDocument *)calloc(1u, sizeof(*document));
    if (!document) return QWOFFICE_ERR_OUT_OF_MEMORY;
    if (format == QWOFFICE_FORMAT_CSV ||
        format == QWOFFICE_FORMAT_TSV) {
        status = qwoffice_csv_parse_spreadsheet(data, size, internal_format, document);
    } else if (format == QWOFFICE_FORMAT_XLS ||
               format == QWOFFICE_FORMAT_XLT) {
        status = qwoffice_xls_parse_spreadsheet(data, size, internal_format, document);
    } else if (format == QWOFFICE_FORMAT_ODS ||
               format == QWOFFICE_FORMAT_OTS ||
               format == QWOFFICE_FORMAT_FODS) {
        status = qwoffice_ods_parse_spreadsheet(data, size, internal_format, document);
    } else {
        status = qwoffice_xlsx_parse_spreadsheet(data, size, internal_format, document);
    }
    if (status != QW_STATUS_OK) {
        qwoffice_document_dispose(document);
        free(document);
        return spreadsheet_status_map(status);
    }
    *out_document = document;
    return QWOFFICE_OK;
}

void qwoffice_document_free(QwOfficeDocument *document)
{
    if (!document) return;
    qwoffice_document_dispose(document);
    free(document);
}

QwOfficeFormat qwoffice_document_format(
    const QwOfficeDocument *document)
{
    if (!document) return QWOFFICE_FORMAT_INVALID;
    switch (document->input_format) {
    case QW_FORMAT_CSV: return QWOFFICE_FORMAT_CSV;
    case QW_FORMAT_TSV: return QWOFFICE_FORMAT_TSV;
    case QW_FORMAT_XLS: return QWOFFICE_FORMAT_XLS;
    case QW_FORMAT_XLT: return QWOFFICE_FORMAT_XLT;
    case QW_FORMAT_XLSX: return QWOFFICE_FORMAT_XLSX;
    case QW_FORMAT_XLSM: return QWOFFICE_FORMAT_XLSM;
    case QW_FORMAT_XLTX: return QWOFFICE_FORMAT_XLTX;
    case QW_FORMAT_ODS: return QWOFFICE_FORMAT_ODS;
    case QW_FORMAT_OTS: return QWOFFICE_FORMAT_OTS;
    case QW_FORMAT_FODS: return QWOFFICE_FORMAT_FODS;
    default: return QWOFFICE_FORMAT_INVALID;
    }
}

size_t qwoffice_sheet_count(const QwOfficeDocument *document)
{
    return document ? document->sheet_count : 0u;
}

const QwOfficeSheet *qwoffice_sheet_at(
    const QwOfficeDocument *document, size_t index)
{
    if (!document || index >= document->sheet_count) return NULL;
    return &document->sheets[index];
}

const char *qwoffice_sheet_name(const QwOfficeSheet *sheet,
                                      size_t *out_size)
{
    if (out_size) *out_size = 0u;
    if (!sheet) return NULL;
    if (out_size) *out_size = strlen(sheet->name);
    return sheet->name;
}

size_t qwoffice_cell_count(const QwOfficeSheet *sheet)
{
    return sheet ? sheet->cell_count : 0u;
}

QwOfficeStatus qwoffice_cell_at(const QwOfficeSheet *sheet,
                                           size_t index,
                                           QwOfficeCellView *out_cell)
{
    const QwOfficeCell *cell;
    if (!out_cell) return QWOFFICE_ERR_INVALID_ARGUMENT;
    *out_cell = (QwOfficeCellView){0};
    if (!sheet) return QWOFFICE_ERR_INVALID_ARGUMENT;
    if (index >= sheet->cell_count) return QWOFFICE_ERR_INVALID_ARGUMENT;
    cell = &sheet->cells[index];
    out_cell->row = cell->row;
    out_cell->column = cell->column;
    out_cell->kind = (QwOfficeCellKind)cell->value_kind;
    out_cell->value = cell->value_utf8;
    out_cell->value_size = cell->value_size;
    out_cell->formula = cell->formula_utf8;
    out_cell->formula_size = cell->formula_size;
    return QWOFFICE_OK;
}
