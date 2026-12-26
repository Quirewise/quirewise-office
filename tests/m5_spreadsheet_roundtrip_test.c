/* M5-C spreadsheet baseline probe: typed cells, formulas, merges and writeback. */
#include <quirewise/office/internal/spreadsheet.h>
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
    size_t s, ca, cb, i;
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

int main(void) {
    probe("basic.xlsx", QWOFFICE_FORMAT_XLSX, QW_FORMAT_XLSX);
    probe("basic.ods", QWOFFICE_FORMAT_ODS, QW_FORMAT_ODS);
    printf("m5_spreadsheet_roundtrip_test: failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
