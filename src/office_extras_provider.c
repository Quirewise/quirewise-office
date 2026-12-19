#include <stdio.h>
#include <string.h>

#include "quirewise/core/core.h"
#include "quirewise/office_extras/office_extras.h"

#include "office_extras_reader.h"

static const char *const qw_office_extra_formats[] = {"eml", "hwpx"};
static const QwExtension qw_office_extra_extensions[] = {
    {".eml", "eml"}, {".hwpx", "hwpx"}};

static const char *qw_office_extra_basename(const char *path) {
    const char *slash;
    const char *backslash;
    const char *base;
    if (path == NULL) {
        return "office";
    }
    slash = strrchr(path, '/');
    backslash = strrchr(path, '\\');
    base = path;
    if (slash != NULL && slash + 1 > base) {
        base = slash + 1;
    }
    if (backslash != NULL && backslash + 1 > base) {
        base = backslash + 1;
    }
    return base[0] != '\0' ? base : "office";
}

static int qw_office_extra_status_to_core(int legacy, QwReport *report,
                                          const char *code) {
    QwStatus status;
    switch (legacy) {
    case QWOFFICE_EXTRAS_READER_INVALID_ARGUMENT:
        status = QW_STATUS_ERR_INVALID_ARGUMENT;
        break;
    case QWOFFICE_EXTRAS_READER_OUT_OF_MEMORY:
        status = QW_STATUS_ERR_OUT_OF_MEMORY;
        break;
    case QWOFFICE_EXTRAS_READER_FORMAT:
        status = QW_STATUS_ERR_FORMAT;
        break;
    case QWOFFICE_EXTRAS_READER_UNSUPPORTED:
        status = QW_STATUS_ERR_UNSUPPORTED;
        break;
    case QWOFFICE_EXTRAS_READER_DECODE:
        status = QW_STATUS_ERR_DECODE;
        break;
    case QWOFFICE_EXTRAS_READER_RESOURCE_LIMIT:
        status = QW_STATUS_ERR_RESOURCE_LIMIT;
        break;
    default:
        status = QW_STATUS_ERR_INTERNAL;
        break;
    }
    if (report != NULL) {
        qw_report_add_error(report, status, code,
                            "the legacy office extractor rejected the input");
    }
    return status;
}

static int qw_office_extra_read(const QwProvider *provider, QwSource *source,
                                const QwReadOptions *options,
                                QwDocumentBuilder *builder, QwReport *report) {
    QwBuffer raw;
    QwLimits limits;
    QwError error;
    QwOfficeExtrasReaderResult extra;
    QwArena *arena;
    QwSection *section;
    QwBlock *block;
    QwRun *run;
    QwMetadata *metadata;
    char *text;
    const char *format;
    const char *path;
    int status;

    (void)provider;
    if (options != NULL && options->has_page_range) {
        if (report != NULL) {
            qw_report_add_error(report, QW_STATUS_ERR_UNSUPPORTED,
                                "office_extras/page_range_unsupported",
                                "the extracted message/package has no page model");
        }
        return QW_STATUS_ERR_UNSUPPORTED;
    }
    format = options != NULL && options->format_hint != NULL
                 ? options->format_hint
                 : "eml";
    path = options != NULL ? options->source_path : NULL;
    qw_limits_init(&limits);
    if (options != NULL) {
        limits = options->limits;
    }
    qw_limits_apply_defaults(&limits);
    qw_buffer_init(&raw);
    qw_error_clear(&error);
    status = qw_source_read_all(source, &raw, &limits, &error);
    if (status != QW_STATUS_OK) {
        if (report != NULL) {
            qw_report_set_error(report, &error);
        }
        qw_buffer_free(&raw);
        return status;
    }
    memset(&extra, 0, sizeof(extra));
    status = qwoffice_extras_reader_extract(raw.data, raw.size, format, &extra);
    if (status != QWOFFICE_EXTRAS_READER_OK) {
        qw_buffer_free(&raw);
        return qw_office_extra_status_to_core(status, report,
                                              "office_extras/extract_failed");
    }
    status = qw_document_builder_set_source(builder, format, raw.size, path);
    if (status == QW_STATUS_OK) {
        status = qw_document_builder_enable_view(builder, QW_VIEW_FLOW);
    }
    if (status != QW_STATUS_OK) {
        qwoffice_extras_reader_result_free(&extra);
        qw_buffer_free(&raw);
        return status;
    }
    arena = qw_document_builder_arena(builder);
    metadata = qw_document_builder_metadata(builder);
    if (metadata != NULL) {
        metadata->title = qw_arena_strdup(arena, qw_office_extra_basename(path));
    }
    section = qw_builder_add_flow_section(builder);
    block = section != NULL ? qw_flow_section_add_block(section, QW_BLOCK_CODE)
                            : NULL;
    run = block != NULL ? qw_block_add_run(block) : NULL;
    text = (char *)qw_arena_alloc(arena, extra.html_size + 1u, 1);
    if (section == NULL || block == NULL || run == NULL || text == NULL) {
        qwoffice_extras_reader_result_free(&extra);
        qw_buffer_free(&raw);
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    memcpy(text, extra.html, extra.html_size);
    text[extra.html_size] = '\0';
    block->language = qw_arena_strdup(arena, "html");
    run->text = text;
    if (strcmp(format, "eml") == 0 && extra.attachments > 0u) {
        (void)qw_document_builder_add_warning(
            builder, "office_extras/attachments_omitted",
            "email attachments are not embedded in the Flow projection", NULL);
    }
    if (strcmp(format, "hwpx") == 0 && extra.omitted_objects > 0u) {
        (void)qw_document_builder_add_loss(
            builder, QW_FEATURE_IMAGE, QW_LOSS_CONTENT,
            "unsupported HWPX objects were omitted by the reader");
    }
    (void)qw_document_builder_add_warning(
        builder, "office_extras/raw_html",
        "the extracted HTML is preserved as a code block", NULL);
    if (report != NULL) {
        QwMetrics *metrics = qw_report_metrics(report);
        metrics->bytes_read = raw.size;
        metrics->blocks = 1u;
    }
    qwoffice_extras_reader_result_free(&extra);
    qw_buffer_free(&raw);
    return QW_STATUS_OK;
}

static const QwProvider qw_office_extra_provider_descriptor = {
    "office-extras",
    "1",
    qw_office_extra_formats,
    sizeof(qw_office_extra_formats) / sizeof(qw_office_extra_formats[0]),
    qw_office_extra_extensions,
    sizeof(qw_office_extra_extensions) / sizeof(qw_office_extra_extensions[0]),
    {QW_VIEW_MASK(QW_VIEW_FLOW), QW_TIER_T2, QW_QUALITY_C, 0,
     qw_office_extra_read},
    {NULL, 0, QW_VIEW_MASK(QW_VIEW_FLOW), QW_VIEW_MASK(QW_VIEW_FLOW), 0,
     QW_TIER_T3, QW_QUALITY_C, NULL},
    {0, 0, 0, 0, 0, 0, 0},
    {"corpus/quirewise-office/office-extras@1.0", NULL, 0, "reports/quirewise-office/office-extras.json"},
    NULL,
    0};

const QwProvider *quirewise_office_extras_provider(void) {
    return &qw_office_extra_provider_descriptor;
}

QwStatus quirewise_office_extras_register(QwError *error) {
    return qw_registry_register(&qw_office_extra_provider_descriptor, error);
}

