#include "../kernel/haiku_pci_device.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

namespace amdgpu_rdna4 {
static status_t sMapStatus = B_OK;
static status_t sUnmapStatus = B_OK;
static area_id sNextArea = 7;
static status_t sVbiosMapStatus = B_OK;
static status_t sVbiosUnmapStatus = B_OK;
static area_id sVbiosArea = 8;
static uint8_t sVbiosImage[0x10000];
static uint32_t sVbiosMapCalls = 0;
static uint32_t sVbiosUnmapCalls = 0;
status_t MapDcn401VbiosRom(uint64_t physicalBase, size_t romSize,
	area_id* area, const uint8_t** bytes)
{
	++sVbiosMapCalls;
	if (physicalBase != 0x91000000 || romSize != sizeof(sVbiosImage)
		|| area == nullptr || bytes == nullptr) {
		return B_BAD_VALUE;
	}
	if (sVbiosMapStatus != B_OK)
		return sVbiosMapStatus;
	*area = sVbiosArea;
	*bytes = sVbiosImage;
	return B_OK;
}
status_t UnmapDcn401VbiosRom(area_id area)
{
	assert(area == sVbiosArea);
	++sVbiosUnmapCalls;
	return sVbiosUnmapStatus;
}
status_t MapDcn401RegisterBar(const Dcn401RegisterBar& bar,
 area_id* area, volatile uint8_t** base)
{
 if (bar.barIndex != 5 || area == nullptr || base == nullptr)
  return B_BAD_VALUE;
 if (sMapStatus != B_OK) return sMapStatus;
 *area = sNextArea;
 *base = reinterpret_cast<volatile uint8_t*>(uintptr_t(0x1000));
 return B_OK;
}
status_t UnmapDcn401RegisterBar(area_id area)
{
 assert(area == sNextArea);
 return sUnmapStatus;
}
}

struct FakePci {
 uint16 command = 0;
 bool reserveFails = false;
 bool unreserveFails = false;
 bool readFails = false;
 bool writeFails = false;
 uint32 romBarValue = 0;
 bool failRestoreRead = false;
 int failReadAt = -1;
 int failWriteAt = -1;
 int reads = 0, writes = 0, reserves = 0, unreserves = 0;
};
static FakePci* sFake;

static status_t Reserve(uint8, uint8, uint8, const char*, void*)
{
 ++sFake->reserves;
 return sFake->reserveFails ? B_BUSY : B_OK;
}
static status_t Unreserve(uint8, uint8, uint8, const char*, void*)
{
 ++sFake->unreserves;
 return sFake->unreserveFails ? B_ERROR : B_OK;
}
static uint32 ReadConfig(uint8, uint8, uint8, uint16 offset, uint8)
{
 ++sFake->reads;
 if (sFake->readFails || sFake->reads == sFake->failReadAt
  || (sFake->failRestoreRead && sFake->writes > 0))
  return 0xffffffff;
 if (offset == PCI_rom_base)
  return sFake->romBarValue;
 if (offset == PCI_command)
  return sFake->command;
 return 0xffffffff;
}
static void WriteConfig(uint8, uint8, uint8, uint16, uint8, uint32 value)
{
 ++sFake->writes;
 if (!sFake->writeFails && sFake->writes != sFake->failWriteAt)
  sFake->command = (uint16)value;
}

static pci_module_info
MakeModule(FakePci& fake)
{
 sFake = &fake;
 pci_module_info module{};
 module.reserve_device = Reserve;
 module.unreserve_device = Unreserve;
 module.read_pci_config = ReadConfig;
 module.write_pci_config = WriteConfig;
 return module;
}

static pci_info
MakeInfo()
{
 pci_info info{};
 info.bus = 3; info.device = 4; info.function = 1;
 info.header_type = PCI_header_type_generic;
 info.u.h0.rom_base = 0x91000000;
 info.u.h0.rom_base_pci = 0x91000000;
 info.u.h0.rom_size = 0x10000;
 return info;
}

static Dcn401RegisterBar
MakeBar()
{
 Dcn401RegisterBar bar{};
 bar.barIndex = 5;
 bar.physicalBase = 0x90000000;
 bar.size = 0x10000;
 return bar;
}

int main()
{
 // VBIOS access is read-only and requires firmware to have already enabled
 // the ROM BAR. The lease never writes PCI_rom_base.
 {
  FakePci fake{}; fake.romBarValue = 0x91000000;
  auto module = MakeModule(fake);
  sVbiosMapCalls = sVbiosUnmapCalls = 0;
  sVbiosImage[0] = 0x55; sVbiosImage[1] = 0xaa;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  const int writesBefore = fake.writes;
  assert(lease.MapVbiosRom() == B_NOT_ALLOWED);
  assert(!lease.IsVbiosMapped() && sVbiosMapCalls == 0);
  assert(fake.writes == writesBefore);
  assert(lease.Release() == B_OK);
 }

 // A valid, already-enabled option ROM is mapped read-only and released
 // before BAR5 and PCI ownership are dropped.
 {
  FakePci fake{}; fake.romBarValue = 0x91000001;
  auto module = MakeModule(fake);
  sVbiosMapStatus = B_OK; sVbiosUnmapStatus = B_OK;
  sVbiosMapCalls = sVbiosUnmapCalls = 0;
  sVbiosImage[0] = 0x55; sVbiosImage[1] = 0xaa;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  const int writesBefore = fake.writes;
  assert(lease.MapVbiosRom() == B_OK);
  assert(lease.IsVbiosMapped());
  assert(lease.VbiosBytes() == sVbiosImage);
  assert(lease.VbiosSize() == sizeof(sVbiosImage));
  assert(sVbiosMapCalls == 1 && fake.writes == writesBefore);
  assert(lease.Release() == B_OK);
  assert(sVbiosUnmapCalls == 1 && !lease.IsVbiosMapped());
 }

 // PCI bridge header types cannot be interpreted through the endpoint
 // h0 ROM fields.
 {
  FakePci fake{}; fake.romBarValue = 0x91000001;
  auto module = MakeModule(fake);
  pci_info info = MakeInfo();
  info.header_type = PCI_header_type_PCI_to_PCI_bridge;
  sVbiosMapCalls = 0;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, info, MakeBar()) == B_OK);
  assert(lease.MapVbiosRom() == B_BAD_VALUE);
  assert(sVbiosMapCalls == 0);
  assert(lease.Release() == B_OK);
 }

 // A stale/mismatched ROM BAR base is rejected without mapping.
 {
  FakePci fake{}; fake.romBarValue = 0x92000001;
  auto module = MakeModule(fake);
  sVbiosMapCalls = 0;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert(lease.MapVbiosRom() == B_BAD_VALUE);
  assert(sVbiosMapCalls == 0);
  assert(lease.Release() == B_OK);
 }

 // Mapping and signature failures never publish a VBIOS pointer.
 {
  FakePci fake{}; fake.romBarValue = 0x91000001;
  auto module = MakeModule(fake);
  sVbiosMapStatus = B_ERROR;
  sVbiosMapCalls = sVbiosUnmapCalls = 0;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert(lease.MapVbiosRom() == B_ERROR);
  assert(!lease.IsVbiosMapped());
  assert(lease.Release() == B_OK);

  sVbiosMapStatus = B_OK;
  sVbiosImage[0] = 0;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert(lease.MapVbiosRom() == B_ERROR);
  assert(!lease.IsVbiosMapped());
  assert(sVbiosUnmapCalls == 1);
  assert(lease.Release() == B_OK);

  sVbiosUnmapStatus = B_ERROR;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert(lease.MapVbiosRom() == B_ERROR);
  assert(!lease.IsVbiosMapped() && lease.HasPendingCleanup());
  assert(lease.Release() == B_ERROR);
  sVbiosUnmapStatus = B_OK;
  assert(lease.Release() == B_OK);
 }

 // A failed VBIOS unmap retains the ROM mapping and PCI lease for retry.
 {
  FakePci fake{}; fake.romBarValue = 0x91000001;
  auto module = MakeModule(fake);
  sVbiosMapStatus = B_OK; sVbiosUnmapStatus = B_ERROR;
  sVbiosImage[0] = 0x55; sVbiosImage[1] = 0xaa;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert(lease.MapVbiosRom() == B_OK);
  assert(lease.Release() == B_ERROR);
  assert(lease.IsVbiosMapped() && lease.IsMapped()
   && lease.HasPendingCleanup());
  sVbiosUnmapStatus = B_OK;
  assert(lease.Release() == B_OK);
  assert(!lease.IsVbiosMapped() && !lease.HasPendingCleanup());
 }


 // Failed BAR mapping rolls memory decode back and releases reservation.
 {
  FakePci fake{}; auto module = MakeModule(fake);
  sMapStatus = B_ERROR; sUnmapStatus = B_OK;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_ERROR);
  assert(!lease.HasPendingCleanup());
  assert(fake.command == 0 && fake.reserves == 1 && fake.unreserves == 1);
 }

 // A failed config read after enabling decode retains the lease for retry.
 {
  FakePci fake{}; auto module = MakeModule(fake);
  sMapStatus = B_OK;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert(lease.IsAcquired() && lease.IsMapped());
  fake.failRestoreRead = true;
  assert(lease.Release() == B_ERROR);
  assert(lease.HasPendingCleanup() && !lease.IsMapped());
  fake.failRestoreRead = false;
  assert(lease.Release() == B_OK);
  assert(!lease.HasPendingCleanup());
 }

 // Unmap failure preserves mapping and all ownership state for retry.
 {
  FakePci fake{}; auto module = MakeModule(fake);
  sMapStatus = B_OK; sUnmapStatus = B_ERROR;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert(lease.Release() == B_ERROR);
  assert(lease.IsMapped() && lease.HasPendingCleanup());
  sUnmapStatus = B_OK;
  assert(lease.Release() == B_OK);
  assert(!lease.HasPendingCleanup());
 }

 // Unreserve failure is retryable after mapping and config cleanup succeeded.
 {
  FakePci fake{}; auto module = MakeModule(fake);
  sMapStatus = B_OK; sUnmapStatus = B_OK;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  fake.unreserveFails = true;
  assert(lease.Release() == B_ERROR);
  assert(lease.HasPendingCleanup() && !lease.IsMapped());
  fake.unreserveFails = false;
  assert(lease.Release() == B_OK);
  assert(!lease.HasPendingCleanup() && fake.unreserves == 2);
 }

 // Initial command-register read failure rolls back the PCI reservation.
 {
  FakePci fake{}; fake.readFails = true;
  auto module = MakeModule(fake);
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_ERROR);
  assert(!lease.HasPendingCleanup());
  assert(fake.reads == 1 && fake.writes == 0);
  assert(fake.reserves == 1 && fake.unreserves == 1);
 }

 // A failed memory-decode enable write is caught by command readback.
 {
  FakePci fake{}; fake.failWriteAt = 1;
  auto module = MakeModule(fake);
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_ERROR);
  assert(!lease.HasPendingCleanup());
  assert(fake.command == 0 && fake.reserves == 1 && fake.unreserves == 1);
 }

 // A failed readback after enabling decode triggers complete acquisition rollback.
 {
  FakePci fake{}; fake.failReadAt = 2;
  auto module = MakeModule(fake);
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_ERROR);
  assert(!lease.HasPendingCleanup());
  assert(fake.command == 0 && fake.reserves == 1 && fake.unreserves == 1);
 }

 // A failed restore write is detected, retained, and succeeds on retry.
 {
  FakePci fake{}; auto module = MakeModule(fake);
  sMapStatus = B_OK; sUnmapStatus = B_OK;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  fake.failWriteAt = 2;
  assert(lease.Release() == B_ERROR);
  assert(lease.HasPendingCleanup() && !lease.IsMapped());
  assert((fake.command & PCI_command_memory) != 0);
  fake.failWriteAt = -1;
  assert(lease.Release() == B_OK);
  assert(!lease.HasPendingCleanup());
  assert((fake.command & PCI_command_memory) == 0);
 }

 // A pre-enabled memory decode bit is never cleared by this lease.
 {
  FakePci fake{}; fake.command = PCI_command_memory;
  auto module = MakeModule(fake);
  sMapStatus = B_OK;
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert(lease.Release() == B_OK);
  assert(fake.command == PCI_command_memory);
  assert(fake.writes == 0);
 }

 // Failed reservation must not trigger config I/O or unreserve.
 {
  FakePci fake{}; fake.reserveFails = true;
  auto module = MakeModule(fake);
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_BUSY);
  assert(!lease.HasPendingCleanup());
  assert(fake.reads == 0 && fake.unreserves == 0);
 }

 // Bus mastering is an explicit opt-in and only toggles PCI_COMMAND_MASTER.
 // Unrelated command bits and memory decode remain intact.
 {
  FakePci fake{}; fake.command = PCI_command_io;
  auto module = MakeModule(fake);
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert((fake.command & PCI_command_master) == 0);
  assert(lease.EnableBusMastering() == B_OK);
  assert((fake.command & PCI_command_master) != 0);
  assert((fake.command & PCI_command_memory) != 0);
  assert((fake.command & PCI_command_io) != 0);
  assert(lease.DisableBusMastering() == B_OK);
  assert((fake.command & PCI_command_master) == 0);
  assert(lease.Release() == B_OK);
  assert(fake.command == PCI_command_io);
 }

 // A pre-enabled bus-master bit is restored after driver shutdown.
 {
  FakePci fake{}; fake.command = PCI_command_master | PCI_command_io;
  auto module = MakeModule(fake);
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert((fake.command & PCI_command_master) == 0);
  assert(lease.DisableBusMastering() == B_OK);
  assert((fake.command & PCI_command_master) == 0);
  assert(lease.Release() == B_OK);
  assert(fake.command == (PCI_command_master | PCI_command_io));
 }

 // A failed bus-master enable readback is reported without claiming DMA
 // permission was acquired.
 {
  FakePci fake{}; auto module = MakeModule(fake);
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  fake.failWriteAt = fake.writes + 1;
  assert(lease.EnableBusMastering() == B_ERROR);
  assert((fake.command & PCI_command_master) == 0);
  fake.failWriteAt = -1;
  assert(lease.Release() == B_OK);
 }

 // Failed bus-master restoration is retryable and does not discard the lease.
 {
  FakePci fake{}; auto module = MakeModule(fake);
  HaikuDcn401DeviceLease lease;
  assert(lease.Acquire(&module, MakeInfo(), MakeBar()) == B_OK);
  assert(lease.EnableBusMastering() == B_OK);
  fake.failWriteAt = fake.writes + 1;
  assert(lease.Release() == B_ERROR);
  assert(lease.HasPendingCleanup() && lease.IsMapped());
  assert((fake.command & PCI_command_master) != 0);
  fake.failWriteAt = -1;
  assert(lease.Release() == B_OK);
  assert(!lease.HasPendingCleanup());
  assert((fake.command & PCI_command_master) == 0);
 }
 return 0;
}
