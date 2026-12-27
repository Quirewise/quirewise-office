# quirewise-office

`Quirewise::Office` is the Office document provider for Quirewise v0.4. It reads
Office packages into the **Flow view** of the Document IR:

- **DOCX** (Office Open XML wordprocessing) — headings, paragraphs, inline
  styles and links, nested lists, tables, figures and core properties;
- **ODT** (OpenDocument text) — the same model for the OpenDocument family:
  `text:h` headings, `text:p` paragraphs, spans/links, `text:list` nesting,
  `table:table` grids with spans and header rows, `draw:frame` figures,
  soft page breaks and `meta.xml` properties;
- **PPTX** (PresentationML) and **ODP** (OpenDocument presentation) — slides
  with positioned text boxes, styled runs, bullets, pictures and tables,
  exposed as the Presentation view plus one Fixed page per slide (the
  projection used by PDF/text targets);
- **XLSX** (SpreadsheetML) and **ODS** (OpenDocument spreadsheet) — worksheets
  with shared/inline strings, numbers, booleans, dates, formulas, errors and
  merged cells, exposed as the Sheet view plus one approximate Fixed print-layout
  page per sheet.

DOCX also writes the `docx` target with the core ZIP writer; the other
Office formats are read-only in v0.4.

The XLSX reader stores formulas independently of cached results. An absent
or empty numeric cache stays empty. An explicit zero and an empty string
result are distinct. The reader expands local A1 shared formulas within the
declared range, respecting absolute references and quoted string literals.
Ambiguous groups and unsupported operands such as external references
produce `office/shared_formula_unresolved` at the follower. Any available
cached value is retained. The reader does not recalculate formulas.

Part of the v0.4 contract:

- static `QwProvider` descriptors with formats `docx`/`odt`, tier **T1**,
  quality **A**, views `flow`/`fixed`/`presentation`/`sheet`, repair `R1 | R2`
  (relocated main part and XML text salvage);
- no third-party runtime dependencies: the package uses the core ZIP container
  reader (core `qw_inflate`) and strict XML DOM (`quirewise/core/zip.h`,
  `quirewise/core/xml.h`);
- deterministic output: no timestamps, no random values, stable ids;
- every missing optional part or dropped feature is reported as a warning;
  nothing is fabricated.

## What DOCX support covers

| Area | Support |
|---|---|
| Container | core ZIP central directory, stored/deflated entries, CRC verification, entry and size budgets |
| XML | core XML DOM: UTF-8/UTF-16, namespaces, entities, CDATA, comments, DOCTYPE skipping, depth/node budgets |
| Blocks | `w:p` paragraphs, `w:tbl` tables, `w:sdt` content controls, page breaks |
| Paragraphs | `w:pStyle` headings (`heading N`, `Title`, `HeadingN`), `w:numPr` lists (bullet/decimal from `numbering.xml`), `w:outlineLvl` fallback |
| Runs | bold/italic/underline/strike, super/subscript, code style, color, font size, tabs, line breaks, `w:hyperlink` → `QwRun.href` |
| Tables | row/column grid, `gridSpan` column spans, `tblHeader` header row |
| Figures | `w:drawing` → `a:blip` relationship, size from `wp:extent`, alt text from `wp:docPr` |
| Metadata | `docProps/core.xml`: title, creator, subject, keywords, created, modified |
| Repair | R1: recover the main part (DOCX `word/document.xml`, ODT `content.xml`) by scanning the package when it is missing |
| ODT specifics | mimetype validation, `text:outline-level` headings, ODF style inheritance (display-name/parent), bullet vs numbered list styles, column/row repetition, `text:s/tab/line-break`, soft page breaks |
| PPTX specifics | `sldIdLst` order, `sldSz` slide size, `p:sp` text boxes with placeholder fallbacks, `a:rPr` attributes (bold/italic/underline/strike/baseline/size/color), `p:pic` images, `a:tbl` tables, `p:grpSp` transform composition, per-slide rels |
| ODP specifics | mimetype validation, `draw:page` order, page size from `style:page-layout-properties` (cm/mm/in/pt), `draw:frame` coordinates, `draw:text-box` paragraphs and `text:list` bullets, `draw:image` rels, `draw:g` offsets, `meta.xml` |
| XLSX specifics | workbook sheet order, shared strings (rich text), inline/formula strings, booleans, errors, number formats (built-in + custom date detection), mergeCells, cell references |
| ODS specifics | mimetype validation, `table:table` sheets, value types (string/float/percentage/currency/boolean/date/time), `table:formula`, repeated rows/columns, spans and merges |

## Not yet

- image bytes are referenced by package name but not embedded (placeholder
  figures; a warning is reported);
- footnote/endnote text and comments are dropped with a warning;
- vertical merges (`vMerge`) are flattened; column spans are preserved;
- styles are resolved for headings; numbering markers/ordinals are approximated
  from `numbering.xml`;
- All Office readers are in; writers are later increments (G3).

## Build

```powershell
cmake -S libraries/quirewise-office -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
      -DQUIREWISE_CORE_SOURCE_DIR="$PWD/libraries/quirewise-core"
cmake --build build
ctest --test-dir build --output-on-failure
```

## Tests

- `tests/office_test.c` reads synthesized DOCX fixtures (headings, styled runs,
  links, nested lists, tables with spans and header, figure, page break,
  metadata, missing main part, malformed XML) and checks conversion and
  determinism.
- `tests/office_zip_test.c` covers the container (stored/deflated entries, CRC,
  truncation, ZIP64 refusal, budgets).
- `tests/office_xml_test.c` covers the XML DOM (namespaces, entities, CDATA,
  UTF-16, budgets, malformed input).
- `tests/office_test.c` additionally covers PPTX slides, shapes, groups, tables,
  pictures, bullet markers; XLSX and ODS worksheets, value types, dates, formulas,
  merges; fixed projections, errors and determinism.
- `tools/make_*_fixtures.py` regenerate the fixture headers and files under
  `tests/fixtures/` for DOCX, ODT, PPTX, XLSX and ODS; all fixtures are
  synthetic and CC0-1.0.

## Register

```c
#include "quirewise/office/office.h"

QwError error;
quirewise_office_register_all(&error);   /* idempotent */
```
