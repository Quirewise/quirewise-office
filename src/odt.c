#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "quirewise/office/office.h"
#include "office_internal.h"

/* ------------------------------------------------------------ constants -- */

static const char qw_odt_office_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:office:1.0";
static const char qw_odt_text_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:text:1.0";
static const char qw_odt_style_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:style:1.0";
static const char qw_odt_fo_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0";
static const char qw_odt_table_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:table:1.0";
static const char qw_odt_draw_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:drawing:1.0";
static const char qw_odt_svg_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0";
static const char qw_odt_xlink_ns[] = "http://www.w3.org/1999/xlink";
static const char qw_odt_dc_ns[] = "http://purl.org/dc/elements/1.1/";
static const char qw_odt_meta_ns[] =
    "urn:oasis:names:tc:opendocument:xmlns:meta:1.0";

/* --------------------------------------------------------------- model --- */

typedef struct QwOdtStyle {
    char *name;
    char *family;
    char *display_name;
    char *parent;
    uint32_t flags;
    double font_size;
    uint32_t color;
} QwOdtStyle;

typedef struct QwOdtListStyle {
    char *name;
    int ordered;
} QwOdtListStyle;

typedef struct QwOdtCounter {
    char *style;
    int level;
    size_t value;
} QwOdtCounter;

typedef struct QwOdtDrawing {
    char *href;
    char *name;
    char *media_type;
    char *alt;
    uint32_t pixel_width;
    uint32_t pixel_height;
} QwOdtDrawing;

typedef struct QwOdtRow {
    const QwXmlNode *node;
    int header;
} QwOdtRow;

typedef struct QwOdt {
    QwArena *arena;
    QwDocumentBuilder *builder;
    QwReport *report;
    QwZip *zip;
    QwXmlDoc *content;
    QwXmlDoc *styles_doc;
    QwXmlDoc *meta_doc;
    QwLimits limits;

    QwOdtStyle *styles;
    size_t style_count;
    QwOdtListStyle *list_styles;
    size_t list_style_count;
    QwOdtCounter *counters;
    size_t counter_count;

    size_t block_count;
    int warned_image;
    int warned_footnote;
    int warned_repeat;
} QwOdt;

/* --------------------------------------------------------------- utils --- */

static int qw_odt_ci_equal(const char *left, const char *right) {
    while (*left != '\0' && *right != '\0') {
        if (tolower((unsigned char)*left) != tolower((unsigned char)*right)) {
            return 0;
        }
        left++;
        right++;
    }
    return *left == '\0' && *right == '\0';
}

static int qw_odt_ci_starts_with(const char *text, const char *prefix) {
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

static char *qw_odt_strdup(QwOdt *odt, const char *text) {
    return qw_arena_strdup(odt->arena, text);
}

static int qw_odt_set_error(QwOdt *odt, QwStatus status, const char *code,
                            const char *message, const char *location) {
    QwError error;
    qw_error_set(&error, status, code, message);
    if (location != NULL) {
        qw_error_set_location(&error, location);
    }
    if (odt->report != NULL) {
        qw_report_set_error(odt->report, &error);
    }
    return status;
}

static void qw_odt_warn(QwOdt *odt, const char *code, const char *message,
                        const char *location) {
    if (odt->report != NULL) {
        qw_report_add_warning(odt->report, code, message, location);
    }
}

static const char *qw_odt_text_attr(QwOdt *odt, const QwXmlNode *node,
                                    const char *local) {
    (void)odt;
    return qw_xml_attr(node, qw_odt_text_ns, local);
}

static const char *qw_odt_style_attr(const QwXmlNode *node,
                                     const char *local) {
    return qw_xml_attr(node, qw_odt_style_ns, local);
}

/* ----------------------------------------------------------- style load -- */

static void qw_odt_style_properties(const QwXmlNode *style,
                                    QwOdtStyle *entry) {
    const QwXmlNode *properties =
        qw_xml_child(style, qw_odt_style_ns, "text-properties");
    if (properties == NULL) {
        return;
    }
    {
        const char *weight =
            qw_xml_attr(properties, qw_odt_fo_ns, "font-weight");
        if (weight != NULL &&
            (qw_odt_ci_equal(weight, "bold") || atoi(weight) >= 600)) {
            entry->flags |= QW_STYLE_BOLD;
        }
    }
    {
        const char *style_value =
            qw_xml_attr(properties, qw_odt_fo_ns, "font-style");
        if (style_value != NULL && qw_odt_ci_equal(style_value, "italic")) {
            entry->flags |= QW_STYLE_ITALIC;
        }
    }
    {
        const char *underline = qw_xml_attr(properties, qw_odt_style_ns,
                                                   "text-underline-style");
        if (underline != NULL && !qw_odt_ci_equal(underline, "none")) {
            entry->flags |= QW_STYLE_UNDERLINE;
        }
    }
    {
        const char *strike = qw_xml_attr(properties, qw_odt_style_ns,
                                                "text-line-through-style");
        if (strike != NULL && !qw_odt_ci_equal(strike, "none")) {
            entry->flags |= QW_STYLE_STRIKETHROUGH;
        }
    }
    {
        const char *position =
            qw_xml_attr(properties, qw_odt_style_ns, "text-position");
        if (position != NULL && qw_odt_ci_starts_with(position, "super")) {
            entry->flags |= QW_STYLE_SUPERSCRIPT;
        } else if (position != NULL &&
                   qw_odt_ci_starts_with(position, "sub")) {
            entry->flags |= QW_STYLE_SUBSCRIPT;
        }
    }
    {
        const char *size =
            qw_xml_attr(properties, qw_odt_fo_ns, "font-size");
        if (size != NULL) {
            double value = atof(size);
            if (strstr(size, "cm") != NULL) {
                value = value * 72.0 / 2.54;
            } else if (strstr(size, "mm") != NULL) {
                value = value * 72.0 / 25.4;
            } else if (strstr(size, "in") != NULL) {
                value = value * 72.0;
            }
            entry->font_size = value;
        }
    }
    {
        const char *color =
            qw_xml_attr(properties, qw_odt_fo_ns, "color");
        if (color != NULL && color[0] == '#' && strlen(color) == 7) {
            unsigned long rgb = strtoul(color + 1, NULL, 16);
            entry->color = 0xFF000000u | (uint32_t)rgb;
        }
    }
}

static void qw_odt_load_styles(QwOdt *odt) {
    const QwXmlNode *root;
    const QwXmlNode *styles;
    size_t i;

    odt->styles_doc = qw_office_load_xml(odt->zip, "styles.xml", odt->arena,
                                         odt->report, NULL);
    if (odt->styles_doc == NULL) {
        qw_odt_warn(odt, "office/part_missing",
                    "the styles part is missing; only explicit run styles are used",
                    "styles.xml");
        return;
    }
    root = qw_xml_root(odt->styles_doc);
    styles = root != NULL ? qw_xml_child(root, qw_odt_office_ns, "styles")
                          : NULL;
    if (styles == NULL) {
        return;
    }
    for (i = 0; i < styles->child_count; i++) {
        const QwXmlNode *node = styles->children[i];
        if (node->kind != QW_XML_ELEMENT || node->local == NULL) {
            continue;
        }
        if (strcmp(node->local, "style") == 0 && node->uri != NULL &&
            strcmp(node->uri, qw_odt_style_ns) == 0) {
            const char *name = qw_odt_style_attr(node, "name");
            QwOdtStyle *grown;
            QwOdtStyle *entry;
            if (name == NULL) {
                continue;
            }
            grown = (QwOdtStyle *)qw_arena_alloc(
                odt->arena, (odt->style_count + 1u) * sizeof(QwOdtStyle),
                sizeof(void *));
            if (grown == NULL) {
                return;
            }
            if (odt->styles != NULL && odt->style_count > 0) {
                memcpy(grown, odt->styles, odt->style_count * sizeof(QwOdtStyle));
            }
            entry = &grown[odt->style_count];
            memset(entry, 0, sizeof(*entry));
            entry->name = qw_odt_strdup(odt, name);
            entry->family = qw_odt_strdup(
                odt, qw_odt_style_attr(node, "family"));
            entry->display_name = qw_odt_strdup(
                odt, qw_odt_style_attr(node, "display-name"));
            entry->parent = qw_odt_strdup(
                odt, qw_odt_style_attr(node, "parent-style-name"));
            qw_odt_style_properties(node, entry);
            odt->styles = grown;
            odt->style_count++;
        } else if (strcmp(node->local, "list-style") == 0 &&
                   node->uri != NULL && strcmp(node->uri, qw_odt_text_ns) == 0) {
            const char *name = qw_odt_style_attr(node, "name");
            QwOdtListStyle *grown;
            QwOdtListStyle *entry;
            size_t level;
            int ordered = 0;
            if (name == NULL) {
                continue;
            }
            for (level = 0; level < node->child_count; level++) {
                const QwXmlNode *level_node = node->children[level];
                if (level_node->kind != QW_XML_ELEMENT ||
                    level_node->local == NULL) {
                    continue;
                }
                if (strcmp(level_node->local, "list-level-style-number") == 0 &&
                    level_node->uri != NULL &&
                    strcmp(level_node->uri, qw_odt_text_ns) == 0) {
                    ordered = 1;
                    break;
                }
            }
            grown = (QwOdtListStyle *)qw_arena_alloc(
                odt->arena,
                (odt->list_style_count + 1u) * sizeof(QwOdtListStyle),
                sizeof(void *));
            if (grown == NULL) {
                return;
            }
            if (odt->list_styles != NULL && odt->list_style_count > 0) {
                memcpy(grown, odt->list_styles,
                       odt->list_style_count * sizeof(QwOdtListStyle));
            }
            entry = &grown[odt->list_style_count];
            entry->name = qw_odt_strdup(odt, name);
            entry->ordered = ordered;
            odt->list_styles = grown;
            odt->list_style_count++;
        }
    }
}

static const QwOdtStyle *qw_odt_find_style(QwOdt *odt, const char *name) {
    size_t i;
    if (name == NULL) {
        return NULL;
    }
    for (i = 0; i < odt->style_count; i++) {
        if (strcmp(odt->styles[i].name, name) == 0) {
            return &odt->styles[i];
        }
    }
    return NULL;
}

static uint32_t qw_odt_style_flags(QwOdt *odt, const char *name, int depth) {
    const QwOdtStyle *style = qw_odt_find_style(odt, name);
    uint32_t flags = 0;
    if (style == NULL || depth > 8) {
        return 0;
    }
    flags |= style->flags;
    if (style->parent != NULL) {
        flags |= qw_odt_style_flags(odt, style->parent, depth + 1);
    }
    return flags;
}

/* Decodes "Heading_20_1" to "Heading 1" for style-name based heuristics. */
static void qw_odt_decode_style_name(const char *name, char *out,
                                     size_t capacity) {
    size_t used = 0;
    while (*name != '\0' && used + 1u < capacity) {
        if (name[0] == '_' && name[1] == '2' && name[2] == '0') {
            out[used++] = ' ';
            name += 3;
            continue;
        }
        out[used++] = *name++;
    }
    out[used] = '\0';
}

static int qw_odt_heading_from_name(const char *name) {
    const char *cursor;
    if (name == NULL) {
        return 0;
    }
    if (qw_odt_ci_equal(name, "title")) {
        return 1;
    }
    if (!qw_odt_ci_starts_with(name, "heading")) {
        return 0;
    }
    cursor = name + 7;
    while (*cursor == ' ') {
        cursor++;
    }
    if (*cursor >= '1' && *cursor <= '6' &&
        (cursor[1] == '\0' || !isdigit((unsigned char)cursor[1]))) {
        return (int)(*cursor - '0');
    }
    return 0;
}

static int qw_odt_style_heading(QwOdt *odt, const char *style_name) {
    const QwOdtStyle *style = qw_odt_find_style(odt, style_name);
    char decoded[256];
    int level;
    if (style != NULL && style->display_name != NULL) {
        level = qw_odt_heading_from_name(style->display_name);
        if (level > 0) {
            return level;
        }
    }
    if (style_name == NULL) {
        return 0;
    }
    qw_odt_decode_style_name(style_name, decoded, sizeof(decoded));
    level = qw_odt_heading_from_name(decoded);
    if (level > 0) {
        return level;
    }
    return qw_odt_heading_from_name(style_name);
}

static int qw_odt_list_ordered(QwOdt *odt, const char *style_name) {
    size_t i;
    if (style_name == NULL) {
        return 0;
    }
    for (i = 0; i < odt->list_style_count; i++) {
        if (strcmp(odt->list_styles[i].name, style_name) == 0) {
            return odt->list_styles[i].ordered;
        }
    }
    return 0;
}

static size_t qw_odt_next_ordinal(QwOdt *odt, const char *style_name,
                                  int level) {
    size_t i;
    QwOdtCounter *grown;
    for (i = 0; i < odt->counter_count; i++) {
        if (strcmp(odt->counters[i].style, style_name) == 0 &&
            odt->counters[i].level == level) {
            odt->counters[i].value++;
            return odt->counters[i].value;
        }
    }
    grown = (QwOdtCounter *)qw_arena_alloc(
        odt->arena, (odt->counter_count + 1u) * sizeof(QwOdtCounter),
        sizeof(void *));
    if (grown == NULL) {
        return 1;
    }
    if (odt->counters != NULL && odt->counter_count > 0) {
        memcpy(grown, odt->counters,
               odt->counter_count * sizeof(QwOdtCounter));
    }
    grown[odt->counter_count].style = qw_odt_strdup(odt, style_name);
    grown[odt->counter_count].level = level;
    grown[odt->counter_count].value = 1;
    odt->counters = grown;
    odt->counter_count++;
    return 1;
}

/* ------------------------------------------------------------- drawings -- */

static double qw_odt_length_px(const char *value) {
    double number;
    if (value == NULL) {
        return 0;
    }
    number = atof(value);
    if (strstr(value, "cm") != NULL) {
        return number * 96.0 / 2.54;
    }
    if (strstr(value, "mm") != NULL) {
        return number * 96.0 / 25.4;
    }
    if (strstr(value, "in") != NULL) {
        return number * 96.0;
    }
    if (strstr(value, "pt") != NULL) {
        return number * 96.0 / 72.0;
    }
    if (strstr(value, "pc") != NULL) {
        return number * 16.0;
    }
    return number;
}

static int qw_odt_scan_drawings(QwOdt *odt, const QwXmlNode *node,
                                QwOdtDrawing **drawings, size_t *count,
                                int depth) {
    size_t i;
    if (node == NULL || depth > 32) {
        return QW_STATUS_OK;
    }
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        if (child->kind != QW_XML_ELEMENT || child->local == NULL) {
            continue;
        }
        if (strcmp(child->local, "image") == 0 && child->uri != NULL &&
            strcmp(child->uri, qw_odt_draw_ns) == 0) {
            const char *href = qw_xml_attr(child, qw_odt_xlink_ns, "href");
            const QwXmlNode *frame = node;
            const QwXmlNode *title;
            QwOdtDrawing *grown;
            QwOdtDrawing *drawing;
            if (href == NULL) {
                continue;
            }
            grown = (QwOdtDrawing *)qw_arena_alloc(
                odt->arena, (*count + 1u) * sizeof(QwOdtDrawing),
                sizeof(void *));
            if (grown == NULL) {
                return QW_STATUS_ERR_OUT_OF_MEMORY;
            }
            if (*drawings != NULL && *count > 0) {
                memcpy(grown, *drawings, *count * sizeof(QwOdtDrawing));
            }
            drawing = &grown[*count];
            memset(drawing, 0, sizeof(*drawing));
            drawing->href = qw_odt_strdup(odt, href);
            {
                const char *slash = strrchr(href, '/');
                drawing->name =
                    qw_odt_strdup(odt, slash != NULL ? slash + 1 : href);
                {
                    size_t length = strlen(href);
                    if (length > 4 && qw_odt_ci_equal(href + length - 4, ".png")) {
                        drawing->media_type = qw_odt_strdup(odt, "image/png");
                    } else if (length > 4 &&
                               (qw_odt_ci_equal(href + length - 4, ".jpg") ||
                                qw_odt_ci_equal(href + length - 4, ".jpeg"))) {
                        drawing->media_type = qw_odt_strdup(odt, "image/jpeg");
                    }
                }
            }
            title = qw_xml_child(child, qw_odt_svg_ns, "title");
            if (title == NULL) {
                title = qw_xml_child(child, qw_odt_svg_ns, "desc");
            }
            if (title != NULL) {
                const char *text = qw_xml_text(odt->content, title);
                if (text != NULL && text[0] != '\0') {
                    drawing->alt = qw_odt_strdup(odt, text);
                }
            }
            if (strcmp(frame->local, "frame") == 0) {
                drawing->pixel_width = (uint32_t)qw_odt_length_px(
                    qw_xml_attr(frame, qw_odt_svg_ns, "width"));
                drawing->pixel_height = (uint32_t)qw_odt_length_px(
                    qw_xml_attr(frame, qw_odt_svg_ns, "height"));
            }
            *drawings = grown;
            (*count)++;
            continue;
        }
        {
            int status =
                qw_odt_scan_drawings(odt, child, drawings, count, depth + 1);
            if (status != QW_STATUS_OK) {
                return status;
            }
        }
    }
    return QW_STATUS_OK;
}

static int qw_odt_emit_figure(QwOdt *odt, QwSection *section,
                              const QwOdtDrawing *drawing);

/* --------------------------------------------------------------- blocks -- */

static QwBlock *qw_odt_add_block(QwOdt *odt, QwSection *section,
                                 QwBlockKind kind) {
    QwBlock *block;
    if (odt->limits.max_blocks > 0 && odt->block_count >= odt->limits.max_blocks) {
        qw_odt_set_error(odt, QW_STATUS_ERR_RESOURCE_LIMIT,
                         "office/block_budget",
                         "the document exceeds the configured block budget",
                         NULL);
        return NULL;
    }
    block = qw_flow_section_add_block(section, kind);
    if (block != NULL) {
        odt->block_count++;
        block->has_confidence = 1;
        block->confidence = 0.9;
    }
    return block;
}

static void qw_odt_append_run(QwOdt *odt, QwBlock *block, const char *text,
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
    run->text = qw_arena_strndup(odt->arena, text, size);
    run->style.flags = flags;
    run->style.font_size = font_size;
    run->style.color = color;
    run->href = href;
    run->has_confidence = 1;
    run->confidence = 0.9;
}

static int qw_odt_scan_text(QwOdt *odt, const QwXmlNode *node,
                            int *has_text, int *has_page_break,
                            int *break_before_text, int depth) {
    size_t i;
    if (node == NULL || depth > 64) {
        return 0;
    }
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        if (child->kind == QW_XML_TEXT) {
            const char *cursor = child->text;
            while (cursor != NULL && *cursor != '\0') {
                if (!isspace((unsigned char)*cursor)) {
                    *has_text = 1;
                    break;
                }
                cursor++;
            }
            continue;
        }
        if (child->local == NULL) {
            continue;
        }
        if (child->uri != NULL && strcmp(child->uri, qw_odt_draw_ns) == 0 &&
            (strcmp(child->local, "frame") == 0 ||
             strcmp(child->local, "image") == 0)) {
            continue;
        }
        if (strcmp(child->local, "s") == 0 || strcmp(child->local, "tab") == 0 ||
            strcmp(child->local, "line-break") == 0) {
            *has_text = 1;
        } else if (strcmp(child->local, "soft-page-break") == 0) {
            *has_page_break = 1;
            if (!*has_text) {
                *break_before_text = 1;
            }
        }
        qw_odt_scan_text(odt, child, has_text, has_page_break,
                         break_before_text, depth + 1);
    }
    return 0;
}

static void qw_odt_walk_inline(QwOdt *odt, QwBlock *block,
                               const QwXmlNode *node, uint32_t flags,
                               const char *href) {
    size_t i;
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        if (child->kind == QW_XML_TEXT) {
            qw_odt_append_run(odt, block, child->text, child->text_size, flags,
                              href, 0, 0);
            continue;
        }
        if (child->local == NULL) {
            continue;
        }
        if (strcmp(child->local, "span") == 0 && child->uri != NULL &&
            strcmp(child->uri, qw_odt_text_ns) == 0) {
            const char *style = qw_odt_text_attr(odt, child, "style-name");
            qw_odt_walk_inline(odt, block, child,
                               flags | qw_odt_style_flags(odt, style, 0), href);
            continue;
        }
        if (strcmp(child->local, "a") == 0 && child->uri != NULL &&
            strcmp(child->uri, qw_odt_text_ns) == 0) {
            const char *target =
                qw_xml_attr(child, qw_odt_xlink_ns, "href");
            qw_odt_walk_inline(odt, block, child, flags,
                               target != NULL ? target : href);
            continue;
        }
        if (strcmp(child->local, "s") == 0) {
            int count = 1;
            const char *value = qw_odt_text_attr(odt, child, "c");
            if (value != NULL) {
                count = atoi(value);
            }
            if (count > 256) {
                count = 256;
            }
            while (count-- > 0) {
                qw_odt_append_run(odt, block, " ", 1, flags, href, 0, 0);
            }
            continue;
        }
        if (strcmp(child->local, "tab") == 0) {
            qw_odt_append_run(odt, block, "\t", 1, flags, href, 0, 0);
            continue;
        }
        if (strcmp(child->local, "line-break") == 0) {
            qw_odt_append_run(odt, block, "\n", 1, flags, href, 0, 0);
            continue;
        }
        if (strcmp(child->local, "note") == 0) {
            if (!odt->warned_footnote) {
                odt->warned_footnote = 1;
                qw_odt_warn(odt, "office/footnote_not_preserved",
                            "footnotes and endnotes are dropped by this reader",
                            "content.xml");
            }
            continue;
        }
        if (strcmp(child->local, "image") == 0 || strcmp(child->local, "frame") == 0) {
            if (!odt->warned_image) {
                odt->warned_image = 1;
                qw_odt_warn(odt, "office/image_not_extracted",
                            "images are referenced by name but their bytes are not embedded yet",
                            "Pictures");
            }
            continue;
        }
        if (strcmp(child->local, "soft-page-break") == 0 ||
            strcmp(child->local, "bookmark") == 0 ||
            strcmp(child->local, "bookmark-start") == 0 ||
            strcmp(child->local, "bookmark-end") == 0 ||
            strcmp(child->local, "reference") == 0 ||
            strcmp(child->local, "change") == 0 ||
            strcmp(child->local, "change-start") == 0 ||
            strcmp(child->local, "change-end") == 0 ||
            strcmp(child->local, "annotation") == 0 ||
            strcmp(child->local, "ruby") == 0) {
            continue;
        }
        /* Unknown text-level containers are transparent for text content. */
        if (child->uri != NULL && strcmp(child->uri, qw_odt_text_ns) == 0) {
            qw_odt_walk_inline(odt, block, child, flags, href);
        }
    }
}

static int qw_odt_embed_image(QwOdt *odt, QwImage *image) {
    const QwZipEntry *entry;
    QwBuffer buffer;
    QwError error;
    uint8_t *copy;
    if (odt->zip == NULL || image->href == NULL) {
        return 0;
    }
    entry = qw_zip_find(odt->zip, image->href);
    if (entry == NULL && image->href[0] == '/') {
        entry = qw_zip_find(odt->zip, image->href + 1);
    }
    if (entry == NULL) {
        return 0;
    }
    qw_buffer_init(&buffer);
    qw_error_clear(&error);
    if (qw_zip_read(odt->zip, entry, &buffer, &error) != QW_STATUS_OK ||
        buffer.size == 0u) {
        qw_buffer_free(&buffer);
        return 0;
    }
    copy = (uint8_t *)qw_arena_alloc(odt->arena, buffer.size, 1);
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

static int qw_odt_emit_figure(QwOdt *odt, QwSection *section,
                              const QwOdtDrawing *drawing) {
    QwBlock *block = qw_odt_add_block(odt, section, QW_BLOCK_FIGURE);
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
    (void)qw_odt_embed_image(odt, &image);
    if (qw_block_set_figure(block, &image, NULL) != QW_STATUS_OK) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    return QW_STATUS_OK;
}

static int qw_odt_emit_paragraph(QwOdt *odt, QwSection *section,
                                 const QwXmlNode *paragraph,
                                 int forced_heading) {
    const char *style_name =
        qw_odt_text_attr(odt, paragraph, "style-name");
    uint32_t flags = qw_odt_style_flags(odt, style_name, 0);
    int heading = forced_heading > 0 ? forced_heading
                                     : qw_odt_style_heading(odt, style_name);
    int has_text = 0;
    int has_page_break = 0;
    int break_before_text = 0;
    QwOdtDrawing *drawings = NULL;
    size_t drawing_count = 0;
    QwBlock *block;
    int status;

    if (heading > 6) {
        heading = 6;
    }
    qw_odt_scan_text(odt, paragraph, &has_text, &has_page_break,
                     &break_before_text, 0);
    status = qw_odt_scan_drawings(odt, paragraph, &drawings, &drawing_count, 0);
    if (status != QW_STATUS_OK) {
        return status;
    }
    if (!has_text && drawing_count > 0) {
        size_t i;
        for (i = 0; i < drawing_count; i++) {
            status = qw_odt_emit_figure(odt, section, &drawings[i]);
            if (status != QW_STATUS_OK) {
                return status;
            }
        }
        return QW_STATUS_OK;
    }
    if (!has_text) {
        if (has_page_break) {
            block = qw_odt_add_block(odt, section, QW_BLOCK_PAGE_BREAK);
            if (block == NULL) {
                return QW_STATUS_ERR_RESOURCE_LIMIT;
            }
        }
        return QW_STATUS_OK;
    }
    if (has_page_break && break_before_text) {
        QwBlock *break_block =
            qw_odt_add_block(odt, section, QW_BLOCK_PAGE_BREAK);
        if (break_block == NULL) {
            return QW_STATUS_ERR_RESOURCE_LIMIT;
        }
    }
    block = qw_odt_add_block(odt, section,
                             heading > 0 ? QW_BLOCK_HEADING : QW_BLOCK_PARAGRAPH);
    if (block == NULL) {
        return QW_STATUS_ERR_RESOURCE_LIMIT;
    }
    if (heading > 0) {
        block->heading_level = heading;
    }
    qw_odt_walk_inline(odt, block, paragraph, flags, NULL);
    if (has_page_break && !break_before_text) {
        block = qw_odt_add_block(odt, section, QW_BLOCK_PAGE_BREAK);
        if (block == NULL) {
            return QW_STATUS_ERR_RESOURCE_LIMIT;
        }
    }
    return QW_STATUS_OK;
}

static int qw_odt_emit_list(QwOdt *odt, QwSection *section,
                            const QwXmlNode *list, int level) {
    const char *style_name = qw_odt_text_attr(odt, list, "style-name");
    int ordered = qw_odt_list_ordered(odt, style_name);
    size_t i;
    for (i = 0; i < list->child_count; i++) {
        const QwXmlNode *item = list->children[i];
        size_t k;
        if (item->kind != QW_XML_ELEMENT || item->local == NULL) {
            continue;
        }
        if (strcmp(item->local, "list-item") != 0 &&
            strcmp(item->local, "list-header") != 0) {
            continue;
        }
        for (k = 0; k < item->child_count; k++) {
            const QwXmlNode *child = item->children[k];
            if (child->kind != QW_XML_ELEMENT || child->local == NULL) {
                continue;
            }
            if (strcmp(child->local, "p") == 0) {
                const char *paragraph_style =
                    qw_odt_text_attr(odt, child, "style-name");
                QwBlock *block = qw_odt_add_block(odt, section, QW_BLOCK_LIST);
                if (block == NULL) {
                    return QW_STATUS_ERR_RESOURCE_LIMIT;
                }
                block->list.kind =
                    ordered ? QW_LIST_ORDERED : QW_LIST_UNORDERED;
                block->list.level = (size_t)(level + 1);
                block->list.marker = ordered ? "1." : "-";
                block->list.ordinal = qw_odt_next_ordinal(
                    odt, style_name != NULL ? style_name : "list", level + 1);
                qw_odt_walk_inline(
                    odt, block, child,
                    qw_odt_style_flags(odt, paragraph_style, 0), NULL);
                continue;
            }
            if (strcmp(child->local, "list") == 0) {
                int status = qw_odt_emit_list(odt, section, child, level + 1);
                if (status != QW_STATUS_OK) {
                    return status;
                }
                continue;
            }
            if (strcmp(child->local, "h") == 0) {
                int heading = 1;
                const char *value = qw_odt_text_attr(odt, child, "outline-level");
                if (value != NULL) {
                    heading = atoi(value);
                }
                {
                    int status =
                        qw_odt_emit_paragraph(odt, section, child, heading);
                    if (status != QW_STATUS_OK) {
                        return status;
                    }
                }
            }
        }
    }
    return QW_STATUS_OK;
}

static int qw_odt_collect_rows(QwOdt *odt, const QwXmlNode *table,
                               QwOdtRow **rows, size_t *row_count,
                               int *has_header) {
    size_t i;
    for (i = 0; i < table->child_count; i++) {
        const QwXmlNode *node = table->children[i];
        if (node->kind != QW_XML_ELEMENT || node->local == NULL) {
            continue;
        }
        if (strcmp(node->local, "table-header-rows") == 0) {
            size_t k;
            *has_header = 1;
            for (k = 0; k < node->child_count; k++) {
                const QwXmlNode *row = node->children[k];
                int repeat = 1;
                const char *repeat_value;
                if (row->kind != QW_XML_ELEMENT || row->local == NULL ||
                    strcmp(row->local, "table-row") != 0) {
                    continue;
                }
                repeat_value =
                    qw_xml_attr(row, qw_odt_table_ns, "number-rows-repeated");
                if (repeat_value != NULL) {
                    repeat = atoi(repeat_value);
                }
                if (repeat < 1) {
                    repeat = 1;
                }
                if (repeat > 1000) {
                    repeat = 1000;
                }
                while (repeat-- > 0) {
                    QwOdtRow *grown = (QwOdtRow *)qw_arena_alloc(
                        odt->arena, (*row_count + 1u) * sizeof(QwOdtRow),
                        sizeof(void *));
                    if (grown == NULL) {
                        return QW_STATUS_ERR_OUT_OF_MEMORY;
                    }
                    if (*rows != NULL && *row_count > 0) {
                        memcpy(grown, *rows, *row_count * sizeof(QwOdtRow));
                    }
                    grown[*row_count].node = row;
                    grown[*row_count].header = 1;
                    *rows = grown;
                    (*row_count)++;
                    if (*row_count >= 1000 && !odt->warned_repeat) {
                        odt->warned_repeat = 1;
                        qw_odt_warn(odt, "office/table_repeat_truncated",
                                    "table rows beyond the limit were truncated",
                                    "content.xml");
                    }
                    if (*row_count >= 1000) {
                        return QW_STATUS_OK;
                    }
                }
            }
            continue;
        }
        if (strcmp(node->local, "table-row") == 0) {
            int repeat = 1;
            const char *repeat_value =
                qw_xml_attr(node, qw_odt_table_ns, "number-rows-repeated");
            if (repeat_value != NULL) {
                repeat = atoi(repeat_value);
            }
            if (repeat < 1) {
                repeat = 1;
            }
            if (repeat > 1000) {
                repeat = 1000;
            }
            while (repeat-- > 0) {
                QwOdtRow *grown = (QwOdtRow *)qw_arena_alloc(
                    odt->arena, (*row_count + 1u) * sizeof(QwOdtRow),
                    sizeof(void *));
                if (grown == NULL) {
                    return QW_STATUS_ERR_OUT_OF_MEMORY;
                }
                if (*rows != NULL && *row_count > 0) {
                    memcpy(grown, *rows, *row_count * sizeof(QwOdtRow));
                }
                grown[*row_count].node = node;
                grown[*row_count].header = 0;
                *rows = grown;
                (*row_count)++;
                if (*row_count >= 1000) {
                    if (!odt->warned_repeat) {
                        odt->warned_repeat = 1;
                        qw_odt_warn(odt, "office/table_repeat_truncated",
                                    "table rows beyond the limit were truncated",
                                    "content.xml");
                    }
                    return QW_STATUS_OK;
                }
            }
        }
    }
    return QW_STATUS_OK;
}

static const char *qw_odt_cell_text(QwOdt *odt, const QwXmlNode *cell) {
    QwBuffer buffer;
    size_t i;
    int first = 1;
    qw_buffer_init(&buffer);
    for (i = 0; i < cell->child_count; i++) {
        const QwXmlNode *child = cell->children[i];
        const char *text;
        if (child->kind != QW_XML_ELEMENT || child->local == NULL ||
            strcmp(child->local, "p") != 0) {
            continue;
        }
        text = qw_xml_text(odt->content, child);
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
        const char *result = qw_arena_strdup(odt->arena, (const char *)buffer.data);
        qw_buffer_free(&buffer);
        return result;
    }
}

static int qw_odt_emit_table(QwOdt *odt, QwSection *section,
                             const QwXmlNode *table) {
    QwOdtRow *rows = NULL;
    size_t row_count = 0;
    size_t columns = 0;
    int has_header = 0;
    size_t i;
    QwBlock *block;
    int status;

    status = qw_odt_collect_rows(odt, table, &rows, &row_count, &has_header);
    if (status != QW_STATUS_OK) {
        return status;
    }
    if (row_count == 0) {
        return QW_STATUS_OK;
    }
    for (i = 0; i < row_count; i++) {
        size_t k;
        size_t width = 0;
        for (k = 0; k < rows[i].node->child_count; k++) {
            const QwXmlNode *cell = rows[i].node->children[k];
            int span = 1;
            int repeat = 1;
            const char *value;
            if (cell->kind != QW_XML_ELEMENT || cell->local == NULL) {
                continue;
            }
            if (strcmp(cell->local, "table-cell") != 0 &&
                strcmp(cell->local, "covered-table-cell") != 0) {
                continue;
            }
            value = qw_xml_attr(cell, qw_odt_table_ns,
                                       "number-columns-spanned");
            if (value != NULL) {
                span = atoi(value);
            }
            value = qw_xml_attr(cell, qw_odt_table_ns,
                                       "number-columns-repeated");
            if (value != NULL) {
                repeat = atoi(value);
            }
            if (span < 1) {
                span = 1;
            }
            if (repeat < 1) {
                repeat = 1;
            }
            width += (size_t)span * (size_t)repeat;
        }
        if (width > columns) {
            columns = width;
        }
    }
    if (columns > 256) {
        columns = 256;
    }
    if (columns == 0) {
        return QW_STATUS_OK;
    }
    block = qw_odt_add_block(odt, section, QW_BLOCK_TABLE);
    if (block == NULL) {
        return QW_STATUS_ERR_RESOURCE_LIMIT;
    }
    if (qw_block_init_table(block, row_count, columns, has_header) !=
        QW_STATUS_OK) {
        return QW_STATUS_ERR_OUT_OF_MEMORY;
    }
    block->table.has_confidence = 1;
    block->table.confidence = 0.9;
    for (i = 0; i < row_count; i++) {
        size_t column = 0;
        size_t k;
        for (k = 0; k < rows[i].node->child_count && column < columns; k++) {
            const QwXmlNode *cell = rows[i].node->children[k];
            int span = 1;
            int repeat = 1;
            const char *value;
            int r;
            if (cell->kind != QW_XML_ELEMENT || cell->local == NULL) {
                continue;
            }
            if (strcmp(cell->local, "table-cell") != 0 &&
                strcmp(cell->local, "covered-table-cell") != 0) {
                continue;
            }
            value = qw_xml_attr(cell, qw_odt_table_ns,
                                       "number-columns-spanned");
            if (value != NULL) {
                span = atoi(value);
            }
            value = qw_xml_attr(cell, qw_odt_table_ns,
                                       "number-columns-repeated");
            if (value != NULL) {
                repeat = atoi(value);
            }
            if (span < 1) {
                span = 1;
            }
            if (repeat < 1) {
                repeat = 1;
            }
            if (span > (int)(columns - column)) {
                span = (int)(columns - column);
            }
            for (r = 0; r < repeat && column < columns; r++) {
                QwCell *target = qw_table_cell(block, i, column);
                if (target != NULL) {
                    size_t c;
                    target->column_span = (size_t)span;
                    target->is_header = rows[i].header;
                    target->text = qw_odt_cell_text(odt, cell);
                    for (c = 1; c < (size_t)span && column + c < columns; c++) {
                        QwCell *covered =
                            qw_table_cell(block, i, column + c);
                        if (covered != NULL) {
                            covered->is_header = rows[i].header;
                        }
                    }
                }
                column += (size_t)span;
            }
        }
    }
    return QW_STATUS_OK;
}

static int qw_odt_walk_body(QwOdt *odt, QwSection *section,
                            const QwXmlNode *node) {
    size_t i;
    for (i = 0; i < node->child_count; i++) {
        const QwXmlNode *child = node->children[i];
        int status;
        if (child->kind != QW_XML_ELEMENT || child->local == NULL) {
            continue;
        }
        status = QW_STATUS_OK;
        if (strcmp(child->local, "h") == 0) {
            int heading = 1;
            const char *value = qw_odt_text_attr(odt, child, "outline-level");
            if (value != NULL) {
                heading = atoi(value);
            }
            status = qw_odt_emit_paragraph(odt, section, child, heading);
        } else if (strcmp(child->local, "p") == 0) {
            status = qw_odt_emit_paragraph(odt, section, child, 0);
        } else if (strcmp(child->local, "list") == 0) {
            status = qw_odt_emit_list(odt, section, child, 0);
        } else if (strcmp(child->local, "table") == 0) {
            status = qw_odt_emit_table(odt, section, child);
        } else if (strcmp(child->local, "soft-page-break") == 0) {
            QwBlock *block = qw_odt_add_block(odt, section, QW_BLOCK_PAGE_BREAK);
            if (block == NULL) {
                status = QW_STATUS_ERR_RESOURCE_LIMIT;
            }
        } else if (strcmp(child->local, "section") == 0 ||
                   strcmp(child->local, "table-of-content") == 0 ||
                   strcmp(child->local, "index") == 0 ||
                   strcmp(child->local, "list-item") == 0) {
            status = qw_odt_walk_body(odt, section, child);
        } else if (strcmp(child->local, "note") == 0) {
            if (!odt->warned_footnote) {
                odt->warned_footnote = 1;
                qw_odt_warn(odt, "office/footnote_not_preserved",
                            "footnotes and endnotes are dropped by this reader",
                            "content.xml");
            }
        }
        if (status != QW_STATUS_OK) {
            return status;
        }
    }
    return QW_STATUS_OK;
}

static void qw_odt_metadata(QwOdt *odt) {
    const QwXmlNode *root;
    const QwXmlNode *meta;
    QwMetadata *metadata;
    size_t i;
    int first_keyword = 1;
    QwBuffer keywords;

    odt->meta_doc = qw_office_load_xml(odt->zip, "meta.xml", odt->arena,
                                       odt->report, NULL);
    if (odt->meta_doc == NULL) {
        qw_odt_warn(odt, "office/part_missing",
                    "the meta part is missing; metadata is empty", "meta.xml");
        return;
    }
    root = qw_xml_root(odt->meta_doc);
    meta = root != NULL ? qw_xml_child(root, qw_odt_office_ns, "meta")
                        : NULL;
    metadata = qw_document_builder_metadata(odt->builder);
    if (meta == NULL || metadata == NULL) {
        return;
    }
    {
        const QwXmlNode *node =
            qw_xml_child(meta, qw_odt_dc_ns, "title");
        if (node != NULL) {
            metadata->title =
                qw_odt_strdup(odt, qw_xml_text(odt->meta_doc, node));
        }
        node = qw_xml_child(meta, qw_odt_dc_ns, "creator");
        if (node != NULL) {
            metadata->author =
                qw_odt_strdup(odt, qw_xml_text(odt->meta_doc, node));
        }
        node = qw_xml_child(meta, qw_odt_dc_ns, "subject");
        if (node != NULL) {
            metadata->subject =
                qw_odt_strdup(odt, qw_xml_text(odt->meta_doc, node));
        }
        node = qw_xml_child(meta, qw_odt_meta_ns, "creation-date");
        if (node != NULL) {
            metadata->created =
                qw_odt_strdup(odt, qw_xml_text(odt->meta_doc, node));
        }
        node = qw_xml_child(meta, qw_odt_dc_ns, "date");
        if (node != NULL) {
            metadata->modified =
                qw_odt_strdup(odt, qw_xml_text(odt->meta_doc, node));
        }
    }
    qw_buffer_init(&keywords);
    for (i = 0; i < meta->child_count; i++) {
        const QwXmlNode *node = meta->children[i];
        const char *text;
        if (node->kind != QW_XML_ELEMENT || node->local == NULL ||
            strcmp(node->local, "keyword") != 0 || node->uri == NULL ||
            strcmp(node->uri, qw_odt_meta_ns) != 0) {
            continue;
        }
        text = qw_xml_text(odt->meta_doc, node);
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
            qw_arena_strdup(odt->arena, (const char *)keywords.data);
    }
    qw_buffer_free(&keywords);
}

/* ---------------------------------------------------------------- read --- */

static int qw_odt_check_mimetype(QwOdt *odt) {
    const QwZipEntry *entry = qw_zip_find(odt->zip, "mimetype");
    QwBuffer buffer;
    int status;
    static const char expected[] = "application/vnd.oasis.opendocument.text";
    size_t expected_length = sizeof(expected) - 1u;

    if (entry == NULL) {
        return QW_STATUS_OK;
    }
    qw_buffer_init(&buffer);
    status = qw_zip_read(odt->zip, entry, &buffer, NULL);
    if (status != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        return status;
    }
    if (buffer.size < expected_length ||
        memcmp(buffer.data, expected, expected_length) != 0) {
        qw_buffer_free(&buffer);
        return qw_odt_set_error(odt, QW_STATUS_ERR_FORMAT, "office/not_odt",
                                "the package mimetype is not an ODT text document",
                                "mimetype");
    }
    qw_buffer_free(&buffer);
    return QW_STATUS_OK;
}

static int qw_odt_read(const QwProvider *provider, QwSource *source,
                       const QwReadOptions *options, QwDocumentBuilder *builder,
                       QwReport *report) {
    QwOdt odt;
    QwLimits limits;
    QwBuffer buffer;
    QwError error;
    const QwZipEntry *content_entry = NULL;
    const QwXmlNode *root;
    const QwXmlNode *body;
    QwSection *section;
    int repair_level = QW_REPAIR_NONE;
    int status;
    size_t i;

    (void)provider;
    memset(&odt, 0, sizeof(odt));
    odt.arena = qw_document_builder_arena(builder);
    odt.builder = builder;
    odt.report = report;
    qw_limits_init(&limits);
    if (options != NULL) {
        limits = options->limits;
        repair_level = options->repair_level;
    }
    qw_limits_apply_defaults(&limits);
    odt.limits = limits;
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
    odt.zip = qw_zip_open(odt.arena, buffer.data, buffer.size, &limits,
                                 &error);
    if (odt.zip == NULL) {
        qw_buffer_free(&buffer);
        if (report != NULL) {
            qw_report_set_error(report, &error);
        }
        return qw_error_is_set(&error) ? (QwStatus)error.status
                                       : QW_STATUS_ERR_FORMAT;
    }
    status = qw_odt_check_mimetype(&odt);
    if (status != QW_STATUS_OK) {
        qw_buffer_free(&buffer);
        return status;
    }
    content_entry = qw_zip_find(odt.zip, "content.xml");
    if (content_entry == NULL && repair_level >= QW_REPAIR_R1) {
        for (i = 0; i < qw_zip_entry_count(odt.zip); i++) {
            const QwZipEntry *entry = qw_zip_entry_at(odt.zip, i);
            size_t length;
            if (entry == NULL || entry->name == NULL) {
                continue;
            }
            length = strlen(entry->name);
            if (length >= 11 &&
                strcmp(entry->name + length - 11, "content.xml") == 0) {
                content_entry = entry;
                qw_odt_warn(&odt, "office/part_relocated",
                            "the content part was found by scanning the package",
                            entry->name);
                if (report != NULL) {
                    qw_report_add_repair_action(
                        report, QW_REPAIR_R1, QW_DAMAGE_STRUCTURE,
                        "office/recover_document",
                        "recovered the content part by scanning the package",
                        0.8, 1);
                }
                break;
            }
        }
    }
    if (content_entry == NULL) {
if (repair_level >= QW_REPAIR_R2 &&
        qw_office_salvage_text(odt.zip, odt.arena, builder, report,
                                "odt")) {
        qw_buffer_free(&buffer);
        return QW_STATUS_OK;
    }
            qw_buffer_free(&buffer);
        return qw_odt_set_error(&odt, QW_STATUS_ERR_FORMAT, "office/not_odt",
                                "the package has no content.xml part",
                                "content.xml");
    }
    {
        QwBuffer part;
        qw_buffer_init(&part);
        status = qw_zip_read(odt.zip, content_entry, &part, &error);
        if (status != QW_STATUS_OK) {
            qw_buffer_free(&part);
            qw_buffer_free(&buffer);
            if (report != NULL) {
                qw_report_set_error(report, &error);
            }
            return status;
        }
        odt.content =
            qw_xml_parse(odt.arena, part.data, part.size, &limits, &error);
        qw_buffer_free(&part);
        if (odt.content == NULL) {
            if (repair_level >= QW_REPAIR_R2 &&
                qw_office_salvage_text(odt.zip, odt.arena, builder, report,
                                       "odt")) {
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
    qw_odt_load_styles(&odt);
    qw_odt_metadata(&odt);

    qw_document_builder_set_provenance_confidence(builder, 0.9, 1);
    section = qw_builder_add_flow_section(builder);
    if (section == NULL) {
        qw_buffer_free(&buffer);
        return QW_STATUS_ERR_INTERNAL;
    }
    root = qw_xml_root(odt.content);
    body = NULL;
    if (root != NULL) {
        const QwXmlNode *office_body =
            qw_xml_child(root, qw_odt_office_ns, "body");
        if (office_body != NULL) {
            body = qw_xml_child(office_body, qw_odt_office_ns, "text");
        }
    }
    if (body == NULL) {
        qw_buffer_free(&buffer);
        return qw_odt_set_error(&odt, QW_STATUS_ERR_FORMAT,
                                "office/odt_malformed",
                                "the content part has no office:text body", NULL);
    }
    status = qw_odt_walk_body(&odt, section, body);
    qw_buffer_free(&buffer);
    return status;
}

/* ------------------------------------------------------------ provider --- */

static const char *const qw_odt_formats[] = {"odt"};
static const QwExtension qw_odt_extensions[] = {{".odt", "odt"}};
static const char *const qw_odt_oracles[] = {"libreoffice", "odfpy"};

static const QwProvider qw_odt_provider_descriptor = {
    "odt",
    "1",
    qw_odt_formats,
    1,
    qw_odt_extensions,
    1,
    {QW_VIEW_MASK(QW_VIEW_FLOW), QW_TIER_T1, QW_QUALITY_A,
     QW_REPAIR_MASK_R1 | QW_REPAIR_MASK_R2, qw_odt_read},
    {NULL, 0, 0, 0, 0, QW_TIER_T3, QW_QUALITY_C, NULL},
    {0, 0, 0, 0, 0, 0, 0},
    {"corpus/quirewise-office/odt@1.0", qw_odt_oracles, 2, "reports/quirewise-office/odt.json"},
    NULL,
    0};

const QwProvider *quirewise_odt_provider(void) {
    return &qw_odt_provider_descriptor;
}
