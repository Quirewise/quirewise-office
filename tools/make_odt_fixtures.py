#!/usr/bin/env python3
"""Generates the deterministic ODT fixtures used by quirewise-office tests.

All fixtures are synthesized here (no third-party documents) and can be
redistributed freely. Run from the package root:

    python tools/make_odt_fixtures.py

It rewrites tests/odt_fixtures.h and tests/fixtures/*.odt.
"""

import base64
import pathlib
import zipfile
from io import BytesIO

TEXT_NS = "urn:oasis:names:tc:opendocument:xmlns:text:1.0"
OFFICE_NS = "urn:oasis:names:tc:opendocument:xmlns:office:1.0"
STYLE_NS = "urn:oasis:names:tc:opendocument:xmlns:style:1.0"
FO_NS = "urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0"
TABLE_NS = "urn:oasis:names:tc:opendocument:xmlns:table:1.0"
DRAW_NS = "urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
SVG_NS = "urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
XLINK_NS = "http://www.w3.org/1999/xlink"
DC_NS = "http://purl.org/dc/elements/1.1/"
META_NS = "urn:oasis:names:tc:opendocument:xmlns:meta:1.0"
MANIFEST_NS = "urn:oasis:names:tc:opendocument:xmlns:manifest:1.0"

PNG = base64.b64decode(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk"
    "+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg=="
)

MIMETYPE = b"application/vnd.oasis.opendocument.text"

MANIFEST = f"""<?xml version="1.0" encoding="UTF-8"?>
<manifest:manifest xmlns:manifest="{MANIFEST_NS}" manifest:version="1.2">
<manifest:file-entry manifest:full-path="/" manifest:media-type="application/vnd.oasis.opendocument.text"/>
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
<style:style style:name="Code" style:family="text"><style:text-properties style:font-name="Liberation Mono" fo:font-size="10pt"/></style:style>
<style:style style:name="Heading_20_1" style:family="paragraph" style:parent-style-name="Heading" style:display-name="Heading 1"><style:paragraph-properties fo:text-align="center"/></style:style>
<style:style style:name="Heading_20_2" style:family="paragraph" style:parent-style-name="Heading" style:display-name="Heading 2"/>
<style:style style:name="Standard" style:family="paragraph"/>
<text:list-style style:name="List1">
<text:list-level-style-bullet text:level="1" text:bullet-char="&#8226;"/>
<text:list-level-style-bullet text:level="2" text:bullet-char="o"/>
</text:list-style>
<text:list-style style:name="Numbering1">
<text:list-level-style-number text:level="1" style:num-format="1"/>
</text:list-style>
</office:styles>
</office:document-styles>"""

META = f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document-meta xmlns:office="{OFFICE_NS}" xmlns:meta="{META_NS}" xmlns:dc="{DC_NS}" office:version="1.2">
<office:meta>
<dc:title>ODT Report</dc:title>
<dc:creator>Quirewise ODT</dc:creator>
<dc:subject>OpenDocument reading</dc:subject>
<meta:keyword>odt</meta:keyword>
<meta:keyword>office</meta:keyword>
<meta:creation-date>2026-02-01T00:00:00Z</meta:creation-date>
<dc:date>2026-02-02T03:04:05Z</dc:date>
</office:meta>
</office:document-meta>"""


def frame():
    return (
        "<draw:frame draw:name=\"Picture 1\" svg:width=\"2in\" svg:height=\"1in\">"
        "<draw:image xlink:href=\"Pictures/image1.png\" xlink:type=\"simple\" xlink:show=\"embed\" xlink:actuate=\"onLoad\">"
        "<svg:title>A blue square</svg:title>"
        "</draw:image></draw:frame>"
    )


BASIC_CONTENT = f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document-content xmlns:office="{OFFICE_NS}" xmlns:text="{TEXT_NS}" xmlns:style="{STYLE_NS}" xmlns:fo="{FO_NS}" xmlns:table="{TABLE_NS}" xmlns:draw="{DRAW_NS}" xmlns:svg="{SVG_NS}" xmlns:xlink="{XLINK_NS}" office:version="1.2">
<office:body><office:text>
<text:h text:outline-level="1">ODT Report</text:h>
<text:p>Plain <text:span text:style-name="Bold">bold</text:span> and <text:span text:style-name="Italic">italic</text:span> and <text:a xlink:href="https://quirewise.example/odt">a link</text:a><text:s text:c="2"/>end.</text:p>
<text:h text:outline-level="2">Items</text:h>
<text:list text:style-name="List1">
<text:list-item><text:p>First bullet</text:p>
<text:list text:style-name="List1"><text:list-item><text:p>Nested bullet</text:p></text:list-item></text:list>
</text:list-item>
</text:list>
<text:list text:style-name="Numbering1">
<text:list-item><text:p>First step</text:p></text:list-item>
<text:list-item><text:p>Second step</text:p></text:list-item>
</text:list>
<text:p>{frame()}</text:p>
<table:table table:name="Data">
<table:table-column table:number-columns-repeated="2"/>
<table:table-header-rows><table:table-row><table:table-cell office:value-type="string"><text:p>Name</text:p></table:table-cell><table:table-cell office:value-type="string"><text:p>Value</text:p></table:table-cell></table:table-row></table:table-header-rows>
<table:table-row><table:table-cell office:value-type="string"><text:p>System</text:p></table:table-cell><table:table-cell office:value-type="string"><text:p>Quirewise</text:p></table:table-cell></table:table-row>
<table:table-row><table:table-cell table:number-columns-spanned="2" office:value-type="string"><text:p>Merged note</text:p></table:table-cell></table:table-row>
</table:table>
<text:p><text:soft-page-break/>After the page break.</text:p>
</office:text></office:body>
</office:document-content>"""

SIMPLE_CONTENT = f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document-content xmlns:office="{OFFICE_NS}" xmlns:text="{TEXT_NS}" xmlns:style="{STYLE_NS}" office:version="1.2">
<office:body><office:text>
<text:h text:outline-level="1">Simple ODT</text:h>
<text:p>First paragraph.</text:p>
<text:p>Second paragraph.</text:p>
</office:text></office:body>
</office:document-content>"""


def build_odt(parts, mimetype=MIMETYPE):
    """parts: list of (name, bytes). mimetype is stored first, uncompressed."""
    buffer = BytesIO()
    with zipfile.ZipFile(buffer, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        info = zipfile.ZipInfo("mimetype", date_time=(1980, 1, 1, 0, 0, 0))
        info.compress_type = zipfile.ZIP_STORED
        info.external_attr = 0o600 << 16
        archive.writestr(info, mimetype)
        if mimetype == MIMETYPE:
            archive.writestr("META-INF/manifest.xml", MANIFEST)
        for name, payload in parts:
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o600 << 16
            archive.writestr(info, payload)
    return buffer.getvalue()


def basic():
    return build_odt([
        ("content.xml", BASIC_CONTENT),
        ("styles.xml", STYLES),
        ("meta.xml", META),
        ("Pictures/image1.png", PNG),
    ])


def simple():
    return build_odt([
        ("content.xml", SIMPLE_CONTENT),
    ])


def missing_content():
    return build_odt([
        ("styles.xml", STYLES),
    ])


def broken_xml():
    content = BASIC_CONTENT.replace("</text:p>", "</text:span>", 1)
    return build_odt([
        ("content.xml", content),
    ])


def wrong_mimetype():
    return build_odt([
        ("content.xml", SIMPLE_CONTENT),
    ], mimetype=b"application/vnd.oasis.opendocument.spreadsheet")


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
        "qw_odt_fixture_basic": basic(),
        "qw_odt_fixture_simple": simple(),
        "qw_odt_fixture_missing_content": missing_content(),
        "qw_odt_fixture_broken_xml": broken_xml(),
        "qw_odt_fixture_wrong_mimetype": wrong_mimetype(),
    }
    fixtures_dir = root / "tests" / "fixtures"
    fixtures_dir.mkdir(exist_ok=True)
    for name, data in fixtures.items():
        (fixtures_dir / (name.replace("qw_odt_fixture_", "") + ".odt")).write_bytes(data)
    target = root / "tests" / "odt_fixtures.h"
    with open(target, "w", encoding="utf-8", newline="\n") as out:
        out.write("/* Generated by tools/make_odt_fixtures.py - do not edit. */\n")
        out.write("#ifndef QUIREWISE_ODT_FIXTURES_H\n#define QUIREWISE_ODT_FIXTURES_H\n\n")
        out.write("#include <stddef.h>\n\n")
        for name, data in fixtures.items():
            emit(name, data, out)
        out.write("#endif /* QUIREWISE_ODT_FIXTURES_H */\n")
    print("wrote", target, "entries", len(fixtures))


if __name__ == "__main__":
    main()
