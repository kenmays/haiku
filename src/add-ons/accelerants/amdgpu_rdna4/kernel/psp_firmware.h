/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_FIRMWARE_H
#define AMDGPU_RDNA4_PSP_FIRMWARE_H

#include <cstddef>
#include <cstdint>

namespace amd::rdna4 {

enum class PspFirmwareStatus {
	Ok,
	NullData,
	Truncated,
	FileSizeMismatch,
	InvalidHeaderSize,
	UnsupportedHeaderVersion,
	UnexpectedIpVersion,
	InvalidPayloadRange,
	InvalidDescriptorTable,
	InvalidDescriptorRange,
	InvalidDescriptorIndex,
	InvalidComponentLayout,
	InvalidProvider,
	FirmwareUnavailable,
	UnsupportedFirmwareVariant
};

struct PspFirmwareDescriptor {
	uint32_t firmwareVersion;
	uint32_t offset;
	uint32_t size;
};



struct PspFirmwareComponent {
	const uint8_t* data;
	uint32_t size;
	uint32_t firmwareVersion;
};

enum class PspV14TaComponentIndex : uint8_t {
	Xgmi = 0,
	Ras = 1,
	Hdcp = 2,
	Dtm = 3,
	SecureDisplay = 4
};

constexpr uint32_t kPspV14TaComponentCount = 5;

// PSP TA v2.0 descriptor type values from the upstream ta_fw_type enum.
enum class PspV14TaV2FirmwareType : uint32_t {
	Unknown = 0,
	Asd = 1,
	Xgmi = 2,
	Ras = 3,
	Hdcp = 4,
	Dtm = 5,
	Rap = 6,
	SecureDisplay = 7,
	XgmiAux = 8
};

constexpr uint32_t kPspV14TaV2MaxDescriptors = 25;


enum class PspV14SosFirmwareType : uint32_t {
	Unknown = 0,
	SecureOs = 1,
	SystemDriver = 2,
	KeyDatabase = 3,
	TableOfContents = 4,
	SplTable = 5,
	RlDriver = 6,
	SocDriver = 7,
	InterfaceDriver = 8,
	HardwareAuthDriver = 9,
	RasDriver = 10,
	IpKeyManagerDriver = 11,
	SpdmDriver = 12,
	AuxSystemDriver = 0x100,
	AuxSecureOs = 0x101
};

constexpr uint32_t kPspV14SosMaxDescriptors = 25;

struct PspV14SosComponent {
	PspV14SosFirmwareType type;
	PspFirmwareComponent firmware;
	// Original descriptor index, used to apply PSP v2.1 set selection.
	uint32_t descriptorIndex;
};

// v2.1 packages may contain a second, auxiliary firmware set. The parser
// returns all entries and reports the split index; platform policy chooses
// which set is applicable. v1.x packages report auxiliary index zero.
PspFirmwareStatus ResolvePspV14SosFirmware(const void* data,
	size_t dataSize, PspV14SosComponent* components,
	size_t componentCapacity, size_t* componentCount,
	uint32_t* auxiliaryFirmwareIndex);

struct PspV14TaV2Component {
	PspV14TaV2FirmwareType type;
	PspFirmwareComponent firmware;
};

struct PspV14FirmwareProvider {
	void* context;
	bool (*load)(void* context, const char* path, const uint8_t** data,
		size_t* size, void** token);
	void (*release)(void* context, void* token);
};

struct PspV14FirmwareBundle {
	const uint8_t* sosData;
	size_t sosSize;
	const uint8_t* taData;
	size_t taSize;
	void* sosToken;
	void* taToken;
	void* providerContext;
	void (*release)(void* context, void* token);
	bool acquired;
};

struct PspV14FirmwareNames {
	const char* sos;
	const char* ta;
};

enum class PspV14FirmwareSelectionStatus : uint8_t {
	Ok,
	InvalidArgument,
	UnsupportedIpVersion,
	UnsupportedKickerVariant
};

// Exact PSP firmware selection. Does not fall back between IP revisions or
// standard/kicker variants.
// Acquires and structurally validates a matched SOS/TA pair. The output
// bundle must be zero-initialized and not already acquired. The provider must
// return a non-null token for each successful load; the bundle owns both
// tokens until ReleasePspV14FirmwareBundle() is called. No hardware I/O occurs.
PspFirmwareStatus AcquirePspV14FirmwareBundle(
	const PspV14FirmwareProvider& provider, uint8_t ipMajor,
	uint8_t ipMinor, uint8_t ipRevision, bool kickerFirmware,
	PspV14FirmwareBundle* bundle);
void ReleasePspV14FirmwareBundle(PspV14FirmwareBundle* bundle);

PspV14FirmwareSelectionStatus SelectPspV14FirmwareNames(uint8_t ipMajor,
	uint8_t ipMinor, uint8_t ipRevision, bool kickerFirmware,
	PspV14FirmwareNames* names);

struct PspFirmwareInfo {
	uint32_t fileSize;
	uint32_t firmwareVersion;
	uint16_t headerMajor;
	uint16_t headerMinor;
	uint16_t ipMajor;
	uint16_t ipMinor;
	uint32_t payloadOffset;
	uint32_t payloadSize;
	uint32_t descriptorCount;
};

// Validates the AMD common firmware header and a caller-selected legacy PSP
// descriptor table (12-byte entries: firmware version, offset, size). The
// generic validator bounds offsets against the payload but does not assign
// component-specific base semantics. No hardware or DMA operation is done.
PspFirmwareStatus ValidatePspFirmwareContainer(const void* data,
	size_t dataSize, uint16_t expectedIpMajor, uint16_t expectedIpMinor,
	size_t descriptorTableOffset, uint32_t descriptorCount,
	PspFirmwareInfo* info);

PspFirmwareStatus ValidatePspV14Sos(const void* data, size_t dataSize,
	PspFirmwareInfo* info);
PspFirmwareStatus ValidatePspV14Ta(const void* data, size_t dataSize,
	PspFirmwareInfo* info);
PspFirmwareStatus ValidatePspV14TaV2(const void* data, size_t dataSize,
	PspFirmwareInfo* info);
PspFirmwareStatus ResolvePspV14TaV2Components(const void* data,
	size_t dataSize, PspV14TaV2Component* components,
	size_t componentCapacity, size_t* componentCount);

// PSP v1.0 SOS packages SYS_DRV immediately before SOS. Resolve both ranges
// using the upstream layout; the returned views borrow the original blob.
PspFirmwareStatus ResolvePspV14SosComponents(const void* data,
	size_t dataSize, PspFirmwareComponent* sysDriver,
	PspFirmwareComponent* secureOs);

// Resolves the five legacy TA v1 components using Linux's component-specific
// relationships. Empty optional components are returned as {nullptr, 0}.
PspFirmwareStatus ResolvePspV14TaComponents(const void* data,
	size_t dataSize, PspFirmwareComponent* components,
	size_t componentCapacity);

// Reads validated descriptor metadata without interpreting component-relative
// offsets. PSP SOS and legacy TA v1 use different offset relationships.
PspFirmwareStatus ReadPspFirmwareDescriptor(const void* data,
	size_t dataSize, size_t descriptorTableOffset, uint32_t descriptorCount,
	uint32_t descriptorIndex, PspFirmwareDescriptor* descriptor);

const char* PspFirmwareStatusName(PspFirmwareStatus status);

} // namespace amd::rdna4

#endif
