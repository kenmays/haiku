/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 */

#include "../legacy_driver_unload.h"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>


typedef int32_t status_t;

static const status_t kOk = 0;
static const status_t kBusy = -1;
static const status_t kError = -2;

static int sOrder[8];
static int sOrderCount;
static status_t sPrepareResult;

static void
Reset(status_t prepareResult)
{
	sOrderCount = 0;
	sPrepareResult = prepareResult;
}


static status_t
PrepareUnload()
{
	sOrder[sOrderCount++] = 1;
	return sPrepareResult;
}


static void
UninitDriver()
{
	sOrder[sOrderCount++] = 2;
}


static void
UninitHardware()
{
	sOrder[sOrderCount++] = 3;
}


static void
UnloadImage()
{
	sOrder[sOrderCount++] = 4;
}


static void
AssertOrder(const int* expected, int count)
{
	assert(sOrderCount == count);
	for (int i = 0; i < count; ++i)
		assert(sOrder[i] == expected[i]);
}


int
main()
{
	Reset(kBusy);
	status_t status = UnloadLegacyDriver(kOk, PrepareUnload,
		UninitDriver, UninitHardware, UnloadImage);
	assert(status == kBusy);
	const int refused[] = {1};
	AssertOrder(refused, 1);

	Reset(kError);
	status = UnloadLegacyDriver(kOk, PrepareUnload,
		UninitDriver, UninitHardware, UnloadImage);
	assert(status == kError);
	AssertOrder(refused, 1);

	Reset(kBusy);
	status = UnloadLegacyDriver(kOk, PrepareUnload,
		UninitDriver, UninitHardware, UnloadImage);
	assert(status == kBusy);
	sPrepareResult = kOk;
	status = UnloadLegacyDriver(kOk, PrepareUnload,
		UninitDriver, UninitHardware, UnloadImage);
	assert(status == kOk);
	const int retried[] = {1, 1, 2, 3, 4};
	AssertOrder(retried, 5);

	Reset(kOk);
	status = UnloadLegacyDriver(kOk, PrepareUnload,
		UninitDriver, UninitHardware, UnloadImage);
	assert(status == kOk);
	const int accepted[] = {1, 2, 3, 4};
	AssertOrder(accepted, 4);

	Reset(kOk);
	status = UnloadLegacyDriver(kOk, (status_t (*)())NULL,
		UninitDriver, UninitHardware, UnloadImage);
	assert(status == kOk);
	const int legacy[] = {2, 3, 4};
	AssertOrder(legacy, 3);

	return 0;
}
