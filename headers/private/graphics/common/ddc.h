/*
 * Copyright (c) 2003, Thomas Kurschel
 * Distributed under the terms of the MIT License.
*/
#ifndef _DDC_H
#define _DDC_H


#include "i2c.h"
#include "edid.h"


#ifdef __cplusplus
extern "C" {
#endif

void ddc2_init_timing(i2c_bus *bus);

// Read EDID 1.x and up to EDID1_MAX_EXTENSION_BLOCKS E-EDID extension
// blocks from a monitor via DDC2 (GPIO I2C or DisplayPort AUX/I2C).
// CTA capabilities are decoded; *vdif and *vdif_len remain NULL.
status_t ddc2_read_edid1(const i2c_bus *bus, edid1_info *edid, 
	void **vdif, size_t *vdifLength);

#ifdef __cplusplus
}
#endif

#endif	/* _DDC_H */
