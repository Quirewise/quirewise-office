#!/usr/bin/env python3
"""Generates the deterministic XLSX fixtures used by quirewise-office tests.

All fixtures are synthesized here (no third-party documents) and can be
redistributed freely. Run from the package root:

    python tools/make_xlsx_fixtures.py

It rewrites tests/xlsx_fixtures.h and tests/fixtures/*.xlsx.
"""

import pathlib
import zipfile
from io import BytesIO

MAIN_NS = "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
R_NS = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
PKG_REL_NS = "http://schemas.openxmlformats.org/package/2006/relationships"
CT_NS = "http://schemas.openxmlformats.org/package/2006/content-types"
CP_NS = "http://schemas.openxmlformats.org/package/2006/metadata/core-properties"
DC_NS = "http://purl.org/dc/elements/1.1/"
DCTERMS_NS = "http://purl.org/dc/terms/"
XSI_NS = "http://www.w3.org/2001/XMLSchema-instance"

CONTENT_TYPES = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Types xmlns="{CT_NS}">
<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
<Default Extension="xml" ContentType="application/xml"/>
<Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/>
<Override PartName="/xl/worksheets/sheet1.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/>
<Override PartName="/xl/worksheets/sheet2.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/>
<Override PartName="/xl/sharedStrings.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sharedStrings+xml"/>
<Override PartName="/xl/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml"/>
<Override PartName="/docProps/core.xml" ContentType="application/vnd.openxmlformats-package.core-properties+xml"/>
</Types>"""

ROOT_RELS = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="{PKG_REL_NS}">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/>
<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties" Target="docProps/core.xml"/>
</Relationships>"""

WORKBOOK = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<workbook xmlns="{MAIN_NS}" xmlns:r="{R_NS}">
<sheets>
<sheet name="Data" sheetId="1" r:id="rId1"/>
<sheet name="Second" sheetId="2" r:id="rId2"/>
</sheets>
</workbook>"""

WORKBOOK_RELS = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="{PKG_REL_NS}">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/>
<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet2.xml"/>
<Relationship Id="rId3" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/sharedStrings" Target="sharedStrings.xml"/>
<Relationship Id="rId4" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/>
</Relationships>"""

SHARED_STRINGS = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<sst xmlns="{MAIN_NS}" count="6" uniqueCount="5">
<si><t>Name</t></si>
<si><t>Value</t></si>
<si><t>System</t></si>
<si><t>Merged note</t></si>
<si><r><t>Rich</t></r><r><t> text</t></r></si>
</sst>"""

STYLES = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<styleSheet xmlns="{MAIN_NS}">
<numFmts count="1"><numFmt numFmtId="164" formatCode="yyyy-mm-dd"/></numFmts>
<cellXfs count="3"><xf numFmtId="0"/><xf numFmtId="14"/><xf numFmtId="164"/></cellXfs>
</styleSheet>"""

SHEET1 = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<worksheet xmlns="{MAIN_NS}" xmlns:r="{R_NS}">
<dimension ref="A1:D6"/>
<sheetData>
<row r="1"><c r="A1" t="s"><v>0</v></c><c r="B1" t="s"><v>1</v></c></row>
<row r="2"><c r="A2" t="s"><v>2</v></c><c r="B2"><v>42</v></c><c r="C2" t="b"><v>1</v></c></row>
<row r="3"><c r="A3" t="inlineStr"><is><t>Inline</t></is></c><c r="B3"><v>45000</v></c><c r="C3" s="1"><v>45000</v></c></row>
<row r="4"><c r="A4" s="2"><v>45001</v></c><c r="B4"><f>SUM(B2:B3)</f><v>45042</v></c><c r="C4" t="e"><v>#DIV/0!</v></c></row>
<row r="5"><c r="A5" t="s"><v>3</v></c><c r="C5" t="str"><v>Cached text</v></c></row>
<row r="6"><c r="A6" t="s"><v>4</v></c></row>
</sheetData>
<mergeCells count="1"><mergeCell ref="A5:B5"/></mergeCells>
</worksheet>"""

SHEET2 = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<worksheet xmlns="{MAIN_NS}">
<sheetData><row r="1"><c r="A1" t="inlineStr"><is><t>Second sheet</t></is></c></row></sheetData>
</worksheet>"""

SIMPLE_SHEET = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<worksheet xmlns="{MAIN_NS}">
<sheetData>
<row r="1"><c r="A1" t="inlineStr"><is><t>Item</t></is></c><c r="B1" t="inlineStr"><is><t>Count</t></is></c></row>
<row r="2"><c r="A2" t="inlineStr"><is><t>Apples</t></is></c><c r="B2"><v>3</v></c></row>
</sheetData>
</worksheet>"""

SIMPLE_WORKBOOK = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<workbook xmlns="{MAIN_NS}" xmlns:r="{R_NS}">
<sheets><sheet name="Simple" sheetId="1" r:id="rId1"/></sheets>
</workbook>"""

SIMPLE_RELS = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="{PKG_REL_NS}">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/>
</Relationships>"""

CORE = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<cp:coreProperties xmlns:cp="{CP_NS}" xmlns:dc="{DC_NS}" xmlns:dcterms="{DCTERMS_NS}" xmlns:xsi="{XSI_NS}">
<dc:title>Office Sheet</dc:title>
<dc:creator>Quirewise Cells</dc:creator>
<dc:subject>Spreadsheet reading</dc:subject>
<cp:keywords>xlsx, sheets</cp:keywords>
<dcterms:created xsi:type="dcterms:W3CDTF">2026-04-01T00:00:00Z</dcterms:created>
<dcterms:modified xsi:type="dcterms:W3CDTF">2026-04-02T03:04:05Z</dcterms:modified>
</cp:coreProperties>"""


def build_xlsx(parts):
    buffer = BytesIO()
    with zipfile.ZipFile(buffer, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name, payload in parts:
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o600 << 16
            archive.writestr(info, payload)
    return buffer.getvalue()


def basic():
    return build_xlsx([
        ("[Content_Types].xml", CONTENT_TYPES.encode()),
        ("_rels/.rels", ROOT_RELS.encode()),
        ("docProps/core.xml", CORE.encode()),
        ("xl/workbook.xml", WORKBOOK.encode()),
        ("xl/_rels/workbook.xml.rels", WORKBOOK_RELS.encode()),
        ("xl/sharedStrings.xml", SHARED_STRINGS.encode()),
        ("xl/styles.xml", STYLES.encode()),
        ("xl/worksheets/sheet1.xml", SHEET1.encode()),
        ("xl/worksheets/sheet2.xml", SHEET2.encode()),
    ])


def simple():
    return build_xlsx([
        ("[Content_Types].xml", CONTENT_TYPES.encode()),
        ("_rels/.rels", ROOT_RELS.encode()),
        ("xl/workbook.xml", SIMPLE_WORKBOOK.encode()),
        ("xl/_rels/workbook.xml.rels", SIMPLE_RELS.encode()),
        ("xl/worksheets/sheet1.xml", SIMPLE_SHEET.encode()),
    ])


def missing_workbook():
    return build_xlsx([
        ("[Content_Types].xml", CONTENT_TYPES.encode()),
        ("xl/worksheets/sheet1.xml", SIMPLE_SHEET.encode()),
    ])


def broken_sheet():
    sheet = SIMPLE_SHEET.replace("</row>", "</c>", 1)
    return build_xlsx([
        ("[Content_Types].xml", CONTENT_TYPES.encode()),
        ("_rels/.rels", ROOT_RELS.encode()),
        ("xl/workbook.xml", SIMPLE_WORKBOOK.encode()),
        ("xl/_rels/workbook.xml.rels", SIMPLE_RELS.encode()),
        ("xl/worksheets/sheet1.xml", sheet.encode()),
        ("xl/sharedStrings.xml", SHARED_STRINGS.encode()),
        ("xl/styles.xml", STYLES.encode()),
    ])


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
        "qw_xlsx_fixture_basic": basic(),
        "qw_xlsx_fixture_simple": simple(),
        "qw_xlsx_fixture_missing_workbook": missing_workbook(),
        "qw_xlsx_fixture_broken_sheet": broken_sheet(),
    }
    fixtures_dir = root / "tests" / "fixtures"
    fixtures_dir.mkdir(exist_ok=True)
    for name, data in fixtures.items():
        (fixtures_dir / (name.replace("qw_xlsx_fixture_", "") + ".xlsx")).write_bytes(data)
    target = root / "tests" / "xlsx_fixtures.h"
    with open(target, "w", encoding="utf-8", newline="\n") as out:
        out.write("/* Generated by tools/make_xlsx_fixtures.py - do not edit. */\n")
        out.write("#ifndef QUIREWISE_XLSX_FIXTURES_H\n#define QUIREWISE_XLSX_FIXTURES_H\n\n")
        out.write("#include <stddef.h>\n\n")
        for name, data in fixtures.items():
            emit(name, data, out)
        out.write("#endif /* QUIREWISE_XLSX_FIXTURES_H */\n")
    print("wrote", target, "entries", len(fixtures))


if __name__ == "__main__":
    main()
