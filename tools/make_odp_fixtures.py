#!/usr/bin/env python3
"""Generates the deterministic ODP fixtures used by quirewise-office tests."""

import base64
import pathlib
import zipfile
from io import BytesIO

OFFICE_NS = "urn:oasis:names:tc:opendocument:xmlns:office:1.0"
DRAW_NS = "urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
TEXT_NS = "urn:oasis:names:tc:opendocument:xmlns:text:1.0"
STYLE_NS = "urn:oasis:names:tc:opendocument:xmlns:style:1.0"
FO_NS = "urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0"
SVG_NS = "urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
XLINK_NS = "http://www.w3.org/1999/xlink"
DC_NS = "http://purl.org/dc/elements/1.1/"
META_NS = "urn:oasis:names:tc:opendocument:xmlns:meta:1.0"
MANIFEST_NS = "urn:oasis:names:tc:opendocument:xmlns:manifest:1.0"

PNG = base64.b64decode(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk"
    "+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg=="
)

MIMETYPE = b"application/vnd.oasis.opendocument.presentation"

MANIFEST = f"""<?xml version="1.0" encoding="UTF-8"?>
<manifest:manifest xmlns:manifest="{MANIFEST_NS}" manifest:version="1.2">
<manifest:file-entry manifest:full-path="/" manifest:media-type="application/vnd.oasis.opendocument.presentation"/>
<manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>
<manifest:file-entry manifest:full-path="styles.xml" manifest:media-type="text/xml"/>
<manifest:file-entry manifest:full-path="meta.xml" manifest:media-type="text/xml"/>
<manifest:file-entry manifest:full-path="Pictures/image1.png" manifest:media-type="image/png"/>
</manifest:manifest>"""

STYLES = f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document-styles xmlns:office="{OFFICE_NS}" xmlns:style="{STYLE_NS}" xmlns:text="{TEXT_NS}" xmlns:fo="{FO_NS}" office:version="1.2">
<office:styles>
<style:style style:name="Bold" style:family="text"><style:text-properties fo:font-weight="bold"/></style:style>
<style:style style:name="Italic" style:family="text"><style:text-properties fo:font-style="italic"/></style:style>
<text:list-style style:name="List1"><text:list-level-style-bullet text:level="1" text:bullet-char="&#8226;"/></text:list-style>
</office:styles>
<office:automatic-styles>
<style:page-layout style:name="PM1"><style:page-layout-properties fo:page-width="28cm" fo:page-height="21cm"/></style:page-layout>
</office:automatic-styles>
<office:master-styles>
<style:master-page style:name="Standard" style:page-layout-name="PM1"/>
</office:master-styles>
</office:document-styles>"""

META = f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document-meta xmlns:office="{OFFICE_NS}" xmlns:meta="{META_NS}" xmlns:dc="{DC_NS}" office:version="1.2">
<office:meta>
<dc:title>ODP Deck</dc:title>
<dc:creator>Quirewise Slides</dc:creator>
<dc:subject>OpenDocument presentation</dc:subject>
<meta:keyword>odp</meta:keyword>
<meta:keyword>slides</meta:keyword>
<meta:creation-date>2026-06-01T00:00:00Z</meta:creation-date>
<dc:date>2026-06-02T03:04:05Z</dc:date>
</office:meta>
</office:document-meta>"""


def frame(x, y, width, height, child):
    return (f"<draw:frame svg:x=\"{x}\" svg:y=\"{y}\" "
            f"svg:width=\"{width}\" svg:height=\"{height}\">{child}</draw:frame>")


def text_box(paragraphs):
    return "<draw:text-box>" + "".join(paragraphs) + "</draw:text-box>"


def paragraph(text, style=None):
    attr = f' text:style-name="{style}"' if style else ""
    return f"<text:p{attr}>{text}</text:p>"


TITLE1 = frame("2cm", "1cm", "24cm", "3cm", text_box([paragraph("ODP Deck")]))
BODY1 = frame("2cm", "5cm", "20cm", "6cm", text_box([
    paragraph("First bullet", "List1"),
    paragraph("Second bullet", "List1"),
    paragraph('Styled <text:span text:style-name="Bold">bold</text:span> and '
              '<text:span text:style-name="Italic">italic</text:span>')]))
IMAGE1 = frame("20cm", "12cm", "6cm", "4cm",
               '<draw:image xlink:href="Pictures/image1.png">'
               "<svg:title>A blue square</svg:title></draw:image>")
TITLE2 = frame("2cm", "1cm", "24cm", "3cm", text_box([paragraph("Second Slide")]))
BODY2 = frame("2cm", "5cm", "20cm", "6cm", text_box([paragraph("Plain body text.")]))

BASIC_CONTENT = f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document-content xmlns:office="{OFFICE_NS}" xmlns:draw="{DRAW_NS}" xmlns:text="{TEXT_NS}" xmlns:style="{STYLE_NS}" xmlns:svg="{SVG_NS}" xmlns:xlink="{XLINK_NS}" office:version="1.2">
<office:body><office:presentation>
<draw:page draw:name="Slide 1" draw:master-page-name="Standard">
{TITLE1}
{BODY1}
{IMAGE1}
</draw:page>
<draw:page draw:name="Slide 2" draw:master-page-name="Standard">
{TITLE2}
{BODY2}
</draw:page>
</office:presentation></office:body></office:document-content>"""

SIMPLE_TITLE = frame("2cm", "1cm", "24cm", "3cm", text_box([paragraph("Simple ODP")]))
SIMPLE_BODY = frame("2cm", "5cm", "20cm", "6cm",
                    text_box([paragraph("First paragraph."),
                              paragraph("Second paragraph.")]))

SIMPLE_CONTENT = f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document-content xmlns:office="{OFFICE_NS}" xmlns:draw="{DRAW_NS}" xmlns:text="{TEXT_NS}" xmlns:svg="{SVG_NS}" office:version="1.2">
<office:body><office:presentation>
<draw:page draw:name="Slide 1" draw:master-page-name="Standard">
{SIMPLE_TITLE}
{SIMPLE_BODY}
</draw:page>
</office:presentation></office:body></office:document-content>"""


def build_odp(parts):
    buffer = BytesIO()
    with zipfile.ZipFile(buffer, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        info = zipfile.ZipInfo("mimetype", date_time=(1980, 1, 1, 0, 0, 0))
        info.compress_type = zipfile.ZIP_STORED
        info.external_attr = 0o600 << 16
        archive.writestr(info, MIMETYPE)
        archive.writestr("META-INF/manifest.xml", MANIFEST)
        for name, payload in parts:
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o600 << 16
            archive.writestr(info, payload)
    return buffer.getvalue()


def basic():
    return build_odp([("content.xml", BASIC_CONTENT), ("styles.xml", STYLES),
                      ("meta.xml", META), ("Pictures/image1.png", PNG)])


def simple():
    return build_odp([("content.xml", SIMPLE_CONTENT)])


def missing_content():
    return build_odp([("styles.xml", STYLES)])


def broken_xml():
    content = BASIC_CONTENT.replace("</draw:page>", "</draw:frame>", 1)
    return build_odp([("content.xml", content)])


def emit(name, data, out):
    out.write("static const unsigned char %s[] = {\n" % name)
    for index in range(0, len(data), 12):
        chunk = data[index:index + 12]
        out.write("    " + ", ".join("0x%02x" % byte for byte in chunk) + ",\n")
    out.write("};\n")
    out.write("static const size_t %s_size = %d;\n\n" % (name, len(data)))


def main():
    root = pathlib.Path(__file__).resolve().parent.parent
    fixtures = {
        "qw_odp_fixture_basic": basic(),
        "qw_odp_fixture_simple": simple(),
        "qw_odp_fixture_missing_content": missing_content(),
        "qw_odp_fixture_broken_xml": broken_xml(),
    }
    fixtures_dir = root / "tests" / "fixtures"
    fixtures_dir.mkdir(exist_ok=True)
    for name, data in fixtures.items():
        (fixtures_dir / (name.replace("qw_odp_fixture_", "") + ".odp")).write_bytes(data)
    target = root / "tests" / "odp_fixtures.h"
    with open(target, "w", encoding="utf-8", newline="\n") as out:
        out.write("/* Generated by tools/make_odp_fixtures.py - do not edit. */\n")
        out.write("#ifndef QUIREWISE_ODP_FIXTURES_H\n#define QUIREWISE_ODP_FIXTURES_H\n\n")
        out.write("#include <stddef.h>\n\n")
        for name, data in fixtures.items():
            emit(name, data, out)
        out.write("#endif /* QUIREWISE_ODP_FIXTURES_H */\n")
    print("wrote", target, "entries", len(fixtures))


if __name__ == "__main__":
    main()
