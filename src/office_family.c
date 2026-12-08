#include "quirewise/office/office.h"

/* Registers the Office providers. ODT is registered once its reader lands. */
QwStatus quirewise_office_register_all(QwError *error) {
    int status = qw_registry_register(quirewise_docx_provider(), error);
    if (status != QW_STATUS_OK) {
        return status;
    }
    status = qw_registry_register(quirewise_odt_provider(), error);
    if (status != QW_STATUS_OK) {
        return status;
    }
    status = qw_registry_register(quirewise_pptx_provider(), error);
    if (status != QW_STATUS_OK) {
        return status;
    }
    status = qw_registry_register(quirewise_xlsx_provider(), error);
    if (status != QW_STATUS_OK) {
        return status;
    }
    status = qw_registry_register(quirewise_ods_provider(), error);
    if (status != QW_STATUS_OK) {
        return status;
    }
    return qw_registry_register(quirewise_odp_provider(), error);
}
