/* M5-C diagnostic counterexamples for RFC 4180-style CSV blank/quote edges. */
#include <quirewise/office/internal/spreadsheet.h>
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

int main(void) {
    dump("empty-and-trailing", "a,,c\n,,\n\"\",x,\n");
    dump("quoted-linebreaks", "name,note\r\n\"line\nbreak\",\"crlf\r\ninside\"\r\n\"\"\"q\"\"\",tail\r\n");
    dump("unterminated-quote", "a,b\r\n\"never closed\n");
    printf("m5_csv_edges_test: failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
