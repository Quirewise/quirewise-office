#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quirewise/office/office.h"
#include "office_internal.h"

/* ------------------------------------------------------------ constants -- */

static const char qw_odp_office_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:office:1.0";
static const char qw_odp_draw_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:drawing:1.0";
static const char qw_odp_text_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:text:1.0";
static const char qw_odp_style_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:style:1.0";
static const char qw_odp_fo_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0";
static const char qw_odp_svg_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0";
static const char qw_odp_xlink_ns[] = "http://www.w3.org/1999/xlink";
static const char qw_odp_dc_ns[] = "http://purl.org/dc/elements/1.1/";
static const char qw_odp_meta_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:meta:1.0";

/* --------------------------------------------------------------- model --- */

typedef struct QwOdpStyle {
    char *name;
    uint32_t flags;
} QwOdpStyle;

typedef struct QwOdp {
    QwArena *arena;
    QwDocumentBuilder *builder;
    QwReport *report;
    QwZip *zip;
    QwLimits limits;
    QwXmlDoc *styles_doc;
    QwXmlDoc *content;
    QwXmlDoc *meta_doc;
    double page_width;
    double page_height;
    QwOdpStyle *styles;
    size_t style_count;
    size_t block_count;
    size_t shape_count;
    int warned_image;
    int warned_object;
    int warned_shape;
} QwOdp;

typedef struct QwOdpWalk {
    QwOdp *odp;
    QwSlide *slide;
    QwFixedPage *fixed;
    double offset_x;
    double offset_y;
} QwOdpWalk;

/* --------------------------------------------------------------- utils --- */

static char *qw_odp_strdup(QwOdp *odp, const char *text) {
    return qw_arena_strdup(odp->arena, text);
}

static int qw_odp_set_error(QwOdp *odp, QwStatus status, const char *code,
                            const char *message, const char *location) {
    QwError error;
    qw_error_set(&error, status, code, message);
    if (location != NULL) {
        qw_error_set_location(&error, location);
    }
    if (odp->report != NULL) {
        qw_report_set_error(odp->report, &error);
    }
    return status;
}

static void qw_odp_warn(QwOdp *odp, const char *code, const char *message,
                        const char *location) {
    if (odp->report != NULL) {
        qw_report_add_warning(odp->report, code, message, location);
    }
}

static double qw_odp_length(const char *value, double fallback) {
    double number;
    if (value == NULL) {
        return fallback;
    }
    number = atof(value);
    if (strstr(value, "cm") != NULL) {
        return number * 72.0 / 2.54;
    }
    if (strstr(value, "mm") != NULL) {
        return number * 72.0 / 25.4;
    }
    if (strstr(value, "in") != NULL) {
        return number * 72.0;
    }
    if (strstr(value, "pt") != NULL) {
        return number;
    }
    if (strstr(value, "pc") != NULL) {
        return number * 12.0;
    }
    return number;
}

static void qw_odp_style_properties(const QwXmlNode *style,
                                    QwOdpStyle *entry) {
    const QwXmlNode *properties =
        qw_xml_child(style, qw_odp_style_ns, "text-properties");
    if (properties == NULL) {
        return;
    }
    {
        const char *value =
            qw_xml_attr(properties, qw_odp_fo_ns, "font-weight");
        if (value != NULL && (strcmp(value, "bold") == 0 || atoi(value) >= 600)) {
            entry->flags |= QW_STYLE_BOLD;
        }
    }
    {
        const char *value =
            qw_xml_attr(properties, qw_odp_fo_ns, "font-style");
        if (value != NULL && strcmp(value, "italic") == 0) {
            entry->flags |= QW_STYLE_ITALIC;
        }
    }
    {
        const char *value = qw_xml_attr(properties, qw_odp_style_ns,
                                               "text-underline-style");
        if (value != NULL && strcmp(value, "none") != 0) {
            entry->flags |= QW_STYLE_UNDERLINE;
        }
    }
}

static void qw_odp_load_styles(QwOdp *odp) {
    QwXmlDoc *doc;
    const QwXmlNode *root;
    const QwXmlNode *styles;
    const QwXmlNode *automatic;
    size_t i;

    odp->page_width = 28.0 * 72.0 / 2.54;
    odp->page_height = 21.0 * 72.0 / 2.54;
    odp->styles_doc = qw_office_load_xml(odp->zip, "styles.xml", odp->arena,
                                         odp->report, NULL);
    doc = odp->styles_doc;
    if (doc == NULL) {
        qw_odp_warn(odp, "office/part_missing",
                    "the styles part is missing; the default page size is used",
                    "styles.xml");
        return;
    }
    root = qw_xml_root(doc);
    styles = root != NULL
                 ? qw_xml_child(root, qw_odp_office_ns, "styles")
                 : NULL;
    automatic = root != NULL
                    ? qw_xml_child(root, qw_odp_office_ns,
                                          "automatic-styles")
                    : NULL;
    if (styles != NULL) {
        for (i = 0; i < styles->child_count; i++) {
            const QwXmlNode *node = styles->children[i];
            const char *name;
            QwOdpStyle *grown;
            if (node->kind != QW_XML_ELEMENT || node->local == NULL ||
                strcmp(node->local, "style") != 0 || node->uri == NULL ||
                strcmp(node->uri, qw_odp_style_ns) != 0) {
                continue;
            }
            name = qw_xml_attr(node, qw_odp_style_ns, "name");
            if (name == NULL) {
                continue;
            }
            grown = (QwOdpStyle *)qw_arena_alloc(
                odp->arena, (odp->style_count + 1u) * sizeof(QwOdpStyle),
                sizeof(void *));
            if (grown == NULL) {
                return;
            }
            if (odp->styles != NULL && odp->style_count > 0) {
                memcpy(grown, odp->styles, odp->style_count * sizeof(QwOdpStyle));
            }
            grown[odp->style_count].name = qw_odp_strdup(odp, name);
            grown[odp->style_count].flags = 0;
            qw_odp_style_properties(node, &grown[odp->style_count]);
            odp->styles = grown;
            odp->style_count++;
        }
    }
    if (automatic != NULL) {
        for (i = 0; i < automatic->child_count; i++) {
            const QwXmlNode *layout = automatic->children[i];
            const QwXmlNode *properties;
            if (layout->kind != QW_XML_ELEMENT || layout->local == NULL ||
                strcmp(layout->local, "page-layout") != 0) {
                continue;
            }
            properties = qw_xml_child(layout, qw_odp_style_ns,
                                             "page-layout-properties");
            if (properties == NULL) {
                continue;
            }
            odp->page_width = qw_odp_length(
                qw_xml_attr(properties, qw_odp_fo_ns, "page-width"),
                odp->page_width);
            odp->page_height = qw_odp_length(
                qw_xml_attr(properties, qw_odp_fo_ns, "page-height"),
                odp->page_height);
            break;
        }
    }
}

static uint32_t qw_odp_style_flags(QwOdp *odp, const char *name) {
    size_t i;
    if (name == NULL) {
        return 0;
    }
    for (i = 0; i < odp->style_count; i++) {
        if (strcmp(odp->styles[i].name, name) == 0) {
            return odp->styles[i].flags;
        }
    }
    return 0;
}

/* --------------------------------------------------------------- blocks -- */

static QwFixedBlock *qw_odp_add_fixed_block(QwOdp *odp, QwFixedPage *page,
                                           QwBBox bbox) {
    QwFixedBlock *block;
    if (page == NULL) {
        return NULL;
    }
    if (odp->limits.max_blocks > 0 && odp->block_count >= odp->limits.max_blocks) {
        return NULL;
    }
    block = qw_fixed_page_add_block(page, QW_FIXED_TEXT);
    if (block == NULL) {
        return NULL;
    }
    block->bbox = bbox;
    block->has_confidence = 1;
    block->confidence = 0.9;
    odp->block_count++;
    return block;
}

static void qw_odp_walk_inline(QwOdp *odp, QwShape *shape, QwBuffer *buffer,
                               const QwXmlNode *node, uint32_t flags) {
    size_t i;
    (void)shape;
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        if (child->kind == QW_XML_TEXT) {
            qw_buffer_append(buffer, child->text, child->text_size);
            continue;
        }
        if (child->local == NULL) {
            continue;
        }
        if (strcmp(child->local, "span") == 0) {
            const char *style =
                qw_xml_attr(child, qw_odp_text_ns, "style-name");
            qw_odp_walk_inline(odp, shape, buffer, child,
                               flags | qw_odp_style_flags(odp, style));
            continue;
        }
        if (strcmp(child->local, "a") == 0) {
            qw_odp_walk_inline(odp, shape, buffer, child, flags);
            continue;
        }
        if (strcmp(child->local, "s") == 0) {
            int count = 1;
            const char *value = qw_xml_attr(child, qw_odp_text_ns, "c");
            if (value != NULL) {
                count = atoi(value);
            }
            while (count-- > 0) {
                qw_buffer_append_byte(buffer, ' ');
            }
            continue;
        }
        if (strcmp(child->local, "tab") == 0) {
            qw_buffer_append_byte(buffer, '\t');
            continue;
        }
        if (strcmp(child->local, "line-break") == 0) {
            qw_buffer_append_byte(buffer, '\n');
            continue;
        }
        if (child->uri != NULL && strcmp(child->uri, qw_odp_text_ns) == 0) {
            qw_odp_walk_inline(odp, shape, buffer, child, flags);
        }
    }
}

static void qw_odp_emit_styled_runs(QwOdp *odp, QwShape *shape,
                                     const QwXmlNode *node,
                                     uint32_t flags) {
    size_t i;
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        if (child->kind == QW_XML_TEXT) {
            QwRun *run = qw_shape_add_run(shape);
            if (run != NULL) {
                run->text = qw_arena_strndup(odp->arena, child->text,
                                             child->text_size);
                run->style.flags = flags;
                run->has_confidence = 1;
                run->confidence = 0.9;
            }
            continue;
        }
        if (child->local == NULL) {
            continue;
        }
        if (strcmp(child->local, "span") == 0) {
            const char *style =
                qw_xml_attr(child, qw_odp_text_ns, "style-name");
            qw_odp_emit_styled_runs(odp, shape, child,
                                    flags | qw_odp_style_flags(odp, style));
            continue;
        }
        if (strcmp(child->local, "a") == 0) {
            qw_odp_emit_styled_runs(odp, shape, child, flags);
            continue;
        }
        if (strcmp(child->local, "s") == 0) {
            int count = 1;
            const char *value = qw_xml_attr(child, qw_odp_text_ns, "c");
            if (value != NULL) {
                count = atoi(value);
            }
            while (count-- > 0) {
                QwRun *run = qw_shape_add_run(shape);
                if (run != NULL) {
                    run->text = qw_arena_strdup(odp->arena, " ");
                    run->style.flags = flags;
                }
            }
            continue;
        }
        if (strcmp(child->local, "tab") == 0) {
            QwRun *run = qw_shape_add_run(shape);
            if (run != NULL) {
                run->text = qw_arena_strdup(odp->arena, "\t");
                run->style.flags = flags;
            }
            continue;
        }
        if (strcmp(child->local, "line-break") == 0) {
            QwRun *run = qw_shape_add_run(shape);
            if (run != NULL) {
                run->text = qw_arena_strdup(odp->arena, "\n");
                run->style.flags = flags;
            }
            continue;
        }
        if (child->uri != NULL && strcmp(child->uri, qw_odp_text_ns) == 0) {
            qw_odp_emit_styled_runs(odp, shape, child, flags);
        }
    }
}

typedef struct QwOdpParagraph {
    const QwXmlNode *node;
    int list_level;
} QwOdpParagraph;

static void qw_odp_collect_paragraphs(QwOdp *odp, const QwXmlNode *node,
                                      int list_level, QwOdpParagraph **items,
                                      size_t *count) {
    size_t i;
    (void)odp;
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        if (child->kind != QW_XML_ELEMENT || child->local == NULL) {
            continue;
        }
        if (strcmp(child->local, "p") == 0 || strcmp(child->local, "h") == 0) {
            QwOdpParagraph *grown = (QwOdpParagraph *)qw_arena_alloc(
                odp->arena, (*count + 1u) * sizeof(QwOdpParagraph),
                sizeof(void *));
            if (grown == NULL) {
                return;
            }
            if (*items != NULL && *count > 0) {
                memcpy(grown, *items, *count * sizeof(QwOdpParagraph));
            }
            grown[*count].node = child;
            grown[*count].list_level = list_level;
            *items = grown;
            (*count)++;
            continue;
        }
        if (strcmp(child->local, "list") == 0) {
            qw_odp_collect_paragraphs(odp, child, list_level + 1, items, count);
            continue;
        }
        if (strcmp(child->local, "list-item") == 0 ||
            strcmp(child->local, "section") == 0) {
            qw_odp_collect_paragraphs(odp, child, list_level, items, count);
        }
    }
}

static void qw_odp_emit_text_box(QwOdpWalk *walk,
                                 const QwXmlNode *text_box, QwBBox bbox) {
    QwOdp *odp = walk->odp;
    QwOdpParagraph *paragraphs = NULL;
    size_t count = 0;
    size_t i;
    QwShape *shape = NULL;
    double slice;

    qw_odp_collect_paragraphs(odp, text_box, 0, &paragraphs, &count);
    if (count == 0) {
        return;
    }
    if (walk->slide != NULL) {
        shape = qw_slide_add_shape(walk->slide, QW_SHAPE_TEXT);
        if (shape != NULL) {
            shape->bbox = bbox;
            shape->has_bbox = 1;
            shape->z_order = (int)odp->shape_count;
        }
    }
    odp->shape_count++;
    slice = (bbox.y1 - bbox.y0) / (double)count;
    for (i = 0; i < count; i++) {
        const QwXmlNode *node = paragraphs[i].node;
        QwBuffer buffer;
        uint32_t flags;
        QwBBox line_bbox;
        QwFixedBlock *fixed_block;
        QwFixedTextRun *fixed_run;

        qw_buffer_init(&buffer);
        if (paragraphs[i].list_level > 0) {
            size_t spaces = (size_t)(paragraphs[i].list_level - 1) * 2u;
            size_t j;
            for (j = 0; j < spaces; j++) {
                qw_buffer_append_byte(&buffer, ' ');
            }
            qw_buffer_append(&buffer, "\u2022 ", 4);
        }
        flags = qw_odp_style_flags(
            odp, qw_xml_attr(node, qw_odp_text_ns, "style-name"));
        qw_odp_walk_inline(odp, NULL, &buffer, node, flags);
        if (qw_buffer_terminate(&buffer) != QW_STATUS_OK || buffer.size == 0) {
            qw_buffer_free(&buffer);
            continue;
        }
        line_bbox.x0 = bbox.x0;
        line_bbox.x1 = bbox.x1;
        line_bbox.y0 = bbox.y0 + slice * (double)i;
        line_bbox.y1 = line_bbox.y0 + (slice > 18.0 ? 14.0 : slice * 0.7);
        if (shape != NULL) {
            if (paragraphs[i].list_level > 0) {
                size_t spaces = (size_t)(paragraphs[i].list_level - 1) * 2u;
                QwRun *marker;
                char prefix[16];
                size_t j;
                for (j = 0; j < spaces && j < sizeof(prefix) - 4u; j++) {
                    prefix[j] = ' ';
                }
                memcpy(prefix + spaces, "\u2022 ", 4);
                marker = qw_shape_add_run(shape);
                if (marker != NULL) {
                    marker->text = qw_arena_strndup(odp->arena, prefix,
                                                    spaces + 4u);
                }
            }
            qw_odp_emit_styled_runs(odp, shape, node, flags);
        }
        fixed_block = qw_odp_add_fixed_block(odp, walk->fixed, line_bbox);
        if (fixed_block != NULL) {
            fixed_run = qw_fixed_block_add_text_run(fixed_block);
            if (fixed_run != NULL) {
                fixed_run->text = qw_arena_strndup(
                    odp->arena, (const char *)buffer.data, buffer.size);
                fixed_run->bbox = line_bbox;
                fixed_run->font_size = 14.0;
                fixed_run->color = 0xFF000000u;
            }
        }
        qw_buffer_free(&buffer);
    }
}

static void qw_odp_emit_image(QwOdpWalk *walk, const QwXmlNode *image,
                              QwBBox bbox) {
    QwOdp *odp = walk->odp;
    const char *href =
        qw_xml_attr(image, qw_odp_xlink_ns, "href");
    QwImage qw_image;
    QwShape *shape;
    QwFixedBlock *block;
    if (href == NULL) {
        return;
    }
    memset(&qw_image, 0, sizeof(qw_image));
    qw_image.href = qw_odp_strdup(odp, href);
    {
        const char *slash = strrchr(href, '/');
        qw_image.name = qw_odp_strdup(odp, slash != NULL ? slash + 1 : href);
        {
            size_t length = strlen(href);
            if (length > 4 && strcmp(href + length - 4, ".png") == 0) {
                qw_image.media_type = qw_odp_strdup(odp, "image/png");
            } else if (length > 4 && (strcmp(href + length - 4, ".jpg") == 0 ||
                                      strcmp(href + length - 4, ".jpeg") == 0)) {
                qw_image.media_type = qw_odp_strdup(odp, "image/jpeg");
            }
        }
    }
    {
        const QwXmlNode *title =
            qw_xml_child(image, qw_odp_svg_ns, "title");
        if (title != NULL) {
            const char *text = qw_xml_text(odp->content, title);
            if (text != NULL && text[0] != '\0') {
                qw_image.alt = qw_odp_strdup(odp, text);
            }
        }
    }
    if (odp->zip != NULL) {
        const QwZipEntry *entry = qw_zip_find(odp->zip, href);
        if (entry != NULL) {
            QwBuffer buffer;
            QwError error;
            qw_buffer_init(&buffer);
            qw_error_clear(&error);
            if (qw_zip_read(odp->zip, entry, &buffer, &error) ==
                    QW_STATUS_OK &&
                buffer.size > 0u) {
                uint8_t *copy =
                    (uint8_t *)qw_arena_alloc(odp->arena, buffer.size, 1);
                if (copy != NULL) {
                    memcpy(copy, buffer.data, buffer.size);
                    qw_image.data = copy;
                    qw_image.size = buffer.size;
                }
            }
            qw_buffer_free(&buffer);
        }
    }
    if (walk->slide != NULL) {
        shape = qw_slide_add_shape(walk->slide, QW_SHAPE_IMAGE);
        if (shape != NULL) {
            shape->bbox = bbox;
            shape->has_bbox = 1;
            shape->image = qw_image;
            shape->z_order = (int)odp->shape_count;
            shape->name = qw_image.name;
        }
    }
    if (walk->fixed != NULL &&
        (odp->limits.max_blocks == 0 || odp->block_count < odp->limits.max_blocks)) {
        block = qw_fixed_page_add_block(walk->fixed, QW_FIXED_IMAGE);
        if (block != NULL) {
            block->bbox = bbox;
            block->image = qw_image;
            block->has_confidence = 1;
            block->confidence = 0.9;
            odp->block_count++;
        }
    }
    odp->shape_count++;
    if (qw_image.data == NULL && !odp->warned_image) {
        odp->warned_image = 1;
        qw_odp_warn(odp, "office/image_not_extracted",
                    "an image could not be read from the package", "Pictures");
    }
}

static QwBBox qw_odp_frame_bbox(QwOdpWalk *walk, const QwXmlNode *frame) {
    QwBBox bbox;
    double x = qw_odp_length(qw_xml_attr(frame, qw_odp_svg_ns, "x"), 0);
    double y = qw_odp_length(qw_xml_attr(frame, qw_odp_svg_ns, "y"), 0);
    double width =
        qw_odp_length(qw_xml_attr(frame, qw_odp_svg_ns, "width"), 10 * 72);
    double height =
        qw_odp_length(qw_xml_attr(frame, qw_odp_svg_ns, "height"), 2 * 72);
    bbox.x0 = walk->offset_x + x;
    bbox.y0 = walk->offset_y + y;
    bbox.x1 = bbox.x0 + width;
    bbox.y1 = bbox.y0 + height;
    return bbox;
}

static void qw_odp_walk_frame(QwOdpWalk *walk, const QwXmlNode *frame) {
    QwOdp *odp = walk->odp;
    QwBBox bbox = qw_odp_frame_bbox(walk, frame);
    size_t i;
    for (i = 0; i < frame->child_count; i++) {
        const QwXmlNode *child = frame->children[i];
        if (child->kind != QW_XML_ELEMENT || child->local == NULL) {
            continue;
        }
        if (strcmp(child->local, "text-box") == 0) {
            qw_odp_emit_text_box(walk, child, bbox);
        } else if (strcmp(child->local, "image") == 0) {
            qw_odp_emit_image(walk, child, bbox);
        } else if (strcmp(child->local, "object") == 0 ||
                   strcmp(child->local, "object-ref") == 0) {
            if (!odp->warned_object) {
                odp->warned_object = 1;
                qw_odp_warn(odp, "office/embedded_object_not_preserved",
                            "embedded objects are not preserved", NULL);
            }
        } else if (strcmp(child->local, "text-box") != 0) {
            /* Frames can contain shapes with text; find a text box inside. */
            const QwXmlNode *text_box =
                qw_xml_child(child, qw_odp_draw_ns, "text-box");
            if (text_box != NULL) {
                qw_odp_emit_text_box(walk, text_box, bbox);
            }
        }
    }
    if (frame->child_count == 0 && !odp->warned_shape) {
        odp->warned_shape = 1;
    }
}

static void qw_odp_walk_shapes(QwOdpWalk *walk, const QwXmlNode *node) {
    size_t i;
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        if (child->kind != QW_XML_ELEMENT || child->local == NULL) {
            continue;
        }
        if (strcmp(child->local, "frame") == 0) {
            qw_odp_walk_frame(walk, child);
        } else if (strcmp(child->local, "g") == 0) {
            double x = qw_odp_length(
                qw_xml_attr(child, qw_odp_svg_ns, "x"), 0);
            double y = qw_odp_length(
                qw_xml_attr(child, qw_odp_svg_ns, "y"), 0);
            double saved_x = walk->offset_x;
            double saved_y = walk->offset_y;
            walk->offset_x += x;
            walk->offset_y += y;
            qw_odp_walk_shapes(walk, child);
            walk->offset_x = saved_x;
            walk->offset_y = saved_y;
        } else if (strcmp(child->local, "custom-shape") == 0) {
            QwBBox bbox = qw_odp_frame_bbox(walk, child);
            const QwXmlNode *text_box =
                qw_xml_child(child, qw_odp_draw_ns, "text-box");
            if (text_box != NULL) {
                qw_odp_emit_text_box(walk, text_box, bbox);
            }
        } else if (strcmp(child->local, "rect") == 0 ||
                   strcmp(child->local, "ellipse") == 0 ||
                   strcmp(child->local, "line") == 0 ||
                   strcmp(child->local, "path") == 0) {
            if (!walk->odp->warned_shape) {
                walk->odp->warned_shape = 1;
                qw_odp_warn(walk->odp, "office/shape_not_preserved",
                            "non-text vector shapes are dropped", NULL);
            }
        }
    }
}

/* ------------------------------------------------------------- metadata -- */

static void qw_odp_metadata(QwOdp *odp) {
    QwXmlDoc *doc = qw_office_load_xml(odp->zip, "meta.xml", odp->arena,
                                             odp->report, NULL);
    const QwXmlNode *root;
    const QwXmlNode *meta;
    QwMetadata *metadata;
    size_t i;
    int first_keyword = 1;
    QwBuffer keywords;
    if (doc == NULL) {
        qw_odp_warn(odp, "office/part_missing",
                    "the meta part is missing; metadata is empty", "meta.xml");
        return;
    }
    root = qw_xml_root(doc);
    meta = root != NULL ? qw_xml_child(root, qw_odp_office_ns, "meta")
                        : NULL;
    metadata = qw_document_builder_metadata(odp->builder);
    if (meta == NULL || metadata == NULL) {
        return;
    }
    {
        const QwXmlNode *node;
        node = qw_xml_child(meta, qw_odp_dc_ns, "title");
        if (node != NULL) {
            metadata->title = qw_odp_strdup(odp, qw_xml_text(doc, node));
        }
        node = qw_xml_child(meta, qw_odp_dc_ns, "creator");
        if (node != NULL) {
            metadata->author = qw_odp_strdup(odp, qw_xml_text(doc, node));
        }
        node = qw_xml_child(meta, qw_odp_dc_ns, "subject");
        if (node != NULL) {
            metadata->subject = qw_odp_strdup(odp, qw_xml_text(doc, node));
        }
        node = qw_xml_child(meta, qw_odp_meta_ns, "creation-date");
        if (node != NULL) {
            metadata->created = qw_odp_strdup(odp, qw_xml_text(doc, node));
        }
        node = qw_xml_child(meta, qw_odp_dc_ns, "date");
        if (node != NULL) {
            metadata->modified = qw_odp_strdup(odp, qw_xml_text(doc, node));
        }
    }
    qw_buffer_init(&keywords);
    for (i = 0; i < meta->child_count; i++) {
        const QwXmlNode *node = meta->children[i];
        const char *text;
        if (node->kind != QW_XML_ELEMENT || node->local == NULL ||
            strcmp(node->local, "keyword") != 0 || node->uri == NULL ||
            strcmp(node->uri, qw_odp_meta_ns) != 0) {
            continue;
        }
        text = qw_xml_text(doc, node);
        if (text == NULL || text[0] == '\0') {
            continue;
        }
        if (!first_keyword) {
            qw_buffer_append(&keywords, ", ", 2);
        }
        qw_buffer_append(&keywords, text, strlen(text));
        first_keyword = 0;
    }
    if (!first_keyword && qw_buffer_terminate(&keywords) == QW_STATUS_OK) {
        metadata->keywords =
            qw_arena_strdup(odp->arena, (const char *)keywords.data);
    }
    qw_buffer_free(&keywords);
}

/* ---------------------------------------------------------------- read --- */

static int qw_odp_check_mimetype(QwOdp *odp) {
    const QwZipEntry *entry = qw_zip_find(odp->zip, "mimetype");
    QwBuffer buffer;
    int status;
    static const char expected[] =
        "application/vnd.oasis.opendocument.presentation";
    size_t expected_length = sizeof(expected) - 1u;
    if (entry == NULL) {
        return QW_STATUS_OK;
    }
    qw_buffer_init(&buffer);
    status = qw_zip_read(odp->zip, entry, &buffer, NULL);
    if (status != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        return status;
    }
    if (buffer.size < expected_length ||
        memcmp(buffer.data, expected, expected_length) != 0) {
        qw_buffer_free(&buffer);
        return qw_odp_set_error(odp, QW_STATUS_ERR_FORMAT, "office/not_odp",
                                "the package mimetype is not an ODP presentation",
                                "mimetype");
    }
    qw_buffer_free(&buffer);
    return QW_STATUS_OK;
}

static int qw_odp_read(const QwProvider *provider, QwSource *source,
                       const QwReadOptions *options, QwDocumentBuilder *builder,
                       QwReport *report) {
    QwOdp odp;
    QwLimits limits;
    QwBuffer buffer;
    QwError error;
    const QwZipEntry *content_entry = NULL;
    const QwXmlNode *root;
    const QwXmlNode *body;
    const QwXmlNode *presentation;
    int repair_level = QW_REPAIR_NONE;
    int status;
    size_t pages = 0;
    size_t i;

    (void)provider;
    memset(&odp, 0, sizeof(odp));
    odp.arena = qw_document_builder_arena(builder);
    odp.builder = builder;
    odp.report = report;
    qw_limits_init(&limits);
    if (options != NULL) {
        limits = options->limits;
        repair_level = options->repair_level;
    }
    qw_limits_apply_defaults(&limits);
    odp.limits = limits;
    qw_error_clear(&error);
    qw_buffer_init(&buffer);
    status = qw_source_read_all(source, &buffer, &limits, &error);
    if (status != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        if (report != NULL) {
            qw_report_set_error(report, &error);
        }
        return status;
    }
    odp.zip = qw_zip_open(odp.arena, buffer.data, buffer.size, &limits,
                                 &error);
    if (odp.zip == NULL) {
        qw_buffer_free(&buffer);
        if (report != NULL) {
            qw_report_set_error(report, &error);
        }
        return qw_error_is_set(&error) ? (QwStatus)error.status
                                       : QW_STATUS_ERR_FORMAT;
    }
    status = qw_odp_check_mimetype(&odp);
    if (status != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        return status;
    }
    content_entry = qw_zip_find(odp.zip, "content.xml");
    if (content_entry == NULL && repair_level >= QW_REPAIR_R1) {
        for (i = 0; i < qw_zip_entry_count(odp.zip); i++) {
            const QwZipEntry *entry = qw_zip_entry_at(odp.zip, i);
            size_t length;
            if (entry == NULL || entry->name == NULL) {
                continue;
            }
            length = strlen(entry->name);
            if (length >= 11 &&
                strcmp(entry->name + length - 11, "content.xml") == 0) {
                content_entry = entry;
                qw_odp_warn(&odp, "office/part_relocated",
                            "the content part was found by scanning the package",
                            entry->name);
                if (report != NULL) {
                    qw_report_add_repair_action(
                        report, QW_REPAIR_R1, QW_DAMAGE_STRUCTURE,
                        "office/recover_document",
                        "recovered the content part by scanning the package", 0.8,
                        1);
                }
                break;
            }
        }
    }
    if (content_entry == NULL) {
if (repair_level >= QW_REPAIR_R2 &&
        qw_office_salvage_text(odp.zip, odp.arena, builder, report,
                                "odp")) {
        qw_buffer_free(&buffer);
        return QW_STATUS_OK;
    }
            qw_buffer_free(&buffer);
        return qw_odp_set_error(&odp, QW_STATUS_ERR_FORMAT, "office/not_odp",
                                "the package has no content.xml part",
                                "content.xml");
    }
    {
        QwBuffer part;
        qw_buffer_init(&part);
        status = qw_zip_read(odp.zip, content_entry, &part, &error);
        if (status != QW_STATUS_OK) {
            qw_buffer_free(&part);
            qw_buffer_free(&buffer);
            if (report != NULL) {
                qw_report_set_error(report, &error);
            }
            return status;
        }
        odp.content =
            qw_xml_parse(odp.arena, part.data, part.size, &limits, &error);
        qw_buffer_free(&part);
        if (odp.content == NULL) {
            if (repair_level >= QW_REPAIR_R2 &&
                qw_office_salvage_text(odp.zip, odp.arena, builder, report,
                                       "odp")) {
                qw_buffer_free(&buffer);
                return QW_STATUS_OK;
            }
            qw_buffer_free(&buffer);
            if (report != NULL) {
                qw_report_set_error(report, &error);
            }
            return qw_error_is_set(&error) ? (QwStatus)error.status
                                           : QW_STATUS_ERR_FORMAT;
        }
    }
    qw_odp_load_styles(&odp);
    qw_odp_metadata(&odp);
    qw_document_builder_set_provenance_confidence(builder, 0.9, 1);
    root = qw_xml_root(odp.content);
    body = root != NULL ? qw_xml_child(root, qw_odp_office_ns, "body")
                        : NULL;
    presentation =
        body != NULL
            ? qw_xml_child(body, qw_odp_office_ns, "presentation")
            : NULL;
    if (presentation == NULL) {
        qw_buffer_free(&buffer);
        return qw_odp_set_error(&odp, QW_STATUS_ERR_FORMAT,
                                "office/odp_malformed",
                                "the content part has no presentation body", NULL);
    }
    for (i = 0; i < presentation->child_count; i++) {
        const QwXmlNode *page = presentation->children[i];
        QwSlide *slide;
        QwFixedPage *fixed;
        QwOdpWalk walk;
        if (page->kind != QW_XML_ELEMENT || page->local == NULL ||
            strcmp(page->local, "page") != 0) {
            continue;
        }
        if (limits.max_pages > 0 && pages >= limits.max_pages) {
            qw_odp_warn(&odp, "office/page_budget",
                        "pages beyond the page budget were skipped", NULL);
            break;
        }
        slide = qw_builder_add_slide(builder, odp.page_width, odp.page_height);
        fixed = qw_builder_add_fixed_page(builder, odp.page_width,
                                          odp.page_height, 0);
        if (slide == NULL || fixed == NULL) {
            qw_buffer_free(&buffer);
            return QW_STATUS_ERR_OUT_OF_MEMORY;
        }
        memset(&walk, 0, sizeof(walk));
        walk.odp = &odp;
        walk.slide = slide;
        walk.fixed = fixed;
        qw_odp_walk_shapes(&walk, page);
        pages++;
    }
    qw_buffer_free(&buffer);
    if (pages == 0) {
        return qw_odp_set_error(&odp, QW_STATUS_ERR_FORMAT,
                                "office/odp_no_pages",
                                "the presentation has no readable pages", NULL);
    }
    return QW_STATUS_OK;
}

/* ------------------------------------------------------------ provider --- */

static const char *const qw_odp_formats[] = {"odp"};
static const QwExtension qw_odp_extensions[] = {{".odp", "odp"}};
static const char *const qw_odp_oracles[] = {"libreoffice", "odfpy"};

static const QwProvider qw_odp_provider_descriptor = {
    "odp",
    "1",
    qw_odp_formats,
    1,
    qw_odp_extensions,
    1,
    {QW_VIEW_MASK(QW_VIEW_PRESENTATION) | QW_VIEW_MASK(QW_VIEW_FIXED),
     QW_TIER_T1, QW_QUALITY_A, QW_REPAIR_MASK_R1 | QW_REPAIR_MASK_R2,
     qw_odp_read},
    {NULL, 0, 0, 0, 0, QW_TIER_T3, QW_QUALITY_C, NULL},
    {0, 0, 0, 0, 0, 0, 0},
    {"corpus/quirewise-office/odp@1.0", qw_odp_oracles, 2, "reports/quirewise-office/odp.json"},
    NULL,
    0};

const QwProvider *quirewise_odp_provider(void) {
    return &qw_odp_provider_descriptor;
}
