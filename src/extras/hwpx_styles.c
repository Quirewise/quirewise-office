/* HWPX style resolution: character properties, paragraph properties and
 * border fills parsed from Contents/header.xml. */

#include <stdlib.h>
#include <string.h>

#include "hwpx_private.h"

QW_OFFICE_LOCAL int hwpx_flag_value(const char *value)
{
    if (!value || !value[0]) return 0;
    if (value[0] == '0' || value[0] == 'f' || value[0] == 'F' ||
        value[0] == 'n' || value[0] == 'N')
        return 0;
    return 1;
}

QW_OFFICE_LOCAL void hwpx_load_char_styles(HwpxRenderContext *context)
{
    size_t header_size = 0u;
    void *header_data;
    QwXmlNode *root;
    QwXmlNode *properties;
    QwXmlNode *style;
    QwXmlError error;
    size_t visited = 0u;
    if (!context || !context->zip) return;
    header_data = hwpx_extract_entry(context->zip, "Contents/header.xml",
                                     HWPX_XML_LIMIT, &header_size);
    if (!header_data) return;
    memset(&error, 0, sizeof(error));
    root = qwdata_generic_xml_parse(header_data, header_size, &error);
    free(header_data);
    if (!root) return;
    properties = hwpx_find_descendant(qwdata_generic_xml_root(root), "charProperties", 0u,
                                      &visited);
    for (style = properties ? qwdata_generic_xml_down(properties) : NULL; style;
         style = qwdata_generic_xml_next(style)) {
        const char *tag = qwdata_generic_xml_tag(style);
        const char *id_text;
        unsigned long id;
        QwXmlNode *child;
        HwpxCharStyle *entry;
        if (!tag || strcmp(hwpx_local_name(tag), "charPr") != 0) continue;
        id_text = qwdata_generic_xml_att(style, "id");
        if (!id_text) continue;
        id = strtoul(id_text, NULL, 10);
        if (id >= HWPX_MAX_CHAR_STYLES) continue;
        entry = &context->char_styles[id];
        entry->used = 1;
        {
            const char *color = qwdata_generic_xml_att(style, "shadeColor");
            if (color) {
                const char *hex = color;
                size_t length;
                if (hex[0] == '#') ++hex;
                else if (hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X'))
                    hex += 2;
                length = strlen(hex);
                if (length == 6u) {
                    size_t i;
                    int valid = 1;
                    for (i = 0u; i < 6u; ++i) {
                        char ch = hex[i];
                        if (!((ch >= '0' && ch <= '9') ||
                              (ch >= 'a' && ch <= 'f') ||
                              (ch >= 'A' && ch <= 'F'))) {
                            valid = 0;
                            break;
                        }
                    }
                    if (valid) {
                        entry->background[0] = '#';
                        memcpy(entry->background + 1u, hex, 6u);
                        entry->background[7] = '\0';
                    }
                }
            }
        }
        {
            const char *color = qwdata_generic_xml_att(style, "textColor");
            if (color) {
                const char *hex = color;
                size_t length;
                if (hex[0] == '#') ++hex;
                else if (hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X'))
                    hex += 2;
                length = strlen(hex);
                if (length == 6u) {
                    size_t i;
                    int valid = 1;
                    for (i = 0u; i < 6u; ++i) {
                        char ch = hex[i];
                        if (!((ch >= '0' && ch <= '9') ||
                              (ch >= 'a' && ch <= 'f') ||
                              (ch >= 'A' && ch <= 'F'))) {
                            valid = 0;
                            break;
                        }
                    }
                    if (valid) {
                        entry->color[0] = '#';
                        memcpy(entry->color + 1u, hex, 6u);
                        entry->color[7] = '\0';
                    }
                }
            }
        }
        for (child = qwdata_generic_xml_down(style); child; child = qwdata_generic_xml_next(child)) {
            const char *child_tag = qwdata_generic_xml_tag(child);
            if (!child_tag) continue;
            if (strcmp(hwpx_local_name(child_tag), "bold") == 0)
                entry->bold = 1;
            else if (strcmp(hwpx_local_name(child_tag), "italic") == 0)
                entry->italic = 1;
            else if (strcmp(hwpx_local_name(child_tag), "underline") == 0)
                entry->underline = 1;
            else if (strcmp(hwpx_local_name(child_tag), "strikeout") == 0)
                entry->strikeout = 1;
            else if (strcmp(hwpx_local_name(child_tag), "supscript") == 0 ||
                     strcmp(hwpx_local_name(child_tag), "superscript") == 0)
                entry->superscript = 1;
            else if (strcmp(hwpx_local_name(child_tag), "subscript") == 0)
                entry->subscript = 1;
            else if (strcmp(hwpx_local_name(child_tag), "spacing") == 0) {
                const char *value = qwdata_generic_xml_att(child, "hangul");
                if (!value) value = qwdata_generic_xml_att(child, "latin");
                if (value) {
                    long parsed = strtol(value, NULL, 10);
                    if (parsed >= -50 && parsed <= 50)
                        entry->spacing_percent = (int)parsed;
                }
            } else if (strcmp(hwpx_local_name(child_tag), "relSz") == 0) {
                const char *value = qwdata_generic_xml_att(child, "hangul");
                if (!value) value = qwdata_generic_xml_att(child, "latin");
                if (value) {
                    unsigned long parsed = strtoul(value, NULL, 10);
                    if (parsed >= 50u && parsed <= 200u)
                        entry->rel_size = (unsigned)parsed;
                }
            }
        }
    }
    qwdata_generic_xml_drop(root);
}

QW_OFFICE_LOCAL void hwpx_load_para_styles(HwpxRenderContext *context)
{
    size_t header_size = 0u;
    void *header_data;
    QwXmlNode *root;
    QwXmlNode *properties;
    QwXmlNode *style;
    QwXmlError error;
    size_t visited = 0u;
    if (!context || !context->zip) return;
    header_data = hwpx_extract_entry(context->zip, "Contents/header.xml",
                                     HWPX_XML_LIMIT, &header_size);
    if (!header_data) return;
    memset(&error, 0, sizeof(error));
    root = qwdata_generic_xml_parse(header_data, header_size, &error);
    free(header_data);
    if (!root) return;
    properties = hwpx_find_descendant(qwdata_generic_xml_root(root), "paraProperties", 0u,
                                      &visited);
    for (style = properties ? qwdata_generic_xml_down(properties) : NULL; style;
         style = qwdata_generic_xml_next(style)) {
        const char *tag = qwdata_generic_xml_tag(style);
        const char *id_text;
        unsigned long id;
        QwXmlNode *child;
        HwpxParaStyle *entry;
        if (!tag || strcmp(hwpx_local_name(tag), "paraPr") != 0) continue;
        id_text = qwdata_generic_xml_att(style, "id");
        if (!id_text) continue;
        id = strtoul(id_text, NULL, 10);
        if (id >= HWPX_MAX_CHAR_STYLES) continue;
        entry = &context->para_styles[id];
        entry->used = 1;
        for (child = qwdata_generic_xml_down(style); child; child = qwdata_generic_xml_next(child)) {
            const char *child_tag = qwdata_generic_xml_tag(child);
            const char *name;
            QwXmlNode *margin_child;
            if (!child_tag) continue;
            name = hwpx_local_name(child_tag);
            if (strcmp(name, "align") == 0) {
                const char *horizontal = qwdata_generic_xml_att(child, "horizontal");
                if (horizontal && strlen(horizontal) < sizeof(entry->align))
                    memcpy(entry->align, horizontal, strlen(horizontal) + 1u);
            } else if (strcmp(name, "breakSetting") == 0) {
                const char *page_break = qwdata_generic_xml_att(child, "pageBreakBefore");
                if (page_break && page_break[0] &&
                    page_break[0] != '0' && page_break[0] != 'f' &&
                    page_break[0] != 'F' && page_break[0] != 'n' &&
                    page_break[0] != 'N')
                    entry->page_break = 1;
            } else if (strcmp(name, "lineSpacing") == 0) {
                const char *type = qwdata_generic_xml_att(child, "type");
                const char *value = qwdata_generic_xml_att(child, "value");
                if ((!type || strcasecmp(type, "PERCENT") == 0) && value) {
                    unsigned long percent = strtoul(value, NULL, 10);
                    if (percent >= 50u && percent <= 1000u)
                        entry->line_percent = (unsigned)percent;
                }
            } else if (strcmp(name, "margin") == 0) {
                for (margin_child = qwdata_generic_xml_down(child); margin_child;
                     margin_child = qwdata_generic_xml_next(margin_child)) {
                    const char *margin_tag = qwdata_generic_xml_tag(margin_child);
                    const char *value;
                    if (!margin_tag) continue;
                    value = qwdata_generic_xml_att(margin_child, "value");
                    if (!value) continue;
                    if (strcmp(hwpx_local_name(margin_tag), "intent") == 0)
                        entry->intent = hwpx_clip_pixels(value);
                    else if (strcmp(hwpx_local_name(margin_tag), "left") == 0)
                        entry->left = hwpx_clip_pixels(value);
                    else if (strcmp(hwpx_local_name(margin_tag), "prev") == 0)
                        entry->prev = hwpx_clip_pixels(value);
                    else if (strcmp(hwpx_local_name(margin_tag), "next") == 0)
                        entry->next = hwpx_clip_pixels(value);
                }
            }
        }
    }
    qwdata_generic_xml_drop(root);
}

QW_OFFICE_LOCAL void hwpx_load_border_fills(HwpxRenderContext *context)
{
    size_t header_size = 0u;
    void *header_data;
    QwXmlNode *root;
    QwXmlNode *fills;
    QwXmlNode *fill;
    QwXmlError error;
    size_t visited = 0u;
    if (!context || !context->zip) return;
    header_data = hwpx_extract_entry(context->zip, "Contents/header.xml",
                                     HWPX_XML_LIMIT, &header_size);
    if (!header_data) return;
    memset(&error, 0, sizeof(error));
    root = qwdata_generic_xml_parse(header_data, header_size, &error);
    free(header_data);
    if (!root) return;
    fills = hwpx_find_descendant(qwdata_generic_xml_root(root), "borderFills", 0u,
                                 &visited);
    for (fill = fills ? qwdata_generic_xml_down(fills) : NULL; fill;
         fill = qwdata_generic_xml_next(fill)) {
        const char *tag = qwdata_generic_xml_tag(fill);
        const char *id_text;
        unsigned long id;
        QwXmlNode *brush;
        QwXmlNode *face;
        const char *color;
        const char *hex;
        size_t i;
        int valid = 1;
        if (!tag || strcmp(hwpx_local_name(tag), "borderFill") != 0) continue;
        id_text = qwdata_generic_xml_att(fill, "id");
        if (!id_text) continue;
        id = strtoul(id_text, NULL, 10);
        if (id >= HWPX_MAX_CHAR_STYLES) continue;
        {
            size_t brush_nodes = 0u;
            brush = hwpx_find_descendant(qwdata_generic_xml_down(fill), "winBrush", 0u,
                                         &brush_nodes);
        }
        if (!brush) continue;
        face = brush;
        color = qwdata_generic_xml_att(face, "faceColor");
        if (!color) continue;
        hex = color;
        if (hex[0] == '#') ++hex;
        else if (hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X')) hex += 2;
        if (strlen(hex) != 6u) continue;
        for (i = 0u; i < 6u; ++i) {
            char ch = hex[i];
            if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
                  (ch >= 'A' && ch <= 'F'))) {
                valid = 0;
                break;
            }
        }
        if (!valid) continue;
        context->border_fills[id].used = 1;
        context->border_fills[id].color[0] = '#';
        memcpy(context->border_fills[id].color + 1u, hex, 6u);
        context->border_fills[id].color[7] = '\0';
        {
            size_t border_nodes = 0u;
            QwXmlNode *border = hwpx_find_descendant(
                qwdata_generic_xml_down(fill), "leftBorder", 0u, &border_nodes);
            const char *border_color;
            const char *width;
            if (!border) {
                size_t top_nodes = 0u;
                border = hwpx_find_descendant(qwdata_generic_xml_down(fill),
                                              "topBorder", 0u, &top_nodes);
            }
            border_color = border ? qwdata_generic_xml_att(border, "color") : NULL;
            width = border ? qwdata_generic_xml_att(border, "width") : NULL;
            if (border_color && width) {
                const char *color_hex = border_color;
                double mm = strtod(width, NULL);
                unsigned px;
                if (color_hex[0] == '#') ++color_hex;
                else if (color_hex[0] == '0' &&
                         (color_hex[1] == 'x' || color_hex[1] == 'X'))
                    color_hex += 2;
                px = (unsigned)(mm * 96.0 / 25.4 + 0.5);
                if (px < 1u) px = 1u;
                if (px > 10u) px = 10u;
                if (strlen(color_hex) == 6u) {
                    size_t ci;
                    int color_valid = 1;
                    for (ci = 0u; ci < 6u; ++ci) {
                        char ch = color_hex[ci];
                        if (!((ch >= '0' && ch <= '9') ||
                              (ch >= 'a' && ch <= 'f') ||
                              (ch >= 'A' && ch <= 'F'))) {
                            color_valid = 0;
                            break;
                        }
                    }
                    if (color_valid) {
                        context->border_fills[id].border_color[0] = '#';
                        memcpy(context->border_fills[id].border_color + 1u,
                               color_hex, 6u);
                        context->border_fills[id].border_color[7] = '\0';
                        context->border_fills[id].border_px = px;
                    }
                }
            }
        }
    }
    qwdata_generic_xml_drop(root);
}
