#ifndef QUIREWISE_OFFICE_SPREADSHEET_READER_H
#define QUIREWISE_OFFICE_SPREADSHEET_READER_H

#include <stddef.h>
#include <stdint.h>

#define QWSPREADSHEET_READER_OK 0
#define QWSPREADSHEET_READER_INVALID_ARGUMENT (-1)
#define QWSPREADSHEET_READER_OUT_OF_MEMORY (-2)
#define QWSPREADSHEET_READER_FORMAT (-3)
#define QWSPREADSHEET_READER_UNSUPPORTED (-4)
#define QWSPREADSHEET_READER_RESOURCE_LIMIT (-5)
#define QWSPREADSHEET_READER_DECODE (-6)

typedef struct QwSpreadsheetReaderCell {
    size_t row;
    size_t column;
    int kind;          /* QwSpreadsheetCellKind value */
    const uint8_t *value;
    size_t value_size;
    const uint8_t *formula;
    size_t formula_size;
} QwSpreadsheetReaderCell;

int qwspreadsheet_reader_parse(const void *data, size_t size, const char *format,
                         void **out_document);
void qwspreadsheet_reader_close(void *document);
size_t qwspreadsheet_reader_count(const void *document);
int qwspreadsheet_reader_info(const void *document, size_t sheet_index,
                        const char **out_name, size_t *out_name_size,
                        size_t *out_cell_count, size_t *out_merge_count);
int qwspreadsheet_reader_cell(const void *document, size_t sheet_index,
                        size_t cell_index, QwSpreadsheetReaderCell *out_cell);
int qwspreadsheet_reader_merge(const void *document, size_t sheet_index,
                         size_t merge_index, size_t *row1, size_t *column1,
                         size_t *row2, size_t *column2);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_SPREADSHEET_READER_H */



