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

// Encode a Gen4 global-GTT PTE for ordinary main memory. Intel 965/G35
// PRM Volume 1, section 8.2.1, defines mapping type 00 as non-snooped Main
// Memory; mapping type 11 is cacheable System Memory and must not be targeted
// through the processor graphics-memory aperture.
static inline bool
intel_encode_gen4_gtt_pte(uint64 address, uint32* _pte)
{
	uint32 encodedAddress;
	if (_pte == NULL
		|| !intel_encode_legacy_gtt_address_36bit(address, &encodedAddress)) {
		return false;
	}

	// Bits 2:1 remain zero (mapping type 00); bit 0 marks the PTE valid.
	*_pte = encodedAddress | 1;
	return true;
}


/*
 * Cherryview's Gen8 GMCH GTT uses a 32-bit PTE with a 39-bit physical
 * address: address bits 38:32 occupy PTE bits 10:4. PTE bit 3 is GFDT,
 * bits 2:1 are the CHV coherency control, and bit 0 is valid.
 *
 * Keep GFDT and coherency bits clear here. The Cherryview PRM states that
 * host/CPU-initiated aperture translations do not use the PTE coherency
 * field; this encoding does not establish display-fetch coherency and must
 * not by itself enable CPU scanout.
 */
static inline bool
intel_encode_chv_gtt_pte_non_snooped(uint64 address, uint32* _pte)
{
	if (_pte == NULL || (address & 0xfff) != 0
		|| address >= (1ULL << 39)) {
		return false;
	}

	uint32 encoded = (uint32)address
		| ((uint32)(address >> 28) & 0x000007f0);
	// Bit 3 (GFDT), bits 2:1 (coherency), and bit 0 (valid) are
	// intentionally explicit rather than inherited from address bits.
	*_pte = encoded | 1;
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
