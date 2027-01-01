/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Queries AMD XCC TMR metadata through Haiku's ACPI bus-manager module.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_XCC_DSM_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_XCC_DSM_H

#include <ACPI.h>
#include <SupportDefs.h>

#include "xcc_dsm.h"

namespace amdgpu_rdna4 {

status_t QueryXccTmr(acpi_module_info* acpi, uint16_t pciDomain,
	uint8_t pciBus, uint8_t pciDevice, uint8_t pciFunction,
	XccTmrInfo* info);

} // namespace amdgpu_rdna4

#endif
