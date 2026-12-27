/* Minimal workbook exercising the public Sheet and Fixed views. */
#include "quirewise/core/zip_write.h"

static void check_xlsx_caches(void) {
    static const char workbook[] =
        "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<sheets><sheet name=\"Data\" sheetId=\"1\" r:id=\"r1\"/></sheets></workbook>";
    static const char rels[] =
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"r1\" Target=\"worksheets/a.xml\" "
        "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\"/>"
        "</Relationships>";
    static const char data[] =
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<sheetData><row r=\"1\">"
        "<c r=\"A1\"><f>1+2</f></c><c r=\"B1\"><f>1+2</f><v/></c>"
        "<c r=\"C1\"><f>1-1</f><v>0</v></c><c r=\"D1\" t=\"b\"><f>TRUE()</f><v/></c>"
        "<c r=\"E1\" t=\"str\"><f>\"\"</f><v/></c>"
        "<c r=\"F1\"><f t=\"shared\" si=\"0\" ref=\"F1:G2\">"
        "SUM($A1:B$2)+LOG10(A1)+$A$1+LEN(\"A1\")</f><v>6</v></c></row>"
        "<row r=\"2\"><c r=\"G2\"><f t=\"shared\" si=\"0\"/><v>8</v></c>"
        "<c r=\"H2\"><f t=\"shared\" si=\"0\"/><v>9</v></c>"
        "<c r=\"I2\"><f t=\"shared\" si=\"9\"/><v>10</v></c></row>"
        "</sheetData></worksheet>";
    QwArena *arena = qw_arena_create(4096);
    QwZipWriter *zip = qw_zip_writer_create(arena);
    QwReport *report = qw_report_create();
    QwBuffer book;
    QwDocument *doc;
    const QwSheetView *view;
    int status = 0, warnings = 0;
    size_t i;
    qw_buffer_init(&book);
    CHECK(zip && report);
    if (!zip || !report) goto done;
    CHECK(qw_zip_writer_add(zip, "xl/workbook.xml", workbook, sizeof(workbook)-1) == QW_STATUS_OK);
    CHECK(qw_zip_writer_add(zip, "xl/_rels/workbook.xml.rels", rels, sizeof(rels)-1) == QW_STATUS_OK);
    CHECK(qw_zip_writer_add(zip, "xl/worksheets/a.xml", data, sizeof(data)-1) == QW_STATUS_OK);
    CHECK(qw_zip_writer_finish(zip, &book) == QW_STATUS_OK);
    doc = read_xlsx(book.data, book.size, report, &status);
    CHECK(status == QW_STATUS_OK && doc);
    view = doc ? qw_document_sheet(doc) : NULL;
    CHECK(view && view->worksheet_count == 1);
    if (view && view->worksheet_count == 1) {
        const QwWorksheet *sheet = &view->worksheets[0];
        const QwSheetCell *c;
        for (i = 0; i < 2; ++i) {
            c = find_cell(sheet, 0, i);
            CHECK(c && c->kind == QW_SHEET_VALUE_EMPTY && c->formula && !strcmp(c->formula, "1+2"));
        }
        c = find_cell(sheet, 0, 2);
        CHECK(c && c->kind == QW_SHEET_VALUE_NUMBER && c->number == 0 && c->formula);
        c = find_cell(sheet, 0, 3);
        CHECK(c && c->kind == QW_SHEET_VALUE_EMPTY && c->formula);
        c = find_cell(sheet, 0, 4);
        CHECK(c && c->kind == QW_SHEET_VALUE_TEXT && c->text && !*c->text);
        c = find_cell(sheet, 1, 6);
        CHECK(c && c->number == 8 && c->formula &&
              !strcmp(c->formula, "SUM($A2:C$2)+LOG10(B2)+$A$1+LEN(\"A1\")"));
        for (i = 7; i <= 8; ++i) {
            c = find_cell(sheet, 1, i);
            CHECK(c && c->number == (double)(i + 2) && !c->formula);
        }
    }
    for (i = 0; i < qw_report_warning_count(report); ++i) {
        const QwWarning *w = qw_report_warning(report, i);
        if (w && w->code && !strcmp(w->code, "office/shared_formula_unresolved")) ++warnings;
    }
    CHECK(warnings == 2);
    qw_document_free(doc);
done:
    qw_buffer_free(&book);
    qw_arena_destroy(arena);
    qw_report_destroy(report);
}
