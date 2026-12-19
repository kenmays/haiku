#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <AGP.h>
#include <PCI.h>
#include <KernelExport.h>


extern "C" status_t _add_builtin_module(module_info *info);

extern module_info* modules[];
static agp_gart_module_info* sGART;
static pci_module_info sPCI;
static void* sApertureBase;
static int32 sBindPageCalls;
static int32 sUnbindPageCalls;
static int32 sFlushCalls;
static int32 sGetMemoryMapCalls;
static int32 sFailBindPageCall;
static int32 sFailGetMemoryMapCall;
static int32 sFailUnbindPageCall1;
static int32 sFailUnbindPageCall2;
static int32 sFailUnbindPageCall3;


//	#pragma mark - Kernel & PCI emulation


static long
pci_get_nth_pci_info(long index, pci_info* info)
{
	return B_ENTRY_NOT_FOUND;
}


static status_t
pci_std_ops(int32, ...)
{
	return B_OK;
}


extern "C" status_t
get_memory_map(const void* address, ulong numBytes, physical_entry* table,
	long numEntries)
{
	if (table == NULL || numEntries < 1)
		return B_BAD_VALUE;

	sGetMemoryMapCalls++;
	if (sGetMemoryMapCalls == sFailGetMemoryMapCall)
		return B_ERROR;

	table[0].address = (void *)((addr_t)address - 0x100000);
	table[0].size = numBytes;
	//dprintf("GET_MEMORY_MAP: %p -> %p\n", address, table[0].address);
	return B_OK;
}


//	#pragma mark - GART bus module


status_t
gart_create_aperture(uint8 bus, uint8 device, uint8 function, size_t size,
	void **_aperture)
{
	dprintf("  gart_create_aperture(%d.%d.%d, %lu bytes)\n", bus, device,
		function, size);

	sApertureBase = memalign(65536, 65536);
	if (sApertureBase == NULL)
		return B_NO_MEMORY;

	*_aperture = (void *)0x42;
	return B_OK;
}


void
gart_delete_aperture(void *aperture)
{
	dprintf("  gart_delete_aperture(%p)\n", aperture);
	free(sApertureBase);
	sApertureBase = NULL;
}


static status_t
gart_get_aperture_info(void *aperture, aperture_info *info)
{
	dprintf("  gart_get_aperture_info(%p)\n", aperture);

	info->base = (addr_t)sApertureBase;
	info->physical_base = 0x800000;
	info->size = 65536;
	info->reserved_size = 3 * 4096;

	return B_OK;
}


status_t
gart_set_aperture_size(void *aperture, size_t size)
{
	dprintf("  gart_set_aperture_size(%p, %lu)\n", aperture, size);
	return B_ERROR;
}


static status_t
gart_bind_page(void *aperture, uint32 offset, addr_t physicalAddress)
{
	dprintf("  gart_bind_page(%p, offset %lx, physical %lx)\n", aperture,
		offset, physicalAddress);
	sBindPageCalls++;
	if (sBindPageCalls == sFailBindPageCall)
		return B_ERROR;
	return B_OK;
}


static status_t
gart_unbind_page(void *aperture, uint32 offset)
{
	dprintf("  gart_unbind_page(%p, offset %lx)\n", aperture, offset);
	sUnbindPageCalls++;
	if (sUnbindPageCalls == sFailUnbindPageCall1
		|| sUnbindPageCalls == sFailUnbindPageCall2
		|| sUnbindPageCalls == sFailUnbindPageCall3)
		return B_ERROR;
	return B_OK;
}


void
gart_flush_tlbs(void *aperture)
{
	sFlushCalls++;
	dprintf("  gart_flush_tlbs(%p)\n", aperture);
}


static int32
gart_std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
			dprintf("GART init\n");
			return B_OK;
		case B_MODULE_UNINIT:
			dprintf("GART uninit\n");
			return B_OK;
	}

	return B_BAD_VALUE;
}


static struct agp_gart_bus_module_info sGARTModuleInfo = {
	{
		"busses/agp_gart/test/v0",
		0,
		gart_std_ops
	},

	gart_create_aperture,
	gart_delete_aperture,

	gart_get_aperture_info,
	gart_set_aperture_size,
	gart_bind_page,
	gart_unbind_page,
	gart_flush_tlbs
};


//	#pragma mark - Tests


void
allocate(aperture_id aperture, size_t size, size_t alignment, uint32 flags,
	addr_t& base, addr_t& physical)
{
	printf("Alloc %lu bytes, alignment %ld%s\n", size, alignment,
		flags & B_APERTURE_NEED_PHYSICAL ? ", need-physical"
		: flags & B_APERTURE_NON_RESERVED ? ", non-reserved" : "");

	status_t status = sGART->allocate_memory(aperture, size, alignment, flags,
		&base, &physical);
	if (status == B_OK)
		printf("  -> base %lx, physical %lx\n", base, physical);
	else
		printf("  -> failed: %s\n", strerror(status));	
}


void
test_gart()
{
	addr_t apertureBase;
	aperture_id aperture = sGART->map_aperture(0, 0, 0, 0, &apertureBase);
	printf("Map Aperture: %ld, base %lx\n", aperture, apertureBase);

	aperture_info info;
	if (sGART->get_aperture_info(aperture, &info) != B_OK) {
		printf("Could not query GART aperture.\n");
		sGART->unmap_aperture(aperture);
		return;
	}
	printf("Aperture: base %lx, physical base %lx, size %ld, reserved %ld\n",
		info.base, info.physical_base, info.size, info.reserved_size);

	addr_t base[5], physical[5];
	allocate(aperture, 2 * B_PAGE_SIZE, 0, 0, base[0], physical[0]);
	allocate(aperture, 4 * B_PAGE_SIZE, 0, B_APERTURE_NON_RESERVED, base[1],
		physical[1]);
	allocate(aperture, 1 * B_PAGE_SIZE, 0, B_APERTURE_NEED_PHYSICAL, base[2],
		physical[2]);
	sGART->deallocate_memory(aperture, base[2]);
	allocate(aperture, 1 * B_PAGE_SIZE, 4 * B_PAGE_SIZE, 0, base[2],
		physical[2]);

	sGART->deallocate_memory(aperture, base[1]);

	allocate(aperture, 5 * B_PAGE_SIZE, 0, 0, base[1], physical[1]);

	sGART->deallocate_memory(aperture, base[2]);
	sGART->deallocate_memory(aperture, base[0]);
	if (sGART->deallocate_memory(aperture, 0x12345) == B_OK)
		debugger("Non-allocated succeeded to be freed!\n");

	void *buffer = memalign(B_PAGE_SIZE, 3 * B_PAGE_SIZE);
	if (buffer == NULL) {
		printf("Could not allocate normal GART test buffer.\n");
		return;
	}
	status_t status = sGART->bind_aperture(aperture, -1, (addr_t)buffer,
		3 * B_PAGE_SIZE, 0, 0, &base[3]);
	if (status < B_OK)
		printf("binding memory failed: %s\n", strerror(status));

	allocate(aperture, 25 * B_PAGE_SIZE, 0, 0, base[0], physical[0]);
		// will fail
	allocate(aperture, 4 * B_PAGE_SIZE, 0, 0, base[0], physical[0]);

	void *address;
	area_id area = create_area("test", &address, B_ANY_ADDRESS, 2 * B_PAGE_SIZE,
		B_NO_LOCK, B_READ_AREA | B_WRITE_AREA);
	printf("Area %ld, address %p\n", area, address);
	status = sGART->bind_aperture(aperture, area, 0, 0, 0, 0, &base[4]);
	if (status < B_OK)
		printf("binding area failed: %s\n", strerror(status));

	sGART->unbind_aperture(aperture, base[3]);
	sGART->unbind_aperture(aperture, base[4]);
//	sGART->deallocate_memory(aperture, base[0]);

	// A failed page unbind must not prevent attempts on the remaining pages.
	// The manager must flush all PTE changes and retain the bound allocation
	// so that the caller can retry cleanup.
	void* unbindFailureBuffer = memalign(B_PAGE_SIZE, 3 * B_PAGE_SIZE);
	if (unbindFailureBuffer == NULL) {
		printf("Could not allocate GART unbind-failure buffer.\n");
		return;
	}
	addr_t unbindFailureBase = 0;
	status = sGART->bind_aperture(aperture, -1,
		(addr_t)unbindFailureBuffer, 3 * B_PAGE_SIZE, 0, 0,
		&unbindFailureBase);
	if (status != B_OK) {
		printf("Could not bind GART unbind-failure buffer.\n");
		free(unbindFailureBuffer);
		return;
	}
	int32 unbindCallsBefore = sUnbindPageCalls;
	int32 flushCallsBefore = sFlushCalls;
	sFailUnbindPageCall1 = unbindCallsBefore + 1;
	status = sGART->unbind_aperture(aperture, unbindFailureBase);
	if (status >= B_OK || sUnbindPageCalls != unbindCallsBefore + 3
		|| sFlushCalls != flushCallsBefore + 1) {
		debugger("GART partial-unbind did not attempt all pages and flush!\n");
	}
	sFailUnbindPageCall1 = 0;
	status = sGART->unbind_aperture(aperture, unbindFailureBase);
	if (status != B_OK)
		debugger("GART partial-unbind cleanup retry failed!\n");
	free(unbindFailureBuffer);

	free(buffer);
	delete_area(area);

	// Exercise partial-bind rollback, failed cleanup, and retryable aperture
	// teardown. The second page bind fails; rollback and the first cleanup
	// attempt also fail, so unmap must retain the aperture and its allocation.
	void* failureBuffer = memalign(2 * B_PAGE_SIZE, 2 * B_PAGE_SIZE);
	if (failureBuffer == NULL) {
		printf("Could not allocate GART failure-test buffer.\n");
		return;
	}

	sFailBindPageCall = sBindPageCalls + 2;
	sFailUnbindPageCall1 = sUnbindPageCalls + 1;
	sFailUnbindPageCall2 = sUnbindPageCalls + 2;
	sFailUnbindPageCall3 = sUnbindPageCalls + 3;
	int32 bindRollbackFlushesBefore = sFlushCalls;
	addr_t failureBase = 0;
	status = sGART->bind_aperture(aperture, -1, (addr_t)failureBuffer,
		2 * B_PAGE_SIZE, 0, 0, &failureBase);
	printf("Injected partial bind failure: %s\n",
		status < B_OK ? "observed" : "NOT OBSERVED");
	if (status >= B_OK)
		debugger("GART partial-bind failure injection did not fail!\n");
	if (sFlushCalls != bindRollbackFlushesBefore + 1)
		debugger("GART partial-bind rollback did not flush exactly once!\n");

	status = sGART->unmap_aperture(aperture);
	printf("Injected teardown failure: %s\n",
		status < B_OK ? "observed; aperture retained" : "NOT OBSERVED");
	if (status >= B_OK)
		debugger("GART failed teardown did not retain aperture!\n");

	sFailBindPageCall = 0;
	sFailUnbindPageCall1 = 0;
	sFailUnbindPageCall2 = 0;
	sFailUnbindPageCall3 = 0;
	status = sGART->unmap_aperture(aperture);
	printf("Retry aperture teardown: %s\n",
		status == B_OK ? "succeeded" : "FAILED");
	if (status != B_OK)
		debugger("GART aperture cleanup retry failed!\n");

	free(failureBuffer);

	// Repeat with get_memory_map() failing on the second page. This exercises
	// partial-bind rollback after one page has already been mapped. Failed
	// rollback must retain the caller-owned buffer until teardown can retry.
	aperture = sGART->map_aperture(0, 0, 0, 0, &apertureBase);
	if (aperture < B_OK || apertureBase == 0) {
		printf("Could not remap GART aperture for memory-map failure test.\n");
		return;
	}

	failureBuffer = memalign(2 * B_PAGE_SIZE, 2 * B_PAGE_SIZE);
	if (failureBuffer == NULL) {
		printf("Could not allocate GART memory-map failure buffer.\n");
		return;
	}

	sFailGetMemoryMapCall = sGetMemoryMapCalls + 2;
	sFailUnbindPageCall1 = sUnbindPageCalls + 1;
	sFailUnbindPageCall2 = sUnbindPageCalls + 2;
	sFailUnbindPageCall3 = sUnbindPageCalls + 3;
	int32 mapRollbackFlushesBefore = sFlushCalls;
	failureBase = 0;
	status = sGART->bind_aperture(aperture, -1, (addr_t)failureBuffer,
		2 * B_PAGE_SIZE, 0, 0, &failureBase);
	printf("Injected physical-map failure: %s\n",
		status < B_OK ? "observed" : "NOT OBSERVED");
	if (status >= B_OK)
		debugger("GART get_memory_map failure injection did not fail!\n");
	if (sFlushCalls != mapRollbackFlushesBefore + 1)
		debugger("GART physical-map rollback did not flush exactly once!\n");

	status = sGART->unmap_aperture(aperture);
	printf("Injected map rollback teardown failure: %s\n",
		status < B_OK ? "observed; aperture retained" : "NOT OBSERVED");
	if (status >= B_OK)
		debugger("GART map rollback teardown did not retain aperture!\n");

	sFailGetMemoryMapCall = 0;
	sFailUnbindPageCall1 = 0;
	sFailUnbindPageCall2 = 0;
	sFailUnbindPageCall3 = 0;
	status = sGART->unmap_aperture(aperture);
	printf("Retry physical-map failure cleanup: %s\n",
		status == B_OK ? "succeeded" : "FAILED");
	if (status != B_OK)
		debugger("GART physical-map failure cleanup retry failed!\n");

	free(failureBuffer);
}


int
main(int argc, char** argv)
{
	sPCI.binfo.minfo.name = B_PCI_MODULE_NAME;
	sPCI.binfo.minfo.std_ops = pci_std_ops;
	sPCI.get_nth_pci_info = pci_get_nth_pci_info;

	_add_builtin_module(modules[0]);
	_add_builtin_module((module_info*)&sPCI);
	_add_builtin_module((module_info*)&sGARTModuleInfo);

	if (get_module(B_AGP_GART_MODULE_NAME, (module_info**)&sGART) != B_OK)
		return 1;

	test_gart();

	put_module(B_AGP_GART_MODULE_NAME);
	return 0;
}

