#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quirewise/office/office.h"
#include "office_internal.h"

/* ------------------------------------------------------------ constants -- */

static const char qw_docx_w_ns[] =
    "http://schemas.openxmlformats.org/wordprocessingml/2006/main";
static const char qw_docx_r_ns[] =
    "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
static const char qw_docx_wp_ns[] =
    "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing";
static const char qw_docx_a_ns[] =
    "http://schemas.openxmlformats.org/drawingml/2006/main";
static const char qw_docx_cp_ns[] =
    "http://schemas.openxmlformats.org/package/2006/metadata/core-properties";
static const char qw_docx_dc_ns[] = "http://purl.org/dc/elements/1.1/";
static const char qw_docx_dcterms_ns[] = "http://purl.org/dc/terms/";

/* --------------------------------------------------------------- model --- */

typedef struct QwDocxStyle {
    char *id;
    char *name;
} QwDocxStyle;

typedef struct QwDocxNumber {
    char *num_id;
    char *abstract_id;
} QwDocxNumber;

typedef struct QwDocxLevel {
    char *abstract_id;
    char *format;
    int level;
} QwDocxLevel;

typedef struct QwDocxRel {
    char *id;
    char *target;
    char *type;
    int external;
} QwDocxRel;

typedef struct QwDocxCounter {
    char *num_id;
    int level;
    size_t value;
} QwDocxCounter;

typedef struct QwDocxDrawing {
    char *href;
    char *name;
    char *media_type;
    char *alt;
    uint32_t pixel_width;
    uint32_t pixel_height;
} QwDocxDrawing;

typedef struct QwDocx {
    QwArena *arena;
    QwDocumentBuilder *builder;
    QwReport *report;
    QwZip *zip;
    QwXmlDoc *document;
    QwLimits limits;

    QwDocxStyle *styles;
    size_t style_count;
    QwDocxNumber *numbers;
    size_t number_count;
    QwDocxLevel *levels;
    size_t level_count;
    QwDocxRel *rels;
    size_t rel_count;
    QwDocxCounter *counters;
    size_t counter_count;

    size_t block_count;
    int warned_image;
    int warned_footnote;
    int warned_merge;
} QwDocx;

/* --------------------------------------------------------------- utils --- */

static int qw_docx_ci_equal(const char *left, const char *right) {
    while (*left != '\0' && *right != '\0') {
        if (tolower((unsigned char)*left) != tolower((unsigned char)*right)) {
            return 0;
        }
        left++;
        right++;
    }
    return *left == '\0' && *right == '\0';
}

static int qw_docx_ci_starts_with(const char *text, const char *prefix) {
    while (*prefix != '\0') {
        if (*text == '\0' ||
            tolower((unsigned char)*text) != tolower((unsigned char)*prefix)) {
            return 0;
        }
        text++;
        prefix++;
    }
    return 1;
}

static char *qw_docx_strdup(QwDocx *docx, const char *text) {
    return qw_arena_strdup(docx->arena, text);
}

static int qw_docx_set_error(QwDocx *docx, QwStatus status, const char *code,
                             const char *message, const char *location) {
    QwError error;
    qw_error_set(&error, status, code, message);
    if (location != NULL) {
        qw_error_set_location(&error, location);
    }
    if (docx->report != NULL) {
        qw_report_set_error(docx->report, &error);
    }
    return status;
}

static void qw_docx_warn(QwDocx *docx, const char *code, const char *message,
                         const char *location) {
    if (docx->report != NULL) {
        qw_report_add_warning(docx->report, code, message, location);
    }
}

static const char *qw_docx_val(QwDocx *docx, const QwXmlNode *node) {
    (void)docx;
    return qw_xml_attr(node, qw_docx_w_ns, "val");
}

static int qw_docx_truthy(QwDocx *docx, const QwXmlNode *node) {
    const char *value = qw_docx_val(docx, node);
    if (value == NULL || value[0] == '\0') {
        return 1;
    }
    return !(qw_docx_ci_equal(value, "0") || qw_docx_ci_equal(value, "false") ||
             qw_docx_ci_equal(value, "none") || qw_docx_ci_equal(value, "off"));
}

/* ---------------------------------------------------------- part loaders -- */

QwXmlDoc *qw_office_load_xml(QwZip *zip, const char *name,
                                   QwArena *arena, QwReport *report,
                                   QwError *error) {
    const QwZipEntry *entry = qw_zip_find(zip, name);
    QwBuffer buffer;
    QwXmlDoc *doc;
    int status;

    (void)report;
    if (entry == NULL) {
        return NULL;
    }
    qw_buffer_init(&buffer);
    status = qw_zip_read(zip, entry, &buffer, error);
    if (status != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        return NULL;
    }
    doc = qw_xml_parse(arena, buffer.data, buffer.size, NULL, error);
    qw_buffer_free(&buffer);
    return doc;
}

static void qw_docx_load_styles(QwDocx *docx) {
    QwXmlDoc *styles =
        qw_office_load_xml(docx->zip, "word/styles.xml", docx->arena,
                           docx->report, NULL);
    const QwXmlNode *root;
    size_t i;

    if (styles == NULL) {
        qw_docx_warn(docx, "office/part_missing",
                     "the styles part is missing; headings fall back to style ids",
                     "word/styles.xml");
        return;
    }
    root = qw_xml_root(styles);
    if (root == NULL) {
        return;
    }
    for (i = 0; i < root->child_count; i++) {
        const QwXmlNode *style = root->children[i];
        const QwXmlNode *name_node;
        const char *type;
        const char *style_id;
        const char *name;
        QwDocxStyle *grown;
        if (style->kind != QW_XML_ELEMENT ||
            strcmp(style->local, "style") != 0) {
            continue;
        }
        type = qw_xml_attr(style, qw_docx_w_ns, "type");
        if (type != NULL && !qw_docx_ci_equal(type, "paragraph")) {
            continue;
        }
        style_id = qw_xml_attr(style, qw_docx_w_ns, "styleId");
        name_node = qw_xml_child(style, qw_docx_w_ns, "name");
        name = name_node != NULL ? qw_docx_val(docx, name_node) : NULL;
        if (style_id == NULL) {
            continue;
        }
        grown = (QwDocxStyle *)qw_arena_alloc(
            docx->arena, (docx->style_count + 1u) * sizeof(QwDocxStyle),
            sizeof(void *));
        if (grown == NULL) {
            return;
        }
        if (docx->styles != NULL && docx->style_count > 0) {
            memcpy(grown, docx->styles, docx->style_count * sizeof(QwDocxStyle));
        }
        grown[docx->style_count].id = qw_docx_strdup(docx, style_id);
        grown[docx->style_count].name =
            qw_docx_strdup(docx, name != NULL ? name : style_id);
        docx->styles = grown;
        docx->style_count++;
    }
}

static void qw_docx_load_numbering(QwDocx *docx) {
    QwXmlDoc *numbering =
        qw_office_load_xml(docx->zip, "word/numbering.xml", docx->arena,
                           docx->report, NULL);
    const QwXmlNode *root;
    size_t i;

    if (numbering == NULL) {
        return;
    }
    root = qw_xml_root(numbering);
    if (root == NULL) {
        return;
    }
    for (i = 0; i < root->child_count; i++) {
        const QwXmlNode *node = root->children[i];
        if (node->kind != QW_XML_ELEMENT) {
            continue;
        }
        if (strcmp(node->local, "abstractNum") == 0) {
            const char *abstract_id =
                qw_xml_attr(node, qw_docx_w_ns, "abstractNumId");
            size_t l;
            if (abstract_id == NULL) {
                continue;
            }
            for (l = 0; l < node->child_count; l++) {
                const QwXmlNode *level = node->children[l];
                const QwXmlNode *format;
                const char *level_value;
                QwDocxLevel *grown;
                if (level->kind != QW_XML_ELEMENT ||
                    strcmp(level->local, "lvl") != 0) {
                    continue;
                }
                level_value = qw_xml_attr(level, qw_docx_w_ns, "ilvl");
                format = qw_xml_child(level, qw_docx_w_ns, "numFmt");
                grown = (QwDocxLevel *)qw_arena_alloc(
                    docx->arena, (docx->level_count + 1u) * sizeof(QwDocxLevel),
                    sizeof(void *));
                if (grown == NULL) {
                    return;
                }
                if (docx->levels != NULL && docx->level_count > 0) {
                    memcpy(grown, docx->levels,
                           docx->level_count * sizeof(QwDocxLevel));
                }
                grown[docx->level_count].abstract_id =
                    qw_docx_strdup(docx, abstract_id);
                grown[docx->level_count].format = qw_docx_strdup(
                    docx, format != NULL ? qw_docx_val(docx, format) : "decimal");
                grown[docx->level_count].level =
                    level_value != NULL ? atoi(level_value) : 0;
                docx->levels = grown;
                docx->level_count++;
            }
        } else if (strcmp(node->local, "num") == 0) {
            const QwXmlNode *abstract_node =
                qw_xml_child(node, qw_docx_w_ns, "abstractNumId");
            const char *num_id = qw_xml_attr(node, qw_docx_w_ns, "numId");
            QwDocxNumber *grown;
            if (num_id == NULL || abstract_node == NULL) {
                continue;
            }
            grown = (QwDocxNumber *)qw_arena_alloc(
                docx->arena, (docx->number_count + 1u) * sizeof(QwDocxNumber),
                sizeof(void *));
            if (grown == NULL) {
                return;
            }
            if (docx->numbers != NULL && docx->number_count > 0) {
                memcpy(grown, docx->numbers,
                       docx->number_count * sizeof(QwDocxNumber));
            }
            grown[docx->number_count].num_id = qw_docx_strdup(docx, num_id);
            grown[docx->number_count].abstract_id =
                qw_docx_strdup(docx, qw_docx_val(docx, abstract_node));
            docx->numbers = grown;
            docx->number_count++;
        }
    }
}

static void qw_docx_load_rels(QwDocx *docx) {
    QwXmlDoc *rels =
        qw_office_load_xml(docx->zip, "word/_rels/document.xml.rels",
                           docx->arena, docx->report, NULL);
    const QwXmlNode *root;
    size_t i;

    if (rels == NULL) {
        return;
    }
    root = qw_xml_root(rels);
    if (root == NULL) {
        return;
    }
    for (i = 0; i < root->child_count; i++) {
        const QwXmlNode *rel = root->children[i];
        const char *id;
        const char *target;
        QwDocxRel *grown;
        if (rel->kind != QW_XML_ELEMENT ||
            strcmp(rel->local, "Relationship") != 0) {
            continue;
        }
        id = qw_xml_attr_any(rel, "Id");
        target = qw_xml_attr_any(rel, "Target");
        if (id == NULL || target == NULL) {
            continue;
        }
        grown = (QwDocxRel *)qw_arena_alloc(
            docx->arena, (docx->rel_count + 1u) * sizeof(QwDocxRel),
            sizeof(void *));
        if (grown == NULL) {
            return;
        }
        if (docx->rels != NULL && docx->rel_count > 0) {
            memcpy(grown, docx->rels, docx->rel_count * sizeof(QwDocxRel));
        }
        grown[docx->rel_count].id = qw_docx_strdup(docx, id);
        grown[docx->rel_count].target = qw_docx_strdup(docx, target);
        grown[docx->rel_count].type =
            qw_docx_strdup(docx, qw_xml_attr_any(rel, "Type"));
        grown[docx->rel_count].external =
            qw_xml_attr_any(rel, "TargetMode") != NULL &&
            qw_docx_ci_equal(qw_xml_attr_any(rel, "TargetMode"),
                             "External");
        docx->rels = grown;
        docx->rel_count++;
    }
}

static const QwDocxRel *qw_docx_rel(QwDocx *docx, const char *id) {
    size_t i;
    if (id == NULL) {
        return NULL;
    }
    for (i = 0; i < docx->rel_count; i++) {
        if (strcmp(docx->rels[i].id, id) == 0) {
            return &docx->rels[i];
        }
    }
    return NULL;
}

static const char *qw_docx_style_name(QwDocx *docx, const char *style_id) {
    size_t i;
    if (style_id == NULL) {
        return NULL;
    }
    for (i = 0; i < docx->style_count; i++) {
        if (qw_docx_ci_equal(docx->styles[i].id, style_id)) {
            return docx->styles[i].name;
        }
    }
    return NULL;
}

/* 1..6 for a heading style, 1 for Title, 0 otherwise. */
static int qw_docx_heading_level(QwDocx *docx, const char *style_id) {
    const char *name;
    const char *cursor;
    if (style_id == NULL) {
        return 0;
    }
    name = qw_docx_style_name(docx, style_id);
    if (name == NULL) {
        name = style_id;
    }
    if (qw_docx_ci_equal(name, "title")) {
        return 1;
    }
    if (qw_docx_ci_starts_with(name, "heading")) {
        cursor = name + 7;
        while (*cursor == ' ' || *cursor == '\t') {
            cursor++;
        }
        if (*cursor >= '1' && *cursor <= '6' &&
            (cursor[1] == '\0' || !isdigit((unsigned char)cursor[1]))) {
            return (int)(*cursor - '0');
        }
    }
    if (qw_docx_ci_starts_with(style_id, "heading")) {
        cursor = style_id + 7;
        while (*cursor == ' ' || *cursor == '\t') {
            cursor++;
        }
        if (*cursor >= '1' && *cursor <= '6' &&
            (cursor[1] == '\0' || !isdigit((unsigned char)cursor[1]))) {
            return (int)(*cursor - '0');
        }
    }
    return 0;
}

static const char *qw_docx_list_format(QwDocx *docx, const char *num_id,
                                       int level) {
    size_t i;
    const char *abstract_id = NULL;
    for (i = 0; i < docx->number_count; i++) {
        if (num_id != NULL && strcmp(docx->numbers[i].num_id, num_id) == 0) {
            abstract_id = docx->numbers[i].abstract_id;
            break;
        }
    }
    if (abstract_id == NULL) {
        return NULL;
    }
    for (i = 0; i < docx->level_count; i++) {
        if (strcmp(docx->levels[i].abstract_id, abstract_id) == 0 &&
            docx->levels[i].level == level) {
            return docx->levels[i].format;
        }
    }
    return NULL;
}

/* ------------------------------------------------------------- drawings -- */

static const QwXmlNode *qw_docx_find_descendant(
    const QwXmlNode *node, const char *uri, const char *local, int depth) {
    size_t i;
    if (node == NULL || depth > 32) {
        return NULL;
    }
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        const QwXmlNode *found;
        if (child->kind != QW_XML_ELEMENT) {
            continue;
        }
        if ((uri == NULL || (child->uri != NULL && strcmp(child->uri, uri) == 0)) &&
            strcmp(child->local, local) == 0) {
            return child;
        }
        found = qw_docx_find_descendant(child, uri, local, depth + 1);
        if (found != NULL) {
            return found;
        }
    }
    return NULL;
}

static int qw_docx_scan_drawings(QwDocx *docx, const QwXmlNode *node,
                                 QwDocxDrawing **drawings, size_t *count,
                                 int depth) {
    size_t i;
    if (node == NULL || depth > 64) {
        return 0;
    }
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        if (child->kind != QW_XML_ELEMENT) {
            continue;
        }
        if (strcmp(child->local, "drawing") == 0 &&
            child->uri != NULL &&
            strcmp(child->uri, qw_docx_w_ns) == 0) {
            const QwXmlNode *blip =
                qw_docx_find_descendant(child, qw_docx_a_ns, "blip", 0);
            const char *embed =
                blip != NULL ? qw_xml_attr(blip, qw_docx_r_ns, "embed")
                             : NULL;
            const QwDocxRel *rel = qw_docx_rel(docx, embed);
            const QwXmlNode *extent =
                qw_docx_find_descendant(child, qw_docx_wp_ns, "extent", 0);
            const QwXmlNode *doc_pr =
                qw_docx_find_descendant(child, qw_docx_wp_ns, "docPr", 0);
            QwDocxDrawing *grown = (QwDocxDrawing *)qw_arena_alloc(
                docx->arena, (*count + 1u) * sizeof(QwDocxDrawing),
                sizeof(void *));
            QwDocxDrawing *drawing;
            if (grown == NULL) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            if (*drawings != NULL && *count > 0) {
                memcpy(grown, *drawings, *count * sizeof(QwDocxDrawing));
            }
            drawing = &grown[*count];
            memset(drawing, 0, sizeof(*drawing));
            if (rel != NULL) {
                drawing->href = qw_docx_strdup(docx, rel->target);
                {
                    const char *slash = strrchr(rel->target, '/');
                    drawing->name =
                        qw_docx_strdup(docx, slash != NULL ? slash + 1 : rel->target);
                }
                {
                    size_t target_length = strlen(rel->target);
                    if (target_length > 4 &&
                        qw_docx_ci_equal(rel->target + target_length - 4,
                                         ".png")) {
                        drawing->media_type = qw_docx_strdup(docx, "image/png");
                    } else if (target_length > 4 &&
                               (qw_docx_ci_equal(rel->target + target_length - 4,
                                                 ".jpg") ||
                                qw_docx_ci_equal(rel->target + target_length - 4,
                                                 ".jpeg"))) {
                        drawing->media_type = qw_docx_strdup(docx, "image/jpeg");
                    }
                }
            }
            if (doc_pr != NULL) {
                const char *descr = qw_xml_attr_any(doc_pr, "descr");
                if (descr != NULL && descr[0] != '\0') {
                    drawing->alt = qw_docx_strdup(docx, descr);
                }
            }
            if (extent != NULL) {
                const char *cx = qw_xml_attr_any(extent, "cx");
                const char *cy = qw_xml_attr_any(extent, "cy");
                if (cx != NULL) {
                    drawing->pixel_width = (uint32_t)(atoll(cx) / 9525);
                }
                if (cy != NULL) {
                    drawing->pixel_height = (uint32_t)(atoll(cy) / 9525);
                }
            }
            *drawings = grown;
            (*count)++;
            continue;
        }
        {
            int status =
                qw_docx_scan_drawings(docx, child, drawings, count, depth + 1);
            if (status != QW_STATUS_OK) {
                return status;
            }
        }
    }
    return QW_STATUS_OK;
}

/* --------------------------------------------------------------- blocks -- */

static QwBlock *qw_docx_add_block(QwDocx *docx, QwSection *section,
                                  QwBlockKind kind) {
    QwBlock *block;
    if (docx->limits.max_blocks > 0 &&
        docx->block_count >= docx->limits.max_blocks) {
        qw_docx_set_error(docx, QW_STATUS_ERR_RESOURCE_LIMIT,
                          "office/block_budget",
                          "the document exceeds the configured block budget",
                          NULL);
        return NULL;
    }
    block = qw_flow_section_add_block(section, kind);
    if (block != NULL) {
        docx->block_count++;
        block->has_confidence = 1;
        block->confidence = 0.9;
    }
    return block;
}

static void qw_docx_append_run(QwDocx *docx, QwBlock *block, const char *text,
                               size_t size, uint32_t flags, const char *href,
                               double font_size, uint32_t color) {
    QwRun *run;
    if (block == NULL || size == 0) {
        return;
    }
    run = qw_block_add_run(block);
    if (run == NULL) {
        return;
    }
    run->text = qw_arena_strndup(docx->arena, text, size);
    run->style.flags = flags;
    run->style.font_size = font_size;
    run->style.color = color;
    run->href = href;
    run->has_confidence = 1;
    run->confidence = 0.9;
}

static uint32_t qw_docx_run_flags(QwDocx *docx, const QwXmlNode *run_props,
                                  double *font_size, uint32_t *color) {
    uint32_t flags = 0;
    size_t i;
    for (i = 0; i < run_props->child_count; i++) {
        const QwXmlNode *node = run_props->children[i];
        if (node->kind != QW_XML_ELEMENT) {
            continue;
        }
        if (strcmp(node->local, "b") == 0) {
            if (qw_docx_truthy(docx, node)) {
                flags |= QW_STYLE_BOLD;
            }
        } else if (strcmp(node->local, "i") == 0) {
            if (qw_docx_truthy(docx, node)) {
                flags |= QW_STYLE_ITALIC;
            }
        } else if (strcmp(node->local, "u") == 0) {
            const char *value = qw_docx_val(docx, node);
            if (value == NULL || !qw_docx_ci_equal(value, "none")) {
                flags |= QW_STYLE_UNDERLINE;
            }
        } else if (strcmp(node->local, "strike") == 0) {
            if (qw_docx_truthy(docx, node)) {
                flags |= QW_STYLE_STRIKETHROUGH;
            }
        } else if (strcmp(node->local, "vertAlign") == 0) {
            const char *value = qw_docx_val(docx, node);
            if (value != NULL && qw_docx_ci_equal(value, "superscript")) {
                flags |= QW_STYLE_SUPERSCRIPT;
            } else if (value != NULL && qw_docx_ci_equal(value, "subscript")) {
                flags |= QW_STYLE_SUBSCRIPT;
            }
        } else if (strcmp(node->local, "rStyle") == 0) {
            const char *value = qw_docx_val(docx, node);
            if (value != NULL &&
                (qw_docx_ci_equal(value, "Code") ||
                 qw_docx_ci_equal(value, "HTMLCode"))) {
                flags |= QW_STYLE_CODE;
            }
        } else if (strcmp(node->local, "sz") == 0) {
            const char *value = qw_docx_val(docx, node);
            if (value != NULL) {
                *font_size = atof(value) / 2.0;
            }
        } else if (strcmp(node->local, "color") == 0) {
            const char *value = qw_docx_val(docx, node);
            if (value != NULL && strlen(value) == 6) {
                unsigned long rgb = strtoul(value, NULL, 16);
                *color = 0xFF000000u | (uint32_t)rgb;
            }
        }
    }
    return flags;
}

static void qw_docx_walk_runs(QwDocx *docx, QwBlock *block,
                              const QwXmlNode *node, uint32_t flags,
                              const char *href) {
    size_t i;
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        if (child->kind != QW_XML_ELEMENT) {
            continue;
        }
        if (child->uri != NULL && strcmp(child->uri, qw_docx_w_ns) == 0) {
            if (strcmp(child->local, "r") == 0) {
                const QwXmlNode *run_props =
                    qw_xml_child(child, qw_docx_w_ns, "rPr");
                uint32_t run_flags = flags;
                double font_size = 0;
                uint32_t color = 0;
                size_t k;
                if (run_props != NULL) {
                    run_flags |=
                        qw_docx_run_flags(docx, run_props, &font_size, &color);
                }
                for (k = 0; k < child->child_count; k++) {
                    const QwXmlNode *part = child->children[k];
                    if (part->kind != QW_XML_ELEMENT) {
                        continue;
                    }
                    if (strcmp(part->local, "t") == 0) {
                        const char *text = qw_xml_text(docx->document, part);
                        if (text != NULL && text[0] != '\0') {
                            qw_docx_append_run(docx, block, text, strlen(text),
                                               run_flags, href, font_size, color);
                        }
                    } else if (strcmp(part->local, "tab") == 0) {
                        qw_docx_append_run(docx, block, "\t", 1, run_flags, href,
                                           font_size, color);
                    } else if (strcmp(part->local, "br") == 0 ||
                               strcmp(part->local, "cr") == 0) {
                        const char *type = qw_xml_attr_any(part, "type");
                        if (type == NULL || !qw_docx_ci_equal(type, "page")) {
                            qw_docx_append_run(docx, block, "\n", 1, run_flags,
                                               href, font_size, color);
                        }
                    } else if (strcmp(part->local, "noBreakHyphen") == 0) {
                        qw_docx_append_run(docx, block, "-", 1, run_flags, href,
                                           font_size, color);
                    }
                }
                continue;
            }
            if (strcmp(child->local, "hyperlink") == 0) {
                const char *rel_id =
                    qw_xml_attr(child, qw_docx_r_ns, "id");
                const QwDocxRel *rel = qw_docx_rel(docx, rel_id);
                qw_docx_walk_runs(docx, block, child, flags,
                                  rel != NULL ? rel->target : href);
                continue;
            }
            if (strcmp(child->local, "del") == 0) {
                continue;
            }
            if (strcmp(child->local, "footnoteReference") == 0 ||
                strcmp(child->local, "endnoteReference") == 0) {
                if (!docx->warned_footnote) {
                    docx->warned_footnote = 1;
                    qw_docx_warn(docx, "office/footnote_not_preserved",
                                 "footnote references are dropped by this reader",
                                 "word/document.xml");
                }
                continue;
            }
            if (strcmp(child->local, "drawing") == 0 ||
                strcmp(child->local, "pict") == 0 ||
                strcmp(child->local, "object") == 0) {
                if (!docx->warned_image) {
                    docx->warned_image = 1;
                    qw_docx_warn(docx, "office/image_not_extracted",
                                 "inline images are referenced by name but their bytes are not embedded yet",
                                 "word/media");
                }
                continue;
            }
            if (strcmp(child->local, "ins") == 0 ||
                strcmp(child->local, "sdt") == 0 ||
                strcmp(child->local, "sdtContent") == 0 ||
                strcmp(child->local, "smartTag") == 0 ||
                strcmp(child->local, "customXml") == 0 ||
                strcmp(child->local, "fldSimple") == 0 ||
                strcmp(child->local, "dir") == 0 ||
                strcmp(child->local, "bdo") == 0) {
                qw_docx_walk_runs(docx, block, child, flags, href);
                continue;
            }
        } else if (child->local != NULL && strcmp(child->local, "drawing") == 0) {
            continue;
        }
    }
}

static int qw_docx_scan_text(QwDocx *docx, const QwXmlNode *node,
                             int *has_text, int *has_page_break, int depth) {
    size_t i;
    if (node == NULL || depth > 64) {
        return 0;
    }
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        if (child->kind != QW_XML_ELEMENT) {
            continue;
        }
        if (child->local == NULL) {
            continue;
        }
        if (strcmp(child->local, "t") == 0) {
            const char *text = qw_xml_text(docx->document, child);
            if (text != NULL) {
                const char *cursor = text;
                while (*cursor != '\0') {
                    if (!isspace((unsigned char)*cursor)) {
                        *has_text = 1;
                        break;
                    }
                    cursor++;
                }
            }
        } else if (strcmp(child->local, "tab") == 0) {
            *has_text = 1;
        } else if (strcmp(child->local, "br") == 0 ||
                   strcmp(child->local, "cr") == 0) {
            const char *type = qw_xml_attr_any(child, "type");
            if (type != NULL && qw_docx_ci_equal(type, "page")) {
                *has_page_break = 1;
            } else {
                *has_text = 1;
            }
        }
        qw_docx_scan_text(docx, child, has_text, has_page_break, depth + 1);
    }
    return 0;
}

static const char *qw_docx_cell_text(QwDocx *docx, const QwXmlNode *cell) {
    QwBuffer buffer;
    size_t i;
    int first = 1;
    qw_buffer_init(&buffer);
    for (i = 0; i < cell->child_count; i++) {
        const QwXmlNode *child = cell->children[i];
        const char *text;
        if (child->kind != QW_XML_ELEMENT ||
            strcmp(child->local, "p") != 0) {
            continue;
        }
        text = qw_xml_text(docx->document, child);
        if (text == NULL || text[0] == '\0') {
            continue;
        }
        if (!first) {
            qw_buffer_append_byte(&buffer, '\n');
        }
        qw_buffer_append(&buffer, text, strlen(text));
        first = 0;
    }
    if (qw_buffer_terminate(&buffer) != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        return NULL;
    }
    {
        const char *result =
            qw_arena_strdup(docx->arena, (const char *)buffer.data);
        qw_buffer_free(&buffer);
        return result;
    }
}

static int qw_docx_embed_image(QwDocx *docx, QwImage *image,
                               const char *href) {
    const QwZipEntry *entry;
    QwBuffer buffer;
    QwError error;
    uint8_t *copy;
    if (docx->zip == NULL || href == NULL) {
        return 0;
    }
    entry = qw_zip_find(docx->zip, href);
    if (entry == NULL && href[0] == '/') {
        entry = qw_zip_find(docx->zip, href + 1);
    }
    if (entry == NULL) {
        char path[512];
        if (href[0] == '/') {
            snprintf(path, sizeof(path), "word%s", href);
        } else {
            snprintf(path, sizeof(path), "word/%s", href);
        }
        entry = qw_zip_find(docx->zip, path);
    }
    if (entry == NULL) {
        return 0;
    }
    qw_buffer_init(&buffer);
    qw_error_clear(&error);
    if (qw_zip_read(docx->zip, entry, &buffer, &error) != QW_STATUS_OK ||
        buffer.size == 0u) {
        qw_buffer_free(&buffer);
        return 0;
    }
    copy = (uint8_t *)qw_arena_alloc(docx->arena, buffer.size, 1);
    if (copy == NULL) {
        qw_buffer_free(&buffer);
        return 0;
    }
    memcpy(copy, buffer.data, buffer.size);
    image->data = copy;
    image->size = buffer.size;
    qw_buffer_free(&buffer);
    return 1;
}

static int qw_docx_emit_figure(QwDocx *docx, QwSection *section,
                               const QwDocxDrawing *drawing) {
    QwBlock *block = qw_docx_add_block(docx, section, QW_BLOCK_FIGURE);
    QwImage image;
    if (block == NULL) {
        return QW_STATUS_ERR_RESOURCE_LIMIT;
    }
    memset(&image, 0, sizeof(image));
    image.href = drawing->href;
    image.name = drawing->name;
    image.media_type = drawing->media_type;
    image.alt = drawing->alt;
    image.pixel_width = drawing->pixel_width;
    image.pixel_height = drawing->pixel_height;
    (void)qw_docx_embed_image(docx, &image, drawing->href);
    if (qw_block_set_figure(block, &image, NULL) != QW_STATUS_OK) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    return QW_STATUS_OK;
}

static size_t qw_docx_next_ordinal(QwDocx *docx, const char *num_id, int level) {
    size_t i;
    QwDocxCounter *grown;
    for (i = 0; i < docx->counter_count; i++) {
        if (strcmp(docx->counters[i].num_id, num_id) == 0 &&
            docx->counters[i].level == level) {
            docx->counters[i].value++;
            return docx->counters[i].value;
        }
    }
    grown = (QwDocxCounter *)qw_arena_alloc(
        docx->arena, (docx->counter_count + 1u) * sizeof(QwDocxCounter),
        sizeof(void *));
    if (grown == NULL) {
        return 1;
    }
    if (docx->counters != NULL && docx->counter_count > 0) {
        memcpy(grown, docx->counters,
               docx->counter_count * sizeof(QwDocxCounter));
    }
    grown[docx->counter_count].num_id = qw_docx_strdup(docx, num_id);
    grown[docx->counter_count].level = level;
    grown[docx->counter_count].value = 1;
    docx->counters = grown;
    docx->counter_count++;
    return 1;
}

static int qw_docx_emit_paragraph(QwDocx *docx, QwSection *section,
                                  const QwXmlNode *paragraph) {
    const QwXmlNode *props =
        qw_xml_child(paragraph, qw_docx_w_ns, "pPr");
    const QwXmlNode *style_node = NULL;
    const QwXmlNode *num_props = NULL;
    const char *style_id = NULL;
    const char *num_id = NULL;
    int level = 0;
    int heading = 0;
    int has_text = 0;
    int has_page_break = 0;
    QwDocxDrawing *drawings = NULL;
    size_t drawing_count = 0;
    QwBlock *block;
    QwBlockKind kind = QW_BLOCK_PARAGRAPH;
    int status;

    if (props != NULL) {
        style_node = qw_xml_child(props, qw_docx_w_ns, "pStyle");
        num_props = qw_xml_child(props, qw_docx_w_ns, "numPr");
        if (style_node != NULL) {
            style_id = qw_docx_val(docx, style_node);
        }
        if (num_props != NULL) {
            const QwXmlNode *ilvl =
                qw_xml_child(num_props, qw_docx_w_ns, "ilvl");
            const QwXmlNode *num =
                qw_xml_child(num_props, qw_docx_w_ns, "numId");
            if (num != NULL) {
                num_id = qw_docx_val(docx, num);
            }
            if (ilvl != NULL) {
                level = atoi(qw_docx_val(docx, ilvl));
            }
        }
        if (style_id == NULL) {
            const QwXmlNode *outline =
                qw_xml_child(props, qw_docx_w_ns, "outlineLvl");
            if (outline != NULL) {
                int outline_level = atoi(qw_docx_val(docx, outline));
                if (outline_level >= 0 && outline_level < 9) {
                    heading = outline_level + 1;
                }
            }
        }
    }
    heading = qw_docx_heading_level(docx, style_id);
    if (heading > 6) {
        heading = 6;
    }

    qw_docx_scan_text(docx, paragraph, &has_text, &has_page_break, 0);
    status = qw_docx_scan_drawings(docx, paragraph, &drawings, &drawing_count, 0);
    if (status != QW_STATUS_OK) {
        return status;
    }

    if (!has_text && drawing_count > 0) {
        size_t i;
        for (i = 0; i < drawing_count; i++) {
            status = qw_docx_emit_figure(docx, section, &drawings[i]);
            if (status != QW_STATUS_OK) {
                return status;
            }
        }
        return QW_STATUS_OK;
    }
    if (!has_text) {
        if (has_page_break) {
            block = qw_docx_add_block(docx, section, QW_BLOCK_PAGE_BREAK);
            if (block == NULL) {
                return QW_STATUS_ERR_RESOURCE_LIMIT;
            }
        }
        return QW_STATUS_OK;
    }

    if (heading > 0) {
        kind = QW_BLOCK_HEADING;
    } else if (num_id != NULL) {
        kind = QW_BLOCK_LIST;
    }
    block = qw_docx_add_block(docx, section, kind);
    if (block == NULL) {
        return QW_STATUS_ERR_RESOURCE_LIMIT;
    }
    if (kind == QW_BLOCK_HEADING) {
        block->heading_level = heading;
    } else if (kind == QW_BLOCK_LIST) {
        const char *format = qw_docx_list_format(docx, num_id, level);
        int ordered = format != NULL && !qw_docx_ci_equal(format, "bullet") &&
                      !qw_docx_ci_equal(format, "none");
        block->list.kind = ordered ? QW_LIST_ORDERED : QW_LIST_UNORDERED;
        block->list.level = (size_t)(level + 1);
        block->list.marker = ordered ? "1." : "-";
        block->list.ordinal = qw_docx_next_ordinal(docx, num_id, level);
    }
    qw_docx_walk_runs(docx, block, paragraph, 0, NULL);
    if (has_page_break) {
        /* A mixed paragraph with a page break: emit the break after the text. */
        block = qw_docx_add_block(docx, section, QW_BLOCK_PAGE_BREAK);
        if (block == NULL) {
            return QW_STATUS_ERR_RESOURCE_LIMIT;
        }
    }
    return QW_STATUS_OK;
}

static int qw_docx_emit_table(QwDocx *docx, QwSection *section,
                              const QwXmlNode *table) {
    size_t rows = 0;
    size_t columns = 0;
    size_t i;
    int has_header = 0;
    QwBlock *block;
    size_t row_index = 0;

    for (i = 0; i < table->child_count; i++) {
        const QwXmlNode *row = table->children[i];
        size_t cells = 0;
        size_t k;
        if (row->kind != QW_XML_ELEMENT ||
            strcmp(row->local, "tr") != 0) {
            continue;
        }
        rows++;
        for (k = 0; k < row->child_count; k++) {
            const QwXmlNode *cell = row->children[k];
            if (cell->kind != QW_XML_ELEMENT ||
                strcmp(cell->local, "tc") != 0) {
                continue;
            }
            {
                const QwXmlNode *cell_props =
                    qw_xml_child(cell, qw_docx_w_ns, "tcPr");
                const QwXmlNode *span =
                    cell_props != NULL
                        ? qw_xml_child(cell_props, qw_docx_w_ns, "gridSpan")
                        : NULL;
                cells += span != NULL ? (size_t)atoi(qw_docx_val(docx, span))
                                      : 1u;
            }
        }
        if (cells > columns) {
            columns = cells;
        }
        if (rows == 1) {
            const QwXmlNode *row_props =
                qw_xml_child(row, qw_docx_w_ns, "trPr");
            has_header = row_props != NULL &&
                         qw_xml_child(row_props, qw_docx_w_ns,
                                             "tblHeader") != NULL;
        }
    }
    if (rows == 0 || columns == 0) {
        return QW_STATUS_OK;
    }
    block = qw_docx_add_block(docx, section, QW_BLOCK_TABLE);
    if (block == NULL) {
        return QW_STATUS_ERR_RESOURCE_LIMIT;
    }
    if (qw_block_init_table(block, rows, columns, has_header) != QW_STATUS_OK) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    block->table.has_confidence = 1;
    block->table.confidence = 0.9;
    for (i = 0; i < table->child_count; i++) {
        const QwXmlNode *row = table->children[i];
        size_t column = 0;
        size_t k;
        if (row->kind != QW_XML_ELEMENT ||
            strcmp(row->local, "tr") != 0) {
            continue;
        }
        for (k = 0; k < row->child_count; k++) {
            const QwXmlNode *cell = row->children[k];
            const QwXmlNode *cell_props;
            const QwXmlNode *span;
            size_t column_span = 1;
            size_t j;
            QwCell *target;
            if (cell->kind != QW_XML_ELEMENT ||
                strcmp(cell->local, "tc") != 0) {
                continue;
            }
            cell_props = qw_xml_child(cell, qw_docx_w_ns, "tcPr");
            span = cell_props != NULL
                       ? qw_xml_child(cell_props, qw_docx_w_ns, "gridSpan")
                       : NULL;
            if (span != NULL) {
                column_span = (size_t)atoi(qw_docx_val(docx, span));
            }
            if (cell_props != NULL &&
                qw_xml_child(cell_props, qw_docx_w_ns, "vMerge") != NULL &&
                !docx->warned_merge) {
                docx->warned_merge = 1;
                qw_docx_warn(docx, "office/table_merge_not_preserved",
                             "vertical merges are flattened to empty cells",
                             "word/document.xml");
            }
            if (column_span == 0) {
                column_span = 1;
            }
            if (column + column_span > columns) {
                column_span = columns - column;
            }
            if (column >= columns) {
                break;
            }
            target = qw_table_cell(block, row_index, column);
            if (target != NULL) {
                target->column_span = column_span;
                target->is_header = has_header && row_index == 0;
                target->text = qw_docx_cell_text(docx, cell);
            }
            for (j = 1; j < column_span && column + j < columns; j++) {
                QwCell *covered = qw_table_cell(block, row_index, column + j);
                if (covered != NULL) {
                    covered->is_header = has_header && row_index == 0;
                }
            }
            column += column_span;
        }
        row_index++;
    }
    return QW_STATUS_OK;
}

static int qw_docx_walk_body(QwDocx *docx, QwSection *section,
                             const QwXmlNode *node);

static int qw_docx_walk_body(QwDocx *docx, QwSection *section,
                             const QwXmlNode *node) {
    size_t i;
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        int status;
        if (child->kind != QW_XML_ELEMENT || child->local == NULL) {
            continue;
        }
        if (child->uri != NULL && strcmp(child->uri, qw_docx_w_ns) != 0) {
            continue;
        }
        if (strcmp(child->local, "p") == 0) {
            status = qw_docx_emit_paragraph(docx, section, child);
        } else if (strcmp(child->local, "tbl") == 0) {
            status = qw_docx_emit_table(docx, section, child);
        } else if (strcmp(child->local, "sdt") == 0) {
            const QwXmlNode *content =
                qw_xml_child(child, qw_docx_w_ns, "sdtContent");
            status = content != NULL ? qw_docx_walk_body(docx, section, content)
                                     : QW_STATUS_OK;
        } else if (strcmp(child->local, "sectPr") == 0) {
            continue;
        } else {
            status = QW_STATUS_OK;
        }
        if (status != QW_STATUS_OK) {
            return status;
        }
    }
    return QW_STATUS_OK;
}

static void qw_docx_metadata(QwDocx *docx) {
    QwXmlDoc *core =
        qw_office_load_xml(docx->zip, "docProps/core.xml", docx->arena,
                           docx->report, NULL);
    const QwXmlNode *root;
    QwMetadata *metadata;
    const QwXmlNode *node;

    if (core == NULL) {
        qw_docx_warn(docx, "office/part_missing",
                     "the core properties part is missing; metadata is empty",
                     "docProps/core.xml");
        return;
    }
    root = qw_xml_root(core);
    metadata = qw_document_builder_metadata(docx->builder);
    if (root == NULL || metadata == NULL) {
        return;
    }
    node = qw_xml_child(root, qw_docx_dc_ns, "title");
    if (node != NULL) {
        metadata->title = qw_docx_strdup(docx, qw_xml_text(docx->document, node));
    }
    node = qw_xml_child(root, qw_docx_dc_ns, "creator");
    if (node != NULL) {
        metadata->author = qw_docx_strdup(docx, qw_xml_text(docx->document, node));
    }
    node = qw_xml_child(root, qw_docx_dc_ns, "subject");
    if (node != NULL) {
        metadata->subject = qw_docx_strdup(docx, qw_xml_text(docx->document, node));
    }
    node = qw_xml_child(root, qw_docx_dc_ns, "language");
    if (node != NULL) {
        metadata->language = qw_docx_strdup(docx, qw_xml_text(docx->document, node));
    }
    node = qw_xml_child(root, qw_docx_cp_ns, "keywords");
    if (node != NULL) {
        metadata->keywords = qw_docx_strdup(docx, qw_xml_text(docx->document, node));
    }
    node = qw_xml_child(root, qw_docx_dcterms_ns, "created");
    if (node != NULL) {
        metadata->created = qw_docx_strdup(docx, qw_xml_text(docx->document, node));
    }
    node = qw_xml_child(root, qw_docx_dcterms_ns, "modified");
    if (node != NULL) {
        metadata->modified = qw_docx_strdup(docx, qw_xml_text(docx->document, node));
    }
}

/* ---------------------------------------------------------------- read --- */

static int qw_docx_read(const QwProvider *provider, QwSource *source,
                        const QwReadOptions *options,
                        QwDocumentBuilder *builder, QwReport *report) {
    QwDocx docx;
    QwLimits limits;
    QwBuffer buffer;
    QwError error;
    const QwZipEntry *document_entry = NULL;
    const QwXmlNode *root;
    const QwXmlNode *body;
    QwSection *section;
    int repair_level = QW_REPAIR_NONE;
    int status;
    size_t i;

    (void)provider;
    memset(&docx, 0, sizeof(docx));
    docx.arena = qw_document_builder_arena(builder);
    docx.builder = builder;
    docx.report = report;
    qw_limits_init(&limits);
    if (options != NULL) {
        limits = options->limits;
        repair_level = options->repair_level;
    }
    qw_limits_apply_defaults(&limits);
    docx.limits = limits;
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
    docx.zip = qw_zip_open(docx.arena, buffer.data, buffer.size, &limits,
                                  &error);
    if (docx.zip == NULL) {
        qw_buffer_free(&buffer);
        if (report != NULL) {
            qw_report_set_error(report, &error);
        }
        return qw_error_is_set(&error) ? (QwStatus)error.status
                                       : QW_STATUS_ERR_FORMAT;
    }
    document_entry = qw_zip_find(docx.zip, "word/document.xml");
    if (document_entry == NULL && repair_level >= QW_REPAIR_R1) {
        for (i = 0; i < qw_zip_entry_count(docx.zip); i++) {
            const QwZipEntry *entry = qw_zip_entry_at(docx.zip, i);
            size_t length;
            if (entry == NULL || entry->name == NULL) {
                continue;
            }
            length = strlen(entry->name);
            if (length >= 12 &&
                strcmp(entry->name + length - 12, "document.xml") == 0) {
                document_entry = entry;
                qw_docx_warn(&docx, "office/part_relocated",
                             "the main document part was found by scanning the package",
                             entry->name);
                if (report != NULL) {
                    qw_report_add_repair_action(
                        report, QW_REPAIR_R1, QW_DAMAGE_STRUCTURE,
                        "office/recover_document",
                        "recovered the main document part by scanning the package",
                        0.8, 1);
                }
                break;
            }
        }
    }
    if (document_entry == NULL) {
if (repair_level >= QW_REPAIR_R2 &&
        qw_office_salvage_text(docx.zip, docx.arena, builder, report,
                                "docx")) {
        qw_buffer_free(&buffer);
        return QW_STATUS_OK;
    }
            qw_buffer_free(&buffer);
        status = qw_docx_set_error(&docx, QW_STATUS_ERR_FORMAT, "office/not_docx",
                                   "the package has no word/document.xml part",
                                   "word/document.xml");
        return status;
    }
    {
        QwBuffer part;
        qw_buffer_init(&part);
        status = qw_zip_read(docx.zip, document_entry, &part, &error);
        if (status != QW_STATUS_OK) {
            qw_buffer_free(&part);
            qw_buffer_free(&buffer);
            if (report != NULL) {
                qw_report_set_error(report, &error);
            }
            return status;
        }
        docx.document =
            qw_xml_parse(docx.arena, part.data, part.size, &limits, &error);
        qw_buffer_free(&part);
        if (docx.document == NULL) {
            if (repair_level >= QW_REPAIR_R2 &&
                qw_office_salvage_text(docx.zip, docx.arena, builder, report,
                                       "docx")) {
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
    qw_docx_load_styles(&docx);
    qw_docx_load_numbering(&docx);
    qw_docx_load_rels(&docx);
    qw_docx_metadata(&docx);

    qw_document_builder_set_provenance_confidence(builder, 0.9, 1);
    section = qw_builder_add_flow_section(builder);
    if (section == NULL) {
        qw_buffer_free(&buffer);
        return QW_STATUS_ERR_INTERNAL;
    }
    root = qw_xml_root(docx.document);
    body = root != NULL ? qw_xml_child(root, qw_docx_w_ns, "body") : NULL;
    if (body == NULL) {
        if (repair_level >= QW_REPAIR_R2 &&
            qw_office_salvage_text(docx.zip, docx.arena, builder, report,
                                   "docx")) {
            qw_buffer_free(&buffer);
            return QW_STATUS_OK;
        }
        qw_buffer_free(&buffer);
        status = qw_docx_set_error(&docx, QW_STATUS_ERR_FORMAT,
                                   "office/docx_malformed",
                                   "the main document part has no body", NULL);
        return status;
    }
    status = qw_docx_walk_body(&docx, section, body);
    qw_buffer_free(&buffer);
    return status;
}

/* ------------------------------------------------------------ provider --- */

static const char *const qw_docx_formats[] = {"docx"};
static const QwExtension qw_docx_extensions[] = {{".docx", "docx"}};
static const char *const qw_docx_oracles[] = {"python-docx", "libreoffice"};

static const char *const qw_docx_targets[] = {"docx"};

static const QwProvider qw_docx_provider_descriptor = {
    "docx",
    "1",
    qw_docx_formats,
    1,
    qw_docx_extensions,
    1,
    {QW_VIEW_MASK(QW_VIEW_FLOW), QW_TIER_T1, QW_QUALITY_A,
     QW_REPAIR_MASK_R1 | QW_REPAIR_MASK_R2, qw_docx_read},
    {qw_docx_targets, 1, QW_VIEW_MASK(QW_VIEW_FLOW),
     QW_VIEW_MASK(QW_VIEW_FLOW),
     QW_FEATURE_TEXT | QW_FEATURE_STYLE | QW_FEATURE_TABLE | QW_FEATURE_IMAGE |
         QW_FEATURE_LINK | QW_FEATURE_METADATA,
     QW_TIER_T1, QW_QUALITY_A, qw_docx_write},
    {0, 0, 0, 0, 0, 0, 0},
    {"corpus/quirewise-office/docx@1.0", qw_docx_oracles, 2, "reports/quirewise-office/docx.json"},
    NULL,
    0};

const QwProvider *quirewise_docx_provider(void) {
    return &qw_docx_provider_descriptor;
}
