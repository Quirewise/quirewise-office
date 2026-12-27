/* M5-C diagnostic counterexamples for RFC 4180-style CSV blank/quote edges. */
#include <quirewise/office/internal/spreadsheet.h>
#include "../src/v03/spreadsheet/src/core/format_registry.h"
#include <stdio.h>
#include <string.h>

static int failures;
static void expect(int condition, const char *name) {
    if (!condition) { ++failures; printf(" FAIL %s\n", name); }
}

static void dump(const char *name, const char *csv) {
    QwOfficeDocument *doc = NULL;
    QwOfficeStatus st = qwoffice_parse(QWOFFICE_FORMAT_CSV, csv, strlen(csv), &doc);
    size_t i, n;
    printf("case=%s status=%d sheets=%zu\n", name, (int)st,
           doc ? qwoffice_sheet_count(doc) : (size_t)0);
    if (strcmp(name, "unterminated-quote") == 0)
        expect(st == QWOFFICE_ERR_FORMAT && doc == NULL,
               "unterminated quoted field must be rejected atomically");
    if (doc != NULL) {
        const QwOfficeSheet *sheet = qwoffice_sheet_at(doc, 0u);
        n = sheet ? qwoffice_cell_count(sheet) : 0u;
        printf(" cells=%zu\n", n);
        if (strcmp(name, "empty-and-trailing") == 0) {
            expect(st == QWOFFICE_OK && n == 9u, "empty/trailing fields retain nine cells");
        } else if (strcmp(name, "quoted-linebreaks") == 0) {
            expect(st == QWOFFICE_OK && n == 6u, "quoted LF/CRLF fields retain six cells");
        }
        for (i = 0u; i < n; ++i) {
            QwOfficeCellView c;
            memset(&c, 0, sizeof(c));
            if (qwoffice_cell_at(sheet, i, &c) != QWOFFICE_OK) continue;
            printf("  r=%zu c=%zu kind=%d len=%zu value=[", c.row, c.column,
                   (int)c.kind, c.value_size);
            if (c.value != NULL) fwrite(c.value, 1u, c.value_size, stdout);
            printf("]\n");
        }
        {
            uint8_t *out = NULL; size_t outsize = 0u; QwConvertReport report;
            memset(&report, 0, sizeof(report));
            st = qwoffice_write_document(doc, QW_FORMAT_CSV, NULL, &out, &outsize, &report);
            printf(" write_csv status=%d size=%zu output=[", (int)st, outsize);
            if (out) fwrite(out, 1u, outsize, stdout);
            printf("]\n");
            if (strcmp(name, "empty-and-trailing") == 0) {
                static const char expected[] = "a,,c\n,,\n,x,\n";
                expect(st == QWOFFICE_OK && outsize == sizeof(expected) - 1u &&
                       memcmp(out, expected, outsize) == 0, "blank rows/fields round-trip as empty CSV fields");
            } else if (strcmp(name, "quoted-linebreaks") == 0) {
                static const char expected[] =
                    "name,note\n\"line\nbreak\",\"crlf\r\ninside\"\n\"\"\"q\"\"\",tail\n";
                expect(st == QWOFFICE_OK && outsize == sizeof(expected) - 1u &&
                       memcmp(out, expected, outsize) == 0,
                       "LF/CRLF inside quoted fields and doubled quotes round-trip quoted");
            }
            qwoffice_buffer_free(out);
        }
    }
    qwoffice_document_free(doc);
}

static void explicit_grid(QwOfficeFormat format, const char *source,
                          const char *expected, size_t cells) {
    QwOfficeDocument *doc = NULL;
    uint8_t *bytes = NULL;
    size_t size = 0;
    QwConvertReport report = {0};
    QwInputFormat output = format == QWOFFICE_FORMAT_TSV ? QW_FORMAT_TSV : QW_FORMAT_CSV;
    QwOfficeStatus status = qwoffice_parse(format, source, strlen(source), &doc);
    if (!expected) {
        expect(status == QWOFFICE_ERR_FORMAT && !doc, "invalid explicit grid rejected");
    } else {
        expect(status == QWOFFICE_OK && doc, "explicit small grid accepted");
        if (doc) {
            const QwOfficeSheet *sheet = qwoffice_sheet_at(doc, 0);
            expect(sheet && qwoffice_cell_count(sheet) == cells, "grid cell count");
            expect(qwoffice_write_document(doc, output, NULL, &bytes, &size, &report) ==
                       QWOFFICE_OK && bytes && size == strlen(expected) &&
                       memcmp(bytes, expected, size) == 0, "explicit grid round trip");
            expect(strstr(report.note, "1 of 1") && !strstr(report.note, "skipped"),
                   "single sheet export has no false loss report");
        }
    }
    qwoffice_buffer_free(bytes);
    qwoffice_document_free(doc);
}

static void small_grids(void) {
    static const char text[] = "alpha\nbeta\n";
    static const char grid[] = "a;b\nc;d\n";
    expect(!qwoffice_format_csv.probe(text, sizeof(text) - 1), "text is not detected as CSV");
    expect(!qwoffice_format_csv.probe("a,b", 3), "one record does not trigger detection");
    expect(qwoffice_format_csv.probe(grid, sizeof(grid) - 1), "semicolon grid detected");
    explicit_grid(QWOFFICE_FORMAT_CSV, grid, "a,b\nc,d\n", 4);
    explicit_grid(QWOFFICE_FORMAT_CSV, text, text, 2);
    explicit_grid(QWOFFICE_FORMAT_CSV, "a,b", "a,b\n", 2);
    explicit_grid(QWOFFICE_FORMAT_CSV, "\"a,b\"\r\n\"c\nd\"", "\"a,b\"\n\"c\nd\"\n", 2);
    explicit_grid(QWOFFICE_FORMAT_TSV, "a\t\"b\tc\"", "a\t\"b\tc\"\n", 2);
    explicit_grid(QWOFFICE_FORMAT_TSV, "one", "one\n", 1);
    explicit_grid(QWOFFICE_FORMAT_CSV, "a,b\nc\n", NULL, 0);
    explicit_grid(QWOFFICE_FORMAT_CSV, "\xef\xbb\xbf", NULL, 0);
    explicit_grid(QWOFFICE_FORMAT_CSV, "\"unclosed", NULL, 0);
}

int main(void) {
    static const uint8_t malformed_utf8[] = "a,b\n\xff,2\n";
    QwOfficeDocument *rejected = (QwOfficeDocument *)(uintptr_t)1u;
    QwOfficeDocument *bomdoc = NULL;
    QwOfficeDocument *tsvdoc = NULL;
    const QwOfficeSheet *sheet;
    QwOfficeCellView cell;
    QwOfficeStatus status;
    uint8_t *out = NULL;
    size_t outsize = 0u;
    QwConvertReport report;
    small_grids();
    dump("empty-and-trailing", "a,,c\n,,\n\"\",x,\n");
    dump("quoted-linebreaks", "name,note\r\n\"line\nbreak\",\"crlf\r\ninside\"\r\n\"\"\"q\"\"\",tail\r\n");
    dump("unterminated-quote", "a,b\r\n\"never closed\n");
    status = qwoffice_parse(QWOFFICE_FORMAT_CSV, malformed_utf8,
                            sizeof(malformed_utf8) - 1u, &rejected);
    expect(status != QWOFFICE_OK && rejected == NULL,
           "malformed UTF-8 CSV rejects atomically");

    {
        static const char bom_csv[] = "\xef\xbb\xbfname,qty\r\na,1\r\n";
        status = qwoffice_parse(QWOFFICE_FORMAT_CSV, bom_csv, sizeof(bom_csv) - 1u, &bomdoc);
        sheet = bomdoc ? qwoffice_sheet_at(bomdoc, 0u) : NULL;
        memset(&cell, 0, sizeof(cell));
        expect(status == QWOFFICE_OK && sheet != NULL &&
               qwoffice_cell_at(sheet, 0u, &cell) == QWOFFICE_OK &&
               cell.value_size == 4u && memcmp(cell.value, "name", 4u) == 0,
               "UTF-8 BOM is metadata and does not enter first header cell");
        qwoffice_document_free(bomdoc);
    }
    {
        static const char tsv[] = "a\tb\r\n\"line\tbreak\"\t\"crlf\r\nin\"\r\n";
        static const char expected[] = "a\tb\n\"line\tbreak\"\t\"crlf\r\nin\"\n";
        memset(&report, 0, sizeof(report));
        status = qwoffice_parse(QWOFFICE_FORMAT_TSV, tsv, sizeof(tsv) - 1u, &tsvdoc);
        expect(status == QWOFFICE_OK && tsvdoc != NULL, "quoted TSV tabs/CRLF parse");
        if (tsvdoc != NULL) {
            expect(qwoffice_write_document(tsvdoc, QW_FORMAT_TSV, NULL, &out, &outsize, &report) ==
                       QWOFFICE_OK && outsize == sizeof(expected) - 1u &&
                       memcmp(out, expected, outsize) == 0,
                   "TSV writer quotes tabs/newlines and preserves embedded CRLF");
        }
        qwoffice_buffer_free(out);
        qwoffice_document_free(tsvdoc);
    }
    printf("m5_csv_edges_test: failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
