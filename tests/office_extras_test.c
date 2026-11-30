#include <stdio.h>
#include <string.h>

#include "quirewise/core/core.h"
#include "quirewise/office_extras/office_extras.h"

#ifndef QW_EXTRA_EML_FIXTURE
#  define QW_EXTRA_EML_FIXTURE "attachments.eml"
#endif
#ifndef QW_EXTRA_HWPX_FIXTURE
#  define QW_EXTRA_HWPX_FIXTURE "align.hwpx"
#endif

static int fail(const char *message) {
    fprintf(stderr, "office_extras_test: %s\n", message);
    return 1;
}

static int read_extra(const char *path, const char *format,
                      QwDocument **out_document, QwReport *report) {
    QwReadOptions options;
    QwSource source;
    QwError error;
    int status;
    qw_read_options_init(&options);
    options.format_hint = format;
    options.source_path = path;
    status = qw_source_file(path, &source, &error);
    if (status != QW_STATUS_OK) {
        return status;
    }
    status = qw_read(&source, &options, out_document, report);
    qw_source_close(&source);
    return status;
}

static int flow_nonempty(const QwDocument *document) {
    const QwFlowView *flow = qw_document_flow(document);
    size_t section_index;
    size_t block_index;
    if (flow == NULL) {
        return 0;
    }
    for (section_index = 0; section_index < flow->section_count;
         section_index++) {
        const QwSection *section = &flow->sections[section_index];
        for (block_index = 0; block_index < section->block_count;
             block_index++) {
            const QwBlock *block = &section->blocks[block_index];
            if (block->run_count > 0u && block->runs[0].text != NULL &&
                block->runs[0].text[0] != '\0') {
                return 1;
            }
        }
    }
    return 0;
}

static int utf8_valid(const char *text) {
    const unsigned char *cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        unsigned char lead = *cursor++;
        unsigned codepoint;
        int extra;
        int index;
        if (lead < 0x80u) {
            continue;
        }
        if ((lead & 0xE0u) == 0xC0u) {
            extra = 1;
            codepoint = lead & 0x1Fu;
        } else if ((lead & 0xF0u) == 0xE0u) {
            extra = 2;
            codepoint = lead & 0x0Fu;
        } else if ((lead & 0xF8u) == 0xF0u) {
            extra = 3;
            codepoint = lead & 0x07u;
        } else {
            return 0;
        }
        for (index = 0; index < extra; index++) {
            if ((*cursor & 0xC0u) != 0x80u) {
                return 0;
            }
            codepoint = (codepoint << 6) | (unsigned)(*cursor++ & 0x3Fu);
        }
        if ((extra == 1 && codepoint < 0x80u) ||
            (extra == 2 && codepoint < 0x800u) ||
            (extra == 3 && codepoint < 0x10000u) ||
            codepoint > 0x10FFFFu ||
            (codepoint >= 0xD800u && codepoint <= 0xDFFFu)) {
            return 0;
        }
    }
    return 1;
}

/* HWPX without page/column settings must not invent a section style, and
 * every extracted run must stay valid UTF-8 (macOS exposed uninitialised
 * stack bytes in the style attribute). */
static int hwpx_html_sane(const QwDocument *document) {
    const QwFlowView *flow = qw_document_flow(document);
    size_t section_index;
    size_t block_index;
    size_t run_index;
    if (flow == NULL) {
        return 0;
    }
    for (section_index = 0; section_index < flow->section_count;
         section_index++) {
        const QwSection *section = &flow->sections[section_index];
        for (block_index = 0; block_index < section->block_count;
             block_index++) {
            const QwBlock *block = &section->blocks[block_index];
            for (run_index = 0; run_index < block->run_count; run_index++) {
                const char *text = block->runs[run_index].text;
                if (text == NULL) {
                    continue;
                }
                if (!utf8_valid(text) ||
                    strstr(text, "<section style=\"") != NULL) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

int main(void) {
    QwError error;
    QwReport *report = NULL;
    QwDocument *document = NULL;
    int status;

    qw_error_clear(&error);
    status = quirewise_office_extras_register(&error);
    if (status != QW_STATUS_OK) {
        return fail("registration failed");
    }
    report = qw_report_create();
    if (report == NULL) {
        return fail("report allocation failed");
    }
    status = read_extra(QW_EXTRA_EML_FIXTURE, "eml", &document, report);
    if (status != QW_STATUS_OK || document == NULL ||
        !flow_nonempty(document)) {
        qw_document_free(document);
        qw_report_destroy(report);
        return fail("EML extraction failed");
    }
    qw_document_free(document);
    document = NULL;
    status = read_extra(QW_EXTRA_HWPX_FIXTURE, "hwpx", &document, report);
    if (status != QW_STATUS_OK || document == NULL ||
        !flow_nonempty(document) || !hwpx_html_sane(document)) {
        qw_document_free(document);
        qw_report_destroy(report);
        return fail("HWPX extraction failed");
    }
    qw_document_free(document);
    qw_report_destroy(report);
    puts("office_extras_test: ok");
    return 0;
}
