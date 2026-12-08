#ifndef QUIREWISE_SPREADSHEET_SPREADSHEET_H
#define QUIREWISE_SPREADSHEET_SPREADSHEET_H

/*
 * Quirewise::Spreadsheet - legacy spreadsheet formats for the v0.4 contract.
 *
 * The provider reads XLS/XLT/CSV/TSV into the Sheet view and writes CSV/TSV
 * from the Sheet view. T2/B.
 */

#include "quirewise/core/core.h"

#ifdef __cplusplus
extern "C" {
#endif

QW_API const QwProvider *quirewise_spreadsheet_provider(void);
QW_API QwStatus quirewise_spreadsheet_register(QwError *error);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_SPREADSHEET_SPREADSHEET_H */
