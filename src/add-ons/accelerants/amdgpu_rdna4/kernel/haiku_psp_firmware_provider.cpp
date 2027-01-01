/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT License.
 *
 * Bounded, read-only PSP firmware loading in kernel context.
 */
#include "haiku_psp_firmware_provider.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>

#include <private/system/syscalls.h>

namespace amdgpu_rdna4 {
namespace {

static const char* const kFirmwareDirectory
	= "/boot/system/data/firmware";
static const size_t kMaximumFirmwareSize = 32 * 1024 * 1024;


static bool
IsTrustedDirectory(int fd)
{
	struct stat st;
	if (_kern_read_stat(fd, NULL, false, &st, sizeof(st)) != B_OK)
		return false;
	return S_ISDIR(st.st_mode) && st.st_uid == 0
		&& (st.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}


static bool
LoadFirmware(void*, const char* relativePath, const uint8_t** data,
	size_t* size, void** token)
{
	if (data == NULL || size == NULL || token == NULL
		|| !IsHaikuPspV14FirmwarePathAllowed(relativePath)) {
		return false;
	}
	*data = NULL;
	*size = 0;
	*token = NULL;

	// Open each directory component separately. O_NOFOLLOW prevents a
	// symlink at the final component of each open; directory ownership and
	// write permissions are checked before descending.
	int firmwareDirectory = _kern_open(-1, kFirmwareDirectory,
		O_RDONLY | O_DIRECTORY | O_NOFOLLOW, 0);
	if (firmwareDirectory < 0)
		return false;
	if (!IsTrustedDirectory(firmwareDirectory)) {
		_kern_close(firmwareDirectory);
		return false;
	}

	int amdDirectory = _kern_open(firmwareDirectory, "amdgpu",
		O_RDONLY | O_DIRECTORY | O_NOFOLLOW, 0);
	_kern_close(firmwareDirectory);
	if (amdDirectory < 0)
		return false;
	if (!IsTrustedDirectory(amdDirectory)) {
		_kern_close(amdDirectory);
		return false;
	}

	const char* leaf = strrchr(relativePath, '/');
	if (leaf == NULL || leaf[1] == '\0') {
		_kern_close(amdDirectory);
		return false;
	}
	++leaf;

	int firmwareFile = _kern_open(amdDirectory, leaf,
		O_RDONLY | O_NOFOLLOW, 0);
	_kern_close(amdDirectory);
	if (firmwareFile < 0)
		return false;

	struct stat st;
	status_t status = _kern_read_stat(firmwareFile, NULL, false, &st,
		sizeof(st));
	if (status != B_OK || !S_ISREG(st.st_mode) || st.st_uid != 0
		|| (st.st_mode & (S_IWGRP | S_IWOTH)) != 0
		|| st.st_size <= 0
		|| static_cast<uint64>(st.st_size) > kMaximumFirmwareSize) {
		_kern_close(firmwareFile);
		return false;
	}

	const size_t firmwareSize = static_cast<size_t>(st.st_size);
	uint8_t* buffer = static_cast<uint8_t*>(malloc(firmwareSize));
	if (buffer == NULL) {
		_kern_close(firmwareFile);
		return false;
	}

	size_t bytesRead = 0;
	while (bytesRead < firmwareSize) {
		ssize_t length = _kern_read(firmwareFile,
			static_cast<off_t>(bytesRead), buffer + bytesRead,
			firmwareSize - bytesRead);
		if (length <= 0
			|| static_cast<size_t>(length) > firmwareSize - bytesRead) {
			free(buffer);
			_kern_close(firmwareFile);
			return false;
		}
		bytesRead += static_cast<size_t>(length);
	}

	// Detect a size change while reading; the caller's parser performs the
	// stronger container-internal declared-size and component-bound checks.
	struct stat afterRead;
	status = _kern_read_stat(firmwareFile, NULL, false, &afterRead,
		sizeof(afterRead));
	_kern_close(firmwareFile);
	if (status != B_OK || afterRead.st_dev != st.st_dev
		|| afterRead.st_ino != st.st_ino || afterRead.st_size != st.st_size) {
		free(buffer);
		return false;
	}

	*data = buffer;
	*size = firmwareSize;
	*token = buffer;
	return true;
}


static void
ReleaseFirmware(void*, void* token)
{
	free(token);
}

} // namespace


bool
IsHaikuPspV14FirmwarePathAllowed(const char* path)
{
	if (path == NULL)
		return false;

	static const char* const kAllowedPaths[] = {
		"amdgpu/psp_14_0_2_sos.bin",
		"amdgpu/psp_14_0_2_ta.bin",
		"amdgpu/psp_14_0_3_sos.bin",
		"amdgpu/psp_14_0_3_ta.bin"
	};
	for (size_t i = 0; i < sizeof(kAllowedPaths) / sizeof(kAllowedPaths[0]);
			++i) {
		if (strcmp(path, kAllowedPaths[i]) == 0)
			return true;
	}
	return false;
}


amd::rdna4::PspV14FirmwareProvider
CreateHaikuPspV14FirmwareProvider()
{
	amd::rdna4::PspV14FirmwareProvider provider = {};
	provider.load = LoadFirmware;
	provider.release = ReleaseFirmware;
	return provider;
}

} // namespace amdgpu_rdna4
