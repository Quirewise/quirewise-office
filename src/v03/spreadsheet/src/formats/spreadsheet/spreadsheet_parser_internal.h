#ifndef QUIREWISE_OFFICE_SPREADSHEET_PARSER_INTERNAL_H
#define QUIREWISE_OFFICE_SPREADSHEET_PARSER_INTERNAL_H

#include "../../core/spreadsheet_document.h"

int qwoffice_csv_parse_spreadsheet(const void *data, size_t size,
                             QwInputFormat input_format,
                             QwOfficeDocument *out_document);
int qwoffice_xls_parse_spreadsheet(const void *data, size_t size,
                             QwInputFormat input_format,
                             QwOfficeDocument *out_document);
int qwoffice_xlsx_parse_spreadsheet(const void *data, size_t size,
                              QwInputFormat input_format,
                              QwOfficeDocument *out_document);
int qwoffice_ods_parse_spreadsheet(const void *data, size_t size,
                             QwInputFormat input_format,
                             QwOfficeDocument *out_document);

#endif
