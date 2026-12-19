#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quirewise/office/office.h"
#include "office_internal.h"

/* ------------------------------------------------------------ constants -- */

static const char qw_pptx_p_ns[] =
    "http://schemas.openxmlformats.org/presentationml/2006/main";
static const char qw_pptx_a_ns[] =
    "http://schemas.openxmlformats.org/drawingml/2006/main";
static const char qw_pptx_r_ns[] =
    "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
static const char qw_pptx_cp_ns[] =
    "http://schemas.openxmlformats.org/package/2006/metadata/core-properties";
static const char qw_pptx_dc_ns[] = "http://purl.org/dc/elements/1.1/";
static const char qw_pptx_dcterms_ns[] = "http://purl.org/dc/terms/";

/* --------------------------------------------------------------- model --- */

typedef struct QwPptxRel {
    char *id;
    char *target;
    char *type;
} QwPptxRel;

typedef struct QwPptxTransform {
    double scale_x;
    double scale_y;
    double translate_x;
    double translate_y;
} QwPptxTransform;

typedef struct QwPptx {
    QwArena *arena;
    QwDocumentBuilder *builder;
    QwReport *report;
    QwZip *zip;
    QwLimits limits;
    size_t block_count;
    size_t shape_count;
    double slide_width;
    double slide_height;
    int warned_image;
    int warned_placeholder;
    int warned_table_merge;
    int warned_mark;
} QwPptx;

typedef struct QwPptxWalk {
    QwPptx *pptx;
    QwSlide *slide;
    QwFixedPage *fixed;
    QwPptxTransform transform;
    QwPptxRel *rels;
    size_t rel_count;
    QwXmlDoc *slide_doc;
    const char *slide_dir;
    size_t paragraph_counter;
    int placeholder;
} QwPptxWalk;

/* --------------------------------------------------------------- utils --- */

static int qw_pptx_ci_equal(const char *left, const char *right) {
    while (*left != '\0' && *right != '\0') {
        if (tolower((unsigned char)*left) != tolower((unsigned char)*right)) {
            return 0;
        }
        left++;
        right++;
    }
    return *left == '\0' && *right == '\0';
}

static char *qw_pptx_strdup(QwPptx *pptx, const char *text) {
    return qw_arena_strdup(pptx->arena, text);
}

static int qw_pptx_set_error(QwPptx *pptx, QwStatus status, const char *code,
                             const char *message, const char *location) {
    QwError error;
    qw_error_set(&error, status, code, message);
    if (location != NULL) {
        qw_error_set_location(&error, location);
    }
    if (pptx->report != NULL) {
        qw_report_set_error(pptx->report, &error);
    }
    return status;
}

static void qw_pptx_warn(QwPptx *pptx, const char *code, const char *message,
                         const char *location) {
    if (pptx->report != NULL) {
        qw_report_add_warning(pptx->report, code, message, location);
    }
}

static double qw_pptx_number(const QwXmlNode *node, const char *local,
                             double fallback) {
    const char *value = qw_xml_attr_any(node, local);
    return value != NULL ? atof(value) : fallback;
}

static double qw_pptx_emu_to_points(double emu) { return emu / 12700.0; }

/* Resolves a relationship target against a package directory (handles ..). */
static char *qw_pptx_resolve_path(QwPptx *pptx, const char *base,
                                  const char *target) {
    char buffer[1024];
    size_t used = 0;
    const char *cursor;
    if (target == NULL) {
        return NULL;
    }
    if (target[0] == '/') {
        target++;
    } else if (base != NULL && base[0] != '\0') {
        size_t length = strlen(base);
        if (length >= sizeof(buffer)) {
            return NULL;
        }
        memcpy(buffer, base, length);
        used = length;
    }
    cursor = target;
    while (*cursor != '\0') {
        const char *slash = strchr(cursor, '/');
        size_t length = slash != NULL ? (size_t)(slash - cursor) : strlen(cursor);
        if (length == 2 && cursor[0] == '.' && cursor[1] == '.') {
            while (used > 0 && buffer[used - 1u] != '/') {
                used--;
            }
            if (used > 0) {
                used--;
            }
        } else if (length > 0 && !(length == 1 && cursor[0] == '.')) {
            if (used > 0 && buffer[used - 1u] != '/') {
                if (used + 1u >= sizeof(buffer)) {
                    return NULL;
                }
                buffer[used++] = '/';
            }
            if (used + length >= sizeof(buffer)) {
                return NULL;
            }
            memcpy(buffer + used, cursor, length);
            used += length;
        }
        if (slash == NULL) {
            break;
        }
        cursor = slash + 1;
    }
    buffer[used] = '\0';
    return qw_pptx_strdup(pptx, buffer);
}

static QwPptxRel *qw_pptx_load_rels(QwPptx *pptx, const char *path,
                                    size_t *count) {
    QwXmlDoc *doc =
        qw_office_load_xml(pptx->zip, path, pptx->arena, pptx->report, NULL);
    const QwXmlNode *root;
    QwPptxRel *rels = NULL;
    size_t i;
    *count = 0;
    if (doc == NULL) {
        return NULL;
    }
    root = qw_xml_root(doc);
    if (root == NULL) {
        return NULL;
    }
    for (i = 0; i < root->child_count; i++) {
        const QwXmlNode *rel = root->children[i];
        const char *id;
        const char *target;
        QwPptxRel *grown;
        if (rel->kind != QW_XML_ELEMENT || rel->local == NULL ||
            strcmp(rel->local, "Relationship") != 0) {
            continue;
        }
        id = qw_xml_attr_any(rel, "Id");
        target = qw_xml_attr_any(rel, "Target");
        if (id == NULL || target == NULL) {
            continue;
        }
        grown = (QwPptxRel *)qw_arena_alloc(
            pptx->arena, (*count + 1u) * sizeof(QwPptxRel), sizeof(void *));
        if (grown == NULL) {
            return rels;
        }
        if (rels != NULL && *count > 0) {
            memcpy(grown, rels, *count * sizeof(QwPptxRel));
        }
        grown[*count].id = qw_pptx_strdup(pptx, id);
        grown[*count].target = qw_pptx_strdup(pptx, target);
        grown[*count].type =
            qw_pptx_strdup(pptx, qw_xml_attr_any(rel, "Type"));
        rels = grown;
        (*count)++;
    }
    return rels;
}

static const QwPptxRel *qw_pptx_find_rel(const QwPptxRel *rels, size_t count,
                                         const char *id) {
    size_t i;
    if (id == NULL) {
        return NULL;
    }
    for (i = 0; i < count; i++) {
        if (strcmp(rels[i].id, id) == 0) {
            return &rels[i];
        }
    }
    return NULL;
}

/* ------------------------------------------------------------- geometry -- */

static QwPptxTransform qw_pptx_identity(void) {
    QwPptxTransform transform;
    transform.scale_x = 1;
    transform.scale_y = 1;
    transform.translate_x = 0;
    transform.translate_y = 0;
    return transform;
}

static QwBBox qw_pptx_apply_bbox(const QwPptxTransform *transform, double x,
                                 double y, double cx, double cy) {
    QwBBox bbox;
    double x0 = x * transform->scale_x + transform->translate_x;
    double y0 = y * transform->scale_y + transform->translate_y;
    double x1 = (x + cx) * transform->scale_x + transform->translate_x;
    double y1 = (y + cy) * transform->scale_y + transform->translate_y;
    bbox.x0 = x0 < x1 ? x0 : x1;
    bbox.y0 = y0 < y1 ? y0 : y1;
    bbox.x1 = x0 < x1 ? x1 : x0;
    bbox.y1 = y0 < y1 ? y1 : y0;
    return bbox;
}

static QwPptxTransform qw_pptx_compose(const QwPptxTransform *outer,
                                       const QwPptxTransform *inner) {
    QwPptxTransform result;
    result.scale_x = inner->scale_x * outer->scale_x;
    result.scale_y = inner->scale_y * outer->scale_y;
    result.translate_x =
        inner->translate_x * outer->scale_x + outer->translate_x;
    result.translate_y =
        inner->translate_y * outer->scale_y + outer->translate_y;
    return result;
}

/* Reads a:xfrm off/ext in EMU; returns 0 when absent. */
static int qw_pptx_xfrm(const QwXmlNode *parent, double *x, double *y,
                        double *cx, double *cy) {
    const QwXmlNode *xfrm =
        parent != NULL ? qw_xml_child(parent, qw_pptx_a_ns, "xfrm")
                       : NULL;
    const QwXmlNode *off;
    const QwXmlNode *ext;
    if (xfrm == NULL) {
        return 0;
    }
    off = qw_xml_child(xfrm, qw_pptx_a_ns, "off");
    ext = qw_xml_child(xfrm, qw_pptx_a_ns, "ext");
    if (off == NULL || ext == NULL) {
        return 0;
    }
    *x = qw_pptx_number(off, "x", 0);
    *y = qw_pptx_number(off, "y", 0);
    *cx = qw_pptx_number(ext, "cx", 0);
    *cy = qw_pptx_number(ext, "cy", 0);
    return *cx > 0 && *cy > 0;
}

static int qw_pptx_shape_bbox(const QwPptxWalk *walk,
                              const QwXmlNode *shape,
                              const char *placeholder_type, QwBBox *bbox,
                              int *has_bbox) {
    double x = 0;
    double y = 0;
    double cx = 0;
    double cy = 0;
    const QwXmlNode *sp_pr =
        qw_xml_child(shape, qw_pptx_p_ns, "spPr");
    if (sp_pr == NULL) {
        sp_pr = qw_xml_child(shape, qw_pptx_p_ns, "grpSpPr");
    }
    if (sp_pr != NULL && qw_pptx_xfrm(sp_pr, &x, &y, &cx, &cy)) {
        *bbox = qw_pptx_apply_bbox(&walk->transform,
                                   qw_pptx_emu_to_points(x),
                                   qw_pptx_emu_to_points(y),
                                   qw_pptx_emu_to_points(cx),
                                   qw_pptx_emu_to_points(cy));
        *has_bbox = 1;
        return 1;
    }
    if (placeholder_type != NULL) {
        double width = walk->slide->width;
        double height = walk->slide->height;
        if (qw_pptx_ci_equal(placeholder_type, "title") ||
            qw_pptx_ci_equal(placeholder_type, "ctrTitle")) {
            x = 0.5 * 72;
            y = 0.3 * 72;
            cx = width - 72;
            cy = 72;
        } else {
            x = 0.5 * 72;
            y = 1.4 * 72;
            cx = width - 72;
            cy = height - 2.2 * 72;
        }
        *bbox = qw_pptx_apply_bbox(&walk->transform, x, y, cx, cy);
        *has_bbox = 1;
        return 1;
    }
    bbox->x0 = bbox->y0 = bbox->x1 = bbox->y1 = 0;
    *has_bbox = 0;
    return 0;
}

/* --------------------------------------------------------------- runs ---- */

static uint32_t qw_pptx_run_flags(const QwXmlNode *run_props,
                                  double *font_size, uint32_t *color) {
    uint32_t flags = 0;
    size_t i;
    const char *attribute;
    if (run_props == NULL) {
        return 0;
    }
    attribute = qw_xml_attr_any(run_props, "b");
    if (attribute != NULL && !(qw_pptx_ci_equal(attribute, "0") ||
                                qw_pptx_ci_equal(attribute, "false"))) {
        flags |= QW_STYLE_BOLD;
    }
    attribute = qw_xml_attr_any(run_props, "i");
    if (attribute != NULL && !(qw_pptx_ci_equal(attribute, "0") ||
                                qw_pptx_ci_equal(attribute, "false"))) {
        flags |= QW_STYLE_ITALIC;
    }
    attribute = qw_xml_attr_any(run_props, "u");
    if (attribute != NULL && !qw_pptx_ci_equal(attribute, "none")) {
        flags |= QW_STYLE_UNDERLINE;
    }
    attribute = qw_xml_attr_any(run_props, "strike");
    if (attribute != NULL && !qw_pptx_ci_equal(attribute, "noStrike")) {
        flags |= QW_STYLE_STRIKETHROUGH;
    }
    attribute = qw_xml_attr_any(run_props, "baseline");
    if (attribute != NULL) {
        double baseline = atof(attribute);
        if (baseline >= 1000) {
            flags |= QW_STYLE_SUPERSCRIPT;
        } else if (baseline <= -1000) {
            flags |= QW_STYLE_SUBSCRIPT;
        }
    }
    attribute = qw_xml_attr_any(run_props, "sz");
    if (attribute != NULL) {
        *font_size = atof(attribute) / 100.0;
    }
    for (i = 0; i < run_props->child_count; i++) {
        const QwXmlNode *node = run_props->children[i];
        if (node->kind != QW_XML_ELEMENT || node->local == NULL) {
            continue;
        }
        if (strcmp(node->local, "b") == 0) {
            const char *value = qw_xml_attr_any(node, "val");
            if (value == NULL || !(qw_pptx_ci_equal(value, "0") ||
                                   qw_pptx_ci_equal(value, "false"))) {
                flags |= QW_STYLE_BOLD;
            }
        } else if (strcmp(node->local, "i") == 0) {
            const char *value = qw_xml_attr_any(node, "val");
            if (value == NULL || !(qw_pptx_ci_equal(value, "0") ||
                                   qw_pptx_ci_equal(value, "false"))) {
                flags |= QW_STYLE_ITALIC;
            }
        } else if (strcmp(node->local, "u") == 0) {
            const char *value = qw_xml_attr_any(node, "val");
            if (value == NULL || !qw_pptx_ci_equal(value, "none")) {
                flags |= QW_STYLE_UNDERLINE;
            }
        } else if (strcmp(node->local, "strike") == 0) {
            const char *value = qw_xml_attr_any(node, "val");
            if (value == NULL || !qw_pptx_ci_equal(value, "noStrike")) {
                flags |= QW_STYLE_STRIKETHROUGH;
            }
        } else if (strcmp(node->local, "baseline") == 0) {
            const char *value = qw_xml_attr_any(node, "val");
            double baseline = value != NULL ? atof(value) : 0;
            if (baseline >= 1000) {
                flags |= QW_STYLE_SUPERSCRIPT;
            } else if (baseline <= -1000) {
                flags |= QW_STYLE_SUBSCRIPT;
            }
        } else if (strcmp(node->local, "sz") == 0) {
            const char *value = qw_xml_attr_any(node, "val");
            if (value != NULL) {
                *font_size = atof(value) / 100.0;
            }
        } else if (strcmp(node->local, "solidFill") == 0) {
            const QwXmlNode *rgb =
                qw_xml_child(node, qw_pptx_a_ns, "srgbClr");
            const char *value =
                rgb != NULL ? qw_xml_attr_any(rgb, "val") : NULL;
            if (value != NULL && strlen(value) == 6) {
                *color = 0xFF000000u | (uint32_t)strtoul(value, NULL, 16);
            }
        }
    }
    return flags;
}

static int qw_pptx_has_bullet(const QwXmlNode *paragraph,
                              int *numbering) {
    const QwXmlNode *props =
        qw_xml_child(paragraph, qw_pptx_a_ns, "pPr");
    size_t i;
    *numbering = 0;
    if (props == NULL) {
        return 0;
    }
    for (i = 0; i < props->child_count; i++) {
        const QwXmlNode *node = props->children[i];
        if (node->kind != QW_XML_ELEMENT || node->local == NULL) {
            continue;
        }
        if (strcmp(node->local, "buChar") == 0) {
            return 1;
        }
        if (strcmp(node->local, "buAutoNum") == 0) {
            *numbering = 1;
            return 1;
        }
        if (strcmp(node->local, "buNone") == 0) {
            return 0;
        }
    }
    return 0;
}

static void qw_pptx_append_run(QwPptx *pptx, QwRun *run, const char *text,
                               size_t size, uint32_t flags, double font_size,
                               uint32_t color) {
    run->text = qw_arena_strndup(pptx->arena, text, size);
    run->style.flags = flags;
    run->style.font_size = font_size;
    run->style.color = color;
    run->has_confidence = 1;
    run->confidence = 0.9;
}

/* Adds one paragraph's text as a fixed block at a vertical slice of bbox. */
static void qw_pptx_fixed_paragraph(QwPptxWalk *walk, QwBBox shape_bbox,
                                    int has_shape_bbox, const char *text,
                                    size_t size, size_t index, size_t count) {
    QwFixedBlock *block;
    QwFixedTextRun *run;
    if (walk->fixed == NULL || size == 0 || !has_shape_bbox) {
        return;
    }
    if (walk->pptx->limits.max_blocks > 0 &&
        walk->pptx->block_count >= walk->pptx->limits.max_blocks) {
        return;
    }
    block = qw_fixed_page_add_block(walk->fixed, QW_FIXED_TEXT);
    if (block == NULL) {
        return;
    }
    {
        double height = shape_bbox.y1 - shape_bbox.y0;
        double slice = count > 0 ? height / (double)count : height;
        double line_height = slice > 18.0 ? 14.0 : slice * 0.7;
        block->bbox.x0 = shape_bbox.x0;
        block->bbox.x1 = shape_bbox.x1;
        block->bbox.y0 = shape_bbox.y0 + slice * (double)index +
                         (slice - line_height) / 2.0;
        block->bbox.y1 = block->bbox.y0 + line_height;
    }
    block->has_confidence = 1;
    block->confidence = has_shape_bbox ? 0.85 : 0.6;
    run = qw_fixed_block_add_text_run(block);
    if (run == NULL) {
        return;
    }
    run->text = qw_arena_strndup(walk->pptx->arena, text, size);
    run->bbox = block->bbox;
    run->color = 0xFF000000u;
    walk->pptx->block_count++;
}

/* --------------------------------------------------------------- tables -- */

static QwTable qw_pptx_make_table(QwPptx *pptx, size_t rows, size_t columns,
                                  int has_header) {
    QwTable table;
    size_t i;
    memset(&table, 0, sizeof(table));
    table.row_count = rows;
    table.column_count = columns;
    table.has_header = has_header;
    table.cell_count = rows * columns;
    if (table.cell_count == 0) {
        return table;
    }
    table.cells = (QwCell *)qw_arena_zalloc(
        pptx->arena, table.cell_count * sizeof(QwCell), sizeof(void *));
    if (table.cells == NULL) {
        table.cell_count = 0;
        return table;
    }
    for (i = 0; i < table.cell_count; i++) {
        table.cells[i].row = i / columns;
        table.cells[i].column = i % columns;
        table.cells[i].row_span = 1;
        table.cells[i].column_span = 1;
        table.cells[i].is_header = has_header && table.cells[i].row == 0;
    }
    return table;
}

static const char *qw_pptx_cell_text(QwPptx *pptx, QwXmlDoc *doc,
                                   const QwXmlNode *cell) {
    QwBuffer buffer;
    const QwXmlNode *text_body;
    size_t i;
    int first = 1;
    text_body = qw_xml_child(cell, qw_pptx_a_ns, "txBody");
    qw_buffer_init(&buffer);
    if (text_body != NULL) {
        for (i = 0; i < text_body->child_count; i++) {
            const QwXmlNode *paragraph = text_body->children[i];
            const char *text;
            if (paragraph->kind != QW_XML_ELEMENT ||
                paragraph->local == NULL ||
                strcmp(paragraph->local, "p") != 0) {
                continue;
            }
            text = qw_xml_text(doc, paragraph);
            if (text == NULL) {
                continue;
            }
            if (!first) {
                qw_buffer_append_byte(&buffer, '\n');
            }
            qw_buffer_append(&buffer, text, strlen(text));
            first = 0;
        }
    }
    if (qw_buffer_terminate(&buffer) != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        return NULL;
    }
    {
        const char *result =
            qw_arena_strdup(pptx->arena, (const char *)buffer.data);
        qw_buffer_free(&buffer);
        return result;
    }
}

/* Loads an a:tbl node into a QwTable. */
static QwTable qw_pptx_table_from_node(QwPptx *pptx, QwXmlDoc *doc,
                                       const QwXmlNode *tbl,
                                       int *ok) {
    size_t rows = 0;
    size_t columns = 0;
    size_t i;
    QwTable table;
    size_t row_index = 0;
    int has_header = 0;
    const QwXmlNode *tbl_pr;
    *ok = 0;
    for (i = 0; i < tbl->child_count; i++) {
        const QwXmlNode *row = tbl->children[i];
        size_t cells = 0;
        size_t k;
        if (row->kind != QW_XML_ELEMENT || row->local == NULL ||
            strcmp(row->local, "tr") != 0) {
            continue;
        }
        rows++;
        for (k = 0; k < row->child_count; k++) {
            const QwXmlNode *cell = row->children[k];
            if (cell->kind == QW_XML_ELEMENT && cell->local != NULL &&
                strcmp(cell->local, "tc") == 0) {
                cells++;
            }
        }
        if (cells > columns) {
            columns = cells;
        }
    }
    if (rows == 0 || columns == 0) {
        return qw_pptx_make_table(pptx, 0, 0, 0);
    }
    tbl_pr = qw_xml_child(tbl, qw_pptx_a_ns, "tblPr");
    if (tbl_pr != NULL) {
        const char *first_row = qw_xml_attr_any(tbl_pr, "firstRow");
        if (first_row != NULL && !qw_pptx_ci_equal(first_row, "0")) {
            has_header = 1;
        }
    }
    table = qw_pptx_make_table(pptx, rows, columns, has_header);
    if (table.cells == NULL) {
        return table;
    }
    for (i = 0; i < tbl->child_count; i++) {
        const QwXmlNode *row = tbl->children[i];
        size_t column = 0;
        size_t k;
        if (row->kind != QW_XML_ELEMENT || row->local == NULL ||
            strcmp(row->local, "tr") != 0) {
            continue;
        }
        for (k = 0; k < row->child_count && column < columns; k++) {
            const QwXmlNode *cell = row->children[k];
            QwCell *target;
            if (cell->kind != QW_XML_ELEMENT || cell->local == NULL ||
                strcmp(cell->local, "tc") != 0) {
                continue;
            }
            target = &table.cells[row_index * columns + column];
            target->text = qw_pptx_cell_text(pptx, doc, cell);
            target->is_header = has_header && row_index == 0;
            column++;
        }
        row_index++;
    }
    *ok = 1;
    return table;
}

/* --------------------------------------------------------------- shapes -- */

static void qw_pptx_walk_shape_tree(QwPptxWalk *walk,
                                    const QwXmlNode *tree);

static void qw_pptx_emit_text_shape(QwPptxWalk *walk,
                                    const QwXmlNode *shape) {
    const QwXmlNode *nv = qw_xml_child(shape, qw_pptx_p_ns, "nvSpPr");
    const QwXmlNode *c_nv_pr =
        nv != NULL ? qw_xml_child(nv, qw_pptx_p_ns, "cNvPr") : NULL;
    const char *name =
        c_nv_pr != NULL ? qw_xml_attr_any(c_nv_pr, "name") : NULL;
    const char *placeholder_type = NULL;
    const QwXmlNode *nv_pr = nv != NULL
                                       ? qw_xml_child(nv, qw_pptx_p_ns, "nvPr")
                                       : NULL;
    const QwXmlNode *placeholder =
        nv_pr != NULL ? qw_xml_child(nv_pr, qw_pptx_p_ns, "ph") : NULL;
    const QwXmlNode *text_body =
        qw_xml_child(shape, qw_pptx_p_ns, "txBody");
    QwBBox bbox;
    int has_bbox = 0;
    QwShape *out_shape = NULL;
    size_t paragraph_count = 0;
    size_t paragraph_index = 0;
    size_t numbered_index = 0;
    size_t i;

    if (placeholder != NULL) {
        placeholder_type = qw_xml_attr_any(placeholder, "type");
    }
    if (text_body == NULL) {
        return;
    }
    for (i = 0; i < text_body->child_count; i++) {
        if (text_body->children[i]->kind == QW_XML_ELEMENT &&
            text_body->children[i]->local != NULL &&
            strcmp(text_body->children[i]->local, "p") == 0) {
            paragraph_count++;
        }
    }
    if (paragraph_count == 0) {
        return;
    }
    qw_pptx_shape_bbox(walk, shape, placeholder_type, &bbox, &has_bbox);
    if (!has_bbox) {
        return;
    }
    if (placeholder_type != NULL && !walk->placeholder &&
        !walk->pptx->warned_placeholder) {
        walk->pptx->warned_placeholder = 1;
        qw_pptx_warn(walk->pptx, "office/placeholder_position",
                     "placeholder positions are approximated from the slide size",
                     NULL);
    }
    walk->placeholder = placeholder_type != NULL;
    if (walk->slide != NULL) {
        out_shape = qw_slide_add_shape(walk->slide, QW_SHAPE_TEXT);
        if (out_shape != NULL) {
            out_shape->name = name != NULL ? qw_pptx_strdup(walk->pptx, name)
                                           : NULL;
            out_shape->bbox = bbox;
            out_shape->has_bbox = 1;
            out_shape->z_order = (int)walk->pptx->shape_count;
        }
    }
    for (i = 0; i < text_body->child_count; i++) {
        const QwXmlNode *paragraph = text_body->children[i];
        int numbering = 0;
        int bullet;
        QwBuffer combined;
        uint32_t paragraph_flags = 0;
        size_t k;
        if (paragraph->kind != QW_XML_ELEMENT ||
            paragraph->local == NULL || strcmp(paragraph->local, "p") != 0) {
            continue;
        }
        bullet = qw_pptx_has_bullet(paragraph, &numbering);
        qw_buffer_init(&combined);
        if (out_shape != NULL && bullet) {
            QwRun *marker = qw_shape_add_run(out_shape);
            char marker_text[24];
            if (marker != NULL) {
                int length;
                if (numbering) {
                    length = snprintf(marker_text, sizeof(marker_text), "%d. ",
                                      (int)(numbered_index + 1));
                } else {
                    length = snprintf(marker_text, sizeof(marker_text), "\u2022 ");
                }
                qw_pptx_append_run(walk->pptx, marker, marker_text,
                                   (size_t)length, 0, 0, 0);
            }
        }
        if (bullet) {
            if (numbering) {
                char marker_text[24];
                int length = snprintf(marker_text, sizeof(marker_text), "%d. ",
                                      (int)(numbered_index + 1));
                qw_buffer_append(&combined, marker_text, (size_t)length);
            } else {
                qw_buffer_append(&combined, "\u2022 ", 4);
            }
        }
        for (k = 0; k < paragraph->child_count; k++) {
            const QwXmlNode *part = paragraph->children[k];
            if (part->kind != QW_XML_ELEMENT || part->local == NULL) {
                continue;
            }
            if (strcmp(part->local, "r") == 0) {
                const QwXmlNode *run_props =
                    qw_xml_child(part, qw_pptx_a_ns, "rPr");
                const QwXmlNode *text =
                    qw_xml_child(part, qw_pptx_a_ns, "t");
                double font_size = 0;
                uint32_t color = 0;
                uint32_t flags =
                    qw_pptx_run_flags(run_props, &font_size, &color);
                const char *value =
                    text != NULL ? qw_xml_text(walk->slide_doc, text) : NULL;
                if (value == NULL || value[0] == '\0') {
                    continue;
                }
                paragraph_flags |= flags;
                qw_buffer_append(&combined, value, strlen(value));
                if (out_shape != NULL) {
                    QwRun *run = qw_shape_add_run(out_shape);
                    if (run != NULL) {
                        qw_pptx_append_run(walk->pptx, run, value, strlen(value),
                                           flags, font_size, color);
                    }
                }
            } else if (strcmp(part->local, "br") == 0) {
                qw_buffer_append_byte(&combined, '\n');
            } else if (strcmp(part->local, "fld") == 0) {
                const QwXmlNode *text =
                    qw_xml_child(part, qw_pptx_a_ns, "t");
                const char *value =
                    text != NULL ? qw_xml_text(walk->slide_doc, text) : NULL;
                if (value != NULL) {
                    qw_buffer_append(&combined, value, strlen(value));
                    if (out_shape != NULL) {
                        QwRun *run = qw_shape_add_run(out_shape);
                        if (run != NULL) {
                            qw_pptx_append_run(walk->pptx, run, value,
                                               strlen(value), paragraph_flags, 0,
                                               0);
                        }
                    }
                }
            }
        }
        if (numbering) {
            numbered_index++;
        }
        if (qw_buffer_terminate(&combined) == QW_STATUS_OK &&
            combined.size > 0) {
            qw_pptx_fixed_paragraph(walk, bbox, has_bbox,
                                    (const char *)combined.data, combined.size,
                                    paragraph_index, paragraph_count);
            paragraph_index++;
            walk->paragraph_counter++;
        }
        qw_buffer_free(&combined);
    }
    walk->pptx->shape_count++;
}

static void qw_pptx_emit_picture(QwPptxWalk *walk,
                                 const QwXmlNode *picture) {
    const QwXmlNode *nv =
        qw_xml_child(picture, qw_pptx_p_ns, "nvPicPr");
    const QwXmlNode *c_nv_pr =
        nv != NULL ? qw_xml_child(nv, qw_pptx_p_ns, "cNvPr") : NULL;
    const QwXmlNode *blip_fill =
        qw_xml_child(picture, qw_pptx_p_ns, "blipFill");
    const QwXmlNode *blip =
        blip_fill != NULL
            ? qw_xml_child(blip_fill, qw_pptx_a_ns, "blip")
            : NULL;
    const char *embed =
        blip != NULL ? qw_xml_attr(blip, qw_pptx_r_ns, "embed") : NULL;
    const QwPptxRel *rel = qw_pptx_find_rel(walk->rels, walk->rel_count, embed);
    const QwXmlNode *sp_pr =
        qw_xml_child(picture, qw_pptx_p_ns, "spPr");
    QwBBox bbox;
    int has_bbox = 0;
    QwImage image;
    QwShape *shape;
    QwFixedBlock *fixed_block;

    if (rel == NULL) {
        if (!walk->pptx->warned_image) {
            walk->pptx->warned_image = 1;
            qw_pptx_warn(walk->pptx, "office/image_not_extracted",
                         "an image relationship could not be resolved", NULL);
        }
        return;
    }
    qw_pptx_shape_bbox(walk, picture, NULL, &bbox, &has_bbox);
    memset(&image, 0, sizeof(image));
    image.href = qw_pptx_resolve_path(walk->pptx, walk->slide_dir, rel->target);
    {
        const char *slash = strrchr(image.href != NULL ? image.href : rel->target,
                                    '/');
        image.name = qw_pptx_strdup(
            walk->pptx, slash != NULL ? slash + 1 : rel->target);
        {
            size_t length = strlen(rel->target);
            if (length > 4 &&
                qw_pptx_ci_equal(rel->target + length - 4, ".png")) {
                image.media_type = qw_pptx_strdup(walk->pptx, "image/png");
            } else if (length > 4 &&
                       (qw_pptx_ci_equal(rel->target + length - 4, ".jpg") ||
                        qw_pptx_ci_equal(rel->target + length - 4, ".jpeg"))) {
                image.media_type = qw_pptx_strdup(walk->pptx, "image/jpeg");
            }
        }
    }
    if (c_nv_pr != NULL) {
        const char *descr = qw_xml_attr_any(c_nv_pr, "descr");
        if (descr != NULL && descr[0] != '\0') {
            image.alt = qw_pptx_strdup(walk->pptx, descr);
        }
    }
    if (walk->pptx->zip != NULL && image.href != NULL) {
        const QwZipEntry *entry = qw_zip_find(walk->pptx->zip, image.href);
        if (entry != NULL) {
            QwBuffer buffer;
            QwError error;
            qw_buffer_init(&buffer);
            qw_error_clear(&error);
            if (qw_zip_read(walk->pptx->zip, entry, &buffer, &error) ==
                    QW_STATUS_OK &&
                buffer.size > 0u) {
                uint8_t *copy =
                    (uint8_t *)qw_arena_alloc(walk->pptx->arena, buffer.size, 1);
                if (copy != NULL) {
                    memcpy(copy, buffer.data, buffer.size);
                    image.data = copy;
                    image.size = buffer.size;
                }
            }
            qw_buffer_free(&buffer);
        }
    }
    if (sp_pr != NULL) {
        double x = 0;
        double y = 0;
        double cx = 0;
        double cy = 0;
        if (qw_pptx_xfrm(sp_pr, &x, &y, &cx, &cy)) {
            image.pixel_width = (uint32_t)(cx / 9525.0);
            image.pixel_height = (uint32_t)(cy / 9525.0);
        }
    }
    if (!has_bbox) {
        return;
    }
    if (walk->slide != NULL) {
        shape = qw_slide_add_shape(walk->slide, QW_SHAPE_IMAGE);
        if (shape != NULL) {
            shape->bbox = bbox;
            shape->has_bbox = 1;
            shape->image = image;
            shape->z_order = (int)walk->pptx->shape_count;
            shape->name = image.name;
        }
    }
    if (walk->fixed != NULL &&
        (walk->pptx->limits.max_blocks == 0 ||
         walk->pptx->block_count < walk->pptx->limits.max_blocks)) {
        fixed_block = qw_fixed_page_add_block(walk->fixed, QW_FIXED_IMAGE);
        if (fixed_block != NULL) {
            fixed_block->bbox = bbox;
            fixed_block->image = image;
            fixed_block->has_confidence = 1;
            fixed_block->confidence = 0.9;
            walk->pptx->block_count++;
        }
    }
    walk->pptx->shape_count++;
}

static void qw_pptx_emit_table_shape(QwPptxWalk *walk,
                                     const QwXmlNode *frame) {
    const QwXmlNode *graphic =
        qw_xml_child(frame, qw_pptx_a_ns, "graphic");
    const QwXmlNode *data =
        graphic != NULL
            ? qw_xml_child(graphic, qw_pptx_a_ns, "graphicData")
            : NULL;
    const QwXmlNode *tbl =
        data != NULL ? qw_xml_child(data, qw_pptx_a_ns, "tbl") : NULL;
    const QwXmlNode *xfrm =
        qw_xml_child(frame, qw_pptx_p_ns, "xfrm");
    QwBBox bbox;
    int has_bbox = 0;
    int ok = 0;
    QwTable table;
    QwShape *shape;

    if (tbl == NULL) {
        return;
    }
    if (xfrm != NULL) {
        double x = 0;
        double y = 0;
        double cx = 0;
        double cy = 0;
        const QwXmlNode *off = qw_xml_child(xfrm, qw_pptx_a_ns, "off");
        const QwXmlNode *ext = qw_xml_child(xfrm, qw_pptx_a_ns, "ext");
        if (off != NULL && ext != NULL) {
            x = qw_pptx_number(off, "x", 0);
            y = qw_pptx_number(off, "y", 0);
            cx = qw_pptx_number(ext, "cx", 0);
            cy = qw_pptx_number(ext, "cy", 0);
            bbox = qw_pptx_apply_bbox(&walk->transform,
                                      qw_pptx_emu_to_points(x),
                                      qw_pptx_emu_to_points(y),
                                      qw_pptx_emu_to_points(cx),
                                      qw_pptx_emu_to_points(cy));
            has_bbox = 1;
        }
    }
    if (!has_bbox) {
        return;
    }
    table = qw_pptx_table_from_node(walk->pptx, walk->slide_doc, tbl, &ok);
    if (!ok) {
        return;
    }
    if (walk->slide != NULL) {
        shape = qw_slide_add_shape(walk->slide, QW_SHAPE_TABLE);
        if (shape != NULL) {
            shape->bbox = bbox;
            shape->has_bbox = 1;
            shape->table = table;
            shape->has_table = 1;
            shape->z_order = (int)walk->pptx->shape_count;
        }
    }
    if (walk->fixed != NULL &&
        (walk->pptx->limits.max_blocks == 0 ||
         walk->pptx->block_count < walk->pptx->limits.max_blocks)) {
        QwFixedBlock *block =
            qw_fixed_page_add_block(walk->fixed, QW_FIXED_TABLE);
        if (block != NULL) {
            block->bbox = bbox;
            block->table = table;
            block->has_table = 1;
            block->has_confidence = 1;
            block->confidence = 0.9;
            walk->pptx->block_count++;
        }
    }
    if (!walk->pptx->warned_table_merge) {
        size_t i;
        int merged = 0;
        for (i = 0; i < tbl->child_count && !merged; i++) {
            const QwXmlNode *row = tbl->children[i];
            size_t k;
            if (row->kind != QW_XML_ELEMENT || row->local == NULL ||
                strcmp(row->local, "tr") != 0) {
                continue;
            }
            for (k = 0; k < row->child_count; k++) {
                const QwXmlNode *cell = row->children[k];
                if (cell->kind != QW_XML_ELEMENT || cell->local == NULL ||
                    strcmp(cell->local, "tc") != 0) {
                    continue;
                }
                if (qw_xml_attr_any(cell, "gridSpan") != NULL ||
                    qw_xml_attr_any(cell, "rowSpan") != NULL ||
                    qw_xml_attr_any(cell, "hMerge") != NULL ||
                    qw_xml_attr_any(cell, "vMerge") != NULL) {
                    merged = 1;
                    break;
                }
            }
        }
        if (merged) {
            walk->pptx->warned_table_merge = 1;
            qw_pptx_warn(walk->pptx, "office/table_merge_not_preserved",
                         "merged table cells are flattened in this reader",
                         NULL);
        }
    }
    walk->pptx->shape_count++;
}

static void qw_pptx_walk_shape_tree(QwPptxWalk *walk,
                                    const QwXmlNode *tree) {
    size_t i;
    for (i = 0; i < tree->child_count; i++) {
        const QwXmlNode *node = tree->children[i];
        if (node->kind != QW_XML_ELEMENT || node->local == NULL) {
            continue;
        }
        if (strcmp(node->local, "sp") == 0) {
            qw_pptx_emit_text_shape(walk, node);
        } else if (strcmp(node->local, "pic") == 0) {
            qw_pptx_emit_picture(walk, node);
        } else if (strcmp(node->local, "graphicFrame") == 0) {
            qw_pptx_emit_table_shape(walk, node);
        } else if (strcmp(node->local, "grpSp") == 0) {
            const QwXmlNode *grp_pr =
                qw_xml_child(node, qw_pptx_p_ns, "grpSpPr");
            const QwXmlNode *xfrm =
                grp_pr != NULL
                    ? qw_xml_child(grp_pr, qw_pptx_a_ns, "xfrm")
                    : NULL;
            QwPptxTransform previous = walk->transform;
            if (xfrm != NULL) {
                const QwXmlNode *off =
                    qw_xml_child(xfrm, qw_pptx_a_ns, "off");
                const QwXmlNode *ext =
                    qw_xml_child(xfrm, qw_pptx_a_ns, "ext");
                const QwXmlNode *ch_off =
                    qw_xml_child(xfrm, qw_pptx_a_ns, "chOff");
                const QwXmlNode *ch_ext =
                    qw_xml_child(xfrm, qw_pptx_a_ns, "chExt");
                if (off != NULL && ext != NULL && ch_off != NULL &&
                    ch_ext != NULL) {
                    QwPptxTransform local;
                    double ext_x = qw_pptx_number(ext, "cx", 0);
                    double ext_y = qw_pptx_number(ext, "cy", 0);
                    double ch_x = qw_pptx_number(ch_ext, "cx", 0);
                    double ch_y = qw_pptx_number(ch_ext, "cy", 0);
                    local.scale_x = ch_x > 0 ? ext_x / ch_x : 1;
                    local.scale_y = ch_y > 0 ? ext_y / ch_y : 1;
                    local.translate_x =
                        qw_pptx_emu_to_points(qw_pptx_number(off, "x", 0)) -
                        qw_pptx_emu_to_points(qw_pptx_number(ch_off, "x", 0)) *
                            local.scale_x;
                    local.translate_y =
                        qw_pptx_emu_to_points(qw_pptx_number(off, "y", 0)) -
                        qw_pptx_emu_to_points(qw_pptx_number(ch_off, "y", 0)) *
                            local.scale_y;
                    walk->transform = qw_pptx_compose(&previous, &local);
                }
            }
            qw_pptx_walk_shape_tree(walk, node);
            walk->transform = previous;
        } else if (strcmp(node->local, "cxnSp") == 0) {
            if (!walk->pptx->warned_mark) {
                walk->pptx->warned_mark = 1;
                qw_pptx_warn(walk->pptx, "office/connector_not_preserved",
                             "connector shapes are dropped", NULL);
            }
        }
    }
}

/* -------------------------------------------------------------- slide ---- */

static int qw_pptx_read_slide(QwPptx *pptx, const char *slide_path,
                              size_t slide_index, int *added) {
    QwXmlDoc *slide_doc;
    const QwXmlNode *root;
    const QwXmlNode *c_sld;
    const QwXmlNode *sp_tree;
    QwSlide *slide;
    QwFixedPage *fixed;
    QwPptxWalk walk;
    char rels_path[1024];
    const char *base;
    const char *name;
    int status = QW_STATUS_OK;

    *added = 0;
    slide_doc = qw_office_load_xml(pptx->zip, slide_path, pptx->arena,
                                   pptx->report, NULL);
    if (slide_doc == NULL) {
        qw_pptx_warn(pptx, "office/slide_missing",
                     "a slide part could not be read and was skipped",
                     slide_path);
        return QW_STATUS_OK;
    }
    root = qw_xml_root(slide_doc);
    c_sld = root != NULL ? qw_xml_child(root, qw_pptx_p_ns, "cSld") : NULL;
    sp_tree = c_sld != NULL ? qw_xml_child(c_sld, qw_pptx_p_ns, "spTree")
                            : NULL;
    if (sp_tree == NULL) {
        qw_pptx_warn(pptx, "office/slide_malformed",
                     "a slide has no shape tree and was skipped", slide_path);
        return QW_STATUS_OK;
    }
    if (pptx->limits.max_pages > 0 && slide_index >= pptx->limits.max_pages) {
        return QW_STATUS_ERR_RESOURCE_LIMIT;
    }
    slide = qw_builder_add_slide(pptx->builder, pptx->slide_width,
                                 pptx->slide_height);
    fixed = qw_builder_add_fixed_page(pptx->builder, pptx->slide_width,
                                      pptx->slide_height, 0);
    if (slide == NULL || fixed == NULL) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    memset(&walk, 0, sizeof(walk));
    walk.pptx = pptx;
    walk.slide = slide;
    walk.fixed = fixed;
    walk.slide_doc = slide_doc;
    walk.transform = qw_pptx_identity();
    base = strrchr(slide_path, '/');
    if (base != NULL) {
        size_t dir_length = (size_t)(base - slide_path);
        name = base + 1;
        {
            char *dir = (char *)qw_arena_alloc(pptx->arena, dir_length + 1u, 1);
            if (dir != NULL) {
                memcpy(dir, slide_path, dir_length);
                dir[dir_length] = '\0';
                walk.slide_dir = dir;
            }
        }
        if (dir_length + 8u + strlen(name) + 1u < sizeof(rels_path)) {
            memcpy(rels_path, slide_path, dir_length);
            rels_path[dir_length] = '\0';
            strcat(rels_path, "/_rels/");
            strcat(rels_path, name);
            strcat(rels_path, ".rels");
            walk.rels = qw_pptx_load_rels(pptx, rels_path, &walk.rel_count);
        }
    }
    qw_pptx_walk_shape_tree(&walk, sp_tree);
    *added = 1;
    return status;
}

/* ------------------------------------------------------------- metadata -- */

static void qw_pptx_metadata(QwPptx *pptx) {
    QwXmlDoc *core = qw_office_load_xml(pptx->zip, "docProps/core.xml",
                                              pptx->arena, pptx->report, NULL);
    const QwXmlNode *root;
    QwMetadata *metadata;
    const QwXmlNode *node;
    if (core == NULL) {
        qw_pptx_warn(pptx, "office/part_missing",
                     "the core properties part is missing; metadata is empty",
                     "docProps/core.xml");
        return;
    }
    root = qw_xml_root(core);
    metadata = qw_document_builder_metadata(pptx->builder);
    if (root == NULL || metadata == NULL) {
        return;
    }
    node = qw_xml_child(root, qw_pptx_dc_ns, "title");
    if (node != NULL) {
        metadata->title = qw_pptx_strdup(pptx, qw_xml_text(core, node));
    }
    node = qw_xml_child(root, qw_pptx_dc_ns, "creator");
    if (node != NULL) {
        metadata->author = qw_pptx_strdup(pptx, qw_xml_text(core, node));
    }
    node = qw_xml_child(root, qw_pptx_dc_ns, "subject");
    if (node != NULL) {
        metadata->subject = qw_pptx_strdup(pptx, qw_xml_text(core, node));
    }
    node = qw_xml_child(root, qw_pptx_cp_ns, "keywords");
    if (node != NULL) {
        metadata->keywords = qw_pptx_strdup(pptx, qw_xml_text(core, node));
    }
    node = qw_xml_child(root, qw_pptx_dcterms_ns, "created");
    if (node != NULL) {
        metadata->created = qw_pptx_strdup(pptx, qw_xml_text(core, node));
    }
    node = qw_xml_child(root, qw_pptx_dcterms_ns, "modified");
    if (node != NULL) {
        metadata->modified = qw_pptx_strdup(pptx, qw_xml_text(core, node));
    }
}

/* ---------------------------------------------------------------- read --- */

static int qw_pptx_read(const QwProvider *provider, QwSource *source,
                        const QwReadOptions *options,
                        QwDocumentBuilder *builder, QwReport *report) {
    QwPptx pptx;
    QwLimits limits;
    QwBuffer buffer;
    QwError error;
    QwXmlDoc *presentation;
    const QwXmlNode *root;
    const QwXmlNode *slide_list;
    QwPptxRel *rels = NULL;
    size_t rel_count = 0;
    int repair_level = QW_REPAIR_NONE;
    int status;
    size_t slide_count = 0;
    size_t i;

    (void)provider;
    memset(&pptx, 0, sizeof(pptx));
    pptx.arena = qw_document_builder_arena(builder);
    pptx.builder = builder;
    pptx.report = report;
    qw_limits_init(&limits);
    if (options != NULL) {
        limits = options->limits;
        repair_level = options->repair_level;
    }
    qw_limits_apply_defaults(&limits);
    pptx.limits = limits;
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
    pptx.zip = qw_zip_open(pptx.arena, buffer.data, buffer.size, &limits,
                                  &error);
    if (pptx.zip == NULL) {
        qw_buffer_free(&buffer);
        if (report != NULL) {
            qw_report_set_error(report, &error);
        }
        return qw_error_is_set(&error) ? (QwStatus)error.status
                                       : QW_STATUS_ERR_FORMAT;
    }
    presentation = qw_office_load_xml(pptx.zip, "ppt/presentation.xml",
                                      pptx.arena, report, NULL);
    if (presentation == NULL && repair_level >= QW_REPAIR_R1) {
        for (i = 0; i < qw_zip_entry_count(pptx.zip); i++) {
            const QwZipEntry *entry = qw_zip_entry_at(pptx.zip, i);
            size_t length;
            if (entry == NULL || entry->name == NULL) {
                continue;
            }
            length = strlen(entry->name);
            if (length >= 16 &&
                strcmp(entry->name + length - 16, "presentation.xml") == 0) {
                presentation = qw_office_load_xml(pptx.zip, entry->name,
                                                  pptx.arena, report, NULL);
                if (presentation != NULL) {
                    qw_pptx_warn(&pptx, "office/part_relocated",
                                 "the presentation part was found by scanning the package",
                                 entry->name);
                    if (report != NULL) {
                        qw_report_add_repair_action(
                            report, QW_REPAIR_R1, QW_DAMAGE_STRUCTURE,
                            "office/recover_document",
                            "recovered the presentation part by scanning the package",
                            0.8, 1);
                    }
                    break;
                }
            }
        }
    }
    if (presentation == NULL) {
if (repair_level >= QW_REPAIR_R2 &&
        qw_office_salvage_text(pptx.zip, pptx.arena, builder, report,
                                "pptx")) {
        qw_buffer_free(&buffer);
        return QW_STATUS_OK;
    }
            qw_buffer_free(&buffer);
        return qw_pptx_set_error(&pptx, QW_STATUS_ERR_FORMAT, "office/not_pptx",
                                 "the package has no ppt/presentation.xml part",
                                 "ppt/presentation.xml");
    }
    root = qw_xml_root(presentation);
    slide_list =
        root != NULL ? qw_xml_child(root, qw_pptx_p_ns, "sldIdLst") : NULL;
    pptx.slide_width = 960.0;
    pptx.slide_height = 540.0;
    {
        const QwXmlNode *size_node =
            qw_xml_child(root, qw_pptx_p_ns, "sldSz");
        if (size_node != NULL) {
            double cx = qw_pptx_number(size_node, "cx", 0);
            double cy = qw_pptx_number(size_node, "cy", 0);
            if (cx > 0 && cy > 0) {
                pptx.slide_width = qw_pptx_emu_to_points(cx);
                pptx.slide_height = qw_pptx_emu_to_points(cy);
            }
        }
    }
    qw_pptx_metadata(&pptx);
    qw_document_builder_set_provenance_confidence(builder, 0.9, 1);
    rels = qw_pptx_load_rels(&pptx, "ppt/_rels/presentation.xml.rels",
                             &rel_count);
    if (slide_list == NULL) {
        qw_buffer_free(&buffer);
        return qw_pptx_set_error(&pptx, QW_STATUS_ERR_FORMAT,
                                 "office/pptx_malformed",
                                 "the presentation has no slide list", NULL);
    }
    for (i = 0; i < slide_list->child_count; i++) {
        const QwXmlNode *slide_id = slide_list->children[i];
        const char *rid;
        const QwPptxRel *rel;
        char *slide_path;
        if (slide_id->kind != QW_XML_ELEMENT || slide_id->local == NULL ||
            strcmp(slide_id->local, "sldId") != 0) {
            continue;
        }
        rid = qw_xml_attr(slide_id, qw_pptx_r_ns, "id");
        rel = qw_pptx_find_rel(rels, rel_count, rid);
        if (rel == NULL) {
            qw_pptx_warn(&pptx, "office/slide_missing",
                         "a slide relationship could not be resolved", NULL);
            continue;
        }
        slide_path = qw_pptx_resolve_path(&pptx, "ppt", rel->target);
        if (slide_path == NULL) {
            continue;
        }
        {
            int added = 0;
            status = qw_pptx_read_slide(&pptx, slide_path, slide_count, &added);
            if (status != QW_STATUS_OK) {
                qw_buffer_free(&buffer);
                return status;
            }
            if (added) {
                slide_count++;
            }
        }
    }
    if (slide_count == 0) {
        if (repair_level >= QW_REPAIR_R2 &&
            qw_office_salvage_text(pptx.zip, pptx.arena, builder, report,
                                   "pptx")) {
            qw_buffer_free(&buffer);
            return QW_STATUS_OK;
        }
        qw_buffer_free(&buffer);
        return qw_pptx_set_error(&pptx, QW_STATUS_ERR_FORMAT,
                                 "office/pptx_no_slides",
                                 "the presentation has no readable slides", NULL);
    }
    qw_buffer_free(&buffer);
    return QW_STATUS_OK;
}

/* ------------------------------------------------------------ provider --- */

static const char *const qw_pptx_formats[] = {"pptx"};
static const QwExtension qw_pptx_extensions[] = {{".pptx", "pptx"}};
static const char *const qw_pptx_oracles[] = {"python-pptx", "libreoffice"};

static const QwProvider qw_pptx_provider_descriptor = {
    "pptx",
    "1",
    qw_pptx_formats,
    1,
    qw_pptx_extensions,
    1,
    {QW_VIEW_MASK(QW_VIEW_PRESENTATION) | QW_VIEW_MASK(QW_VIEW_FIXED),
     QW_TIER_T1, QW_QUALITY_A, QW_REPAIR_MASK_R1 | QW_REPAIR_MASK_R2,
     qw_pptx_read},
    {NULL, 0, 0, 0, 0, QW_TIER_T3, QW_QUALITY_C, NULL},
    {0, 0, 0, 0, 0, 0, 0},
    {"corpus/quirewise-office/pptx@1.0", qw_pptx_oracles, 2, "reports/quirewise-office/pptx.json"},
    NULL,
    0};

const QwProvider *quirewise_pptx_provider(void) {
    return &qw_pptx_provider_descriptor;
}
