#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "quirewise/office/office.h"
#include "office_internal.h"
#include "quirewise/core/zip_write.h"

/*
 * DOCX writer: projects the Flow view to a minimal but valid WordprocessingML
 * package. Parts are generated deterministically (fixed part order, fixed ZIP
 * timestamps, no generator/timestamp attributes) and stored without compression,
 * so two writes of the same IR are byte-identical.
 *
 * Coverage: headings (Heading1..6), paragraphs, nested lists (numbering.xml),
 * tables (tblHeader/gridSpan), inline bold/italic/underline/strike/sub/sup/code,
 * hyperlinks, images (embedded when the IR carries bytes), block quotes, rules
 * and page breaks, plus core/extended properties from the IR metadata.
 */

#define QW_DW_W_NS "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
#define QW_DW_R_NS "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
#define QW_DW_WP_NS "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing"
#define QW_DW_A_NS "http://schemas.openxmlformats.org/drawingml/2006/main"
#define QW_DW_PIC_NS "http://schemas.openxmlformats.org/drawingml/2006/picture"

typedef struct QwDocxWriteRel {
    char *id;
    char *type;
    char *target;
    int external;
} QwDocxWriteRel;

typedef struct QwDocxWriteImage {
    char *name;
    const unsigned char *data;
    size_t size;
    char *media_type;
} QwDocxWriteImage;

typedef struct QwDocxWriter {
    QwArena *arena;
    QwReport *report;
    QwBuffer document;
    QwDocxWriteRel *rels;
    size_t rel_count;
    QwDocxWriteImage *images;
    size_t image_count;
    size_t drawing_id;
} QwDocxWriter;

/* -------------------------------------------------------------- output --- */

static int qw_dw_put(QwDocxWriter *writer, const char *text) {
    return qw_buffer_append(&writer->document, text, strlen(text));
}

static int qw_dw_printf(QwDocxWriter *writer, const char *format, ...) {
    char buffer[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    return qw_dw_put(writer, buffer);
}

static int qw_dw_escape(QwDocxWriter *writer, const char *text) {
    const char *cursor;
    if (text == NULL) {
        return QW_STATUS_OK;
    }
    for (cursor = text; *cursor != '\0'; cursor++) {
        const char *replacement = NULL;
        switch (*cursor) {
        case '&': replacement = "&amp;"; break;
        case '<': replacement = "&lt;"; break;
        case '>': replacement = "&gt;"; break;
        case '"': replacement = "&quot;"; break;
        default: break;
        }
        if (replacement != NULL) {
            if (qw_dw_put(writer, replacement) != QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
        } else if (qw_buffer_append(&writer->document, cursor, 1) !=
                   QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    return QW_STATUS_OK;
}

static int qw_dw_append_escaped(QwBuffer *buffer, const char *text) {
    const char *cursor;
    if (text == NULL) {
        return QW_STATUS_OK;
    }
    for (cursor = text; *cursor != '\0'; cursor++) {
        const char *replacement = NULL;
        switch (*cursor) {
        case '&': replacement = "&amp;"; break;
        case '<': replacement = "&lt;"; break;
        case '>': replacement = "&gt;"; break;
        case '"': replacement = "&quot;"; break;
        default: break;
        }
        if (replacement != NULL) {
            if (qw_buffer_append(buffer, replacement, strlen(replacement)) !=
                QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
        } else if (qw_buffer_append(buffer, cursor, 1) != QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    return QW_STATUS_OK;
}

/* --------------------------------------------------------------- rels --- */

static char *qw_dw_add_rel(QwDocxWriter *writer, const char *type,
                           const char *target, int external) {
    QwDocxWriteRel *grown = (QwDocxWriteRel *)qw_arena_alloc(
        writer->arena, (writer->rel_count + 1u) * sizeof(QwDocxWriteRel),
        sizeof(void *));
    char id[32];
    if (grown == NULL) {
        return NULL;
    }
    if (writer->rels != NULL && writer->rel_count > 0) {
        memcpy(grown, writer->rels,
               writer->rel_count * sizeof(QwDocxWriteRel));
    }
    snprintf(id, sizeof(id), "rId%lu", (unsigned long)(writer->rel_count + 1u));
    grown[writer->rel_count].id = qw_arena_strdup(writer->arena, id);
    grown[writer->rel_count].type = qw_arena_strdup(writer->arena, type);
    grown[writer->rel_count].target = qw_arena_strdup(writer->arena, target);
    grown[writer->rel_count].external = external;
    writer->rels = grown;
    writer->rel_count++;
    return grown[writer->rel_count - 1u].id;
}

static char *qw_dw_add_image(QwDocxWriter *writer, const QwImage *image) {
    QwDocxWriteImage *grown;
    const char *media_type =
        image->media_type != NULL ? image->media_type : "image/png";
    const char *ext = "png";
    char name[64];
    if (strcmp(media_type, "image/jpeg") == 0 ||
        strcmp(media_type, "image/jpg") == 0) {
        ext = "jpg";
    } else if (strcmp(media_type, "image/gif") == 0) {
        ext = "gif";
    }
    grown = (QwDocxWriteImage *)qw_arena_alloc(
        writer->arena, (writer->image_count + 1u) * sizeof(QwDocxWriteImage),
        sizeof(void *));
    if (grown == NULL) {
        return NULL;
    }
    if (writer->images != NULL && writer->image_count > 0) {
        memcpy(grown, writer->images,
               writer->image_count * sizeof(QwDocxWriteImage));
    }
    snprintf(name, sizeof(name), "image%lu.%s",
             (unsigned long)(writer->image_count + 1u), ext);
    grown[writer->image_count].name = qw_arena_strdup(writer->arena, name);
    grown[writer->image_count].data = image->data;
    grown[writer->image_count].size = image->size;
    grown[writer->image_count].media_type =
        qw_arena_strdup(writer->arena, media_type);
    writer->images = grown;
    writer->image_count++;
    return grown[writer->image_count - 1u].name;
}

/* ---------------------------------------------------------------- runs --- */

static int qw_dw_run_properties(QwDocxWriter *writer, const QwRun *run) {
    uint32_t flags = run->style.flags;
    uint32_t rgb = run->style.color & 0x00FFFFFFu;
    if (flags == 0 && run->style.font_size <= 0 && rgb == 0) {
        return QW_STATUS_OK;
    }
    if (qw_dw_put(writer, "<w:rPr>") != QW_STATUS_OK) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    if (flags & QW_STYLE_CODE) {
        if (qw_dw_put(writer,
                      "<w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\"/>") !=
            QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    if (flags & QW_STYLE_BOLD) {
        if (qw_dw_put(writer, "<w:b/>") != QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    if (flags & QW_STYLE_ITALIC) {
        if (qw_dw_put(writer, "<w:i/>") != QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    if (flags & QW_STYLE_UNDERLINE) {
        if (qw_dw_put(writer, "<w:u w:val=\"single\"/>") != QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    if (flags & QW_STYLE_STRIKETHROUGH) {
        if (qw_dw_put(writer, "<w:strike/>") != QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    if (flags & QW_STYLE_SUPERSCRIPT) {
        if (qw_dw_put(writer, "<w:vertAlign w:val=\"superscript\"/>") !=
            QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    if (flags & QW_STYLE_SUBSCRIPT) {
        if (qw_dw_put(writer, "<w:vertAlign w:val=\"subscript\"/>") !=
            QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    if (run->style.font_size > 0) {
        if (qw_dw_printf(writer, "<w:sz w:val=\"%d\"/>",
                         (int)(run->style.font_size * 2.0 + 0.5)) !=
            QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    if (rgb != 0) {
        if (qw_dw_printf(writer, "<w:color w:val=\"%06X\"/>", (unsigned)rgb) !=
            QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    return qw_dw_put(writer, "</w:rPr>");
}

static int qw_dw_run_text(QwDocxWriter *writer, const char *text) {
    const char *cursor;
    if (text == NULL) {
        return QW_STATUS_OK;
    }
    cursor = text;
    while (*cursor != '\0') {
        if (*cursor == '\n') {
            if (qw_dw_put(writer, "<w:br/>") != QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            cursor++;
            continue;
        }
        if (*cursor == '\t') {
            if (qw_dw_put(writer, "<w:tab/>") != QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            cursor++;
            continue;
        }
        {
            const char *end = cursor;
            while (*end != '\0' && *end != '\n' && *end != '\t') {
                end++;
            }
            if (qw_dw_put(writer, "<w:t xml:space=\"preserve\">") !=
                QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            {
                char buffer[1024];
                size_t length = (size_t)(end - cursor);
                if (length >= sizeof(buffer)) {
                    length = sizeof(buffer) - 1u;
                }
                memcpy(buffer, cursor, length);
                buffer[length] = '\0';
                if (qw_dw_escape(writer, buffer) != QW_STATUS_OK) {
                    return QW_STATUS_ERR_OUT_OF_MEMORY;
                }
            }
            if (qw_dw_put(writer, "</w:t>") != QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            cursor = end;
        }
    }
    return QW_STATUS_OK;
}

static int qw_dw_single_run(QwDocxWriter *writer, const QwRun *run) {
    if (qw_dw_put(writer, "<w:r>") != QW_STATUS_OK ||
        qw_dw_run_properties(writer, run) != QW_STATUS_OK ||
        qw_dw_run_text(writer, run->text) != QW_STATUS_OK ||
        qw_dw_put(writer, "</w:r>") != QW_STATUS_OK) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    return QW_STATUS_OK;
}

static int qw_dw_paragraph_fallback(QwDocxWriter *writer, const QwRun *run) {
    if (qw_dw_put(writer, "<w:p>") != QW_STATUS_OK ||
        qw_dw_single_run(writer, run) != QW_STATUS_OK ||
        qw_dw_put(writer, "</w:p>") != QW_STATUS_OK) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    return QW_STATUS_OK;
}

static int qw_dw_runs(QwDocxWriter *writer, const QwRun *runs, size_t count) {
    size_t i;
    for (i = 0; i < count; i++) {
        const QwRun *run = &runs[i];
        if (run->href != NULL && run->href[0] != '\0') {
            char *id = qw_dw_add_rel(
                writer,
                "http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink",
                run->href, 1);
            if (id == NULL) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            if (qw_dw_printf(writer, "<w:hyperlink r:id=\"%s\">", id) !=
                    QW_STATUS_OK ||
                qw_dw_single_run(writer, run) != QW_STATUS_OK ||
                qw_dw_put(writer, "</w:hyperlink>") != QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
        } else if (qw_dw_single_run(writer, run) != QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    return QW_STATUS_OK;
}

/* --------------------------------------------------------------- lists --- */

static int qw_dw_paragraph_props(QwDocxWriter *writer, const QwBlock *block) {
    if (block->kind == QW_BLOCK_HEADING) {
        int level = block->heading_level;
        if (level < 1) {
            level = 1;
        }
        if (level > 6) {
            level = 6;
        }
        return qw_dw_printf(writer,
                            "<w:pPr><w:pStyle w:val=\"Heading%d\"/></w:pPr>",
                            level);
    }
    if (block->kind == QW_BLOCK_LIST) {
        size_t level = block->list.level > 0 ? block->list.level - 1u : 0;
        unsigned num_id = block->list.kind == QW_LIST_ORDERED ? 2u : 1u;
        if (level > 8) {
            level = 8;
        }
        return qw_dw_printf(
            writer,
            "<w:pPr><w:pStyle w:val=\"ListParagraph\"/>"
            "<w:numPr><w:ilvl w:val=\"%lu\"/><w:numId w:val=\"%u\"/></w:numPr>"
            "</w:pPr>",
            (unsigned long)level, num_id);
    }
    if (block->kind == QW_BLOCK_QUOTE) {
        return qw_dw_put(writer, "<w:pPr><w:pStyle w:val=\"Quote\"/></w:pPr>");
    }
    if (block->kind == QW_BLOCK_CODE) {
        return qw_dw_put(writer,
                         "<w:pPr><w:pStyle w:val=\"CodeBlock\"/></w:pPr>");
    }
    return QW_STATUS_OK;
}

static int qw_dw_paragraph(QwDocxWriter *writer, const QwBlock *block) {
    if (qw_dw_put(writer, "<w:p>") != QW_STATUS_OK ||
        qw_dw_paragraph_props(writer, block) != QW_STATUS_OK ||
        qw_dw_runs(writer, block->runs, block->run_count) != QW_STATUS_OK ||
        qw_dw_put(writer, "</w:p>") != QW_STATUS_OK) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    return QW_STATUS_OK;
}

/* --------------------------------------------------------------- table --- */

static int qw_dw_table(QwDocxWriter *writer, const QwBlock *block) {
    size_t row;
    if (qw_dw_put(writer, "<w:tbl><w:tblPr><w:tblStyle w:val=\"TableGrid\"/>"
                           "<w:tblW w:w=\"0\" w:type=\"auto\"/></w:tblPr>"
                           "<w:tblGrid>") != QW_STATUS_OK) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    for (row = 0; row < block->table.column_count; row++) {
        if (qw_dw_put(writer, "<w:gridCol w:w=\"2400\"/>") != QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    if (qw_dw_put(writer, "</w:tblGrid>") != QW_STATUS_OK) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    for (row = 0; row < block->table.row_count; row++) {
        size_t cell_index;
        size_t emitted_until = 0;
        if (qw_dw_put(writer, "<w:tr>") != QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
        if (block->table.has_header && row == 0) {
            if (qw_dw_put(writer, "<w:trPr><w:tblHeader/></w:trPr>") !=
                QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
        }
        for (cell_index = 0; cell_index < block->table.cell_count;
             cell_index++) {
            const QwCell *cell = &block->table.cells[cell_index];
            size_t column_span = cell->column_span > 0 ? cell->column_span : 1;
            if (cell->row != row || cell->column < emitted_until) {
                continue;
            }
            emitted_until = cell->column + column_span;
            if (qw_dw_put(writer, "<w:tc><w:tcPr>") != QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            if (column_span > 1) {
                if (qw_dw_printf(writer, "<w:gridSpan w:val=\"%lu\"/>",
                                 (unsigned long)column_span) != QW_STATUS_OK) {
                    return QW_STATUS_ERR_OUT_OF_MEMORY;
                }
            }
            if (qw_dw_put(writer, "<w:tcW w:w=\"0\" w:type=\"auto\"/></w:tcPr>"
                                  "<w:p>") != QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            if (cell->run_count > 0) {
                if (qw_dw_runs(writer, cell->runs, cell->run_count) !=
                    QW_STATUS_OK) {
                    return QW_STATUS_ERR_OUT_OF_MEMORY;
                }
            } else if (cell->text != NULL) {
                QwRun run;
                memset(&run, 0, sizeof(run));
                run.text = cell->text;
                if (qw_dw_single_run(writer, &run) != QW_STATUS_OK) {
                    return QW_STATUS_ERR_OUT_OF_MEMORY;
                }
            }
            if (qw_dw_put(writer, "</w:p></w:tc>") != QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
        }
        if (qw_dw_put(writer, "</w:tr>") != QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    return qw_dw_put(writer, "</w:tbl>");
}

/* -------------------------------------------------------------- figure --- */

static int qw_dw_figure(QwDocxWriter *writer, const QwBlock *block) {
    const QwImage *image = &block->figure.image;
    if (image->data == NULL || image->size == 0) {
        QwRun run;
        memset(&run, 0, sizeof(run));
        run.text = image->alt != NULL
                       ? image->alt
                       : (image->href != NULL ? image->href : "image");
        if (writer->report != NULL) {
            qw_report_add_warning(
                writer->report, "office/docx_image_reference",
                "an image without bytes was written as its reference text",
                block->figure.image.href);
        }
        return qw_dw_paragraph_fallback(writer, &run);
    }
    {
        char *name = qw_dw_add_image(writer, image);
        char target[64];
        char *rel;
        double width =
            image->pixel_width > 0 ? (double)image->pixel_width : 96.0;
        double height =
            image->pixel_height > 0 ? (double)image->pixel_height : 96.0;
        long long cx = (long long)(width * 9525.0);
        long long cy = (long long)(height * 9525.0);
        unsigned id = (unsigned)writer->drawing_id++;
        if (name == NULL) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
        snprintf(target, sizeof(target), "media/%s", name);
        rel = qw_dw_add_rel(
            writer,
            "http://schemas.openxmlformats.org/officeDocument/2006/relationships/image",
            target, 0);
        if (rel == NULL) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
        if (qw_dw_put(writer, "<w:p><w:r><w:drawing>"
                              "<wp:inline distT=\"0\" distB=\"0\" distL=\"0\" "
                              "distR=\"0\">") != QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
        if (qw_dw_printf(writer,
                         "<wp:extent cx=\"%lld\" cy=\"%lld\"/>"
                         "<wp:docPr id=\"%u\" name=\"Picture %u\"/>"
                         "<a:graphic><a:graphicData "
                         "uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
                         "<pic:pic><pic:nvPicPr><pic:cNvPr id=\"%u\" name=\"%s\"/>"
                         "<pic:cNvPicPr/></pic:nvPicPr>"
                         "<pic:blipFill><a:blip r:embed=\"%s\"/>"
                         "<a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
                         "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/>"
                         "<a:ext cx=\"%lld\" cy=\"%lld\"/></a:xfrm>"
                         "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom>"
                         "</pic:spPr></pic:pic></a:graphicData></a:graphic>"
                         "</wp:inline></w:drawing></w:r></w:p>",
                         cx, cy, id, id, id, name, rel, cx, cy) !=
            QW_STATUS_OK) {
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
    }
    return QW_STATUS_OK;
}

/* --------------------------------------------------------------- parts --- */

static int qw_dw_append_part(QwZipWriter *zip, const char *name,
                             QwBuffer *buffer) {
    return qw_zip_writer_add(zip, name, buffer->data, buffer->size);
}

static void qw_dw_append_literal(QwBuffer *buffer, const char *text) {
    qw_buffer_append(buffer, text, strlen(text));
}

static int qw_dw_build_parts(QwDocxWriter *writer, QwBuffer *content_types,
                             QwBuffer *rels, QwBuffer *styles,
                             QwBuffer *numbering, QwBuffer *document_rels,
                             QwBuffer *core, QwBuffer *app,
                             const QwMetadata *metadata) {
    size_t i;
    qw_dw_append_literal(
        content_types,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Default Extension=\"png\" ContentType=\"image/png\"/>"
        "<Default Extension=\"jpg\" ContentType=\"image/jpeg\"/>"
        "<Default Extension=\"gif\" ContentType=\"image/gif\"/>"
        "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
        "<Override PartName=\"/word/numbering.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml\"/>"
        "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>"
        "<Override PartName=\"/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.extended-properties+xml\"/>"
        "</Types>");
    qw_dw_append_literal(
        rels,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>"
        "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/extended-properties\" Target=\"docProps/app.xml\"/>"
        "</Relationships>");
    qw_dw_append_literal(
        styles,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<w:styles xmlns:w=\"" QW_DW_W_NS "\">"
        "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Calibri\" w:hAnsi=\"Calibri\"/>"
        "<w:sz w:val=\"22\"/></w:rPr></w:rPrDefault>"
        "<w:pPrDefault><w:pPr><w:spacing w:after=\"120\"/></w:pPr></w:pPrDefault>"
        "</w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\">"
        "<w:name w:val=\"Normal\"/></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"ListParagraph\">"
        "<w:name w:val=\"List Paragraph\"/></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Quote\">"
        "<w:name w:val=\"Quote\"/><w:pPr><w:ind w:left=\"720\"/></w:pPr>"
        "<w:rPr><w:i/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"CodeBlock\">"
        "<w:name w:val=\"Code Block\"/><w:pPr><w:shd w:val=\"clear\" "
        "w:color=\"auto\" w:fill=\"F5F5F5\"/></w:pPr>"
        "<w:rPr><w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\"/>"
        "<w:sz w:val=\"18\"/></w:rPr></w:style>"
        "<w:style w:type=\"table\" w:styleId=\"TableGrid\">"
        "<w:name w:val=\"Table Grid\"/></w:style>");
    for (i = 1; i <= 6; i++) {
        char style[512];
        snprintf(style, sizeof(style),
                 "<w:style w:type=\"paragraph\" w:styleId=\"Heading%lu\">"
                 "<w:name w:val=\"heading %lu\"/><w:basedOn w:val=\"Normal\"/>"
                 "<w:pPr><w:keepNext/><w:outlineLvl w:val=\"%lu\"/></w:pPr>"
                 "<w:rPr><w:b/><w:sz w:val=\"%lu\"/></w:rPr></w:style>",
                 (unsigned long)i, (unsigned long)i,
                 (unsigned long)(i - 1u), (unsigned long)(32u - i * 2u));
        qw_dw_append_literal(styles, style);
    }
    qw_dw_append_literal(styles, "</w:styles>");

    qw_dw_append_literal(numbering,
                         "<?xml version=\"1.0\" encoding=\"UTF-8\" "
                         "standalone=\"yes\"?><w:numbering xmlns:w=\"" QW_DW_W_NS
                         "\">");
    for (i = 0; i < 2; i++) {
        char abstract_num[128];
        size_t level;
        snprintf(abstract_num, sizeof(abstract_num),
                 "<w:abstractNum w:abstractNumId=\"%lu\"><w:multiLevelType "
                 "w:val=\"hybridMultilevel\"/>",
                 (unsigned long)i);
        qw_dw_append_literal(numbering, abstract_num);
        for (level = 0; level < 9; level++) {
            char level_xml[360];
            snprintf(level_xml, sizeof(level_xml),
                     "<w:lvl w:ilvl=\"%lu\"><w:start w:val=\"1\"/>"
                     "<w:numFmt w:val=\"%s\"/><w:lvlText w:val=\"%s\"/>"
                     "<w:lvlJc w:val=\"left\"/>"
                     "<w:pPr><w:ind w:left=\"%lu\" w:hanging=\"360\"/>"
                     "</w:pPr></w:lvl>",
                     (unsigned long)level, i == 0 ? "bullet" : "decimal",
                     i == 0 ? "\xE2\x80\xA2" : "%1.",
                     (unsigned long)(720u + level * 360u));
            qw_dw_append_literal(numbering, level_xml);
        }
        qw_dw_append_literal(numbering, "</w:abstractNum>");
    }
    qw_dw_append_literal(
        numbering,
        "<w:num w:numId=\"1\"><w:abstractNumId w:val=\"0\"/></w:num>"
        "<w:num w:numId=\"2\"><w:abstractNumId w:val=\"1\"/></w:num>"
        "</w:numbering>");

    qw_dw_append_literal(
        document_rels,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");
    for (i = 0; i < writer->rel_count; i++) {
        char rel[1024];
        snprintf(rel, sizeof(rel),
                 "<Relationship Id=\"%s\" Type=\"%s\" Target=\"%s\"%s/>",
                 writer->rels[i].id, writer->rels[i].type,
                 writer->rels[i].target,
                 writer->rels[i].external ? " TargetMode=\"External\"" : "");
        qw_dw_append_literal(document_rels, rel);
    }
    qw_dw_append_literal(document_rels, "</Relationships>");

    qw_dw_append_literal(
        core,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<cp:coreProperties "
        "xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" "
        "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
        "xmlns:dcterms=\"http://purl.org/dc/terms/\" "
        "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">");
    if (metadata != NULL) {
        static const struct {
            const char *open;
            const char *value;
            const char *close;
        } fields[] = {
            {"<dc:title>", NULL, "</dc:title>"},
            {"<dc:creator>", NULL, "</dc:creator>"},
            {"<dc:subject>", NULL, "</dc:subject>"},
            {"<cp:keywords>", NULL, "</cp:keywords>"},
            {"<dc:language>", NULL, "</dc:language>"},
        };
        const char *values[5];
        values[0] = metadata->title;
        values[1] = metadata->author;
        values[2] = metadata->subject;
        values[3] = metadata->keywords;
        values[4] = metadata->language;
        for (i = 0; i < 5; i++) {
            if (values[i] != NULL && values[i][0] != '\0') {
                qw_dw_append_literal(core, fields[i].open);
                if (qw_dw_append_escaped(core, values[i]) != QW_STATUS_OK) {
                    return QW_STATUS_ERR_OUT_OF_MEMORY;
                }
                qw_dw_append_literal(core, fields[i].close);
            }
        }
        if (metadata->created != NULL && metadata->created[0] != '\0') {
            qw_dw_append_literal(
                core, "<dcterms:created xsi:type=\"dcterms:W3CDTF\">");
            if (qw_dw_append_escaped(core, metadata->created) != QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            qw_dw_append_literal(core, "</dcterms:created>");
        }
        if (metadata->modified != NULL && metadata->modified[0] != '\0') {
            qw_dw_append_literal(
                core, "<dcterms:modified xsi:type=\"dcterms:W3CDTF\">");
            if (qw_dw_append_escaped(core, metadata->modified) != QW_STATUS_OK) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            qw_dw_append_literal(core, "</dcterms:modified>");
        }
    }
    qw_dw_append_literal(core, "</cp:coreProperties>");

    qw_dw_append_literal(
        app,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\">"
        "<Application>Quirewise</Application></Properties>");
    return QW_STATUS_OK;
}

/* ----------------------------------------------------------------- run --- */

int qw_docx_write(const QwProvider *provider, const QwDocument *document,
                  const QwWriteOptions *options, QwSink *sink,
                  QwReport *report) {
    const QwFlowView *flow = qw_document_flow(document);
    const QwMetadata *metadata = qw_document_metadata(document);
    QwDocxWriter writer;
    QwZipWriter *zip;
    QwBuffer content_types;
    QwBuffer rels;
    QwBuffer styles;
    QwBuffer numbering;
    QwBuffer core;
    QwBuffer app;
    QwBuffer document_rels;
    QwBuffer output;
    QwArena *arena;
    size_t section_index;
    size_t i;
    int status = QW_STATUS_OK;

    (void)provider;
    (void)options;
    if (flow == NULL) {
        return QW_STATUS_ERR_UNSUPPORTED;
    }
    arena = qw_arena_create(8192);
    if (arena == NULL) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    memset(&writer, 0, sizeof(writer));
    writer.arena = arena;
    writer.report = report;
    qw_buffer_init(&writer.document);
    qw_buffer_init(&content_types);
    qw_buffer_init(&rels);
    qw_buffer_init(&styles);
    qw_buffer_init(&numbering);
    qw_buffer_init(&core);
    qw_buffer_init(&app);
    qw_buffer_init(&document_rels);
    qw_buffer_init(&output);
    zip = qw_zip_writer_create(arena);
    if (zip == NULL) {
        status = QW_STATUS_ERR_OUT_OF_MEMORY;
        goto done;
    }
    if (qw_dw_put(&writer,
                  "<w:document xmlns:w=\"" QW_DW_W_NS "\" "
                  "xmlns:r=\"" QW_DW_R_NS "\" "
                  "xmlns:wp=\"" QW_DW_WP_NS "\" "
                  "xmlns:a=\"" QW_DW_A_NS "\" "
                  "xmlns:pic=\"" QW_DW_PIC_NS "\"><w:body>") != QW_STATUS_OK) {
        status = QW_STATUS_ERR_OUT_OF_MEMORY;
        goto done;
    }
    for (section_index = 0; section_index < flow->section_count;
         section_index++) {
        const QwSection *section = &flow->sections[section_index];
        size_t block_index;
        for (block_index = 0; block_index < section->block_count;
             block_index++) {
            const QwBlock *block = &section->blocks[block_index];
            switch (block->kind) {
            case QW_BLOCK_HEADING:
            case QW_BLOCK_PARAGRAPH:
            case QW_BLOCK_LIST:
            case QW_BLOCK_QUOTE:
            case QW_BLOCK_CODE:
                status = qw_dw_paragraph(&writer, block);
                break;
            case QW_BLOCK_TABLE:
                status = qw_dw_table(&writer, block);
                break;
            case QW_BLOCK_FIGURE:
                status = qw_dw_figure(&writer, block);
                break;
            case QW_BLOCK_HR:
                status = qw_dw_put(
                    &writer,
                    "<w:p><w:pPr><w:pBdr><w:bottom w:val=\"single\" "
                    "w:sz=\"6\" w:space=\"1\" w:color=\"auto\"/></w:pBdr>"
                    "</w:pPr></w:p>");
                break;
            case QW_BLOCK_PAGE_BREAK:
                status = qw_dw_put(&writer, "<w:p><w:r><w:br w:type=\"page\"/>"
                                            "</w:r></w:p>");
                break;
            default:
                status = QW_STATUS_OK;
                break;
            }
            if (status != QW_STATUS_OK) {
                goto done;
            }
        }
    }
    if (qw_dw_put(&writer,
                  "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/>"
                  "<w:pgMar w:top=\"1440\" w:right=\"1440\" w:bottom=\"1440\" "
                  "w:left=\"1440\" w:header=\"720\" w:footer=\"720\" "
                  "w:gutter=\"0\"/></w:sectPr>"
                  "</w:body></w:document>") != QW_STATUS_OK) {
        status = QW_STATUS_ERR_OUT_OF_MEMORY;
        goto done;
    }
    status = qw_dw_build_parts(&writer, &content_types, &rels, &styles,
                               &numbering, &document_rels, &core, &app,
                               metadata);
    if (status != QW_STATUS_OK) {
        goto done;
    }
    status = qw_dw_append_part(zip, "[Content_Types].xml", &content_types);
    if (status == QW_STATUS_OK) {
        status = qw_dw_append_part(zip, "_rels/.rels", &rels);
    }
    if (status == QW_STATUS_OK) {
        status = qw_dw_append_part(zip, "word/document.xml", &writer.document);
    }
    if (status == QW_STATUS_OK) {
        status = qw_dw_append_part(zip, "word/styles.xml", &styles);
    }
    if (status == QW_STATUS_OK) {
        status = qw_dw_append_part(zip, "word/numbering.xml", &numbering);
    }
    if (status == QW_STATUS_OK) {
        status = qw_dw_append_part(zip, "word/_rels/document.xml.rels",
                                   &document_rels);
    }
    if (status == QW_STATUS_OK) {
        status = qw_dw_append_part(zip, "docProps/core.xml", &core);
    }
    if (status == QW_STATUS_OK) {
        status = qw_dw_append_part(zip, "docProps/app.xml", &app);
    }
    for (i = 0; status == QW_STATUS_OK && i < writer.image_count; i++) {
        char name[96];
        snprintf(name, sizeof(name), "word/media/%s", writer.images[i].name);
        status = qw_zip_writer_add(zip, name, writer.images[i].data,
                                          writer.images[i].size);
    }
    if (status == QW_STATUS_OK) {
        status = qw_zip_writer_finish(zip, &output);
    }
    if (status == QW_STATUS_OK) {
        status = qw_sink_write_all(sink, output.data, output.size);
    }

done:
    qw_buffer_free(&output);
    qw_buffer_free(&content_types);
    qw_buffer_free(&rels);
    qw_buffer_free(&styles);
    qw_buffer_free(&numbering);
    qw_buffer_free(&writer.document);
    qw_buffer_free(&document_rels);
    qw_buffer_free(&core);
    qw_buffer_free(&app);
    qw_arena_destroy(arena);
    return status;
}
