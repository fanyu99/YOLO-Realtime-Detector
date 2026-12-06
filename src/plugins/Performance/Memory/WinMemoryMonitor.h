#pragma once
#include <QtGlobal>
#include <mutex>
#include <optional>
#include <wrl/client.h>
#include <dxgi1_4.h>
#include "MemoryMonitor.h"
// Windows内存监控插件
class WinMemoryMonitor: public MemoryMonitor {
public:
	~WinMemoryMonitor () override = default;
	void setDeviceId ( int deviceId ) override;
	quint64 getTotalMemory ()const override;
	quint64 getTotalGpuMemory ()const override;
	quint64 getAvailableMemory ()const override;
	quint64 getAvailableGpuMemory ()const override;
	quint64 getProcessMemory ()const override;
	quint64 getProcessGpuMemory ()const override;

private:
	bool ensureGpu ()const;
	int m_deviceId = 0;	// 要监控的CUDA设备号
	mutable std::optional<std::once_flag> m_gpuOnce;   // 设备变化时重置
	mutable Microsoft::WRL::ComPtr<IDXGIAdapter3> m_adapter;
};