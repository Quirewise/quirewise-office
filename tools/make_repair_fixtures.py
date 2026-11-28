#!/usr/bin/env python3
"""Generates relocated-main-part repair fixtures for quirewise-office tests.

Each fixture moves the provider's main part to a subdirectory while keeping the
package relationships in their standard location, so the reader's R1 recovery
(scan the package for the part by suffix) is exercised.
"""

import pathlib
import shutil
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
FIXTURES = ROOT / "tests" / "fixtures"

RELOCATIONS = {
    "basic.docx": ("word/document.xml", "word/backup/document.xml"),
    "basic.odt": ("content.xml", "backup/content.xml"),
    "basic.odp": ("content.xml", "backup/content.xml"),
    "basic.ods": ("content.xml", "backup/content.xml"),
    "basic.pptx": ("ppt/presentation.xml", "ppt/backup/presentation.xml"),
    "basic.xlsx": ("xl/workbook.xml", "xl/backup/workbook.xml"),
}

OUTPUT_NAMES = {
    "basic.docx": "relocated_document.docx",
    "basic.odt": "relocated_content.odt",
    "basic.odp": "relocated_content.odp",
    "basic.ods": "relocated_content.ods",
    "basic.pptx": "relocated_presentation.pptx",
    "basic.xlsx": "relocated_workbook.xlsx",
}


def main():
    for source, (original, relocated) in RELOCATIONS.items():
        src = FIXTURES / source
        if not src.exists():
            print("skip missing", src)
            continue
        target = FIXTURES / OUTPUT_NAMES[source]
        buffer_path = target.with_suffix(target.suffix + ".tmp")
        with zipfile.ZipFile(src) as archive, zipfile.ZipFile(
            buffer_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9
        ) as out:
            for info in archive.infolist():
                if info.filename == "mimetype":
                    data = archive.read(info)
                    new_info = zipfile.ZipInfo("mimetype")
                    new_info.compress_type = zipfile.ZIP_STORED
                    new_info.external_attr = 0o600 << 16
                    out.writestr(new_info, data)
                    continue
                name = relocated if info.filename == original else info.filename
                new_info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
                new_info.compress_type = zipfile.ZIP_DEFLATED
                new_info.external_attr = 0o600 << 16
                out.writestr(new_info, archive.read(info))
        shutil.move(buffer_path, target)
        print("wrote", target, target.stat().st_size)


if __name__ == "__main__":
    main()
