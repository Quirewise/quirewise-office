/* SpreadsheetML writer keeps all worksheets, cell values and merged ranges. */

#include <quirewise/office/internal/spreadsheet.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef QUIREWISE_OFFICE_XLSX_WRITE_SRC
#error "QUIREWISE_XLSX_WRITE_SRC must be defined"
#endif

static void fail(const char *message)
{
    fprintf(stderr, "FAIL: %s\n", message);
    exit(1);
}

static uint8_t *read_file(const char *path, size_t *out_size)
{
    FILE *file = fopen(path, "rb");
    long size;
    uint8_t *data;
    if (!file) return NULL;
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return NULL; }
    size = ftell(file);
    if (size <= 0 || fseek(file, 0, SEEK_SET) != 0) { fclose(file); return NULL; }
    data = (uint8_t *)malloc((size_t)size);
    if (!data) { fclose(file); return NULL; }
    if (fread(data, 1u, (size_t)size, file) != (size_t)size) {
        free(data);
        fclose(file);
        return NULL;
    }
    fclose(file);
    *out_size = (size_t)size;
    return data;
}

static int sheet_contains(const QwOfficeSheet *sheet, size_t row,
                          size_t column, const char *value)
{
    size_t index;
    size_t size = strlen(value);
    for (index = 0u; index < qwoffice_cell_count(sheet); ++index) {
        QwOfficeCellView cell;
        if (qwoffice_cell_at(sheet, index, &cell) != QWOFFICE_OK)
            continue;
        if (cell.row == row && cell.column == column &&
            cell.value_size == size && memcmp(cell.value, value, size) == 0)
            return 1;
    }
    return 0;
}

int main(void)
{
    uint8_t *data;
    size_t data_size = 0u;
    QwOfficeDocument *document = NULL;
    QwOfficeDocument *round = NULL;
    QwConvertReport report;
    uint8_t *output = NULL;
    size_t output_size = 0u;

    data = read_file(QUIREWISE_OFFICE_XLSX_WRITE_SRC, &data_size);
    if (!data || !data_size) fail("cannot read the workbook fixture");
    if (qwoffice_parse(QWOFFICE_FORMAT_XLSX, data, data_size,
                             &document) != QWOFFICE_OK ||
        !document) {
        free(data);
        fail("input workbook did not parse");
    }
    free(data);
    memset(&report, 0, sizeof(report));
    if (qwoffice_write_document(document, QW_FORMAT_XLSX, NULL, &output,
                                      &output_size, &report) !=
            QWOFFICE_OK ||
        !output || !output_size)
        fail("XLSX write failed");
    if (qwoffice_parse(QWOFFICE_FORMAT_XLSX, output, output_size,
                             &round) != QWOFFICE_OK ||
        !round)
        fail("written workbook did not parse back");
    if (qwoffice_sheet_count(round) != qwoffice_sheet_count(document))
        fail("worksheet count changed");
    {
        const QwOfficeSheet *sheet = qwoffice_sheet_at(round, 0u);
        const char *name = qwoffice_sheet_name(sheet, NULL);
        if (!name || strcmp(name, "First") != 0)
            fail("first worksheet name changed");
        if (!sheet_contains(sheet, 0u, 0u, "Header") ||
            !sheet_contains(sheet, 1u, 0u, "alpha"))
            fail("first worksheet values changed");
    }
    {
        const QwOfficeSheet *sheet = qwoffice_sheet_at(round, 1u);
        const char *name = qwoffice_sheet_name(sheet, NULL);
        if (!name || strcmp(name, "Second") != 0)
            fail("second worksheet name changed");
        if (!sheet_contains(sheet, 0u, 0u, "Second header") ||
            !sheet_contains(sheet, 1u, 0u, "beta"))
            fail("second worksheet values changed");
    }
    qwoffice_document_free(round);
    qwoffice_document_free(document);
    qwoffice_buffer_free(output);

    /* The merged fixture round-trips its merge rectangle. */
    data = read_file(QUIREWISE_OFFICE_MERGED_XLSX, &data_size);
    if (!data || !data_size) fail("cannot read the merged fixture");
    if (qwoffice_parse(QWOFFICE_FORMAT_XLSX, data, data_size,
                             &document) != QWOFFICE_OK ||
        !document) {
        free(data);
        fail("merged workbook did not parse");
    }
    free(data);
    if (qwoffice_sheet_merge_count(
            qwoffice_sheet_at(document, 0u)) != 1u)
        fail("merged fixture lost its merge on input");
    output = NULL;
    output_size = 0u;
    if (qwoffice_write_document(document, QW_FORMAT_XLSX, NULL, &output,
                                      &output_size, &report) !=
            QWOFFICE_OK ||
        !output || !output_size)
        fail("merged XLSX write failed");
    qwoffice_document_free(document);
    if (qwoffice_parse(QWOFFICE_FORMAT_XLSX, output, output_size,
                             &round) != QWOFFICE_OK ||
        !round)
        fail("merged output did not parse back");
    if (qwoffice_sheet_merge_count(
            qwoffice_sheet_at(round, 0u)) != 1u)
        fail("merged range did not survive the XLSX round trip");
    qwoffice_document_free(round);
    qwoffice_buffer_free(output);
    puts("Quirewise XLSX write tests passed");
    return 0;
}
