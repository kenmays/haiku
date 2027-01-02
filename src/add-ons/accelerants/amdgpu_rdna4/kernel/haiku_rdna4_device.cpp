#include "haiku_rdna4_device.h"
#include "haiku_discovery_tmr_reader.h"
#include "haiku_vram_reservation.h"
#include "haiku_vram_access.h"
#include "haiku_psp_vram_memory.h"
#include "haiku_psp_mailbox.h"
#include "haiku_psp_firmware_provider.h"

#include <new>
#include <string.h>

namespace amdgpu_rdna4 {
namespace {

void
ReleaseAdoptedPspFirmware(void*, void* token)
{
	delete[] static_cast<uint8_t*>(token);
}

} // namespace

HaikuRdna4Device::HaikuRdna4Device()
	:
	fLease(),
	fDiscoveryRegisters(),
	fTmrReader(nullptr),
	fAux(),
	fHpdMonitor(nullptr),
	fRegisterBar(),
	fAcquiredDiscovery(),
	fTmrReservationOps(nullptr),
	fPspFirmwareBundle{},
	fPspDmaStagingBuffer{},
	fPspDmaStagingBufferInitialized(false),
	fVramAccess(nullptr),
	fPspVramMemoryProvider(nullptr),
	fPspMailboxTransport(nullptr),
	fPspPlatformContext{},
	fPspBootloaderOps{},
	fPspBootloaderOpsInitialized(false),
	fPspRecoveryRequired(false),
	fPspBootCompleted(false),
	fHasDiscoveryTable(false)
{
}


HaikuRdna4Device::~HaikuRdna4Device()
{
	// Shutdown can fail while an AUX transaction, VRAM allocation, DMA
	// staging buffer, discovery reservation, or PCI lease is still owned.
	// Never silently destroy the composition root with live resources: the
	// caller must retain it and retry Shutdown() before deletion.
	status_t status = Shutdown();
	if (status != B_OK || HasPendingCleanup())
		panic("amdgpu_rdna4: destroying device with pending hardware cleanup");
}


status_t
HaikuRdna4Device::AcquirePci(pci_module_info* pci, const pci_info& info,
	const Dcn401RegisterBar& registerBar)
{
	if (HasPendingCleanup())
		return B_BUSY;

	status_t status = fLease.Acquire(pci, info, registerBar);
	if (status != B_OK)
		return status;

	fRegisterBar = registerBar;
	status = fDiscoveryRegisters.InitializeMapped(fLease.MmioBase(),
		(size_t)registerBar.size);
	if (status != B_OK) {
		fDiscoveryRegisters.Shutdown();
		status_t cleanupStatus = fLease.Release();
		if (cleanupStatus == B_OK)
			memset(&fRegisterBar, 0, sizeof(fRegisterBar));
		else
			return cleanupStatus;
	}
	return status;
}


Dcn401DiscoveryRegisterStatus
HaikuRdna4Device::ReadTmrSnapshot(bool isVirtualFunction,
	Dcn401DiscoveryTmrSnapshot* snapshot)
{
	if (!fLease.IsMapped() || !fDiscoveryRegisters.IsInitialized())
		return Dcn401DiscoveryRegisterStatus::InvalidArgument;
	return fDiscoveryRegisters.ReadTmrSnapshot(isVirtualFunction, snapshot);
}


Dcn401DiscoveryRegisterStatus
HaikuRdna4Device::ApplyTmrSnapshot(
	const Dcn401DiscoveryTmrSnapshot& snapshot,
	DiscoveryTmrInputs* inputs)
{
	if (fTmrReader == nullptr || !fTmrReader->IsValid())
		return Dcn401DiscoveryRegisterStatus::InvalidArgument;

	Dcn401DiscoveryRegisterStatus status
		= fDiscoveryRegisters.ApplyTmrSnapshot(snapshot, inputs);
	if (status != Dcn401DiscoveryRegisterStatus::Ok)
		return status;

	// Verify the default VRAM TMR signature exactly once while constructing
	// resolver inputs. A valid default region takes precedence over scratch.
	inputs->defaultVramSignatureValid
		= IsDefaultVramTmrSignatureValid(*fTmrReader, inputs->vramSizeBytes);
	return Dcn401DiscoveryRegisterStatus::Ok;
}

status_t
HaikuRdna4Device::AcquireDiscoveryTable(bool isVirtualFunction,
	bool hasAcpiTmr,
	uint64_t acpiTmrBase, uint64_t acpiTmrSize,
	HaikuTmrReservationOps* reservationOps, uint8_t* buffer,
	size_t bufferCapacity, IpDiscoveryInfo* info)
{
	if (!fLease.IsMapped() || !fDiscoveryRegisters.IsInitialized())
		return B_NOT_ALLOWED;
	if (fHasDiscoveryTable)
		return B_BUSY;
	if (reservationOps == nullptr || buffer == nullptr || info == nullptr)
		return B_BAD_VALUE;

	Dcn401DiscoveryTmrSnapshot snapshot = {};
	Dcn401DiscoveryRegisterStatus registerStatus
		= ReadTmrSnapshot(isVirtualFunction, &snapshot);
	if (registerStatus != Dcn401DiscoveryRegisterStatus::Ok)
		return B_ERROR;
	if (!snapshot.ifwiReady)
		return B_NOT_ALLOWED;

	status_t readerStatus = InitializeTmrReader(reservationOps);
	if (readerStatus != B_OK)
		return readerStatus;

	DiscoveryTmrInputs inputs = {};
	registerStatus = ApplyTmrSnapshot(snapshot, &inputs);
	if (registerStatus != Dcn401DiscoveryRegisterStatus::Ok)
		return B_ERROR;
	inputs.hasAcpiTmr = hasAcpiTmr;
	inputs.acpiTmrBase = acpiTmrBase;
	inputs.acpiTmrSize = acpiTmrSize;

	if (!fTmrReader->IsValid())
		return B_BAD_VALUE;

	AcquiredIpDiscovery acquired;
	DiscoveryAcquireStatus acquireStatus = amdgpu_rdna4::AcquireIpDiscovery(
		inputs, *fTmrReader, buffer, bufferCapacity, info, &acquired);
	if (acquireStatus != DiscoveryAcquireStatus::Ok) {
		// A failed rollback is still an owned reservation. Keep the reader and
		// location alive so Shutdown() can retry rather than losing ownership.
		if (acquired.tmrReserved || acquired.systemMemoryMapped)
			fAcquiredDiscovery = acquired;
		if (acquireStatus == DiscoveryAcquireStatus::BufferTooSmall
			|| acquireStatus == DiscoveryAcquireStatus::InvalidArgument) {
			return B_BAD_VALUE;
		}
		if (acquireStatus == DiscoveryAcquireStatus::ReserveFailed)
			return B_BUSY;
		return B_ERROR;
	}

	fAcquiredDiscovery = acquired;
	fTmrReservationOps = reservationOps;
	fHasDiscoveryTable = true;
	return B_OK;
}


status_t
HaikuRdna4Device::AcquirePspFirmwareFromSystem(const IpDiscoveryInfo& info,
	uint8_t dieId, uint8_t mp0Instance)
{
	const amd::rdna4::PspV14FirmwareProvider provider
		= CreateHaikuPspV14FirmwareProvider();
	// Standard firmware only. Kicker images remain disabled until their
	// provenance and Navi48 board requirements are established.
	return AcquirePspFirmware(provider, info, dieId, mp0Instance, false);
}


status_t
HaikuRdna4Device::AcquirePspFirmware(
	const amd::rdna4::PspV14FirmwareProvider& provider,
	const IpDiscoveryInfo& info, uint8_t dieId, uint8_t mp0Instance,
	bool kickerFirmware)
{
	if (!fHasDiscoveryTable || !fLease.IsMapped())
		return B_NOT_ALLOWED;
	if (fPspFirmwareBundle.acquired)
		return B_BUSY;

	DiscoveredIp mp0{};
	if (!FindDiscoveredIp(info, kMp0HardwareId, dieId,
			mp0Instance, &mp0)) {
		return B_BAD_VALUE;
	}

	const amd::rdna4::PspFirmwareStatus status
		= amd::rdna4::AcquirePspV14FirmwareBundle(provider, mp0.major,
			mp0.minor, mp0.revision, kickerFirmware, &fPspFirmwareBundle);
	if (status == amd::rdna4::PspFirmwareStatus::Ok)
		return B_OK;
	if (status == amd::rdna4::PspFirmwareStatus::FirmwareUnavailable)
		return B_ENTRY_NOT_FOUND;
	if (status == amd::rdna4::PspFirmwareStatus::InvalidProvider)
		return B_BAD_VALUE;
	return B_NOT_SUPPORTED;
}


status_t
HaikuRdna4Device::AdoptStagedPspFirmware(
	const amd::rdna4::PspFirmwareHandoffView& view,
	const IpDiscoveryInfo& info, uint8_t dieId, uint8_t mp0Instance)
{
	if (!fHasDiscoveryTable || !fLease.IsMapped())
		return B_NOT_ALLOWED;
	if (fPspFirmwareBundle.acquired)
		return B_BUSY;
	if (view.sosData == nullptr || view.taData == nullptr
		|| view.sosSize == 0 || view.taSize == 0
		|| view.sosSize > amd::rdna4::kPspFirmwareHandoffMaxBlobSize
		|| view.taSize > amd::rdna4::kPspFirmwareHandoffMaxBlobSize) {
		return B_BAD_VALUE;
	}

	DiscoveredIp mp0{};
	if (!FindDiscoveredIp(info, kMp0HardwareId, dieId, mp0Instance, &mp0))
		return B_BAD_VALUE;

	// Reject unknown PSP revisions before taking ownership. The exact
	// revision/variant mapping remains centralized in the firmware selector.
	amd::rdna4::PspV14FirmwareNames expectedNames{};
	if (amd::rdna4::SelectPspV14FirmwareNames(mp0.major, mp0.minor,
			mp0.revision, view.kickerFirmware, &expectedNames)
			!= amd::rdna4::PspV14FirmwareSelectionStatus::Ok) {
		return B_NOT_SUPPORTED;
	}
	if (amd::rdna4::ValidatePspV14Sos(view.sosData, view.sosSize, nullptr)
			!= amd::rdna4::PspFirmwareStatus::Ok) {
		return B_BAD_DATA;
	}
	amd::rdna4::PspFirmwareStatus taStatus
		= amd::rdna4::ValidatePspV14Ta(view.taData, view.taSize, nullptr);
	if (taStatus != amd::rdna4::PspFirmwareStatus::Ok)
		taStatus = amd::rdna4::ValidatePspV14TaV2(view.taData,
			view.taSize, nullptr);
	if (taStatus != amd::rdna4::PspFirmwareStatus::Ok)
		return B_BAD_DATA;

	uint8_t* sosCopy = new(std::nothrow) uint8_t[view.sosSize];
	if (sosCopy == nullptr)
		return B_NO_MEMORY;
	uint8_t* taCopy = new(std::nothrow) uint8_t[view.taSize];
	if (taCopy == nullptr) {
		delete[] sosCopy;
		return B_NO_MEMORY;
	}
	memcpy(sosCopy, view.sosData, view.sosSize);
	memcpy(taCopy, view.taData, view.taSize);

	amd::rdna4::PspV14FirmwareBundle adopted{};
	adopted.sosData = sosCopy;
	adopted.sosSize = view.sosSize;
	adopted.taData = taCopy;
	adopted.taSize = view.taSize;
	adopted.sosToken = sosCopy;
	adopted.taToken = taCopy;
	adopted.release = ReleaseAdoptedPspFirmware;
	adopted.acquired = true;
	fPspFirmwareBundle = adopted;
	return B_OK;
}


const amd::rdna4::PspV14FirmwareBundle*
HaikuRdna4Device::PspFirmwareBundle() const
{
	return fPspFirmwareBundle.acquired ? &fPspFirmwareBundle : nullptr;
}



status_t
HaikuRdna4Device::InitializePspVramMemoryProvider(const IpDiscoveryInfo& info,
	uint8_t dieId, uint8_t mmhubInstance,
	HaikuDcn401VramReservationOps* reservationOps)
{
	if (!fHasDiscoveryTable || !fLease.IsMapped())
		return B_NOT_ALLOWED;
	if (reservationOps == nullptr
		|| static_cast<HaikuTmrReservationOps*>(reservationOps)
			!= fTmrReservationOps
		|| !reservationOps->IsInitialized()) {
		return B_BAD_VALUE;
	}
	if (fPspVramMemoryProvider != nullptr || fVramAccess != nullptr) {
		return B_BUSY;
	}

	uint64_t vramMcBase = 0;
	Dcn401DiscoveryRegisterStatus readStatus
		= fDiscoveryRegisters.ReadMmhubVramBase(info, dieId, mmhubInstance,
			&vramMcBase);
	if (readStatus != Dcn401DiscoveryRegisterStatus::Ok)
		return readStatus == Dcn401DiscoveryRegisterStatus::UnsupportedMmhubVersion
			? B_NOT_SUPPORTED : B_ERROR;

	// Reuse the exact MM_INDEX semaphore instance owned by the discovery
	// TMR reader. A second MM_INDEX object for this BAR would allow index/data
	// register races between TMR reads and PSP VRAM synchronization.
	if (fTmrReader == nullptr || !fTmrReader->IsValid())
		return B_NOT_ALLOWED;
	fVramAccess = new(std::nothrow) HaikuDcn401VramAccess(
		fTmrReader->VramIo(), *reservationOps);
	if (fVramAccess == nullptr || !fVramAccess->IsValid()) {
		delete fVramAccess;
		fVramAccess = nullptr;
		return B_NOT_ALLOWED;
	}

	fPspVramMemoryProvider = new(std::nothrow)
		HaikuPspVramMemoryProvider(*fVramAccess, vramMcBase);
	if (fPspVramMemoryProvider == nullptr
		|| !fPspVramMemoryProvider->IsValid()) {
		delete fPspVramMemoryProvider;
		fPspVramMemoryProvider = nullptr;
		delete fVramAccess;
		fVramAccess = nullptr;
		return B_NOT_ALLOWED;
	}
	return B_OK;
}


status_t
HaikuRdna4Device::GetPspVramMemoryProvider(
	amd::rdna4::PspV14MemoryProvider* provider) const
{
	if (provider == nullptr)
		return B_BAD_VALUE;
	if (fPspVramMemoryProvider == nullptr
		|| !fPspVramMemoryProvider->IsValid()) {
		return B_NOT_ALLOWED;
	}
	*provider = fPspVramMemoryProvider->GetProvider();
	return B_OK;
}



status_t
HaikuRdna4Device::InitializePspMailboxTransport(const IpDiscoveryInfo& info,
	uint8_t dieId, uint8_t mp0Instance)
{
	if (!fHasDiscoveryTable || !fLease.IsMapped())
		return B_NOT_ALLOWED;
	if (fPspMailboxTransport != nullptr)
		return B_BUSY;

	uint32_t mp0BaseDwordOffset = 0;
	if (BuildMp0RegisterBaseOffset(info, dieId, mp0Instance,
			&mp0BaseDwordOffset) != Mp0RegisterBaseStatus::Ok) {
		return B_BAD_VALUE;
	}

	auto* transport = new(std::nothrow) HaikuPspMailboxTransport();
	if (transport == nullptr)
		return B_NO_MEMORY;
	if (!transport->Initialize(fLease.MmioBase(), MmioSize(),
			mp0BaseDwordOffset)) {
		delete transport;
		return B_BAD_VALUE;
	}
	fPspMailboxTransport = transport;
	return B_OK;
}


status_t
HaikuRdna4Device::InitializePspDmaStagingBuffer(pci_module_info* pci)
{
	if (!fLease.IsMapped())
		return B_NOT_ALLOWED;
	if (fPspDmaStagingBufferInitialized)
		return B_BUSY;
	status_t status = amd::rdna4::CreatePspDmaStagingBuffer(pci,
		&fPspDmaStagingBuffer);
	if (status == B_OK)
		fPspDmaStagingBufferInitialized = true;
	return status;
}


status_t
HaikuRdna4Device::GetPspDmaStagingBusAddress(uint64_t* address) const
{
	if (address == nullptr)
		return B_BAD_VALUE;
	if (!fPspDmaStagingBufferInitialized)
		return B_NOT_ALLOWED;
	*address = fPspDmaStagingBuffer.busAddress;
	return B_OK;
}


status_t
HaikuRdna4Device::BuildPspBootFirmware(
	amd::rdna4::PspV14SosFirmwareSet firmwareSet,
	amd::rdna4::PspV14BootFirmware* firmware) const
{
	if (firmware == nullptr)
		return B_BAD_VALUE;
	if (!fPspFirmwareBundle.acquired)
		return B_NOT_ALLOWED;
	const amd::rdna4::PspFirmwareStatus status
		= amd::rdna4::BuildPspV14BootFirmware(&fPspFirmwareBundle,
			firmwareSet, firmware);
	return status == amd::rdna4::PspFirmwareStatus::Ok
		? B_OK : B_BAD_DATA;
}


status_t
HaikuRdna4Device::BuildPspBootloaderOps(
	amd::rdna4::PspV14BootloaderOps* ops)
{
	if (ops == nullptr)
		return B_BAD_VALUE;
	if (!fPspDmaStagingBufferInitialized
		|| fPspMailboxTransport == nullptr
		|| !fPspMailboxTransport->IsInitialized()) {
		return B_NOT_ALLOWED;
	}
	if (fPspBootloaderOpsInitialized) {
		*ops = fPspBootloaderOps;
		return B_OK;
	}

	// The generic bootloader callbacks retain a pointer to this context.
	// Keep it in the device object rather than accepting a caller's stack
	// object, so the context and its child transports share one lifetime.
	fPspPlatformContext.stagingContext = &fPspDmaStagingBuffer;
	fPspPlatformContext.clearStagingBuffer
		= amd::rdna4::PspDmaStagingClearCallback;
	fPspPlatformContext.copyToStagingBuffer
		= amd::rdna4::PspDmaStagingCopyCallback;
	fPspPlatformContext.syncStagingBufferForDevice
		= amd::rdna4::PspDmaStagingSyncCallback;
	fPspPlatformContext.mailbox = fPspMailboxTransport->Io();
	if (!amd::rdna4::BuildPspV14BootloaderOps(&fPspPlatformContext,
			&fPspBootloaderOps)) {
		fPspPlatformContext = {};
		fPspBootloaderOps = {};
		return B_BAD_VALUE;
	}
	fPspBootloaderOpsInitialized = true;
	*ops = fPspBootloaderOps;
	return B_OK;
}


amd::rdna4::PspV14BootStatus
HaikuRdna4Device::RunPspBootloader(
	amd::rdna4::PspV14SosFirmwareSet firmwareSet, uint32_t timeoutMs)
{
	using amd::rdna4::PspV14BootStatus;
	if (fPspRecoveryRequired)
		return PspV14BootStatus::RecoveryRequired;
	if (fPspBootCompleted)
		return PspV14BootStatus::AlreadyRunning;
	if (!fLease.IsMapped() || !fHasDiscoveryTable
		|| !fPspFirmwareBundle.acquired || !fPspDmaStagingBufferInitialized
		|| fPspMailboxTransport == nullptr
		|| !fPspMailboxTransport->IsInitialized()) {
		return PspV14BootStatus::InvalidArgument;
	}

	// Build from the device-owned bundle. Firmware acquisition selected the
	// package against the discovered MP0 IP revision; callers cannot inject
	// arbitrary component pointers at this hardware activation boundary.
	amd::rdna4::PspV14BootFirmware firmware{};
	if (BuildPspBootFirmware(firmwareSet, &firmware) != B_OK)
		return PspV14BootStatus::InvalidFirmwareSize;

	uint64_t stagingAddress = 0;
	if (GetPspDmaStagingBusAddress(&stagingAddress) != B_OK)
		return PspV14BootStatus::InvalidStagingAddress;
	const PspV14BootStatus preflight
		= amd::rdna4::ValidatePspV14BootFirmware(firmware,
			stagingAddress, timeoutMs);
	if (preflight != PspV14BootStatus::Ok)
		return preflight;

	amd::rdna4::PspV14BootloaderOps ops{};
	if (BuildPspBootloaderOps(&ops) != B_OK)
		return PspV14BootStatus::InvalidArgument;

	// Bus mastering is the final gate before PSP mailbox commands can trigger
	// DMA. All firmware and DMA-address checks have completed first.
	if (fLease.EnableBusMastering() != B_OK)
		return PspV14BootStatus::IoError;

	PspV14BootStatus status = amd::rdna4::RunPspV14Bootloader(
		firmware, stagingAddress, timeoutMs, ops);
	if (status == PspV14BootStatus::RecoveryRequired) {
		// A command may have reached PSP. Preserve bus mastering and staging
		// memory until a real reset/quiescence handshake is implemented.
		fPspRecoveryRequired = true;
		return status;
	}

	if (status == PspV14BootStatus::Ok
		|| status == PspV14BootStatus::AlreadyRunning) {
		// SOS is live (either newly booted or already running) and may need
		// PCI DMA for normal PSP services.
		// Keep bus mastering and all boot resources owned until a verified
		// PSP shutdown/quiescence protocol exists.
		fPspBootCompleted = true;
		return status;
	}

	// All other non-recovery outcomes occur before a command was accepted
	// (for example, PSP already running or a pre-command I/O failure).
	if (fLease.DisableBusMastering() != B_OK) {
		fPspRecoveryRequired = true;
		return PspV14BootStatus::RecoveryRequired;
	}
	return status;
}


bool
HaikuRdna4Device::PspRecoveryRequired() const
{
	return fPspRecoveryRequired;
}


status_t
HaikuRdna4Device::ReadPspKmRingSnapshot(const IpDiscoveryInfo& info,
	uint8_t dieId, uint8_t mp0Instance,
	amd::rdna4::PspV14KmRingMailboxSnapshot* snapshot)
{
	if (!fHasDiscoveryTable || !fLease.IsMapped() || snapshot == nullptr)
		return B_NOT_ALLOWED;

	uint32_t mp0BaseDwordOffset = 0;
	if (BuildMp0RegisterBaseOffset(info, dieId, mp0Instance,
			&mp0BaseDwordOffset) != Mp0RegisterBaseStatus::Ok) {
		return B_BAD_VALUE;
	}

	amd::rdna4::PspV14MmioMailboxReader mailboxReader;
	if (!mailboxReader.Initialize(fLease.MmioBase(), MmioSize(),
			mp0BaseDwordOffset)) {
		return B_BAD_VALUE;
	}
	if (!amd::rdna4::ReadPspV14KmRingMailboxSnapshot(mailboxReader.Io(),
			snapshot)) {
		return B_ERROR;
	}
	return B_OK;
}


status_t
HaikuRdna4Device::ReadPspMailboxSnapshot(const IpDiscoveryInfo& info,
	uint8_t dieId, uint8_t mp0Instance, amd::rdna4::PspV14MailboxSnapshot* snapshot)
{
	if (!fHasDiscoveryTable || !fLease.IsMapped() || snapshot == nullptr)
		return B_NOT_ALLOWED;

	uint32_t mp0BaseDwordOffset = 0;
	if (BuildMp0RegisterBaseOffset(info, dieId, mp0Instance,
			&mp0BaseDwordOffset) != Mp0RegisterBaseStatus::Ok) {
		return B_BAD_VALUE;
	}

	amd::rdna4::PspV14MmioMailboxReader mailboxReader;
	if (!mailboxReader.Initialize(fLease.MmioBase(), MmioSize(),
			mp0BaseDwordOffset)) {
		return B_BAD_VALUE;
	}
	if (!amd::rdna4::ReadPspV14MailboxSnapshot(mailboxReader.Io(), snapshot))
		return B_ERROR;

	return B_OK;
}


bool
HaikuRdna4Device::HasDiscoveryTable() const
{
	return fHasDiscoveryTable;
}

status_t
HaikuRdna4Device::InitializeTmrReader(
	HaikuTmrReservationOps* reservationOps)
{
	if (!fLease.IsMapped())
		return B_NOT_ALLOWED;
	if (reservationOps == nullptr)
		return B_BAD_VALUE;
	if (fTmrReader != nullptr)
		return fTmrReservationOps == reservationOps ? B_OK : B_BUSY;

	fTmrReader = new(std::nothrow) HaikuDiscoveryTmrReader(
		fLease.MmioBase(), (size_t)fRegisterBar.size, reservationOps);
	if (fTmrReader == nullptr)
		return B_NO_MEMORY;
	if (!fTmrReader->IsValid()) {
		delete fTmrReader;
		fTmrReader = nullptr;
		return B_NO_MEMORY;
	}
	fTmrReservationOps = reservationOps;
	return B_OK;
}


HaikuDiscoveryTmrReader*
HaikuRdna4Device::TmrReader() const
{
	return fTmrReader;
}


status_t
HaikuRdna4Device::InitializeAuxFromDiscovery(const IpDiscoveryInfo& info,
	uint8_t dieId, uint8_t displayIpInstance, uint8_t auxInstance)
{
	if (!fHasDiscoveryTable || !fLease.IsMapped())
		return B_NOT_ALLOWED;
	if (fAux.HasPendingCleanup())
		return B_BUSY;

	uint32_t offsets[kIpDiscoveryMaxBaseAddresses] = {};
	size_t offsetCount = 0;
	RegisterOffsetStatus status = BuildDcn401RegisterOffsets(info, dieId,
		displayIpInstance, offsets, kIpDiscoveryMaxBaseAddresses,
		&offsetCount);
	if (status != RegisterOffsetStatus::Ok)
		return B_BAD_VALUE;

	// HaikuDcn401AuxDevice copies the offsets into its owned storage before
	// this stack buffer goes out of scope.
	return InitializeAux(auxInstance, offsets, offsetCount);
}


status_t
HaikuRdna4Device::InitializeHpdMonitor()
{
	if (!fAux.IsInitialized() || fAux.RegisterIo() == nullptr)
		return B_NOT_ALLOWED;
	if (fHpdMonitor != nullptr)
		return B_BUSY;
	HaikuDcn401HpdMonitor* monitor = new(std::nothrow)
		HaikuDcn401HpdMonitor();
	if (monitor == nullptr)
		return B_NO_MEMORY;
	if (!monitor->Initialize(fAux.RegisterIo())) {
		delete monitor;
		return B_ERROR;
	}
	fHpdMonitor = monitor;
	return B_OK;
}


Dcn401HpdIrqStatus
HaikuRdna4Device::PollHpd(uint8_t hpdSource, bool* changed, bool* connected)
{
	if (fHpdMonitor == nullptr)
		return Dcn401HpdIrqStatus::InvalidArgument;
	return fHpdMonitor->Poll(hpdSource, changed, connected);
}


status_t
HaikuRdna4Device::InitializeAux(uint8_t auxInstance)
{
	const uint32_t* offsets = nullptr;
	size_t count = 0;
	if (!Dcn401Navi48RegisterOffsets(&offsets, &count))
		return B_BAD_VALUE;
	return InitializeAux(auxInstance, offsets, count);
}


status_t
HaikuRdna4Device::InitializeAux(uint8_t auxInstance,
	const uint32_t* dcnRegOffsets, size_t offsetCount)
{
	if (!fLease.IsAcquired() || !fLease.IsMapped())
		return B_NOT_ALLOWED;
	if (fAux.HasPendingCleanup())
		return B_BUSY;

	return fAux.InitializeMapped(fLease.MmioBase(),
		(size_t)fRegisterBar.size, auxInstance, dcnRegOffsets, offsetCount);
}


status_t
HaikuRdna4Device::Initialize(pci_module_info* pci, const pci_info& info,
	const Dcn401RegisterBar& registerBar, uint8_t auxInstance)
{
	const uint32_t* offsets = nullptr;
	size_t count = 0;
	if (!Dcn401Navi48RegisterOffsets(&offsets, &count))
		return B_BAD_VALUE;
	return Initialize(pci, info, registerBar, auxInstance, offsets, count);
}


status_t
HaikuRdna4Device::Initialize(pci_module_info* pci, const pci_info& info,
	const Dcn401RegisterBar& registerBar, uint8_t auxInstance,
	const uint32_t* dcnRegOffsets, size_t offsetCount)
{
	status_t status = AcquirePci(pci, info, registerBar);
	if (status != B_OK)
		return status;

	status = InitializeAux(auxInstance, dcnRegOffsets, offsetCount);
	if (status != B_OK) {
		// Preserve the cleanup error: Shutdown may have retained a PCI or
		// mapping resource that requires the caller to retry explicitly.
		status_t cleanupStatus = Shutdown();
		return cleanupStatus != B_OK ? cleanupStatus : status;
	}
	return B_OK;
}


status_t
HaikuRdna4Device::Shutdown()
{
	// Without a hardware-confirmed PSP reset/stop handshake, an uncertain
	// partial boot may still own or access the DMA staging buffer. Retain all
	// PSP/PCI resources rather than freeing memory or restoring bus mastering.
	if (fPspRecoveryRequired || fPspBootCompleted)
		return B_BUSY;

	// Revoke any previously returned bootloader callback context before
	// tearing down the staging area or mailbox. A caller must not race
	// Shutdown() with PSP work; the callbacks become inert for later calls.
	fPspBootloaderOps = {};
	fPspPlatformContext = {};
	fPspBootloaderOpsInitialized = false;

	if (fHpdMonitor != nullptr) {
		if (!fHpdMonitor->Shutdown())
			return B_ERROR;
		delete fHpdMonitor;
		fHpdMonitor = nullptr;
	}
	status_t auxStatus = fAux.Shutdown();
	if (auxStatus != B_OK)
		return auxStatus;
	if (fPspVramMemoryProvider != nullptr) {
		if (fPspVramMemoryProvider->OutstandingAllocations() != 0)
			return B_BUSY;
		delete fPspVramMemoryProvider;
		fPspVramMemoryProvider = nullptr;
	}
	delete fVramAccess;
	fVramAccess = nullptr;
	if (fPspDmaStagingBufferInitialized) {
		status_t stagingStatus = amd::rdna4::DestroyPspDmaStagingBuffer(
			&fPspDmaStagingBuffer);
		if (stagingStatus != B_OK)
			return stagingStatus;
		fPspDmaStagingBufferInitialized = false;
	}
	if (fPspMailboxTransport != nullptr) {
		status_t mailboxStatus = fPspMailboxTransport->Shutdown();
		if (mailboxStatus != B_OK)
			return mailboxStatus;
		delete fPspMailboxTransport;
		fPspMailboxTransport = nullptr;
	}
	if (fAcquiredDiscovery.tmrReserved
		|| fAcquiredDiscovery.systemMemoryMapped) {
		if (fTmrReader == nullptr)
			return B_ERROR;
		if (!ReleaseAcquiredIpDiscovery(*fTmrReader, &fAcquiredDiscovery))
			return B_ERROR;
	}
	amd::rdna4::ReleasePspV14FirmwareBundle(&fPspFirmwareBundle);
	fAcquiredDiscovery = AcquiredIpDiscovery();
	fHasDiscoveryTable = false;
	delete fTmrReader;
	fTmrReader = nullptr;
	fTmrReservationOps = nullptr;
	fDiscoveryRegisters.Shutdown();
	status_t status = fLease.Release();
	if (status == B_OK)
		memset(&fRegisterBar, 0, sizeof(fRegisterBar));
	return status;
}


bool
HaikuRdna4Device::IsPciReserved() const
{
	return fLease.IsAcquired();
}


bool
HaikuRdna4Device::IsPciAcquired() const
{
	return fLease.IsAcquired() && fLease.IsMapped();
}


bool
HaikuRdna4Device::HasPendingCleanup() const
{
	return fHpdMonitor != nullptr || fAux.HasPendingCleanup()
		|| fLease.HasPendingCleanup()
		|| fTmrReader != nullptr || fHasDiscoveryTable
		|| fPspDmaStagingBufferInitialized
		|| fPspFirmwareBundle.acquired || fVramAccess != nullptr
		|| fPspRecoveryRequired || fPspBootCompleted
		|| fPspVramMemoryProvider != nullptr || fPspMailboxTransport != nullptr
		|| fAcquiredDiscovery.tmrReserved
		|| fAcquiredDiscovery.systemMemoryMapped;
}


volatile uint8_t*
HaikuRdna4Device::MmioBase() const
{
	return fLease.IsMapped() ? fLease.MmioBase() : nullptr;
}


size_t
HaikuRdna4Device::MmioSize() const
{
	return fLease.IsMapped() && fRegisterBar.size <= SIZE_MAX
		? (size_t)fRegisterBar.size : 0;
}


bool
HaikuRdna4Device::IsAuxInitialized() const
{
	return fAux.IsInitialized();
}


bool
HaikuRdna4Device::IsInitialized() const
{
	return IsPciAcquired() && IsAuxInitialized();
}


DpAuxChannel*
HaikuRdna4Device::AuxChannel() const
{
	return IsInitialized() ? fAux.Channel() : nullptr;
}


status_t
HaikuRdna4Device::MapVbiosRom()
{
	return fLease.MapVbiosRom();
}


const uint8_t*
HaikuRdna4Device::VbiosData() const
{
	return fLease.VbiosBytes();
}


size_t
HaikuRdna4Device::VbiosSize() const
{
	return fLease.VbiosSize();
}


AtomBiosCommandTableStatus
HaikuRdna4Device::FindTransmitterControlV17Table(
	AtomBiosCommandTableView* view) const
{
	const uint8_t* bios = fLease.VbiosBytes();
	const size_t biosSize = fLease.VbiosSize();
	if (bios == nullptr || biosSize == 0)
		return AtomBiosCommandTableStatus::InvalidArgument;
	return FindDcn401TransmitterControlV17Table(bios, biosSize, view);
}


Dp21CapabilityReadStatus
HaikuRdna4Device::ReadDp21Capabilities(uint8_t sourceRates,
	Dp21Capabilities* capabilities) const
{
	DpAuxChannel* channel = AuxChannel();
	if (channel == nullptr)
		return Dp21CapabilityReadStatus::InvalidArgument;
	return amdgpu_rdna4::ReadDp21Capabilities(*channel, sourceRates,
		capabilities);
}


Dcn401AuxRegisterIo*
HaikuRdna4Device::DisplayRegisterIo() const
{
	return IsAuxInitialized() ? fAux.RegisterIo() : nullptr;
}

} // namespace amdgpu_rdna4
