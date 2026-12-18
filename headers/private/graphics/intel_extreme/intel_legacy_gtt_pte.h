/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#ifndef _INTEL_LEGACY_GTT_PTE_H
#define _INTEL_LEGACY_GTT_PTE_H

#include <SupportDefs.h>


/*
 * Encode the 36-bit physical-address extension used by the i965-style
 * 32-bit global GTT PTE. This helper deliberately does not set cacheability
 * or snoop policy bits: those are chipset-specific and must be selected by
 * the caller from the applicable PRM.
 */
static inline bool
intel_encode_legacy_gtt_address_36bit(uint64 address, uint32* _encoded)
{
	if (_encoded == NULL || (address & 0xfff) != 0
		|| address >= (1ULL << 36)) {
		return false;
	}

	*_encoded = (uint32)address
		| ((uint32)(address >> 28) & 0x000000f0);
	return true;
}

// Validate a firmware-provided chipset flush-page address before mapping it.
// The 915/945 IFPADDR is 32-bit; i965/G4x/Iron Lake use a 36-bit address.
static inline bool
intel_legacy_gtt_flush_page_address_is_valid(uint64 address,
	bool address64Bit)
{
	uint64 addressLimit = address64Bit ? (1ULL << 36) : (1ULL << 32);
	return (address & 0xfff) == 0 && address < addressLimit;
}

#endif /* _INTEL_LEGACY_GTT_PTE_H */
