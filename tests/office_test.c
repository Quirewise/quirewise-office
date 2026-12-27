/* DOCX provider tests over synthesized fixtures. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quirewise/core/core.h"
#include "quirewise/office/office.h"
#include "docx_fixtures.h"
#include "odt_fixtures.h"
#include "pptx_fixtures.h"
#include "xlsx_fixtures.h"
#include "ods_fixtures.h"
#include "odp_fixtures.h"

static int g_failures;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            g_failures++;                                                       \
        }                                                                       \
    } while (0)

/* ------------------------------------------------------------- fixtures --- */

static QwDocument *read_format(const unsigned char *data, size_t size,
                               const char *format, QwReport *report,
                               int *status_out) {
    QwReadOptions options;
    QwSource source;
    QwDocument *document = NULL;
    int status;

    qw_read_options_init(&options);
    options.format_hint = format;
    qw_source_memory(data, size, &source);
    status = qw_read(&source, &options, &document, report);
    qw_source_close(&source);
    if (status_out != NULL) {
        *status_out = status;
    }
    return document;
}

static QwDocument *read_docx(const unsigned char *data, size_t size,
                             QwReport *report, int *status_out) {
    return read_format(data, size, "docx", report, status_out);
}

static QwDocument *read_odt(const unsigned char *data, size_t size,
                            QwReport *report, int *status_out) {
    return read_format(data, size, "odt", report, status_out);
}

static const QwSection *first_section(const QwDocument *document) {
    const QwFlowView *flow = qw_document_flow(document);
    if (flow == NULL || flow->section_count == 0) {
        return NULL;
    }
    return &flow->sections[0];
}

static const QwBlock *find_block(const QwSection *section, QwBlockKind kind,
                                 const char *text) {
    size_t i;
    for (i = 0; i < section->block_count; i++) {
        const QwBlock *block = &section->blocks[i];
        size_t r;
        char buffer[1024];
        size_t used = 0;
        buffer[0] = '\0';
        if (block->kind != kind) {
            continue;
        }
        if (kind == QW_BLOCK_TABLE || kind == QW_BLOCK_FIGURE ||
            kind == QW_BLOCK_PAGE_BREAK) {
            return block;
        }
        for (r = 0; r < block->run_count; r++) {
            const char *value = block->runs[r].text;
            size_t length = value != NULL ? strlen(value) : 0;
            if (used + length + 1u >= sizeof(buffer)) {
                break;
            }
            if (value != NULL) {
                memcpy(buffer + used, value, length);
                used += length;
                buffer[used] = '\0';
            }
        }
        if (text == NULL || strstr(buffer, text) != NULL) {
            return block;
        }
    }
    return NULL;
}

static size_t block_kind_count(const QwSection *section, QwBlockKind kind) {
    size_t i;
    size_t count = 0;
    for (i = 0; i < section->block_count; i++) {
        if (section->blocks[i].kind == kind) {
            count++;
        }
    }
    return count;
}

/* --------------------------------------------------------- test writer --- */

static const char *const test_writer_targets[] = {"txt"};

static int test_writer_run(const QwProvider *provider, const QwDocument *document,
                           const QwWriteOptions *options, QwSink *sink,
                           QwReport *report) {
    const QwFlowView *flow = qw_document_flow(document);
    size_t section_index;
    (void)provider;
    (void)options;
    (void)report;
    if (flow == NULL) {
        return QW_STATUS_ERR_UNSUPPORTED;
    }
    for (section_index = 0; section_index < flow->section_count; section_index++) {
        const QwSection *section = &flow->sections[section_index];
        size_t block_index;
        for (block_index = 0; block_index < section->block_count; block_index++) {
            const QwBlock *block = &section->blocks[block_index];
            size_t run_index;
            if (block_index > 0 &&
                sink->write(sink->ctx, "\n", 1) != QW_STATUS_OK) {
                return QW_STATUS_ERR_IO;
            }
            for (run_index = 0; run_index < block->run_count; run_index++) {
                const char *text = block->runs[run_index].text;
                if (text != NULL &&
                    sink->write(sink->ctx, text, strlen(text)) != QW_STATUS_OK) {
                    return QW_STATUS_ERR_IO;
                }
            }
        }
    }
    return QW_STATUS_OK;
}

static const QwProvider test_writer = {
    "officecheck",
    "1",
    NULL,
    0,
    NULL,
    0,
    {0, 0, 0, 0, NULL},
    {test_writer_targets, 1, QW_VIEW_MASK(QW_VIEW_FLOW),
     QW_VIEW_MASK(QW_VIEW_FLOW), QW_FEATURE_TEXT | QW_FEATURE_LAYOUT,
     QW_TIER_T2, QW_QUALITY_B, test_writer_run},
    {0, 0, 0, 0, 0, 0},
    {"corpus/quirewise-office/docx@1.0", NULL, 0, "reports/quirewise-office/docx.json"},
    NULL,
    0};

/* ---------------------------------------------------------------- tests --- */

static void check_registry(void) {
    QwError error;
    qw_error_clear(&error);
    qw_registry_clear();
    CHECK(qw_registry_register(&test_writer, &error) == QW_STATUS_OK);
    CHECK(quirewise_office_register_all(&error) == QW_STATUS_OK);
    CHECK(quirewise_office_register_all(&error) == QW_STATUS_OK);
    CHECK(qw_registry_find_reader_for_format("docx") ==
          quirewise_docx_provider());
    CHECK(qw_registry_find_reader_for_format("odt") ==
          quirewise_odt_provider());
    CHECK(qw_registry_find_reader_for_format("pptx") ==
          quirewise_pptx_provider());
    CHECK(qw_registry_find_reader_for_format("xlsx") ==
          quirewise_xlsx_provider());
    CHECK(qw_registry_find_reader_for_format("ods") ==
          quirewise_ods_provider());
    CHECK(qw_registry_find_reader_for_format("odp") ==
          quirewise_odp_provider());
}

static void check_basic(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    const QwSection *section;
    int status = 0;

    document = read_docx(qw_docx_fixture_basic, qw_docx_fixture_basic_size,
                         report, &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(document != NULL);
    if (document == NULL) {
        qw_report_destroy(report);
        return;
    }
    section = first_section(document);
    CHECK(section != NULL);
    if (section != NULL) {
        const QwBlock *heading = find_block(section, QW_BLOCK_HEADING, "Quarterly Report");
        const QwBlock *paragraph = find_block(section, QW_BLOCK_PARAGRAPH, "Plain bold");
        const QwBlock *figure = find_block(section, QW_BLOCK_FIGURE, NULL);
        const QwBlock *table = find_block(section, QW_BLOCK_TABLE, NULL);
        const QwBlock *page_break = find_block(section, QW_BLOCK_PAGE_BREAK, NULL);
        CHECK(heading != NULL && heading->heading_level == 1);
        if (heading != NULL) {
            CHECK(heading->run_count == 1);
            CHECK(strcmp(heading->runs[0].text, "Quarterly Report") == 0);
        }
        CHECK(paragraph != NULL);
        if (paragraph != NULL) {
            size_t i;
            int bold = 0;
            int italic = 0;
            int link = 0;
            for (i = 0; i < paragraph->run_count; i++) {
                if (paragraph->runs[i].style.flags & QW_STYLE_BOLD) {
                    bold = 1;
                }
                if (paragraph->runs[i].style.flags & QW_STYLE_ITALIC) {
                    italic = 1;
                }
                if (paragraph->runs[i].href != NULL) {
                    link = 1;
                    CHECK(strcmp(paragraph->runs[i].href,
                                 "https://quirewise.example/report") == 0);
                }
            }
            CHECK(bold);
            CHECK(italic);
            CHECK(link);
        }
        CHECK(block_kind_count(section, QW_BLOCK_HEADING) == 2);
        CHECK(block_kind_count(section, QW_BLOCK_LIST) == 4);
        {
            size_t i;
            int unordered = 0;
            int ordered = 0;
            int nested = 0;
            for (i = 0; i < section->block_count; i++) {
                const QwBlock *block = &section->blocks[i];
                if (block->kind != QW_BLOCK_LIST) {
                    continue;
                }
                if (block->list.kind == QW_LIST_ORDERED) {
                    ordered++;
                } else {
                    unordered++;
                }
                if (block->list.level == 2) {
                    nested++;
                }
            }
            CHECK(unordered == 2);
            CHECK(ordered == 2);
            CHECK(nested == 1);
        }
        CHECK(figure != NULL);
        if (figure != NULL) {
            CHECK(figure->figure.image.pixel_width == 200);
            CHECK(figure->figure.image.pixel_height == 100);
            CHECK(figure->figure.image.alt != NULL &&
                  strstr(figure->figure.image.alt, "blue square") != NULL);
            CHECK(figure->figure.image.href != NULL &&
                  strstr(figure->figure.image.href, "media/image1.png") != NULL);
            CHECK(figure->figure.image.data != NULL &&
                  figure->figure.image.size > 0u);
        }
        CHECK(table != NULL);
        if (table != NULL) {
            CHECK(table->table.row_count == 3);
            CHECK(table->table.column_count == 2);
            CHECK(table->table.has_header == 1);
            CHECK(table->table.cells != NULL);
            if (table->table.cells != NULL) {
                const QwCell *name = qw_table_cell((QwBlock *)table, 0, 0);
                const QwCell *value = qw_table_cell((QwBlock *)table, 0, 1);
                const QwCell *merged = qw_table_cell((QwBlock *)table, 2, 0);
                CHECK(name != NULL && name->text != NULL &&
                      strcmp(name->text, "Name") == 0);
                CHECK(name != NULL && name->is_header == 1);
                CHECK(value != NULL && value->text != NULL &&
                      strcmp(value->text, "Value") == 0);
                CHECK(merged != NULL && merged->text != NULL &&
                      strcmp(merged->text, "Merged note") == 0);
                CHECK(merged != NULL && merged->column_span == 2);
            }
        }
        CHECK(page_break != NULL);
        CHECK(find_block(section, QW_BLOCK_PARAGRAPH,
                         "After the page break.") != NULL);
    }
    {
        const QwMetadata *metadata = qw_document_metadata(document);
        CHECK(metadata->title != NULL &&
              strcmp(metadata->title, "Quarterly Report") == 0);
        CHECK(metadata->author != NULL &&
              strcmp(metadata->author, "Quirewise Docs") == 0);
        CHECK(metadata->subject != NULL &&
              strcmp(metadata->subject, "Office reading") == 0);
        CHECK(metadata->keywords != NULL &&
              strcmp(metadata->keywords, "docx, office") == 0);
        CHECK(metadata->created != NULL &&
              strcmp(metadata->created, "2026-01-01T00:00:00Z") == 0);
        CHECK(metadata->modified != NULL &&
              strcmp(metadata->modified, "2026-01-02T03:04:05Z") == 0);
    }
    {
        const QwProvenance *provenance = qw_document_provenance(document);
        CHECK(provenance->reader_id != NULL &&
              strcmp(provenance->reader_id, "docx") == 0);
        CHECK(provenance->has_confidence == 1);
    }
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_convert(void) {
    QwConvertOptions options;
    QwBuffer output;
    QwSink sink;
    QwSource source;
    int status;

    qw_convert_options_init(&options);
    options.format_hint = "docx";
    qw_buffer_init(&output);
    CHECK(qw_sink_memory(&output, &sink) == QW_STATUS_OK);
    CHECK(qw_source_memory(qw_docx_fixture_simple, qw_docx_fixture_simple_size,
                           &source) == QW_STATUS_OK);
    status = qw_convert(&source, "txt", &options, &sink, NULL);
    qw_source_close(&source);
    CHECK(qw_sink_close(&sink) == QW_STATUS_OK);
    CHECK(status == QW_STATUS_OK);
    if (output.data != NULL) {
        CHECK(strstr((const char *)output.data, "Simple") != NULL);
        CHECK(strstr((const char *)output.data, "First paragraph.") != NULL);
        CHECK(strstr((const char *)output.data, "Second paragraph.") != NULL);
    }
    qw_buffer_free(&output);
}

static void check_simple(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    const QwSection *section;
    int status = 0;

    document = read_docx(qw_docx_fixture_simple, qw_docx_fixture_simple_size,
                         report, &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(document != NULL);
    if (document != NULL) {
        section = first_section(document);
        CHECK(section != NULL && section->block_count == 3);
        CHECK(find_block(section, QW_BLOCK_HEADING, "Simple") != NULL);
        CHECK(find_block(section, QW_BLOCK_PARAGRAPH, "First paragraph.") != NULL);
        CHECK(find_block(section, QW_BLOCK_PARAGRAPH, "Second paragraph.") != NULL);
        qw_document_free(document);
    }
    qw_report_destroy(report);
}

static void check_errors(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    int status = 0;

    document = read_docx(qw_docx_fixture_missing_document,
                         qw_docx_fixture_missing_document_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL &&
          strcmp(qw_report_error(report)->code, "office/not_docx") == 0);
    qw_document_free(document);
    qw_report_reset(report);

    document = read_docx(qw_docx_fixture_broken_xml,
                         qw_docx_fixture_broken_xml_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL);
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_determinism(void) {
    QwReport *report = qw_report_create();
    QwDocument *first;
    QwDocument *second;
    QwBuffer first_json;
    QwBuffer second_json;
    int status = 0;

    first = read_docx(qw_docx_fixture_basic, qw_docx_fixture_basic_size, report,
                      &status);
    CHECK(status == QW_STATUS_OK);
    second = read_docx(qw_docx_fixture_basic, qw_docx_fixture_basic_size, report,
                       &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(first != NULL && second != NULL);
    if (first != NULL && second != NULL) {
        qw_buffer_init(&first_json);
        qw_buffer_init(&second_json);
        CHECK(qw_document_serialize(first, QW_IR_FORMAT_JSON, &first_json) ==
              QW_STATUS_OK);
        CHECK(qw_document_serialize(second, QW_IR_FORMAT_JSON, &second_json) ==
              QW_STATUS_OK);
        CHECK(first_json.size == second_json.size);
        CHECK(first_json.size > 0 &&
              memcmp(first_json.data, second_json.data, first_json.size) == 0);
        qw_buffer_free(&first_json);
        qw_buffer_free(&second_json);
    }
    qw_document_free(first);
    qw_document_free(second);
    qw_report_destroy(report);
}

static void check_garbage(void) {
    unsigned char garbage[256];
    size_t i;
    QwReport *report = qw_report_create();
    QwDocument *document;
    int status = 0;

    for (i = 0; i < sizeof(garbage); i++) {
        garbage[i] = (unsigned char)((i * 53u + 7u) & 0xFFu);
    }
    memcpy(garbage, "PK\x03\x04", 4);
    document = read_docx(garbage, sizeof(garbage), report, &status);
    CHECK(status != QW_STATUS_OK);
    CHECK(document == NULL);
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_odt_basic(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    const QwSection *section;
    int status = 0;

    document = read_odt(qw_odt_fixture_basic, qw_odt_fixture_basic_size, report,
                        &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(document != NULL);
    if (document == NULL) {
        qw_report_destroy(report);
        return;
    }
    section = first_section(document);
    CHECK(section != NULL);
    if (section != NULL) {
        const QwBlock *heading = find_block(section, QW_BLOCK_HEADING, "ODT Report");
        const QwBlock *paragraph = find_block(section, QW_BLOCK_PARAGRAPH, "Plain bold");
        const QwBlock *figure = find_block(section, QW_BLOCK_FIGURE, NULL);
        const QwBlock *table = find_block(section, QW_BLOCK_TABLE, NULL);
        CHECK(heading != NULL && heading->heading_level == 1);
        CHECK(block_kind_count(section, QW_BLOCK_HEADING) == 2);
        CHECK(paragraph != NULL);
        if (paragraph != NULL) {
            size_t i;
            int bold = 0;
            int italic = 0;
            int link = 0;
            for (i = 0; i < paragraph->run_count; i++) {
                if (paragraph->runs[i].style.flags & QW_STYLE_BOLD) {
                    bold = 1;
                }
                if (paragraph->runs[i].style.flags & QW_STYLE_ITALIC) {
                    italic = 1;
                }
                if (paragraph->runs[i].href != NULL) {
                    link = 1;
                    CHECK(strcmp(paragraph->runs[i].href,
                                 "https://quirewise.example/odt") == 0);
                }
            }
            CHECK(bold);
            CHECK(italic);
            CHECK(link);
        }
        CHECK(block_kind_count(section, QW_BLOCK_LIST) == 4);
        {
            size_t i;
            int unordered = 0;
            int ordered = 0;
            int nested = 0;
            for (i = 0; i < section->block_count; i++) {
                const QwBlock *block = &section->blocks[i];
                if (block->kind != QW_BLOCK_LIST) {
                    continue;
                }
                if (block->list.kind == QW_LIST_ORDERED) {
                    ordered++;
                } else {
                    unordered++;
                }
                if (block->list.level == 2) {
                    nested++;
                }
            }
            CHECK(unordered == 2);
            CHECK(ordered == 2);
            CHECK(nested == 1);
        }
        CHECK(figure != NULL);
        if (figure != NULL) {
            CHECK(figure->figure.image.pixel_width == 192);
            CHECK(figure->figure.image.pixel_height == 96);
            CHECK(figure->figure.image.href != NULL &&
                  strcmp(figure->figure.image.href, "Pictures/image1.png") == 0);
            CHECK(figure->figure.image.data != NULL &&
                  figure->figure.image.size > 0u);
            CHECK(figure->figure.image.alt != NULL &&
                  strstr(figure->figure.image.alt, "blue square") != NULL);
        }
        CHECK(table != NULL);
        if (table != NULL) {
            CHECK(table->table.row_count == 3);
            CHECK(table->table.column_count == 2);
            CHECK(table->table.has_header == 1);
            if (table->table.cells != NULL) {
                const QwCell *name = qw_table_cell((QwBlock *)table, 0, 0);
                const QwCell *value = qw_table_cell((QwBlock *)table, 0, 1);
                const QwCell *system = qw_table_cell((QwBlock *)table, 1, 0);
                const QwCell *merged = qw_table_cell((QwBlock *)table, 2, 0);
                CHECK(name != NULL && name->text != NULL &&
                      strcmp(name->text, "Name") == 0);
                CHECK(name != NULL && name->is_header == 1);
                CHECK(value != NULL && value->text != NULL &&
                      strcmp(value->text, "Value") == 0);
                CHECK(system != NULL && system->text != NULL &&
                      strcmp(system->text, "System") == 0);
                CHECK(merged != NULL && merged->text != NULL &&
                      strcmp(merged->text, "Merged note") == 0);
                CHECK(merged != NULL && merged->column_span == 2);
            }
        }
        CHECK(find_block(section, QW_BLOCK_PAGE_BREAK, NULL) != NULL);
        CHECK(find_block(section, QW_BLOCK_PARAGRAPH,
                         "After the page break.") != NULL);
    }
    {
        const QwMetadata *metadata = qw_document_metadata(document);
        CHECK(metadata->title != NULL &&
              strcmp(metadata->title, "ODT Report") == 0);
        CHECK(metadata->author != NULL &&
              strcmp(metadata->author, "Quirewise ODT") == 0);
        CHECK(metadata->subject != NULL &&
              strcmp(metadata->subject, "OpenDocument reading") == 0);
        CHECK(metadata->keywords != NULL &&
              strcmp(metadata->keywords, "odt, office") == 0);
        CHECK(metadata->created != NULL &&
              strcmp(metadata->created, "2026-02-01T00:00:00Z") == 0);
        CHECK(metadata->modified != NULL &&
              strcmp(metadata->modified, "2026-02-02T03:04:05Z") == 0);
    }
    {
        const QwProvenance *provenance = qw_document_provenance(document);
        CHECK(provenance->reader_id != NULL &&
              strcmp(provenance->reader_id, "odt") == 0);
    }
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_odt_simple_and_convert(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    const QwSection *section;
    QwConvertOptions options;
    QwBuffer output;
    QwSink sink;
    QwSource source;
    int status = 0;

    document = read_odt(qw_odt_fixture_simple, qw_odt_fixture_simple_size, report,
                        &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(document != NULL);
    if (document != NULL) {
        section = first_section(document);
        CHECK(section != NULL && section->block_count == 3);
        CHECK(find_block(section, QW_BLOCK_HEADING, "Simple ODT") != NULL);
        CHECK(find_block(section, QW_BLOCK_PARAGRAPH, "First paragraph.") != NULL);
        CHECK(find_block(section, QW_BLOCK_PARAGRAPH, "Second paragraph.") != NULL);
        qw_document_free(document);
    }
    qw_report_reset(report);

    qw_convert_options_init(&options);
    options.format_hint = "odt";
    qw_buffer_init(&output);
    CHECK(qw_sink_memory(&output, &sink) == QW_STATUS_OK);
    CHECK(qw_source_memory(qw_odt_fixture_simple, qw_odt_fixture_simple_size,
                           &source) == QW_STATUS_OK);
    status = qw_convert(&source, "txt", &options, &sink, report);
    qw_source_close(&source);
    CHECK(qw_sink_close(&sink) == QW_STATUS_OK);
    CHECK(status == QW_STATUS_OK);
    if (output.data != NULL) {
        CHECK(strstr((const char *)output.data, "Simple ODT") != NULL);
        CHECK(strstr((const char *)output.data, "First paragraph.") != NULL);
    }
    qw_buffer_free(&output);
    qw_report_destroy(report);
}

static void check_odt_errors(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    int status = 0;

    document = read_odt(qw_odt_fixture_missing_content,
                        qw_odt_fixture_missing_content_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL &&
          strcmp(qw_report_error(report)->code, "office/not_odt") == 0);
    qw_document_free(document);
    qw_report_reset(report);

    document = read_odt(qw_odt_fixture_wrong_mimetype,
                        qw_odt_fixture_wrong_mimetype_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL &&
          strcmp(qw_report_error(report)->code, "office/not_odt") == 0);
    qw_document_free(document);
    qw_report_reset(report);

    document = read_odt(qw_odt_fixture_broken_xml,
                        qw_odt_fixture_broken_xml_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL);
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_odt_determinism(void) {
    QwReport *report = qw_report_create();
    QwDocument *first;
    QwDocument *second;
    QwBuffer first_json;
    QwBuffer second_json;
    int status = 0;

    first = read_odt(qw_odt_fixture_basic, qw_odt_fixture_basic_size, report,
                     &status);
    CHECK(status == QW_STATUS_OK);
    second = read_odt(qw_odt_fixture_basic, qw_odt_fixture_basic_size, report,
                      &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(first != NULL && second != NULL);
    if (first != NULL && second != NULL) {
        qw_buffer_init(&first_json);
        qw_buffer_init(&second_json);
        CHECK(qw_document_serialize(first, QW_IR_FORMAT_JSON, &first_json) ==
              QW_STATUS_OK);
        CHECK(qw_document_serialize(second, QW_IR_FORMAT_JSON, &second_json) ==
              QW_STATUS_OK);
        CHECK(first_json.size == second_json.size);
        CHECK(first_json.size > 0 &&
              memcmp(first_json.data, second_json.data, first_json.size) == 0);
        qw_buffer_free(&first_json);
        qw_buffer_free(&second_json);
    }
    qw_document_free(first);
    qw_document_free(second);
    qw_report_destroy(report);
}

static QwDocument *read_pptx(const unsigned char *data, size_t size,
                            QwReport *report, int *status_out) {
    return read_format(data, size, "pptx", report, status_out);
}

static const QwShape *find_shape(const QwSlide *slide, QwShapeKind kind,
                                 const char *text) {
    size_t i;
    for (i = 0; i < slide->shape_count; i++) {
        const QwShape *shape = &slide->shapes[i];
        size_t r;
        char buffer[512];
        size_t used = 0;
        buffer[0] = '\0';
        if (shape->kind != kind) {
            continue;
        }
        if (kind != QW_SHAPE_TEXT) {
            return shape;
        }
        for (r = 0; r < shape->run_count; r++) {
            const char *value = shape->runs[r].text;
            size_t length = value != NULL ? strlen(value) : 0;
            if (used + length + 1u >= sizeof(buffer)) {
                break;
            }
            if (value != NULL) {
                memcpy(buffer + used, value, length);
                used += length;
                buffer[used] = '\0';
            }
        }
        if (text == NULL || strstr(buffer, text) != NULL) {
            return shape;
        }
    }
    return NULL;
}

static void check_pptx_basic(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    const QwPresentationView *presentation;
    const QwFixedView *fixed;
    int status = 0;

    document = read_pptx(qw_pptx_fixture_basic, qw_pptx_fixture_basic_size,
                         report, &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(document != NULL);
    if (document == NULL) {
        qw_report_destroy(report);
        return;
    }
    presentation = qw_document_presentation(document);
    fixed = qw_document_fixed(document);
    CHECK(presentation != NULL && presentation->slide_count == 2);
    CHECK(fixed != NULL && fixed->page_count == 2);
    if (fixed != NULL && fixed->page_count == 2) {
        CHECK(fixed->pages[0].width == 960);
        CHECK(fixed->pages[0].height == 540);
        CHECK(fixed->pages[0].block_count > 0);
    }
    if (presentation != NULL && presentation->slide_count == 2) {
        const QwSlide *slide = &presentation->slides[0];
        const QwShape *title = find_shape(slide, QW_SHAPE_TEXT, "Quarterly Deck");
        const QwShape *styled = find_shape(slide, QW_SHAPE_TEXT, "Bold run");
        const QwShape *body = find_shape(slide, QW_SHAPE_TEXT, "First bullet");
        const QwShape *image = find_shape(slide, QW_SHAPE_IMAGE, NULL);
        const QwShape *table = find_shape(slide, QW_SHAPE_TABLE, NULL);
        const QwShape *grouped = find_shape(slide, QW_SHAPE_TEXT, "Grouped text");
        CHECK(slide->width == 960 && slide->height == 540);
        CHECK(slide->shape_count == 6);
        CHECK(title != NULL);
        if (title != NULL) {
            CHECK(title->has_bbox == 1);
            CHECK(title->bbox.x0 > 0 && title->bbox.y0 > 0);
        }
        CHECK(styled != NULL);
        if (styled != NULL) {
            size_t i;
            int bold = 0;
            int italic = 0;
            int color = 0;
            for (i = 0; i < styled->run_count; i++) {
                if (styled->runs[i].style.flags & QW_STYLE_BOLD) {
                    bold = 1;
                }
                if (styled->runs[i].style.flags & QW_STYLE_ITALIC) {
                    italic = 1;
                }
                if (styled->runs[i].style.color == 0xFF1F4E79u) {
                    color = 1;
                }
            }
            CHECK(bold);
            CHECK(italic);
            CHECK(color);
        }
        CHECK(body != NULL);
        if (body != NULL) {
            size_t i;
            int bullet_marker = 0;
            int numeral_marker = 0;
            for (i = 0; i < body->run_count; i++) {
                if (body->runs[i].text != NULL &&
                    strcmp(body->runs[i].text, "\u2022 ") == 0) {
                    bullet_marker = 1;
                }
                if (body->runs[i].text != NULL &&
                    strncmp(body->runs[i].text, "1. ", 3) == 0) {
                    numeral_marker = 1;
                }
            }
            CHECK(bullet_marker);
            CHECK(numeral_marker);
        }
        CHECK(image != NULL);
        if (image != NULL) {
            CHECK(image->image.href != NULL &&
                  strcmp(image->image.href, "ppt/media/image1.png") == 0);
            CHECK(image->image.pixel_width == 200);
            CHECK(image->image.pixel_height == 100);
            CHECK(image->image.data != NULL && image->image.size > 0u);
            CHECK(image->image.alt != NULL &&
                  strstr(image->image.alt, "blue square") != NULL);
        }
        CHECK(table != NULL);
        if (table != NULL && table->has_table) {
            const QwCell *name = &table->table.cells[0];
            CHECK(table->table.row_count == 2);
            CHECK(table->table.column_count == 2);
            CHECK(table->table.has_header == 1);
            CHECK(name->text != NULL && strcmp(name->text, "Name") == 0);
            CHECK(name->is_header == 1);
        }
        CHECK(grouped != NULL);
        if (grouped != NULL) {
            CHECK(grouped->bbox.x0 > 60 && grouped->bbox.x0 < 70);
            CHECK(grouped->bbox.y0 > 249 && grouped->bbox.y0 < 255);
        }
        CHECK(find_shape(&presentation->slides[1], QW_SHAPE_TEXT,
                         "Second Slide") != NULL);
    }
    {
        const QwMetadata *metadata = qw_document_metadata(document);
        CHECK(metadata->title != NULL &&
              strcmp(metadata->title, "Office Deck") == 0);
        CHECK(metadata->author != NULL &&
              strcmp(metadata->author, "Quirewise Slides") == 0);
        CHECK(metadata->subject != NULL &&
              strcmp(metadata->subject, "Presentation reading") == 0);
        CHECK(metadata->keywords != NULL &&
              strcmp(metadata->keywords, "pptx, slides") == 0);
        CHECK(metadata->created != NULL &&
              strcmp(metadata->created, "2026-03-01T00:00:00Z") == 0);
    }
    {
        const QwProvenance *provenance = qw_document_provenance(document);
        CHECK(provenance->reader_id != NULL &&
              strcmp(provenance->reader_id, "pptx") == 0);
    }
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_pptx_convert(void) {
    QwConvertOptions options;
    QwBuffer output;
    QwSink sink;
    QwSource source;
    int status;

    qw_convert_options_init(&options);
    options.format_hint = "pptx";
    qw_buffer_init(&output);
    CHECK(qw_sink_memory(&output, &sink) == QW_STATUS_OK);
    CHECK(qw_source_memory(qw_pptx_fixture_simple, qw_pptx_fixture_simple_size,
                           &source) == QW_STATUS_OK);
    status = qw_convert(&source, "txt", &options, &sink, NULL);
    qw_source_close(&source);
    CHECK(qw_sink_close(&sink) == QW_STATUS_OK);
    CHECK(status == QW_STATUS_OK);
    if (output.data != NULL) {
        CHECK(strstr((const char *)output.data, "Simple Deck") != NULL);
        CHECK(strstr((const char *)output.data, "First paragraph.") != NULL);
        CHECK(strstr((const char *)output.data, "Second paragraph.") != NULL);
    }
    qw_buffer_free(&output);
}

static void check_pptx_errors(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    int status = 0;

    document = read_pptx(qw_pptx_fixture_missing_presentation,
                         qw_pptx_fixture_missing_presentation_size, report,
                         &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL &&
          strcmp(qw_report_error(report)->code, "office/not_pptx") == 0);
    qw_document_free(document);
    qw_report_reset(report);

    document = read_pptx(qw_pptx_fixture_broken_slide,
                         qw_pptx_fixture_broken_slide_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL &&
          strcmp(qw_report_error(report)->code, "office/pptx_no_slides") == 0);
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_pptx_determinism(void) {
    QwReport *report = qw_report_create();
    QwDocument *first;
    QwDocument *second;
    QwBuffer first_json;
    QwBuffer second_json;
    int status = 0;

    first = read_pptx(qw_pptx_fixture_basic, qw_pptx_fixture_basic_size, report,
                      &status);
    CHECK(status == QW_STATUS_OK);
    second = read_pptx(qw_pptx_fixture_basic, qw_pptx_fixture_basic_size, report,
                       &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(first != NULL && second != NULL);
    if (first != NULL && second != NULL) {
        qw_buffer_init(&first_json);
        qw_buffer_init(&second_json);
        CHECK(qw_document_serialize(first, QW_IR_FORMAT_JSON, &first_json) ==
              QW_STATUS_OK);
        CHECK(qw_document_serialize(second, QW_IR_FORMAT_JSON, &second_json) ==
              QW_STATUS_OK);
        CHECK(first_json.size == second_json.size);
        CHECK(first_json.size > 0 &&
              memcmp(first_json.data, second_json.data, first_json.size) == 0);
        qw_buffer_free(&first_json);
        qw_buffer_free(&second_json);
    }
    qw_document_free(first);
    qw_document_free(second);
    qw_report_destroy(report);
}

static QwDocument *read_xlsx(const unsigned char *data, size_t size,
                            QwReport *report, int *status_out) {
    return read_format(data, size, "xlsx", report, status_out);
}

static const QwSheetCell *find_cell(const QwWorksheet *worksheet, size_t row,
                                    size_t column) {
    size_t i;
    for (i = 0; i < worksheet->cell_count; i++) {
        if (worksheet->cells[i].row == row &&
            worksheet->cells[i].column == column) {
            return &worksheet->cells[i];
        }
    }
    return NULL;
}

#include "xlsx_caches.h"

static void check_xlsx_basic(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    const QwSheetView *sheet;
    const QwFixedView *fixed;
    int status = 0;

    document = read_xlsx(qw_xlsx_fixture_basic, qw_xlsx_fixture_basic_size,
                         report, &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(document != NULL);
    if (document == NULL) {
        qw_report_destroy(report);
        return;
    }
    sheet = qw_document_sheet(document);
    fixed = qw_document_fixed(document);
    CHECK(sheet != NULL && sheet->worksheet_count == 2);
    CHECK(fixed != NULL && fixed->page_count == 2);
    if (sheet != NULL && sheet->worksheet_count == 2) {
        const QwWorksheet *data = &sheet->worksheets[0];
        const QwWorksheet *second = &sheet->worksheets[1];
        const QwSheetCell *name;
        const QwSheetCell *number;
        const QwSheetCell *flag;
        const QwSheetCell *inline_cell;
        const QwSheetCell *date_builtin;
        const QwSheetCell *date_custom;
        const QwSheetCell *formula_cell;
        const QwSheetCell *error_cell;
        const QwSheetCell *rich;
        CHECK(data->name != NULL && strcmp(data->name, "Data") == 0);
        CHECK(second->name != NULL && strcmp(second->name, "Second") == 0);
        CHECK(data->row_count == 6);
        CHECK(data->column_count == 3);
        name = find_cell(data, 0, 0);
        CHECK(name != NULL && name->kind == QW_SHEET_VALUE_TEXT &&
              name->text != NULL && strcmp(name->text, "Name") == 0);
        number = find_cell(data, 1, 1);
        CHECK(number != NULL && number->kind == QW_SHEET_VALUE_NUMBER &&
              number->number == 42);
        flag = find_cell(data, 1, 2);
        CHECK(flag != NULL && flag->kind == QW_SHEET_VALUE_BOOLEAN &&
              flag->boolean == 1);
        inline_cell = find_cell(data, 2, 0);
        CHECK(inline_cell != NULL && inline_cell->text != NULL &&
              strcmp(inline_cell->text, "Inline") == 0);
        date_builtin = find_cell(data, 2, 2);
        CHECK(date_builtin != NULL &&
              date_builtin->kind == QW_SHEET_VALUE_DATE &&
              date_builtin->text != NULL &&
              strcmp(date_builtin->text, "2023-03-15") == 0);
        date_custom = find_cell(data, 3, 0);
        CHECK(date_custom != NULL &&
              date_custom->kind == QW_SHEET_VALUE_DATE &&
              date_custom->text != NULL &&
              strcmp(date_custom->text, "2023-03-16") == 0);
        formula_cell = find_cell(data, 3, 1);
        CHECK(formula_cell != NULL && formula_cell->formula != NULL &&
              strcmp(formula_cell->formula, "SUM(B2:B3)") == 0);
        error_cell = find_cell(data, 3, 2);
        CHECK(error_cell != NULL && error_cell->kind == QW_SHEET_VALUE_ERROR &&
              error_cell->text != NULL &&
              strcmp(error_cell->text, "#DIV/0!") == 0);
        rich = find_cell(data, 5, 0);
        CHECK(rich != NULL && rich->text != NULL &&
              strcmp(rich->text, "Rich text") == 0);
        CHECK(data->merge_count == 1);
        if (data->merge_count == 1) {
            CHECK(data->merges[0].first_row == 4);
            CHECK(data->merges[0].last_row == 4);
            CHECK(data->merges[0].first_column == 0);
            CHECK(data->merges[0].last_column == 1);
        }
        {
            const QwSheetCell *second_cell = find_cell(second, 0, 0);
            CHECK(second_cell != NULL && second_cell->text != NULL &&
                  strcmp(second_cell->text, "Second sheet") == 0);
        }
    }
    if (fixed != NULL && fixed->page_count == 2) {
        CHECK(fixed->pages[0].block_count >= 6);
        CHECK(fixed->pages[0].width > 0 && fixed->pages[0].height > 0);
    }
    {
        const QwMetadata *metadata = qw_document_metadata(document);
        CHECK(metadata->title != NULL &&
              strcmp(metadata->title, "Office Sheet") == 0);
        CHECK(metadata->author != NULL &&
              strcmp(metadata->author, "Quirewise Cells") == 0);
        CHECK(metadata->keywords != NULL &&
              strcmp(metadata->keywords, "xlsx, sheets") == 0);
    }
    {
        const QwProvenance *provenance = qw_document_provenance(document);
        CHECK(provenance->reader_id != NULL &&
              strcmp(provenance->reader_id, "xlsx") == 0);
    }
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_xlsx_convert(void) {
    QwConvertOptions options;
    QwBuffer output;
    QwSink sink;
    QwSource source;
    int status;

    qw_convert_options_init(&options);
    options.format_hint = "xlsx";
    qw_buffer_init(&output);
    CHECK(qw_sink_memory(&output, &sink) == QW_STATUS_OK);
    CHECK(qw_source_memory(qw_xlsx_fixture_simple, qw_xlsx_fixture_simple_size,
                           &source) == QW_STATUS_OK);
    status = qw_convert(&source, "txt", &options, &sink, NULL);
    qw_source_close(&source);
    CHECK(qw_sink_close(&sink) == QW_STATUS_OK);
    CHECK(status == QW_STATUS_OK);
    if (output.data != NULL) {
        CHECK(strstr((const char *)output.data, "Item") != NULL);
        CHECK(strstr((const char *)output.data, "Count") != NULL);
        CHECK(strstr((const char *)output.data, "Apples") != NULL);
        CHECK(strstr((const char *)output.data, "3") != NULL);
    }
    qw_buffer_free(&output);
}

static void check_xlsx_errors(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    int status = 0;

    document = read_xlsx(qw_xlsx_fixture_missing_workbook,
                         qw_xlsx_fixture_missing_workbook_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL &&
          strcmp(qw_report_error(report)->code, "office/not_xlsx") == 0);
    qw_document_free(document);
    qw_report_reset(report);

    document = read_xlsx(qw_xlsx_fixture_broken_sheet,
                         qw_xlsx_fixture_broken_sheet_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL &&
          strcmp(qw_report_error(report)->code, "office/xlsx_no_sheets") == 0);
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_xlsx_determinism(void) {
    QwReport *report = qw_report_create();
    QwDocument *first;
    QwDocument *second;
    QwBuffer first_json;
    QwBuffer second_json;
    int status = 0;

    first = read_xlsx(qw_xlsx_fixture_basic, qw_xlsx_fixture_basic_size, NULL,
                      &status);
    CHECK(status == QW_STATUS_OK);
    second = read_xlsx(qw_xlsx_fixture_basic, qw_xlsx_fixture_basic_size, NULL,
                       &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(first != NULL && second != NULL);
    if (first != NULL && second != NULL) {
        qw_buffer_init(&first_json);
        qw_buffer_init(&second_json);
        CHECK(qw_document_serialize(first, QW_IR_FORMAT_JSON, &first_json) ==
              QW_STATUS_OK);
        CHECK(qw_document_serialize(second, QW_IR_FORMAT_JSON, &second_json) ==
              QW_STATUS_OK);
        CHECK(first_json.size == second_json.size);
        CHECK(first_json.size > 0 &&
              memcmp(first_json.data, second_json.data, first_json.size) == 0);
        qw_buffer_free(&first_json);
        qw_buffer_free(&second_json);
    }
    qw_document_free(first);
    qw_document_free(second);
    qw_report_destroy(report);
}

static QwDocument *read_ods(const unsigned char *data, size_t size,
                            QwReport *report, int *status_out) {
    return read_format(data, size, "ods", report, status_out);
}

static void check_ods_basic(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    const QwSheetView *sheet;
    const QwFixedView *fixed;
    int status = 0;

    document = read_ods(qw_ods_fixture_basic, qw_ods_fixture_basic_size, report,
                        &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(document != NULL);
    if (document == NULL) {
        qw_report_destroy(report);
        return;
    }
    sheet = qw_document_sheet(document);
    fixed = qw_document_fixed(document);
    CHECK(sheet != NULL && sheet->worksheet_count == 2);
    CHECK(fixed != NULL && fixed->page_count == 2);
    if (sheet != NULL && sheet->worksheet_count == 2) {
        const QwWorksheet *data = &sheet->worksheets[0];
        const QwWorksheet *second = &sheet->worksheets[1];
        const QwSheetCell *name = find_cell(data, 0, 0);
        const QwSheetCell *number = find_cell(data, 1, 1);
        const QwSheetCell *flag = find_cell(data, 1, 2);
        const QwSheetCell *date = find_cell(data, 2, 0);
        const QwSheetCell *formula = find_cell(data, 2, 1);
        const QwSheetCell *merged = find_cell(data, 2, 2);
        CHECK(data->name != NULL && strcmp(data->name, "Data") == 0);
        CHECK(second->name != NULL && strcmp(second->name, "Second") == 0);
        CHECK(name != NULL && name->text != NULL &&
              strcmp(name->text, "Name") == 0);
        CHECK(number != NULL && number->kind == QW_SHEET_VALUE_NUMBER &&
              number->number == 42);
        CHECK(flag != NULL && flag->kind == QW_SHEET_VALUE_BOOLEAN &&
              flag->boolean == 1);
        CHECK(date != NULL && date->kind == QW_SHEET_VALUE_DATE &&
              date->text != NULL && strcmp(date->text, "2023-03-15") == 0);
        CHECK(formula != NULL && formula->formula != NULL &&
              strcmp(formula->formula, "of:=SUM([.B2:.B3])") == 0);
        CHECK(merged != NULL && merged->column_span == 2);
        CHECK(data->merge_count == 1);
        if (data->merge_count == 1) {
            CHECK(data->merges[0].first_row == 2);
            CHECK(data->merges[0].last_row == 2);
            CHECK(data->merges[0].first_column == 2);
            CHECK(data->merges[0].last_column == 3);
        }
        {
            const QwSheetCell *second_cell = find_cell(second, 0, 0);
            CHECK(second_cell != NULL && second_cell->text != NULL &&
                  strcmp(second_cell->text, "Second sheet") == 0);
        }
    }
    {
        const QwMetadata *metadata = qw_document_metadata(document);
        CHECK(metadata->title != NULL &&
              strcmp(metadata->title, "ODS Sheet") == 0);
        CHECK(metadata->author != NULL &&
              strcmp(metadata->author, "Quirewise Cells") == 0);
        CHECK(metadata->keywords != NULL &&
              strcmp(metadata->keywords, "ods, sheet") == 0);
    }
    {
        const QwProvenance *provenance = qw_document_provenance(document);
        CHECK(provenance->reader_id != NULL &&
              strcmp(provenance->reader_id, "ods") == 0);
    }
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_ods_convert(void) {
    QwConvertOptions options;
    QwBuffer output;
    QwSink sink;
    QwSource source;
    int status;

    qw_convert_options_init(&options);
    options.format_hint = "ods";
    qw_buffer_init(&output);
    CHECK(qw_sink_memory(&output, &sink) == QW_STATUS_OK);
    CHECK(qw_source_memory(qw_ods_fixture_simple, qw_ods_fixture_simple_size,
                           &source) == QW_STATUS_OK);
    status = qw_convert(&source, "txt", &options, &sink, NULL);
    qw_source_close(&source);
    CHECK(qw_sink_close(&sink) == QW_STATUS_OK);
    CHECK(status == QW_STATUS_OK);
    if (output.data != NULL) {
        CHECK(strstr((const char *)output.data, "Item") != NULL);
        CHECK(strstr((const char *)output.data, "Count") != NULL);
        CHECK(strstr((const char *)output.data, "Apples") != NULL);
    }
    qw_buffer_free(&output);
}

static void check_ods_errors(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    int status = 0;

    document = read_ods(qw_ods_fixture_missing_content,
                        qw_ods_fixture_missing_content_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL &&
          strcmp(qw_report_error(report)->code, "office/not_ods") == 0);
    qw_document_free(document);
    qw_report_reset(report);

    document = read_ods(qw_ods_fixture_wrong_mimetype,
                        qw_ods_fixture_wrong_mimetype_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL &&
          strcmp(qw_report_error(report)->code, "office/not_ods") == 0);
    qw_document_free(document);
    qw_report_reset(report);

    document = read_ods(qw_ods_fixture_broken_xml,
                        qw_ods_fixture_broken_xml_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL);
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_ods_determinism(void) {
    QwDocument *first;
    QwDocument *second;
    QwBuffer first_json;
    QwBuffer second_json;
    int status = 0;

    first = read_ods(qw_ods_fixture_basic, qw_ods_fixture_basic_size, NULL,
                     &status);
    CHECK(status == QW_STATUS_OK);
    second = read_ods(qw_ods_fixture_basic, qw_ods_fixture_basic_size, NULL,
                      &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(first != NULL && second != NULL);
    if (first != NULL && second != NULL) {
        qw_buffer_init(&first_json);
        qw_buffer_init(&second_json);
        CHECK(qw_document_serialize(first, QW_IR_FORMAT_JSON, &first_json) ==
              QW_STATUS_OK);
        CHECK(qw_document_serialize(second, QW_IR_FORMAT_JSON, &second_json) ==
              QW_STATUS_OK);
        CHECK(first_json.size == second_json.size);
        CHECK(first_json.size > 0 &&
              memcmp(first_json.data, second_json.data, first_json.size) == 0);
        qw_buffer_free(&first_json);
        qw_buffer_free(&second_json);
    }
    qw_document_free(first);
    qw_document_free(second);
}

static QwDocument *read_odp(const unsigned char *data, size_t size,
                            QwReport *report, int *status_out) {
    return read_format(data, size, "odp", report, status_out);
}

static void check_odp_basic(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    const QwPresentationView *presentation;
    const QwFixedView *fixed;
    int status = 0;

    document = read_odp(qw_odp_fixture_basic, qw_odp_fixture_basic_size, report,
                        &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(document != NULL);
    if (document == NULL) {
        qw_report_destroy(report);
        return;
    }
    presentation = qw_document_presentation(document);
    fixed = qw_document_fixed(document);
    CHECK(presentation != NULL && presentation->slide_count == 2);
    CHECK(fixed != NULL && fixed->page_count == 2);
    if (fixed != NULL && fixed->page_count == 2) {
        CHECK(fixed->pages[0].width > 793.0 && fixed->pages[0].width < 794.0);
        CHECK(fixed->pages[0].height > 595.0 && fixed->pages[0].height < 596.0);
        CHECK(fixed->pages[0].block_count >= 3);
    }
    if (presentation != NULL && presentation->slide_count == 2) {
        const QwSlide *slide = &presentation->slides[0];
        const QwShape *title = find_shape(slide, QW_SHAPE_TEXT, "ODP Deck");
        const QwShape *body = find_shape(slide, QW_SHAPE_TEXT, "First bullet");
        const QwShape *image = find_shape(slide, QW_SHAPE_IMAGE, NULL);
        CHECK(slide->width > 793.0 && slide->width < 794.0);
        CHECK(slide->height > 595.0 && slide->height < 596.0);
        CHECK(slide->shape_count == 3);
        CHECK(title != NULL);
        if (title != NULL) {
            CHECK(title->has_bbox == 1);
            CHECK(title->bbox.x0 > 50 && title->bbox.x0 < 60);
            CHECK(title->bbox.y0 > 25 && title->bbox.y0 < 35);
        }
        CHECK(body != NULL);
        if (body != NULL) {
            size_t i;
            int bold = 0;
            int italic = 0;
            for (i = 0; i < body->run_count; i++) {
                if (body->runs[i].style.flags & QW_STYLE_BOLD) {
                    bold = 1;
                }
                if (body->runs[i].style.flags & QW_STYLE_ITALIC) {
                    italic = 1;
                }
            }
            CHECK(bold);
            CHECK(italic);
        }
        CHECK(image != NULL);
        if (image != NULL) {
            CHECK(image->image.href != NULL &&
                  strcmp(image->image.href, "Pictures/image1.png") == 0);
            CHECK(image->image.data != NULL && image->image.size > 0u);
            CHECK(image->image.alt != NULL &&
                  strstr(image->image.alt, "blue square") != NULL);
        }
        CHECK(find_shape(&presentation->slides[1], QW_SHAPE_TEXT,
                         "Second Slide") != NULL);
    }
    {
        const QwMetadata *metadata = qw_document_metadata(document);
        CHECK(metadata->title != NULL &&
              strcmp(metadata->title, "ODP Deck") == 0);
        CHECK(metadata->author != NULL &&
              strcmp(metadata->author, "Quirewise Slides") == 0);
        CHECK(metadata->keywords != NULL &&
              strcmp(metadata->keywords, "odp, slides") == 0);
    }
    {
        const QwProvenance *provenance = qw_document_provenance(document);
        CHECK(provenance->reader_id != NULL &&
              strcmp(provenance->reader_id, "odp") == 0);
    }
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_odp_convert(void) {
    QwConvertOptions options;
    QwBuffer output;
    QwSink sink;
    QwSource source;
    int status;

    qw_convert_options_init(&options);
    options.format_hint = "odp";
    qw_buffer_init(&output);
    CHECK(qw_sink_memory(&output, &sink) == QW_STATUS_OK);
    CHECK(qw_source_memory(qw_odp_fixture_simple, qw_odp_fixture_simple_size,
                           &source) == QW_STATUS_OK);
    status = qw_convert(&source, "txt", &options, &sink, NULL);
    qw_source_close(&source);
    CHECK(qw_sink_close(&sink) == QW_STATUS_OK);
    CHECK(status == QW_STATUS_OK);
    if (output.data != NULL) {
        CHECK(strstr((const char *)output.data, "Simple ODP") != NULL);
        CHECK(strstr((const char *)output.data, "First paragraph.") != NULL);
        CHECK(strstr((const char *)output.data, "Second paragraph.") != NULL);
    }
    qw_buffer_free(&output);
}

static void check_odp_errors(void) {
    QwReport *report = qw_report_create();
    QwDocument *document;
    int status = 0;

    document = read_odp(qw_odp_fixture_missing_content,
                        qw_odp_fixture_missing_content_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL &&
          strcmp(qw_report_error(report)->code, "office/not_odp") == 0);
    qw_document_free(document);
    qw_report_reset(report);

    document = read_odp(qw_odp_fixture_broken_xml,
                        qw_odp_fixture_broken_xml_size, report, &status);
    CHECK(status == QW_STATUS_ERR_FORMAT);
    CHECK(document == NULL);
    CHECK(qw_report_error(report) != NULL);
    qw_document_free(document);
    qw_report_destroy(report);
}

static void check_odp_determinism(void) {
    QwDocument *first;
    QwDocument *second;
    QwBuffer first_json;
    QwBuffer second_json;
    int status = 0;

    first = read_odp(qw_odp_fixture_basic, qw_odp_fixture_basic_size, NULL,
                     &status);
    CHECK(status == QW_STATUS_OK);
    second = read_odp(qw_odp_fixture_basic, qw_odp_fixture_basic_size, NULL,
                      &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(first != NULL && second != NULL);
    if (first != NULL && second != NULL) {
        qw_buffer_init(&first_json);
        qw_buffer_init(&second_json);
        CHECK(qw_document_serialize(first, QW_IR_FORMAT_JSON, &first_json) ==
              QW_STATUS_OK);
        CHECK(qw_document_serialize(second, QW_IR_FORMAT_JSON, &second_json) ==
              QW_STATUS_OK);
        CHECK(first_json.size == second_json.size);
        CHECK(first_json.size > 0 &&
              memcmp(first_json.data, second_json.data, first_json.size) == 0);
        qw_buffer_free(&first_json);
        qw_buffer_free(&second_json);
    }
    qw_document_free(first);
    qw_document_free(second);
}

int main(void) {
    check_registry();
    check_basic();
    check_simple();
    check_odt_basic();
    check_odt_simple_and_convert();
    check_odt_errors();
    check_odt_determinism();
    check_pptx_basic();
    check_pptx_convert();
    check_pptx_errors();
    check_pptx_determinism();
    check_xlsx_caches();
    check_xlsx_basic();
    check_xlsx_convert();
    check_xlsx_errors();
    check_xlsx_determinism();
    check_ods_basic();
    check_ods_convert();
    check_ods_errors();
    check_ods_determinism();
    check_odp_basic();
    check_odp_convert();
    check_odp_errors();
    check_odp_determinism();
    check_convert();
    check_errors();
    check_determinism();
    check_garbage();
    if (g_failures != 0) {
        fprintf(stderr, "%d office check(s) failed\n", g_failures);
        return 1;
    }
    printf("quirewise_office: all checks passed\n");
    return 0;
}
