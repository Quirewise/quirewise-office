#!/usr/bin/env python3
"""Generates the deterministic ODS fixtures used by quirewise-office tests."""

import pathlib
import zipfile
from io import BytesIO

OFFICE_NS = "urn:oasis:names:tc:opendocument:xmlns:office:1.0"
TABLE_NS = "urn:oasis:names:tc:opendocument:xmlns:table:1.0"
TEXT_NS = "urn:oasis:names:tc:opendocument:xmlns:text:1.0"
DC_NS = "http://purl.org/dc/elements/1.1/"
META_NS = "urn:oasis:names:tc:opendocument:xmlns:meta:1.0"
MANIFEST_NS = "urn:oasis:names:tc:opendocument:xmlns:manifest:1.0"

MIMETYPE = b"application/vnd.oasis.opendocument.spreadsheet"

MANIFEST = f"""<?xml version="1.0" encoding="UTF-8"?>
<manifest:manifest xmlns:manifest="{MANIFEST_NS}" manifest:version="1.2">
<manifest:file-entry manifest:full-path="/" manifest:media-type="application/vnd.oasis.opendocument.spreadsheet"/>
<manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>
<manifest:file-entry manifest:full-path="meta.xml" manifest:media-type="text/xml"/>
</manifest:manifest>"""

META = f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document-meta xmlns:office="{OFFICE_NS}" xmlns:meta="{META_NS}" xmlns:dc="{DC_NS}" office:version="1.2">
<office:meta>
<dc:title>ODS Sheet</dc:title>
<dc:creator>Quirewise Cells</dc:creator>
<dc:subject>OpenDocument spreadsheet</dc:subject>
<meta:keyword>ods</meta:keyword>
<meta:keyword>sheet</meta:keyword>
<meta:creation-date>2026-05-01T00:00:00Z</meta:creation-date>
<dc:date>2026-05-02T03:04:05Z</dc:date>
</office:meta>
</office:document-meta>"""


def cell(value_type, text, attrs="", spans=""):
    attrs = (" office:value-type=\"%s\"" % value_type) if value_type else ""
    return (f"<table:table-cell{spans}{attrs}><text:p>{text}</text:p></table:table-cell>"
            if text is not None and value_type != "float" and value_type != "boolean"
            else f"<table:table-cell{spans}{attrs}><text:p>{text}</text:p></table:table-cell>")


BASIC_CONTENT = f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document-content xmlns:office="{OFFICE_NS}" xmlns:table="{TABLE_NS}" xmlns:text="{TEXT_NS}" office:version="1.2">
<office:body><office:spreadsheet>
<table:table table:name="Data">
<table:table-column table:number-columns-repeated="3"/>
<table:table-row>
<table:table-cell office:value-type="string"><text:p>Name</text:p></table:table-cell>
<table:table-cell office:value-type="string"><text:p>Value</text:p></table:table-cell>
<table:table-cell office:value-type="string"><text:p>Flag</text:p></table:table-cell>
</table:table-row>
<table:table-row>
<table:table-cell office:value-type="string"><text:p>System</text:p></table:table-cell>
<table:table-cell office:value-type="float" office:value="42"><text:p>42</text:p></table:table-cell>
<table:table-cell office:value-type="boolean" office:boolean-value="true"><text:p>TRUE</text:p></table:table-cell>
</table:table-row>
<table:table-row>
<table:table-cell office:value-type="date" office:date-value="2023-03-15"><text:p>2023-03-15</text:p></table:table-cell>
<table:table-cell table:formula="of:=SUM([.B2:.B3])" office:value-type="float" office:value="42"><text:p>42</text:p></table:table-cell>
<table:table-cell table:number-columns-spanned="2" office:value-type="string"><text:p>Merged</text:p></table:table-cell>
</table:table-row>
</table:table>
<table:table table:name="Second">
<table:table-row><table:table-cell office:value-type="string"><text:p>Second sheet</text:p></table:table-cell></table:table-row>
</table:table>
</office:spreadsheet></office:body></office:document-content>"""

SIMPLE_CONTENT = f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document-content xmlns:office="{OFFICE_NS}" xmlns:table="{TABLE_NS}" xmlns:text="{TEXT_NS}" office:version="1.2">
<office:body><office:spreadsheet>
<table:table table:name="Simple">
<table:table-row>
<table:table-cell office:value-type="string"><text:p>Item</text:p></table:table-cell>
<table:table-cell office:value-type="string"><text:p>Count</text:p></table:table-cell>
</table:table-row>
<table:table-row>
<table:table-cell office:value-type="string"><text:p>Apples</text:p></table:table-cell>
<table:table-cell office:value-type="float" office:value="3"><text:p>3</text:p></table:table-cell>
</table:table-row>
</table:table>
</office:spreadsheet></office:body></office:document-content>"""


def build_ods(parts):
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
    return build_ods([("content.xml", BASIC_CONTENT), ("meta.xml", META)])


def simple():
    return build_ods([("content.xml", SIMPLE_CONTENT)])


def missing_content():
    return build_ods([("meta.xml", META)])


def broken_xml():
    content = BASIC_CONTENT.replace("</table:table-row>", "</table:table-cell>", 1)
    return build_ods([("content.xml", content)])


def wrong_mimetype():
    return build_ods_with_mimetype(
        [("content.xml", SIMPLE_CONTENT)],
        b"application/vnd.oasis.opendocument.text")


def build_ods_with_mimetype(parts, mimetype):
    buffer = BytesIO()
    with zipfile.ZipFile(buffer, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        info = zipfile.ZipInfo("mimetype", date_time=(1980, 1, 1, 0, 0, 0))
        info.compress_type = zipfile.ZIP_STORED
        info.external_attr = 0o600 << 16
        archive.writestr(info, mimetype)
        for name, payload in parts:
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o600 << 16
            archive.writestr(info, payload)
    return buffer.getvalue()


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
        "qw_ods_fixture_basic": basic(),
        "qw_ods_fixture_simple": simple(),
        "qw_ods_fixture_missing_content": missing_content(),
        "qw_ods_fixture_broken_xml": broken_xml(),
        "qw_ods_fixture_wrong_mimetype": wrong_mimetype(),
    }
    fixtures_dir = root / "tests" / "fixtures"
    fixtures_dir.mkdir(exist_ok=True)
    for name, data in fixtures.items():
        (fixtures_dir / (name.replace("qw_ods_fixture_", "") + ".ods")).write_bytes(data)
    target = root / "tests" / "ods_fixtures.h"
    with open(target, "w", encoding="utf-8", newline="\n") as out:
        out.write("/* Generated by tools/make_ods_fixtures.py - do not edit. */\n")
        out.write("#ifndef QUIREWISE_ODS_FIXTURES_H\n#define QUIREWISE_ODS_FIXTURES_H\n\n")
        out.write("#include <stddef.h>\n\n")
        for name, data in fixtures.items():
            emit(name, data, out)
        out.write("#endif /* QUIREWISE_ODS_FIXTURES_H */\n")
    print("wrote", target, "entries", len(fixtures))


if __name__ == "__main__":
    main()
