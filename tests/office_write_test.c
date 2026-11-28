/* DOCX writer round-trip test over a hand-built Flow document. */

#include <stdio.h>
#include <string.h>

#include "quirewise/core/core.h"
#include "quirewise/office/office.h"

static int g_failures;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            g_failures++;                                                       \
        }                                                                       \
    } while (0)

static const unsigned char PNG[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A,
                                     '\n'};

static QwRun *add_run(QwDocumentBuilder *builder, QwBlock *block,
                      const char *text) {
    QwRun *run = qw_block_add_run(block);
    if (run != NULL) {
        run->text = qw_arena_strdup(qw_document_builder_arena(builder), text);
    }
    return run;
}

static QwDocument *build_document(void) {
    QwError error;
    QwDocumentBuilder *builder;
    QwDocument *document = NULL;
    QwMetadata *metadata;
    QwSection *section;
    QwBlock *block;
    QwRun *run;
    QwImage image;

    qw_error_clear(&error);
    builder = qw_document_builder_create(&error);
    if (builder == NULL) {
        return NULL;
    }
    qw_document_builder_set_fingerprint(builder, "sha256:source",
                                        "sha256:options");
    qw_document_builder_set_source(builder, "docx", 2048, "test.docx");
    qw_document_builder_set_provenance(builder, "docx", "1", "sha256:options",
                                       0.9, 1);
    metadata = qw_document_builder_metadata(builder);
    metadata->title = qw_arena_strdup(qw_document_builder_arena(builder),
                                      "Writer Report");
    metadata->author = qw_arena_strdup(qw_document_builder_arena(builder),
                                       "Tester");
    metadata->subject = qw_arena_strdup(qw_document_builder_arena(builder),
                                        "Writer subject");
    metadata->keywords = qw_arena_strdup(qw_document_builder_arena(builder),
                                         "docx, writer");
    metadata->language = qw_arena_strdup(qw_document_builder_arena(builder),
                                         "en");

    section = qw_builder_add_flow_section(builder);
    block = qw_flow_section_add_block(section, QW_BLOCK_HEADING);
    block->heading_level = 1;
    add_run(builder, block, "Writer Report");

    block = qw_flow_section_add_block(section, QW_BLOCK_PARAGRAPH);
    add_run(builder, block, "Plain ");
    run = add_run(builder, block, "bold");
    run->style.flags = QW_STYLE_BOLD;
    add_run(builder, block, " ");
    run = add_run(builder, block, "italic");
    run->style.flags = QW_STYLE_ITALIC;
    add_run(builder, block, " ");
    run = add_run(builder, block, "link");
    run->href = qw_arena_strdup(qw_document_builder_arena(builder),
                                "https://quirewise.example/docx");

    block = qw_flow_section_add_block(section, QW_BLOCK_LIST);
    block->list.kind = QW_LIST_UNORDERED;
    block->list.level = 1;
    add_run(builder, block, "Item one");

    block = qw_flow_section_add_block(section, QW_BLOCK_LIST);
    block->list.kind = QW_LIST_ORDERED;
    block->list.level = 2;
    block->list.ordinal = 1;
    add_run(builder, block, "Nested item");

    block = qw_flow_section_add_block(section, QW_BLOCK_TABLE);
    CHECK(qw_block_init_table(block, 2, 2, 1) == QW_STATUS_OK);
    qw_table_cell(block, 0, 0)->text =
        qw_arena_strdup(qw_document_builder_arena(builder), "A");
    qw_table_cell(block, 0, 1)->text =
        qw_arena_strdup(qw_document_builder_arena(builder), "B");
    qw_table_cell(block, 1, 0)->text =
        qw_arena_strdup(qw_document_builder_arena(builder), "1");
    qw_table_cell(block, 1, 1)->text =
        qw_arena_strdup(qw_document_builder_arena(builder), "2");

    block = qw_flow_section_add_block(section, QW_BLOCK_CODE);
    block->language =
        qw_arena_strdup(qw_document_builder_arena(builder), "c");
    add_run(builder, block, "int main(void);");

    block = qw_flow_section_add_block(section, QW_BLOCK_FIGURE);
    memset(&image, 0, sizeof(image));
    image.href = qw_arena_strdup(qw_document_builder_arena(builder),
                                 "media/image1.png");
    image.alt = qw_arena_strdup(qw_document_builder_arena(builder), "Pic");
    image.media_type =
        qw_arena_strdup(qw_document_builder_arena(builder), "image/png");
    image.data = PNG;
    image.size = sizeof(PNG);
    image.pixel_width = 2;
    image.pixel_height = 2;
    CHECK(qw_block_set_figure(block, &image, "Caption") == QW_STATUS_OK);

    block = qw_flow_section_add_block(section, QW_BLOCK_PAGE_BREAK);
    block = qw_flow_section_add_block(section, QW_BLOCK_PARAGRAPH);
    add_run(builder, block, "After the break.");

    document = qw_document_builder_finish(builder, &error);
    return document;
}

static QwBuffer write_docx(const QwDocument *document, int *status_out) {
    QwBuffer output;
    QwSink sink;
    QwWriteOptions options;
    int status;
    qw_buffer_init(&output);
    qw_write_options_init(&options);
    if (qw_sink_memory(&output, &sink) != QW_STATUS_OK) {
        status = QW_STATUS_ERR_IO;
    } else {
        status = qw_write(document, "docx", &options, &sink, NULL);
        qw_sink_close(&sink);
    }
    if (status_out != NULL) {
        *status_out = status;
    }
    return output;
}

static QwDocument *read_docx(const QwBuffer *input, int *status_out) {
    QwReadOptions options;
    QwSource source;
    QwDocument *document = NULL;
    int status;
    qw_read_options_init(&options);
    options.format_hint = "docx";
    if (qw_source_memory(input->data, input->size, &source) != QW_STATUS_OK) {
        return NULL;
    }
    status = qw_read(&source, &options, &document, NULL);
    qw_source_close(&source);
    if (status_out != NULL) {
        *status_out = status;
    }
    return document;
}

static void check_roundtrip(const QwDocument *original) {
    QwBuffer first;
    QwBuffer second;
    QwDocument *parsed;
    int status = 0;
    const QwSection *section;

    first = write_docx(original, &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(first.size > 0);
    second = write_docx(original, &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(first.size == second.size);
    CHECK(first.size == 0 || memcmp(first.data, second.data, first.size) == 0);

    parsed = read_docx(&first, &status);
    CHECK(status == QW_STATUS_OK);
    CHECK(parsed != NULL);
    if (parsed != NULL) {
        section = qw_document_flow(parsed) != NULL
                      ? &qw_document_flow(parsed)->sections[0]
                      : NULL;
        CHECK(section != NULL);
        if (section != NULL) {
            size_t i;
            int found_heading = 0;
            int found_bold = 0;
            int found_italic = 0;
            int found_link = 0;
            int found_lists = 0;
            int found_table = 0;
            int found_figure = 0;
            int found_break = 0;
            for (i = 0; i < section->block_count; i++) {
                const QwBlock *block = &section->blocks[i];
                size_t r;
                if (block->kind == QW_BLOCK_HEADING &&
                    block->heading_level == 1 && block->run_count > 0 &&
                    strcmp(block->runs[0].text, "Writer Report") == 0) {
                    found_heading = 1;
                }
                if (block->kind == QW_BLOCK_PARAGRAPH) {
                    for (r = 0; r < block->run_count; r++) {
                        const QwRun *run = &block->runs[r];
                        if (run->text != NULL &&
                            strcmp(run->text, "bold") == 0 &&
                            (run->style.flags & QW_STYLE_BOLD)) {
                            found_bold = 1;
                        }
                        if (run->text != NULL &&
                            strcmp(run->text, "italic") == 0 &&
                            (run->style.flags & QW_STYLE_ITALIC)) {
                            found_italic = 1;
                        }
                        if (run->text != NULL &&
                            strcmp(run->text, "link") == 0 &&
                            run->href != NULL &&
                            strcmp(run->href,
                                   "https://quirewise.example/docx") == 0) {
                            found_link = 1;
                        }
                    }
                }
                if (block->kind == QW_BLOCK_LIST && block->run_count > 0) {
                    if (strcmp(block->runs[0].text, "Item one") == 0) {
                        found_lists |= 1;
                    }
                    if (strcmp(block->runs[0].text, "Nested item") == 0) {
                        found_lists |= 2;
                    }
                }
                if (block->kind == QW_BLOCK_TABLE &&
                    block->table.row_count == 2 &&
                    block->table.column_count == 2) {
                    const QwCell *a = qw_table_cell((QwBlock *)block, 0, 0);
                    const QwCell *two = qw_table_cell((QwBlock *)block, 1, 1);
                    if (a != NULL && a->text != NULL &&
                        strcmp(a->text, "A") == 0 && two != NULL &&
                        two->text != NULL && strcmp(two->text, "2") == 0) {
                        found_table = 1;
                    }
                }
                if (block->kind == QW_BLOCK_FIGURE &&
                    block->figure.image.href != NULL &&
                    strstr(block->figure.image.href, "image1.png") != NULL) {
                    found_figure = 1;
                }
                if (block->kind == QW_BLOCK_PAGE_BREAK) {
                    found_break = 1;
                }
            }
            CHECK(found_heading);
            CHECK(found_bold);
            CHECK(found_italic);
            CHECK(found_link);
            CHECK(found_lists == 3);
            CHECK(found_table);
            CHECK(found_figure);
            CHECK(found_break);
        }
        {
            const QwMetadata *metadata = qw_document_metadata(parsed);
            CHECK(metadata->title != NULL &&
                  strcmp(metadata->title, "Writer Report") == 0);
            CHECK(metadata->author != NULL &&
                  strcmp(metadata->author, "Tester") == 0);
            CHECK(metadata->subject != NULL &&
                  strcmp(metadata->subject, "Writer subject") == 0);
            CHECK(metadata->keywords != NULL &&
                  strcmp(metadata->keywords, "docx, writer") == 0);
            CHECK(metadata->language != NULL &&
                  strcmp(metadata->language, "en") == 0);
        }
        qw_document_free(parsed);
    }
    qw_buffer_free(&first);
    qw_buffer_free(&second);
}

int main(void) {
    QwError error;
    QwDocument *document;

    qw_error_clear(&error);
    CHECK(quirewise_office_register_all(&error) == QW_STATUS_OK);
    document = build_document();
    CHECK(document != NULL);
    if (document != NULL) {
        check_roundtrip(document);
        qw_document_free(document);
    }
    if (g_failures != 0) {
        fprintf(stderr, "%d docx writer check(s) failed\n", g_failures);
        return 1;
    }
    printf("quirewise_office_write: all checks passed\n");
    return 0;
}
