/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Haiku-owned DCN401 HPD polling monitor.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_HPD_MONITOR_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_HPD_MONITOR_H

#include "dcn401_hpd_irq.h"

namespace amdgpu_rdna4 {

class HaikuDcn401HpdMonitor {
public:
	HaikuDcn401HpdMonitor();
	~HaikuDcn401HpdMonitor();

	bool Initialize(Dcn401AuxRegisterIo* registerIo);
	bool Shutdown();
	bool IsInitialized() const;
	Dcn401HpdIrqStatus Poll(uint8_t hpdSource, bool* changed,
		bool* connected);
	void Reset();

private:
	HaikuDcn401HpdMonitor(const HaikuDcn401HpdMonitor&);
	HaikuDcn401HpdMonitor& operator=(const HaikuDcn401HpdMonitor&);

	Dcn401HpdInterruptController* fControllers[4];
	Dcn401HpdPollingService* fPollers[4];
	bool fInitialized;
};

} // namespace amdgpu_rdna4

#endif
