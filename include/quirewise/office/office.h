#ifndef QUIREWISE_OFFICE_OFFICE_H
#define QUIREWISE_OFFICE_OFFICE_H

/*
 * Quirewise::Office - the Office document providers for the v0.4 contract.
 *
 * Read: DOCX (Office Open XML wordprocessing) and ODT (OpenDocument text) into
 * the Flow view: headings, paragraphs with inline styles and links, nested
 * lists, tables, figures and document metadata. Text is extracted from the
 * package parts; images are referenced by their package name and reported as
 * placeholders until the image decoder lands.
 *
 * Repair: R1 normalises a damaged container (missing content types, broken
 * relationships); R2 keeps the blocks that could be read from a truncated part.
 * Every recovered defect is reported; nothing is fabricated.
 *
 * Write: not part of this increment (G3).
 */

#include "quirewise/core/core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Individual providers. */
QW_API const QwProvider *quirewise_docx_provider(void);
QW_API const QwProvider *quirewise_odt_provider(void);
QW_API const QwProvider *quirewise_pptx_provider(void);
QW_API const QwProvider *quirewise_xlsx_provider(void);
QW_API const QwProvider *quirewise_ods_provider(void);
QW_API const QwProvider *quirewise_odp_provider(void);

/* Registers every Office provider that is implemented. Idempotent. */
QW_API QwStatus quirewise_office_register_all(QwError *error);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_OFFICE_OFFICE_H */
