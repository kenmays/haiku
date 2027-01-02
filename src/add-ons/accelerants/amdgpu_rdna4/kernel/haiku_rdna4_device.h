/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Top-level PCI lease and DCN401 AUX stack composition.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_RDNA4_DEVICE_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_RDNA4_DEVICE_H

#include "haiku_pci_device.h"
#include "atom_bios_command_table.h"
#include "haiku_aux_device.h"
#include "haiku_hpd_monitor.h"
#include "../display/dp21/dp21_caps_aux.h"
#include "haiku_discovery_registers.h"
#include "haiku_discovery_tmr_reader.h"
#include "discovery_acquire.h"
#include "psp_platform.h"
#include "psp_firmware.h"
#include "psp_firmware_handoff.h"
#include "psp_device_memory.h"
#include "psp_boot_firmware.h"
#include "psp_dma_staging.h"
#include "psp_bootloader.h"

namespace amdgpu_rdna4 {

class HaikuTmrReservationOps;
class HaikuDcn401VramReservationOps;
class HaikuDcn401VramAccess;
class HaikuPspVramMemoryProvider;
class HaikuPspMailboxTransport;

class HaikuRdna4Device {
public:
	HaikuRdna4Device();

	// Owners must call Shutdown() and keep this object alive if it fails.
	// Destruction is permitted only after Shutdown() succeeds and
	// HasPendingCleanup() is false; otherwise the destructor fail-stops.
	~HaikuRdna4Device();

	status_t AcquirePci(pci_module_info* pci, const pci_info& info,
		const Dcn401RegisterBar& registerBar);
	Dcn401DiscoveryRegisterStatus ReadTmrSnapshot(bool isVirtualFunction,
		Dcn401DiscoveryTmrSnapshot* snapshot);
	Dcn401DiscoveryRegisterStatus ApplyTmrSnapshot(
		const Dcn401DiscoveryTmrSnapshot& snapshot,
		DiscoveryTmrInputs* inputs);
	status_t InitializeTmrReader(HaikuTmrReservationOps* reservationOps);
	HaikuDiscoveryTmrReader* TmrReader() const;
	status_t AcquireDiscoveryTable(bool isVirtualFunction,
		bool hasAcpiTmr,
		uint64_t acpiTmrBase, uint64_t acpiTmrSize,
		HaikuTmrReservationOps* reservationOps, uint8_t* buffer,
		size_t bufferCapacity, IpDiscoveryInfo* info);
	bool HasDiscoveryTable() const;
	// Read-only PSP mailbox diagnostics after IP Discovery has been acquired.
	// This never writes a PSP command or starts firmware.
	// Acquires a matched, structurally validated PSP firmware pair from an
	// injected provider. Provider context and callback code must remain valid
	// until Shutdown() releases the bundle. No PSP command is issued.
	status_t AcquirePspFirmwareFromSystem(const IpDiscoveryInfo& info,
		uint8_t dieId, uint8_t mp0Instance);
	status_t AcquirePspFirmware(const amd::rdna4::PspV14FirmwareProvider& provider,
		const IpDiscoveryInfo& info, uint8_t dieId, uint8_t mp0Instance,
		bool kickerFirmware);
	// Copies an already kernel-owned handoff view into device-owned storage.
	// The caller must hold the probe-device staging lock while the view is live.
	// Firmware is revalidated and the asserted kicker variant is checked for
	// support on the discovered MP0 IP revision. The handoff has no filename
	// or signed variant binding, so this does not prove blob identity or
	// authenticity. No PSP command or hardware activation occurs.
	status_t AdoptStagedPspFirmware(
		const amd::rdna4::PspFirmwareHandoffView& view,
		const IpDiscoveryInfo& info, uint8_t dieId, uint8_t mp0Instance);
	const amd::rdna4::PspV14FirmwareBundle* PspFirmwareBundle() const;
	// Uses the same VRAM allocator/TMR reservation object passed to
	// AcquireDiscoveryTable(). The provider must be queried before use and
	// all allocated memory must be released before Shutdown().
	status_t InitializePspVramMemoryProvider(const IpDiscoveryInfo& info,
		uint8_t dieId, uint8_t mmhubInstance,
		HaikuDcn401VramReservationOps* reservationOps);
	status_t GetPspVramMemoryProvider(
		amd::rdna4::PspV14MemoryProvider* provider) const;
	// Creates the writable MP0 mailbox transport only after IP Discovery has
	// resolved the exact MP0 instance. PSP boot remains an explicit caller action.
	status_t InitializePspMailboxTransport(const IpDiscoveryInfo& info,
		uint8_t dieId, uint8_t mp0Instance);
	status_t InitializePspDmaStagingBuffer(pci_module_info* pci);
	status_t GetPspDmaStagingBusAddress(uint64_t* address) const;
	status_t BuildPspBootFirmware(amd::rdna4::PspV14SosFirmwareSet firmwareSet,
		amd::rdna4::PspV14BootFirmware* firmware) const;
	// Builds callbacks against platform context owned by this device. The
	// returned ops remain valid only until Shutdown() begins.
	status_t BuildPspBootloaderOps(
		amd::rdna4::PspV14BootloaderOps* ops);
	// Executes the bootloader through the device-owned callback context and
	// latches uncertain/partial boots. A latched recovery state blocks teardown
	// because no verified PSP reset/quiescence handshake is implemented yet.
	amd::rdna4::PspV14BootStatus RunPspBootloader(
		amd::rdna4::PspV14SosFirmwareSet firmwareSet, uint32_t timeoutMs);
	bool PspRecoveryRequired() const;
	status_t ReadPspKmRingSnapshot(const IpDiscoveryInfo& info,
		uint8_t dieId, uint8_t mp0Instance,
		amd::rdna4::PspV14KmRingMailboxSnapshot* snapshot);
	status_t ReadPspMailboxSnapshot(const IpDiscoveryInfo& info,
		uint8_t dieId, uint8_t mp0Instance,
		amd::rdna4::PspV14MailboxSnapshot* snapshot);
	status_t InitializeAuxFromDiscovery(const IpDiscoveryInfo& info,
		uint8_t dieId, uint8_t displayIpInstance, uint8_t auxInstance);
	status_t InitializeHpdMonitor();
	Dcn401HpdIrqStatus PollHpd(uint8_t hpdSource, bool* changed,
		bool* connected);
	status_t InitializeAux(uint8_t auxInstance);
	status_t InitializeAux(uint8_t auxInstance,
		const uint32_t* dcnRegOffsets, size_t offsetCount);
	status_t Initialize(pci_module_info* pci, const pci_info& info,
		const Dcn401RegisterBar& registerBar, uint8_t auxInstance);
	status_t Initialize(pci_module_info* pci, const pci_info& info,
		const Dcn401RegisterBar& registerBar, uint8_t auxInstance,
		const uint32_t* dcnRegOffsets, size_t offsetCount);
	// A failed shutdown leaves the corresponding ownership state intact.
	// Retry Shutdown() before destroying this object or releasing callback
	// and PCI module dependencies.
	status_t Shutdown();

	bool IsPciReserved() const;
	bool IsPciAcquired() const;
	// True while any child, discovery, or PCI resource still needs teardown.
	bool HasPendingCleanup() const;
	volatile uint8_t* MmioBase() const;
	size_t MmioSize() const;
	bool IsAuxInitialized() const;
	bool IsInitialized() const;
	DpAuxChannel* AuxChannel() const;
	status_t MapVbiosRom();
	const uint8_t* VbiosData() const;
	size_t VbiosSize() const;
	AtomBiosCommandTableStatus FindTransmitterControlV17Table(
		AtomBiosCommandTableView* view) const;
	// Borrowed MMIO register interface; valid only while AUX is initialized.
	Dcn401AuxRegisterIo* DisplayRegisterIo() const;
	Dp21CapabilityReadStatus ReadDp21Capabilities(uint8_t sourceRates,
		Dp21Capabilities* capabilities) const;

private:
	HaikuRdna4Device(const HaikuRdna4Device&);
	HaikuRdna4Device& operator=(const HaikuRdna4Device&);

	HaikuDcn401DeviceLease fLease;
	HaikuDcn401DiscoveryRegisters fDiscoveryRegisters;
	HaikuDiscoveryTmrReader* fTmrReader;
	HaikuDcn401AuxDevice fAux;
	HaikuDcn401HpdMonitor* fHpdMonitor;
	Dcn401RegisterBar fRegisterBar;
	AcquiredIpDiscovery fAcquiredDiscovery;
	// The reservation callback object must outlive this device while a TMR
	// reservation is retained.
	HaikuTmrReservationOps* fTmrReservationOps;
	amd::rdna4::PspV14FirmwareBundle fPspFirmwareBundle;
	amd::rdna4::PspDmaStagingBuffer fPspDmaStagingBuffer;
	bool fPspDmaStagingBufferInitialized;
	HaikuDcn401VramAccess* fVramAccess;
	HaikuPspVramMemoryProvider* fPspVramMemoryProvider;
	HaikuPspMailboxTransport* fPspMailboxTransport;
	amd::rdna4::PspV14PlatformContext fPspPlatformContext;
	amd::rdna4::PspV14BootloaderOps fPspBootloaderOps;
	bool fPspBootloaderOpsInitialized;
	bool fPspRecoveryRequired;
	bool fPspBootCompleted;
	bool fHasDiscoveryTable;
};

} // namespace amdgpu_rdna4

#endif
