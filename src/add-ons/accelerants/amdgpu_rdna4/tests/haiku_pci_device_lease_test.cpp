#include "../kernel/haiku_pci_device.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

namespace amdgpu_rdna4 {
static status_t sMapStatus = B_OK;
static status_t sUnmapStatus = B_OK;
static area_id sNextArea = 7;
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
static uint32 ReadConfig(uint8, uint8, uint8, uint16, uint8)
{
 ++sFake->reads;
 if (sFake->readFails || sFake->reads == sFake->failReadAt
  || (sFake->failRestoreRead && sFake->writes > 0))
  return 0xffffffff;
 return sFake->command;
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
 return 0;
}
