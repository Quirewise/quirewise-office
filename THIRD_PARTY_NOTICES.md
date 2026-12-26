# Third-party notices for corpus samples

The repository source code is Apache-2.0 licensed (see `LICENSE`). Two corpus samples
under `tests/fixtures/real/` are third-party test data and remain under their
upstream license:

| File | SHA-256 | Source | License |
|---|---|---|---|
| `tests/fixtures/real/office/sample.docx` | `be4fc1bf778ad8183f714e09b9df40669de34e9ecbc3adecfc8953f00749036f` | Apache POI test data: https://raw.githubusercontent.com/apache/poi/trunk/test-data/document/sample.docx | Apache-2.0 |
| `tests/fixtures/real/sheet/Simple.xls` | `2b5ec8298bacffdca61c50f6f7607da0a4e63cf76fa011c62f203e6a66bc072a` | Apache POI test data: https://raw.githubusercontent.com/apache/poi/trunk/test-data/spreadsheet/Simple.xls | Apache-2.0 |

Apache POI is Copyright (c) The Apache Software Foundation. The full Apache
License 2.0 text is provided in `LICENSES/Apache-2.0.txt`. The files are
included unmodified as read-only test inputs; their provenance, license and
expected behavior are also recorded in `corpus-manifest.json` (entries
`real-docx-poi` and `real-xls-poi`).

All other corpus entries owned by this repository are synthetic CC0-1.0
samples; see `corpus-manifest.json` for the per-entry license, source and
SHA-256.
