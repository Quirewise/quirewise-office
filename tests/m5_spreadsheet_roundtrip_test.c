/* M5-C spreadsheet baseline probe: typed cells, formulas, merges and writeback. */
#include <quirewise/office/internal/spreadsheet.h>
#include "../src/v03/spreadsheet/src/core/spreadsheet_document.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void expect(int condition, const char *message) {
    if (!condition) { ++failures; printf(" FAIL %s\n", message); }
}

static uint8_t *load(const char *name, size_t *size) {
    char path[1024];
    FILE *f;
    long n;
    uint8_t *data;
    snprintf(path, sizeof(path), "%s/%s", QW_M5_OFFICE_FIXTURE_DIR, name);
    f = fopen(path, "rb");
    if (f == NULL || fseek(f, 0L, SEEK_END) != 0) return NULL;
    n = ftell(f);
    if (n <= 0 || fseek(f, 0L, SEEK_SET) != 0) { fclose(f); return NULL; }
    data = (uint8_t *)malloc((size_t)n);
    if (data == NULL || fread(data, 1u, (size_t)n, f) != (size_t)n) {
        free(data); fclose(f); return NULL;
    }
    fclose(f); *size = (size_t)n; return data;
}

static int documents_equivalent(const QwOfficeDocument *a, const QwOfficeDocument *b) {
    size_t s, i;
    if (qwoffice_sheet_count(a) != qwoffice_sheet_count(b)) return 0;
    for (s = 0u; s < qwoffice_sheet_count(a); ++s) {
        const QwOfficeSheet *sa = qwoffice_sheet_at(a, s), *sb = qwoffice_sheet_at(b, s);
        size_t na = 0u, nb = 0u, ma, mb;
        const char *namea = qwoffice_sheet_name(sa, &na), *nameb = qwoffice_sheet_name(sb, &nb);
        if (na != nb || memcmp(namea, nameb, na) != 0) return 0;
        if (sa) na = qwoffice_cell_count(sa);
        if (sb) nb = qwoffice_cell_count(sb);
        if (na != nb) { printf(" DIFF cell count sheet %zu a=%zu b=%zu\n", s, na, nb); return 0; }
        for (i = 0u; i < na; ++i) {
            QwOfficeCellView ca_v, cb_v;
            memset(&ca_v, 0, sizeof(ca_v)); memset(&cb_v, 0, sizeof(cb_v));
            if (qwoffice_cell_at(sa, i, &ca_v) != QWOFFICE_OK ||
                qwoffice_cell_at(sb, i, &cb_v) != QWOFFICE_OK) return 0;
            if (ca_v.row != cb_v.row || ca_v.column != cb_v.column || ca_v.kind != cb_v.kind ||
                ca_v.value_size != cb_v.value_size ||
                (ca_v.value_size && memcmp(ca_v.value, cb_v.value, ca_v.value_size) != 0) ||
                ca_v.formula_size != cb_v.formula_size ||
                (ca_v.formula_size && memcmp(ca_v.formula, cb_v.formula, ca_v.formula_size) != 0)) {
                printf(" DIFF sheet=%zu index=%zu a=(r%zu,c%zu,k%d,v[%.*s],f[%.*s]) b=(r%zu,c%zu,k%d,v[%.*s],f[%.*s])\n",
                       s, i, ca_v.row, ca_v.column, (int)ca_v.kind, (int)ca_v.value_size,
                       ca_v.value ? (const char *)ca_v.value : "", (int)ca_v.formula_size,
                       ca_v.formula ? (const char *)ca_v.formula : "", cb_v.row, cb_v.column,
                       (int)cb_v.kind, (int)cb_v.value_size, cb_v.value ? (const char *)cb_v.value : "",
                       (int)cb_v.formula_size, cb_v.formula ? (const char *)cb_v.formula : "");
                return 0;
            }
        }
        ma = qwoffice_sheet_merge_count(sa); mb = qwoffice_sheet_merge_count(sb);
        if (ma != mb) { printf(" DIFF merge count sheet %zu a=%zu b=%zu\n", s, ma, mb); return 0; }
        for (i = 0u; i < ma; ++i) {
            size_t ar, ac, ar2, ac2, br, bc, br2, bc2;
            if (qwoffice_sheet_merge_at(sa, i, &ar, &ac, &ar2, &ac2) != QWOFFICE_OK ||
                qwoffice_sheet_merge_at(sb, i, &br, &bc, &br2, &bc2) != QWOFFICE_OK ||
                ar != br || ac != bc || ar2 != br2 || ac2 != bc2) return 0;
        }
    }
    return 1;
}

static void check_export_selection(const QwOfficeDocument *doc) {
    QwLegacyConvertOptions options = QW_LEGACY_CONVERT_OPTIONS_INIT;
    QwConvertReport report = {0};
    uint8_t *data = NULL;
    size_t size = 0;
    static const char first[] = "Name,Value";
    static const char second[] = "Second sheet\n";
    expect(qwoffice_sheet_count(doc) == 2, "multisheet fixture");
    expect(qwoffice_write_document(doc, QW_FORMAT_CSV, NULL, &data, &size, &report)
               == QWOFFICE_OK && data && size >= sizeof(first) - 1 &&
               !memcmp(data, first, sizeof(first) - 1) &&
               strstr(report.note, "1 of 2") && strstr(report.note, "skipped"),
           "default export identifies the skipped worksheet");
    qwoffice_buffer_free(data);
    data = NULL;
    options.sheet_index = 1;
    expect(qwoffice_write_document(doc, QW_FORMAT_CSV, &options, &data, &size, &report)
               == QWOFFICE_OK && data && size == sizeof(second) - 1 &&
               !memcmp(data, second, size) && strstr(report.note, "2 of 2") &&
               strstr(report.note, "skipped"), "second sheet alone exported");
    qwoffice_buffer_free(data);
    data = (uint8_t *)(uintptr_t)1;
    size = 7;
    options.sheet_index = 2;
    expect(qwoffice_write_document(doc, QW_FORMAT_CSV, &options, &data, &size, &report)
               == QWOFFICE_ERR_INVALID_ARGUMENT && !data && !size,
           "invalid sheet index leaves no output");
}

static void probe(const char *name, QwOfficeFormat fmt, QwOutputFormat outfmt) {
    size_t size = 0u, s, i;
    uint8_t *data = load(name, &size), *out = NULL;
    QwOfficeDocument *doc = NULL, *round = NULL;
    QwOfficeStatus st;
    QwConvertReport report;
    memset(&report, 0, sizeof(report));
    st = data ? qwoffice_parse(fmt, data, size, &doc) : QWOFFICE_ERR_FORMAT;
    printf("case=%s status=%d sheets=%zu size=%zu\n", name, (int)st,
           doc ? qwoffice_sheet_count(doc) : 0u, size);
    expect(st == QWOFFICE_OK && doc != NULL, "baseline spreadsheet fixture parses");
    if (doc != NULL) {
        if (!strcmp(name, "basic.xlsx")) check_export_selection(doc);
        for (s = 0u; s < qwoffice_sheet_count(doc); ++s) {
            const QwOfficeSheet *sheet = qwoffice_sheet_at(doc, s);
            size_t nc = qwoffice_cell_count(sheet), nm = qwoffice_sheet_merge_count(sheet);
            printf(" sheet=%zu cells=%zu merges=%zu\n", s, nc, nm);
            for (i = 0u; i < nc; ++i) {
                QwOfficeCellView c;
                memset(&c, 0, sizeof(c));
                if (qwoffice_cell_at(sheet, i, &c) != QWOFFICE_OK) continue;
                printf("  r=%zu c=%zu kind=%d value=[", c.row, c.column, (int)c.kind);
                if (c.value) fwrite(c.value, 1u, c.value_size, stdout);
                printf("] formula=[");
                if (c.formula) fwrite(c.formula, 1u, c.formula_size, stdout);
                printf("]\n");
            }
        }
        st = qwoffice_write_document(doc, outfmt, NULL, &out, &size, &report);
        expect(st == QWOFFICE_OK && out != NULL && size > 0u, "spreadsheet writes back");
        if (out != NULL) {
            st = qwoffice_parse(fmt, out, size, &round);
            expect(st == QWOFFICE_OK && round != NULL, "written spreadsheet parses again");
            if (round != NULL) {
                expect(documents_equivalent(doc, round),
                       "writeback preserves sheets, typed cell values/formulas and merges");
            }
        }
        qwoffice_buffer_free(out);
        qwoffice_document_free(round);
    }
    qwoffice_document_free(doc);
    free(data);
}

static void uncached_formulas(QwInputFormat format, const char *formula)
{
    QwOfficeDocument doc;
    QwOfficeDocument *round = NULL;
    QwConvertReport report = {0};
    size_t si = 0u, size = 0u, row, col;
    uint8_t *out = NULL;
    qwoffice_document_init(&doc, format);
    expect(qwoffice_document_add_sheet(&doc, (const uint8_t *)"NoCache", 7u, &si),
           "add sheet for uncached formulas");
    /* First, middle, last and only cell. No cached value may be invented. */
    for (row = 0; row < 4u; ++row) {
        for (col = 0; col < (row == 3u ? 1u : 3u); ++col) {
            int uncached = row == col || row == 3u;
            expect(qwoffice_document_add_cell(&doc, si, row, col,
                       uncached ? QWOFFICE_VALUE_EMPTY : QWOFFICE_VALUE_NUMBER,
                       uncached ? NULL : (const uint8_t *)"3", uncached ? 0u : 1u,
                       uncached ? (const uint8_t *)formula : NULL,
                       uncached ? strlen(formula) : 0u), "add uncached formula or number");
        }
    }
    expect(qwoffice_write_document(&doc, format, NULL, &out, &size, &report) ==
           QWOFFICE_OK && out && size, "write sheet with uncached formulas");
    expect(out && qwoffice_parse(format == QW_FORMAT_XLSX ? QWOFFICE_FORMAT_XLSX :
           QWOFFICE_FORMAT_ODS, out, size, &round) == QWOFFICE_OK && round &&
           documents_equivalent(&doc, round), "preserve uncached formulas and row boundaries");
    qwoffice_buffer_free(out);
    qwoffice_document_free(round);
    qwoffice_document_dispose(&doc);
}

int main(void) {
    uncached_formulas((QwInputFormat)QW_FORMAT_XLSX, "IF(1<2,3,4)");
    uncached_formulas((QwInputFormat)QW_FORMAT_ODS, "of:=IF(1<2;3;4)");
    {
        QwOfficeDocument doc;
        QwOfficeDocument *round = NULL;
        QwInputFormat input = (QwInputFormat)QW_FORMAT_XLSX;
        size_t si = 0u, size = 0u, i;
        static const uint8_t sheet_name[] = "M5";
        static const uint8_t bool_formula[] = "TRUE()";
        static const uint8_t str_formula[] = "A1&\"<x>\"";
        static const uint8_t error_formula[] = "NA()";
        static const uint8_t date_formula[] = "DATE(2024;2;29)+TIME(23;59;59.5)";
        static const uint8_t date_value[] = "2024-02-29T23:59:59.500";
        static const uint8_t date_only_value[] = "2025-01-01T00:00:00.000";
        uint8_t *out = NULL;
        QwConvertReport report;
        printf("case=constructed-xlsx-formula-cache-types\n");
        memset(&doc, 0, sizeof(doc)); memset(&report, 0, sizeof(report));
        qwoffice_document_init(&doc, input);
        expect(qwoffice_document_add_sheet(&doc, sheet_name, 2u, &si) != 0 &&
               qwoffice_document_add_cell(&doc, 0u, 0u, 0u, QWOFFICE_VALUE_BOOLEAN,
                   (const uint8_t *)"1", 1u, bool_formula, sizeof(bool_formula) - 1u) != 0 &&
               qwoffice_document_add_cell(&doc, 0u, 1u, 0u, QWOFFICE_VALUE_STRING,
                   (const uint8_t *)"a&<b>", 5u, str_formula, sizeof(str_formula) - 1u) != 0 &&
               qwoffice_document_add_cell(&doc, 0u, 2u, 0u, QWOFFICE_VALUE_ERROR,
                   (const uint8_t *)"#N/A", 4u, error_formula, sizeof(error_formula) - 1u) != 0 &&
               qwoffice_document_add_cell(&doc, 0u, 3u, 0u, QWOFFICE_VALUE_DATE_TIME,
                   date_value, sizeof(date_value) - 1u, date_formula, sizeof(date_formula) - 1u) != 0 &&
               qwoffice_document_add_cell(&doc, 0u, 4u, 0u, QWOFFICE_VALUE_DATE_TIME,
                   date_only_value, sizeof(date_only_value) - 1u, NULL, 0u) != 0,
               "construct formula-cache document");
        expect(qwoffice_write_document(&doc, QW_FORMAT_XLSX, NULL, &out, &size, &report) ==
                   QWOFFICE_OK && out != NULL && size > 0u, "write formula-cache XLSX");
        if (out != NULL) {
            const QwOfficeSheet *s;
            expect(qwoffice_parse(QWOFFICE_FORMAT_XLSX, out, size, &round) == QWOFFICE_OK &&
                       round != NULL && qwoffice_sheet_count(round) == 1u,
                   "reparse formula-cache XLSX");
            s = round ? qwoffice_sheet_at(round, 0u) : NULL;
            expect(s != NULL && qwoffice_cell_count(s) == 5u, "five typed formula/date cells survive");
            if (s != NULL && qwoffice_cell_count(s) == 5u) {
                const QwOfficeCellView *W = NULL;
                const QwOfficeCellKind kinds[5] = {QWOFFICE_CELL_BOOLEAN, QWOFFICE_CELL_STRING, QWOFFICE_CELL_ERROR, QWOFFICE_CELL_DATE_TIME, QWOFFICE_CELL_DATE_TIME};
                const char *vals[5] = {"1", "a&<b>", "#N/A", "2024-02-29T23:59:59.500", "2025-01-01T00:00:00.000"};
                const char *forms[5] = {"TRUE()", "A1&\"<x>\"", "NA()", "DATE(2024;2;29)+TIME(23;59;59.5)", ""};
                for (i = 0u; i < 5u; ++i) {
                    QwOfficeCellView c;
                    memset(&c, 0, sizeof(c));
                    qwoffice_cell_at(s, i, &c);
                    printf(" formula cell %zu kind=%d val=[%.*s] formula=[%.*s]\n", i,
                           (int)c.kind, (int)c.value_size, c.value ? (const char *)c.value : "",
                           (int)c.formula_size, c.formula ? (const char *)c.formula : "");
                    expect(qwoffice_cell_at(s, i, &c) == QWOFFICE_OK && c.kind == kinds[i] &&
                           c.value && c.value_size == strlen(vals[i]) &&
                           memcmp(c.value, vals[i], c.value_size) == 0 &&
                           c.formula_size == strlen(forms[i]) &&
                           (!c.formula_size || (c.formula &&
                            memcmp(c.formula, forms[i], c.formula_size) == 0)),
                           "typed cached formula value/formula survive");
                }
                (void)W;
            }
        }
        qwoffice_buffer_free(out); qwoffice_document_free(round);
        qwoffice_document_dispose(&doc);
    }
    {
        QwOfficeDocument od;
        QwOfficeDocument *round = NULL;
        size_t si = 0u, size = 0u;
        static const uint8_t sheet_name[] = "M5ODS";
        static const uint8_t bf[] = "of:=TRUE()";
        static const uint8_t sf[] = "of:=A1&\"<x>\"";
        static const uint8_t df[] = "of:=DATE(2024;2;29)";
        static const uint8_t ef[] = "of:=1/0";
        uint8_t *out = NULL;
        QwConvertReport report;
        memset(&od, 0, sizeof(od)); memset(&report, 0, sizeof(report));
        qwoffice_document_init(&od, (QwInputFormat)QW_FORMAT_ODS);
        expect(qwoffice_document_add_sheet(&od, sheet_name, 5u, &si) != 0 &&
               qwoffice_document_add_cell(&od, 0u, 0u, 0u, QWOFFICE_VALUE_BOOLEAN,
                   (const uint8_t *)"1", 1u, bf, sizeof(bf) - 1u) != 0 &&
               qwoffice_document_add_cell(&od, 0u, 1u, 0u, QWOFFICE_VALUE_STRING,
                   (const uint8_t *)"a&<b>", 5u, sf, sizeof(sf) - 1u) != 0 &&
               qwoffice_document_add_cell(&od, 0u, 2u, 0u, QWOFFICE_VALUE_DATE_TIME,
                   (const uint8_t *)"2024-02-29", 10u, df, sizeof(df) - 1u) != 0 &&
               qwoffice_document_add_cell(&od, 0u, 3u, 0u, QWOFFICE_VALUE_ERROR,
                   (const uint8_t *)"#DIV/0!", 7u, ef, sizeof(ef) - 1u) != 0,
               "construct ODS formula/date document");
        expect(qwoffice_write_document(&od, QW_FORMAT_ODS, NULL, &out, &size, &report) == QWOFFICE_OK &&
                   out != NULL &&
                   qwoffice_parse(QWOFFICE_FORMAT_ODS, out, size, &round) == QWOFFICE_OK &&
                   round != NULL && qwoffice_sheet_count(round) == 1u,
               "ODS formula/date document writes and reparses");
        if (round != NULL) {
            const QwOfficeSheet *s = qwoffice_sheet_at(round, 0u);
            QwOfficeCellView c;
            expect(s != NULL && qwoffice_cell_count(s) == 4u, "four ODS cells survive");
            if (s != NULL && qwoffice_cell_count(s) == 4u) {
                memset(&c, 0, sizeof(c));
                qwoffice_cell_at(s, 0u, &c);
                expect(c.kind == QWOFFICE_CELL_BOOLEAN && c.value_size == 1u && c.value[0] == '1' &&
                       c.formula_size == sizeof(bf) - 1u && memcmp(c.formula, bf, c.formula_size) == 0,
                       "ODS boolean formula/cache survives");
                memset(&c, 0, sizeof(c));
                qwoffice_cell_at(s, 1u, &c);
                expect(c.kind == QWOFFICE_CELL_STRING && c.value_size == 5u &&
                       memcmp(c.value, "a&<b>", 5u) == 0 &&
                       c.formula_size == sizeof(sf) - 1u && memcmp(c.formula, sf, c.formula_size) == 0,
                       "ODS quoted/escaped string formula and result survive");
                memset(&c, 0, sizeof(c));
                qwoffice_cell_at(s, 2u, &c);
                expect(c.kind == QWOFFICE_CELL_DATE_TIME && c.value_size == 10u &&
                       memcmp(c.value, "2024-02-29", 10u) == 0 &&
                       c.formula_size == sizeof(df) - 1u && memcmp(c.formula, df, c.formula_size) == 0,
                       "ODS date formula and leap-day cache survives");
                memset(&c, 0, sizeof(c));
                qwoffice_cell_at(s, 3u, &c);
                expect(c.kind == QWOFFICE_CELL_ERROR && c.value_size == 7u &&
                       memcmp(c.value, "#DIV/0!", 7u) == 0 &&
                       c.formula_size == sizeof(ef) - 1u && memcmp(c.formula, ef, c.formula_size) == 0,
                       "ODS formula error cache is classified as ERROR and survives");
            }
        }
        qwoffice_buffer_free(out);
        qwoffice_document_free(round);
        qwoffice_document_dispose(&od);
    }
    probe("basic.xlsx", QWOFFICE_FORMAT_XLSX, QW_FORMAT_XLSX);
    probe("basic.ods", QWOFFICE_FORMAT_ODS, QW_FORMAT_ODS);
    printf("m5_spreadsheet_roundtrip_test: failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
