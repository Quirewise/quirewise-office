# M5-C spreadsheet regression slice

Status: development evidence for the opt-in M5 migration, not a sign-off of
the Office format family. The isolated absorbed build links the locked
dependencies and runs `quirewise_office`, `quirewise_office_write`,
`quirewise_office_extras`, the existing CSV parse/write tests enabled for this
slice, and the M5 CSV/spreadsheet regression executables. The current
isolated absorbed superbuild passes all 98 registered tests (7 Office-related);
this is a regression baseline, not a substitute for the M5 switch/platform
matrix or independent acceptance.

## CSV/TSV

- Existing and added tests cover quoted commas, doubled quotes, empty fields
  in leading/middle/trailing positions, empty rows, embedded LF and CRLF,
  TSV tabs, UTF-8 BOM metadata, and malformed UTF-8/unterminated quote atomic
  rejection. Embedded field bytes survive writeback; record separators
  normalize to LF.
- Automatic detection requires at least two rows and two columns. The typed
  spreadsheet reader retains existing detected dialects. If detection is
  inconclusive, an explicit CSV or TSV request uses a comma or tab and checks
  the width of nonblank records. One column and one record are both valid.
  An input containing only a UTF-8 BOM is rejected.
- CSV and TSV export select worksheet zero by default. A zero-based
  `sheet_index` selects a different sheet. The report identifies the chosen
  sheet and reports skipped sheets only for a multi-sheet source. Invalid
  indices return an error with a null buffer and zero output size.

## Formula/date round-trip fixes

Writing a parsed `basic.xlsx` or `basic.ods` and reparsing now preserves:

- XLSX numeric/boolean/string/error cells with cached formula results;
- XLSX `t="d"` ISO date-time values, with or without a formula;
- XML-escaped string formula results (ampersand/angle brackets), decoded
  through the plain-text entity path instead of truncating at the entity;
- ODS `table:formula` attributes with XML escaping, ODS boolean/string/numeric
  cached results, ODS date value type, and ODS aware date formula/result;
- ODS formula-bearing error caches whose text is a recognized spreadsheet
  error literal are read back as `ERROR` (ODF has no distinct error type;
  formulas returning such literal strings are indistinguishable, and an
  error-valued cell without a formula remains a plain string);
- sheet names, typed cell values/formulas and merged ranges across writeback.

Tests construct extra in-memory cells for the writer paths not present in the
small checked-in fixtures: XLSX boolean/string/error/date-time formulas and
ODS boolean/string/date formulas, including a leap-day fractional timestamp.

## Explicit limits

- Formulas are cached values, never recalculated. Shared/array/dynamic-array
  formulas, dependency edits across sheets, styles/number formats,
  headers/footers, charts/macros, Excel 1900/1904 serial
  to ISO conversion and invalid-date policy are not implemented or not
  verified here.
- Large/corrupted/adversarial package limits, encryption/malicious paths,
  OCF/EPUB, sanitizer/cross-platform matrices, CLI/Dart/Ebook and independent
  final review remain outside this slice.
