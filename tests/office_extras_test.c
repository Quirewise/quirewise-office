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
        !flow_nonempty(document)) {
        qw_document_free(document);
        qw_report_destroy(report);
        return fail("HWPX extraction failed");
    }
    qw_document_free(document);
    qw_report_destroy(report);
    puts("office_extras_test: ok");
    return 0;
}
