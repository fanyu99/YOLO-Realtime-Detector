#pragma once
#include <QElapsedTimer>
#include <QString>
#include "PerformanceTypes.h"

// 性能监控接口
// loadEnabled / recordStage / recordFrameResult / isStageEnabled	随便调用
// 配置更新、flushSnapshot、snapshotReady信号 仅在监测器所属线程调用
class IPerformanceMonitor {
public:
	virtual ~IPerformanceMonitor() = default;
	virtual bool isEnabled() const noexcept = 0;	  // 返回是否全局启用性能监控器
	// 返回该阶段是否在当前监控级别下允许记录（monitor内部依据级别掩码过滤）
	virtual bool isStageEnabled( PerformanceStage stage ) const noexcept = 0;
	virtual void recordStage( PerformanceStage stage, quint64 nsElapsed ) noexcept = 0;		  // 记录阶段耗时，单位为ns
	// 记录本次会话的预热轮数（会话级，快照中携带）
	virtual void setWarmupIterations( int iterations ) noexcept = 0;
	// 记录一帧的结果与广义端到端耗时(读帧到显示/保存完成的耗时)
	virtual void recordFrameResult( bool success, quint64 frameTotalNs ) noexcept = 0;
	virtual void setConfig(const PerformanceConfig& config) noexcept = 0;
	virtual void setIsRunning ( bool running ) = 0;
	// 暂停/恢复统计：暂停期间不出快照，暂停时长不计入窗口时长
	virtual void setPaused ( bool paused ) = 0;
	// 立即生成并发送一次快照（作业停止前补发最后一个未满统计窗口）
	virtual void flushSnapshot () = 0;
};
