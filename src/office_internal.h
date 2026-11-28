#ifndef QUIREWISE_OFFICE_INTERNAL_H
#define QUIREWISE_OFFICE_INTERNAL_H

/*
 * Private Office helpers shared by the DOCX/ODT/PPTX/ODP/XLSX/ODS providers.
 * The ZIP and XML primitives live in core (quirewise/core/zip.h and xml.h).
 */

#include <stddef.h>
#include <stdint.h>

#include "quirewise/core/core.h"

/* DOCX writer entry point (Flow view). */
int qw_docx_write(const QwProvider *provider, const QwDocument *document,
                  const QwWriteOptions *options, QwSink *sink,
                  QwReport *report);

/* R2 salvage: scans the remaining XML parts for text and projects paragraphs. */
int qw_office_salvage_text(QwZip *zip, QwArena *arena,
                           QwDocumentBuilder *builder, QwReport *report,
                           const char *domain);

/* Loads and parses an XML part from the package; NULL when absent. */
QwXmlDoc *qw_office_load_xml(QwZip *zip, const char *name, QwArena *arena,
                             QwReport *report, QwError *error);

#endif /* QUIREWISE_OFFICE_INTERNAL_H */
