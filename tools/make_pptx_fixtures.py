#!/usr/bin/env python3
"""Generates the deterministic PPTX fixtures used by quirewise-office tests.

All fixtures are synthesized here (no third-party documents) and can be
redistributed freely. Run from the package root:

    python tools/make_pptx_fixtures.py

It rewrites tests/pptx_fixtures.h and tests/fixtures/*.pptx.
"""

import base64
import pathlib
import zipfile
from io import BytesIO

P_NS = "http://schemas.openxmlformats.org/presentationml/2006/main"
A_NS = "http://schemas.openxmlformats.org/drawingml/2006/main"
R_NS = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
CT_NS = "http://schemas.openxmlformats.org/package/2006/content-types"
PKG_REL_NS = "http://schemas.openxmlformats.org/package/2006/relationships"
CP_NS = "http://schemas.openxmlformats.org/package/2006/metadata/core-properties"
DC_NS = "http://purl.org/dc/elements/1.1/"
DCTERMS_NS = "http://purl.org/dc/terms/"
XSI_NS = "http://www.w3.org/2001/XMLSchema-instance"

PNG = base64.b64decode(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk"
    "+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg=="
)

CONTENT_TYPES = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Types xmlns="{CT_NS}">
<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
<Default Extension="xml" ContentType="application/xml"/>
<Default Extension="png" ContentType="image/png"/>
<Override PartName="/ppt/presentation.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml"/>
<Override PartName="/ppt/slides/slide1.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slide+xml"/>
<Override PartName="/ppt/slides/slide2.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slide+xml"/>
<Override PartName="/docProps/core.xml" ContentType="application/vnd.openxmlformats-package.core-properties+xml"/>
</Types>"""

ROOT_RELS = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="{PKG_REL_NS}">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="ppt/presentation.xml"/>
<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties" Target="docProps/core.xml"/>
</Relationships>"""

PRESENTATION = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<p:presentation xmlns:p="{P_NS}" xmlns:a="{A_NS}" xmlns:r="{R_NS}">
<p:sldIdLst><p:sldId id="256" r:id="rId1"/><p:sldId id="257" r:id="rId2"/></p:sldIdLst>
<p:sldSz cx="12192000" cy="6858000" type="screen16x9"/>
<p:notesSz cx="6858000" cy="9144000"/>
</p:presentation>"""

PRESENTATION_RELS = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="{PKG_REL_NS}">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide" Target="slides/slide1.xml"/>
<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide" Target="slides/slide2.xml"/>
</Relationships>"""

SLIDE2_RELS = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="{PKG_REL_NS}"/>"""

SLIDE1_RELS = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="{PKG_REL_NS}">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image" Target="../media/image1.png"/>
</Relationships>"""

CORE = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<cp:coreProperties xmlns:cp="{CP_NS}" xmlns:dc="{DC_NS}" xmlns:dcterms="{DCTERMS_NS}" xmlns:xsi="{XSI_NS}">
<dc:title>Office Deck</dc:title>
<dc:creator>Quirewise Slides</dc:creator>
<dc:subject>Presentation reading</dc:subject>
<cp:keywords>pptx, slides</cp:keywords>
<dcterms:created xsi:type="dcterms:W3CDTF">2026-03-01T00:00:00Z</dcterms:created>
<dcterms:modified xsi:type="dcterms:W3CDTF">2026-03-02T03:04:05Z</dcterms:modified>
</cp:coreProperties>"""


def text_shape(shape_id, name, x, y, cx, cy, paragraphs):
    body = []
    for paragraph in paragraphs:
        if isinstance(paragraph, tuple):
            text, bullet = paragraph
            ppr = ""
            if bullet == "char":
                ppr = '<a:pPr marL="285750" indent="-285750"><a:buChar char="&#8226;"/></a:pPr>'
            elif bullet == "number":
                ppr = '<a:pPr marL="285750" indent="-285750"><a:buAutoNum type="arabicPeriod"/></a:pPr>'
            body.append(f"<a:p>{ppr}<a:r><a:t>{text}</a:t></a:r></a:p>")
        else:
            body.append(f"<a:p><a:r><a:t>{paragraph}</a:t></a:r></a:p>")
    return f"""<p:sp>
<p:nvSpPr><p:cNvPr id="{shape_id}" name="{name}"/><p:cNvSpPr/><p:nvPr/></p:nvSpPr>
<p:spPr><a:xfrm><a:off x="{x}" y="{y}"/><a:ext cx="{cx}" cy="{cy}"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr>
<p:txBody><a:bodyPr/><a:lstStyle/>{''.join(body)}</p:txBody>
</p:sp>"""


def styled_text_shape(shape_id, name, x, y, cx, cy):
    return f"""<p:sp>
<p:nvSpPr><p:cNvPr id="{shape_id}" name="{name}"/><p:cNvSpPr/><p:nvPr/></p:nvSpPr>
<p:spPr><a:xfrm><a:off x="{x}" y="{y}"/><a:ext cx="{cx}" cy="{cy}"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr>
<p:txBody><a:bodyPr/><a:lstStyle/>
<a:p><a:r><a:rPr b="1"><a:solidFill><a:srgbClr val="1F4E79"/></a:solidFill></a:rPr><a:t>Bold run</a:t></a:r><a:r><a:t xml:space="preserve"> and </a:t></a:r><a:r><a:rPr i="1" sz="2400"/><a:t>italic run</a:t></a:r></a:p>
</p:txBody>
</p:sp>"""


def picture(shape_id, x, y, cx, cy):
    return f"""<p:pic>
<p:nvPicPr><p:cNvPr id="{shape_id}" name="Picture 1" descr="A blue square"/><p:cNvPicPr/><p:nvPr/></p:nvPicPr>
<p:blipFill><a:blip r:embed="rId1"/><a:stretch><a:fillRect/></a:stretch></p:blipFill>
<p:spPr><a:xfrm><a:off x="{x}" y="{y}"/><a:ext cx="{cx}" cy="{cy}"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr>
</p:pic>"""


def table_frame(shape_id, x, y, cx, cy):
    return f"""<p:graphicFrame>
<p:nvGraphicFramePr><p:cNvPr id="{shape_id}" name="Table 1"/><p:cNvGraphicFramePr/><p:nvPr/></p:nvGraphicFramePr>
<p:xfrm><a:off x="{x}" y="{y}"/><a:ext cx="{cx}" cy="{cy}"/></p:xfrm>
<a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/table">
<a:tbl><a:tblPr firstRow="1"/><a:tblGrid><a:gridCol w="3048000"/><a:gridCol w="3048000"/></a:tblGrid>
<a:tr h="457200"><a:tc><a:txBody><a:bodyPr/><a:p><a:r><a:t>Name</a:t></a:r></a:p></a:txBody><a:tcPr/></a:tc><a:tc><a:txBody><a:bodyPr/><a:p><a:r><a:t>Value</a:t></a:r></a:p></a:txBody><a:tcPr/></a:tc></a:tr>
<a:tr h="457200"><a:tc><a:txBody><a:bodyPr/><a:p><a:r><a:t>System</a:t></a:r></a:p></a:txBody><a:tcPr/></a:tc><a:tc><a:txBody><a:bodyPr/><a:p><a:r><a:t>Quirewise</a:t></a:r></a:p></a:txBody><a:tcPr/></a:tc></a:tr>
</a:tbl></a:graphicData></a:graphic>
</p:graphicFrame>"""


def group(shape_id, children_xml):
    return f"""<p:grpSp>
<p:nvGrpSpPr><p:cNvPr id="{shape_id}" name="Group 1"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>
<p:grpSpPr><a:xfrm><a:off x="838200" y="3200400"/><a:ext cx="4000000" cy="600000"/><a:chOff x="0" y="0"/><a:chExt cx="4000000" cy="600000"/></a:xfrm></p:grpSpPr>
{children_xml}
</p:grpSp>"""


def slide_xml(shapes):
    return f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<p:sld xmlns:p="{P_NS}" xmlns:a="{A_NS}" xmlns:r="{R_NS}">
<p:cSld><p:spTree>
<p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>
<p:grpSpPr/>
{shapes}
</p:spTree></p:cSld>
<p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr>
</p:sld>"""


SLIDE1 = slide_xml(
    text_shape(2, "Title 1", 838200, 365125, 10515600, 1325563, ["Quarterly Deck"])
    + styled_text_shape(3, "Styled", 838200, 2000000, 6000000, 1000000)
    + text_shape(4, "Body", 838200, 4000000, 5000000, 1500000,
                 [("First bullet", "char"), ("Nested bullet", "char"),
                  ("First step", "number"), ("Second step", "number")])
    + picture(5, 7000000, 2000000, 1905000, 952500)
    + table_frame(6, 838200, 5000000, 6096000, 914400)
    + group(7, text_shape(8, "Grouped", 0, 0, 4000000, 600000, ["Grouped text"])))

SLIDE2 = slide_xml(
    text_shape(2, "Title 2", 838200, 365125, 10515600, 1325563, ["Second Slide"])
    + text_shape(3, "Body 2", 838200, 2000000, 8000000, 2000000,
                 ["Plain body text."]))

SIMPLE_PRESENTATION = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<p:presentation xmlns:p="{P_NS}" xmlns:a="{A_NS}" xmlns:r="{R_NS}">
<p:sldIdLst><p:sldId id="256" r:id="rId1"/></p:sldIdLst>
<p:sldSz cx="12192000" cy="6858000"/>
</p:presentation>"""

SIMPLE_RELS = f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="{PKG_REL_NS}">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide" Target="slides/slide1.xml"/>
</Relationships>"""

SIMPLE_SLIDE = slide_xml(
    text_shape(2, "Title", 838200, 365125, 10515600, 1325563, ["Simple Deck"])
    + text_shape(3, "Body", 838200, 2000000, 8000000, 2000000,
                 ["First paragraph.", "Second paragraph."]))


def build_pptx(parts):
    buffer = BytesIO()
    with zipfile.ZipFile(buffer, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name, payload in parts:
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o600 << 16
            archive.writestr(info, payload)
    return buffer.getvalue()


def basic():
    return build_pptx([
        ("[Content_Types].xml", CONTENT_TYPES.encode()),
        ("_rels/.rels", ROOT_RELS.encode()),
        ("docProps/core.xml", CORE.encode()),
        ("ppt/presentation.xml", PRESENTATION.encode()),
        ("ppt/_rels/presentation.xml.rels", PRESENTATION_RELS.encode()),
        ("ppt/slides/slide1.xml", SLIDE1.encode()),
        ("ppt/slides/_rels/slide1.xml.rels", SLIDE1_RELS.encode()),
        ("ppt/slides/slide2.xml", SLIDE2.encode()),
        ("ppt/slides/_rels/slide2.xml.rels", SLIDE2_RELS.encode()),
        ("ppt/media/image1.png", PNG),
    ])


def simple():
    return build_pptx([
        ("[Content_Types].xml", CONTENT_TYPES.encode()),
        ("_rels/.rels", ROOT_RELS.encode()),
        ("ppt/presentation.xml", SIMPLE_PRESENTATION.encode()),
        ("ppt/_rels/presentation.xml.rels", SIMPLE_RELS.encode()),
        ("ppt/slides/slide1.xml", SIMPLE_SLIDE.encode()),
    ])


def missing_presentation():
    return build_pptx([
        ("[Content_Types].xml", CONTENT_TYPES.encode()),
        ("ppt/slides/slide1.xml", SIMPLE_SLIDE.encode()),
    ])


def broken_slide():
    slide = SLIDE1.replace("</p:sp>", "</p:txBody>", 1)
    return build_pptx([
        ("[Content_Types].xml", CONTENT_TYPES.encode()),
        ("_rels/.rels", ROOT_RELS.encode()),
        ("ppt/presentation.xml", PRESENTATION.encode()),
        ("ppt/_rels/presentation.xml.rels", PRESENTATION_RELS.encode()),
        ("ppt/slides/slide1.xml", slide.encode()),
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
        "qw_pptx_fixture_basic": basic(),
        "qw_pptx_fixture_simple": simple(),
        "qw_pptx_fixture_missing_presentation": missing_presentation(),
        "qw_pptx_fixture_broken_slide": broken_slide(),
    }
    fixtures_dir = root / "tests" / "fixtures"
    fixtures_dir.mkdir(exist_ok=True)
    for name, data in fixtures.items():
        (fixtures_dir / (name.replace("qw_pptx_fixture_", "") + ".pptx")).write_bytes(data)
    target = root / "tests" / "pptx_fixtures.h"
    with open(target, "w", encoding="utf-8", newline="\n") as out:
        out.write("/* Generated by tools/make_pptx_fixtures.py - do not edit. */\n")
        out.write("#ifndef QUIREWISE_PPTX_FIXTURES_H\n#define QUIREWISE_PPTX_FIXTURES_H\n\n")
        out.write("#include <stddef.h>\n\n")
        for name, data in fixtures.items():
            emit(name, data, out)
        out.write("#endif /* QUIREWISE_PPTX_FIXTURES_H */\n")
    print("wrote", target, "entries", len(fixtures))


if __name__ == "__main__":
    main()
