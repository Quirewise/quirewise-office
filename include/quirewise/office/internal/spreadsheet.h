#ifndef QUIREWISE_OFFICE_SPREADSHEET_H
#define QUIREWISE_OFFICE_SPREADSHEET_H

#include "quirewise/types/format.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum QwOfficeStatus {
    QWOFFICE_OK = 0,
    QWOFFICE_ERR_INVALID_ARGUMENT = -1,
    QWOFFICE_ERR_OUT_OF_MEMORY = -2,
    QWOFFICE_ERR_FORMAT = -3,
    QWOFFICE_ERR_UNSUPPORTED = -4,
    QWOFFICE_ERR_RESOURCE_LIMIT = -5,
    QWOFFICE_ERR_DECODE = -6
} QwOfficeStatus;

typedef enum QwOfficeFormat {
    QWOFFICE_FORMAT_INVALID = -1,
    QWOFFICE_FORMAT_CSV = 0,
    QWOFFICE_FORMAT_TSV,
    QWOFFICE_FORMAT_XLS,
    QWOFFICE_FORMAT_XLT,
    QWOFFICE_FORMAT_XLSX,
    QWOFFICE_FORMAT_XLSM,
    QWOFFICE_FORMAT_XLTX,
    QWOFFICE_FORMAT_ODS,
    QWOFFICE_FORMAT_OTS,
    QWOFFICE_FORMAT_FODS
} QwOfficeFormat;

typedef enum QwOfficeCellKind {
    QWOFFICE_CELL_EMPTY = 0,
    QWOFFICE_CELL_STRING,
    QWOFFICE_CELL_NUMBER,
    QWOFFICE_CELL_BOOLEAN,
    QWOFFICE_CELL_ERROR,
    QWOFFICE_CELL_DATE_TIME
} QwOfficeCellKind;

typedef struct QwOfficeDocument QwOfficeDocument;
typedef struct QwOfficeSheet QwOfficeSheet;

typedef struct QwOfficeCellView {
    size_t row;
    size_t column;
    QwOfficeCellKind kind;
    const uint8_t *value;
    size_t value_size;
    const uint8_t *formula;
    size_t formula_size;
} QwOfficeCellView;

/* Input bytes are borrowed only while parsing. Cell data is owned by document. */
QwOfficeStatus qwoffice_parse(QwOfficeFormat format,
                                         const void *data, size_t size,
                                         QwOfficeDocument **out_document);
/*! Release a document returned by qw_spreadsheet_parse(); NULL is accepted. */
void qwoffice_document_free(QwOfficeDocument *document);
/*! Return the source format of a parsed workbook. */
QwOfficeFormat qwoffice_document_format(
    const QwOfficeDocument *document);
/*! Return the number of worksheets. */
size_t qwoffice_sheet_count(const QwOfficeDocument *document);
/*! Return the worksheet at index, or NULL. */
const QwOfficeSheet *qwoffice_sheet_at(
    const QwOfficeDocument *document, size_t index);
/*! Return the sheet name and its byte length. */
const char *qwoffice_sheet_name(const QwOfficeSheet *sheet,
                                      size_t *out_size);
/*! Return the number of populated cells in a sheet. */
size_t qwoffice_cell_count(const QwOfficeSheet *sheet);
/*! Return one cell value by index. */
QwOfficeStatus qwoffice_cell_at(const QwOfficeSheet *sheet,
                                           size_t index,
                                           QwOfficeCellView *out_cell);

/* Merged cell rectangles (row/column are zero-based, inclusive). */
size_t qwoffice_sheet_merge_count(const QwOfficeSheet *sheet);
/*! Return one merged rectangle by index. */
QwOfficeStatus qwoffice_sheet_merge_at(
    const QwOfficeSheet *sheet, size_t index, size_t *out_row1,
    size_t *out_column1, size_t *out_row2, size_t *out_column2);

/*
 * Write XLSX (QW_FORMAT_XLSX) or ODS (QW_FORMAT_ODS) with all worksheets,
 * values and merged ranges, or one worksheet as CSV (QW_FORMAT_CSV) or TSV
 * (QW_FORMAT_TSV). Text targets have no sheet concept: options->sheet_index
 * selects the worksheet (zero-based) and the report names any skipped sheets.
 * CSV/TSV fields are quoted when they contain the delimiter, a quote or a line
 * break. Other output formats return QWOFFICE_ERR_UNSUPPORTED. The
 * result is malloc-owned and must be released with qwoffice_buffer_free();
 * it is not NUL-terminated.
 */
QwOfficeStatus qwoffice_write_document(
    const QwOfficeDocument *document, QwOutputFormat output_format,
    const QwLegacyConvertOptions *options, uint8_t **out_data, size_t *out_size,
    QwConvertReport *report);

/* Release a buffer returned by qw_spreadsheet_write_document(). */
void qwoffice_buffer_free(void *buffer);

#ifdef __cplusplus
}
#endif

#endif
