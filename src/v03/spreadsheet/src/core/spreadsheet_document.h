#ifndef QUIREWISE_OFFICE_SPREADSHEET_DOCUMENT_INTERNAL_H
#define QUIREWISE_OFFICE_SPREADSHEET_DOCUMENT_INTERNAL_H

#include "quirewise/types/format.h"

typedef enum QwOfficeValueKind {
    QWOFFICE_VALUE_EMPTY = 0,
    QWOFFICE_VALUE_STRING,
    QWOFFICE_VALUE_NUMBER,
    QWOFFICE_VALUE_BOOLEAN,
    QWOFFICE_VALUE_ERROR,
    QWOFFICE_VALUE_DATE_TIME
} QwOfficeValueKind;

typedef struct QwOfficeCell {
    size_t row;
    size_t column;
    QwOfficeValueKind value_kind;
    uint8_t *value_utf8;
    size_t value_size;
    uint8_t *formula_utf8;
    size_t formula_size;
} QwOfficeCell;

typedef struct QwOfficeMerge {
    size_t row1;
    size_t column1;
    size_t row2;
    size_t column2;
} QwOfficeMerge;

typedef struct QwOfficeSheet {
    char *name;
    QwOfficeCell *cells;
    size_t cell_count;
    size_t cell_capacity;
    QwOfficeMerge *merges;
    size_t merge_count;
    size_t merge_capacity;
} QwOfficeSheet;

typedef struct QwOfficeDocument {
    QwInputFormat input_format;
    QwOfficeSheet *sheets;
    size_t sheet_count;
    size_t sheet_capacity;
    size_t total_cell_count;
    size_t content_bytes;
} QwOfficeDocument;

/* The document owns every name, value and formula inserted through these APIs. */
void qwoffice_document_init(QwOfficeDocument *document,
                                 QwInputFormat input_format);
int qwoffice_document_add_sheet(QwOfficeDocument *document,
                                      const uint8_t *name, size_t name_size,
                                      size_t *out_sheet_index);
int qwoffice_document_add_cell(QwOfficeDocument *document,
                                     size_t sheet_index,
                                     size_t row, size_t column,
                                     QwOfficeValueKind value_kind,
                                     const uint8_t *value, size_t value_size,
                                     const uint8_t *formula,
                                     size_t formula_size);
int qwoffice_document_add_merge(QwOfficeDocument *document,
                                      size_t sheet_index, size_t row1,
                                      size_t column1, size_t row2,
                                      size_t column2);
int qwoffice_document_validate(const QwOfficeDocument *document);
void qwoffice_document_dispose(QwOfficeDocument *document);

#endif
