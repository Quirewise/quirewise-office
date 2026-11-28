# quirewise-office usage

Read Office text documents into the v0.4 Document IR.

## 1. Register and read

```c
#include "quirewise/core/core.h"
#include "quirewise/office/office.h"

QwError error;
QwReport *report = qw_report_create();
quirewise_office_register_all(&error);

QwSource source;
qw_source_file("report.docx", &source, &error);

QwReadOptions options;
qw_read_options_init(&options);
options.format_hint = "docx";      /* the extension hint also works */

QwDocument *document = NULL;
int status = qw_read(&source, &options, &document, report);
qw_source_close(&source);
```

For ODT the same flow model is produced from `content.xml` (`text:h`,
`text:p`, `text:list`, `table:table`, `draw:frame`, `text:soft-page-break`)
with `styles.xml` style inheritance and `meta.xml` properties.

ODP uses the same presentation model as PPTX: `draw:page` gives the slide order,
`style:page-layout-properties` gives the page size (28×21cm default), and
`draw:frame`/`draw:text-box`/`draw:image` produce text and image shapes plus one
Fixed page per slide. `text:list` items become `• ` prefixed runs.

PPTX documents expose the **Presentation** view (slides with positioned shapes:
text, image, table) *and* one **Fixed** page per slide. Slide size comes from
`p:sldSz`; shapes use `p:spPr/a:xfrm` (placeholders fall back to a slide-relative
box with a warning), groups compose their `chOff/chExt` transform, and tables
live in `QwShape.table` (`has_table`). Text paragraphs with `a:buChar` /
`a:buAutoNum` become `• ` / `1. ` run prefixes; the fixed projection keeps one
block per paragraph so layout can reflow it.

XLSX and ODS documents expose the **Sheet** view (worksheets with typed cells)
*and* one **Fixed** page per sheet using an approximate print layout
(`office/print_layout_approximated` warning): rows are 15pt apart and columns
64pt wide, so text targets receive one paragraph per non-empty row.

DOCX/ODT documents expose a Flow view:

- headings (`heading_level` 1–6 from `heading N`, `Title`, `HeadingN`),
- paragraphs with styled runs (`bold`, `italic`, `underline`, `strikethrough`,
  `superscript`, `subscript`, `code`), font size/color and `href` for hyperlinks,
- lists (`kind`, `level`, `marker`, `ordinal` derived from `numbering.xml`),
- tables (`row_count`, `column_count`, `has_header`, `column_span`),
- figures (image name/href/media type/pixel size/alt), page-break blocks,
- metadata from `docProps/core.xml`.

Provenance is `docx` / `1` with confidence `0.9`; block confidence is `0.9`.

## 2. Convert to text

```c
QwConvertOptions convert;
qw_convert_options_init(&convert);
convert.format_hint = "docx";

QwSink sink;
qw_sink_file("out.txt", 0, &sink, &error);
status = qw_convert(&source, "txt", &convert, &sink, report);
qw_sink_close(&sink);
```

Images are placeholders and are declared as a content loss by the target writer;
the reader reports `office/image_not_extracted` once.

## 3. Repair

`R1` recovers a relocated main part by scanning the package (DOCX
`word/document.xml`, ODT `content.xml`; repair action `office/recover_document`,
warning `office/part_relocated`). ODT packages whose `mimetype` names another
document type are rejected with `office/not_odt`.
Malformed XML parts are not salvaged yet; they fail with the XML error code and
remediation to inspect the part.

## 4. Errors and warnings

| Code | Category | Meaning |
|---|---|---|
| `office/not_docx` | FORMAT | DOCX package has no main document part |
| `office/not_odt` | FORMAT | ODT package has no content part or a foreign mimetype |
| `office/not_pptx` | FORMAT | package has no `ppt/presentation.xml` |
| `office/pptx_no_slides` | FORMAT | no readable slides |
| `office/pptx_malformed` | FORMAT | presentation has no slide list |
| `office/not_xlsx` | FORMAT | package has no `xl/workbook.xml` |
| `office/xlsx_no_sheets` | FORMAT | workbook has no readable sheets |
| `office/not_odp` | FORMAT | package mimetype is not an ODP presentation |
| `office/odp_no_pages` | FORMAT | no readable pages |
| `office/not_ods` | FORMAT | spreadsheet package has no content part or a foreign mimetype |
| `office/ods_no_sheets` | FORMAT | spreadsheet has no readable sheets |
| `office/docx_malformed` | FORMAT | main part has no body |
| `office/xml_malformed` / `office/xml_truncated` | FORMAT | malformed XML part |
| `office/xml_encoding` | FORMAT/UNSUPPORTED | unsupported or invalid text encoding |
| `office/zip_directory` / `office/zip_truncated` / `office/zip_corrupt` | FORMAT | damaged container |
| `office/zip_encrypted` | SECURITY | encrypted entry |
| `office/zip64` | UNSUPPORTED | ZIP64 archives |
| `office/zip_budget` / `office/xml_budget` / `office/block_budget` | RESOURCE | configured limit exceeded |
| `office/part_missing` | warning | optional package part absent |
| `office/image_not_extracted` | warning | image bytes not embedded yet |
| `office/footnote_not_preserved` | warning | footnotes dropped |
| `office/table_merge_not_preserved` | warning | vertical merges flattened |

## 5. Limitations

- DOCX, ODT, PPTX, ODP, XLSX and ODS are read.
- XLSX number formats are used for date detection; custom display formats
  (currency symbols, percentages) keep the raw number.
- The fixed print layout is approximate: no column widths, row heights or page
  breaks from the workbook are used yet.
- Images are referenced but not embedded (no image decoder in the reader yet).
- Footnotes/endnotes/comments are dropped with a warning.
- Vertical table merges are flattened; column spans are kept.
- No writer in this increment.
