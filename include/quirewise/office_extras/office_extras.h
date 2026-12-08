#ifndef QUIREWISE_OFFICE_EXTRAS_OFFICE_EXTRAS_H
#define QUIREWISE_OFFICE_EXTRAS_OFFICE_EXTRAS_H

/*
 * Quirewise::OfficeExtras - EML/HWPX readers for v0.4.
 *
 * The restored readers render a message/package to HTML. This T2/C provider
 * preserves that HTML as a Flow code block; it does not write EML/HWPX.
 */

#include "quirewise/core/core.h"

#ifdef __cplusplus
extern "C" {
#endif

QW_API const QwProvider *quirewise_office_extras_provider(void);
QW_API QwStatus quirewise_office_extras_register(QwError *error);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_OFFICE_EXTRAS_OFFICE_EXTRAS_H */
