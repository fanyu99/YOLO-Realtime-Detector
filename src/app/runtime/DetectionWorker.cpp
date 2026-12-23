#include "DetectionWorker.h"
#include "ScopedStageTimer.h"
#include "CpuFrameHandle.h"
#include "GpuFrameHandle.h"
#include "DetectionRenderer.h"
#include "DetectionResultSaver.h"
#include <vector>
#include <QElapsedTimer>
#include <opencv2/opencv.hpp>
#include "Logger.h"
#include <span>
#ifdef YOLO_HAVE_CUDA
#include "CudaDevice.h"
#endif

namespace {
	// CPU句柄零拷贝取引用；
	// GPU句柄下载显存帧并转 BGR（失败返回空Mat）
	cv::Mat frameToCvMat ( const FrameHandlePtr& handle ) {
		if (!handle)
			return {};
		if (handle->memoryType () == MemoryType::GPU) {
#ifdef YOLO_HAVE_CUDA
			if (const auto gpu = std::dynamic_pointer_cast<GpuFrameHandle>(handle))
				return gpu->constMat ();
#endif
			return {};
		}
		return toCvMat ( handle );
	}
	bool needCpuPixels ( const DetectionTask& task, const DetectionResultSaver& saver,
		bool overlayNativeOk ) {
		if (!task.shared)
			return saver.active ();
		const DisplaySaveStatus& status = task.shared->display_saveStatus;
		return status.renderBoxes || saver.active ()
			|| (status.needSnapshot && !overlayNativeOk);
	}

}

// fallback机制函数,返回是否触发fallback
bool DetectionWorker::fallbackIf ( const DetectionError& error, bool fatal ) {
	if (fatal) {
		emit detectorFailed ( error );
		return true;
	}
	if (!error.has_error ())
		return false;
	if (error.errorCode == DetectionErrorCode::FallbackRequested) {
		rebuildSession (); // 重建会话并发送信号以及自愈配置
		return true;
	}
	return false;
}

//设置暂停
void DetectionWorker::requestPause () {
	if (m_paused.load ( std::memory_order_acquire ))
		return;
	m_paused.store ( true, std::memory_order_release );
	// 设置session中的暂停状态……
	m_cv.notify_all (); // 通知工作线程检查暂停状态
	m_pauseCv.notify_all ();
}
void DetectionWorker::resume () {
	if (!m_paused.load ( std::memory_order_acquire ))
		return;
	m_paused.store ( false, std::memory_order_release );
	// 恢复session中的暂停状态……
	m_cv.notify_all ();
	m_pauseCv.notify_all ();
}

DetectionWorker::DetectionWorker ( QObject* parent ) : QObject ( parent ) {}

DetectionWorker::~DetectionWorker () {
	stop ();
}

// 设置配置
void DetectionWorker::setConfig ( const DetectorConfig& config ) {
	if (m_running.load ( std::memory_order_acquire )) {
		Logger::instance ()->warning ( QStringLiteral ( "[DetectionWorker]: 工作线程运行中，忽略配置变更" ) );
		return;
	}
	m_config = config;
}

// 启动工作线程
bool DetectionWorker::start () {
	if (m_running.load ( std::memory_order_acquire ))
		return true;							// 已在运行

	if (m_config.model_path.isEmpty ()) {
		Logger::instance ()->error ( QStringLiteral ( "[DetectionWorker]: 未设置检测器配置，无法启动" ) );
		return false;
	}

	m_running.store ( true, std::memory_order_release );
	m_paused.store ( false, std::memory_order_release );

	m_thread = std::unique_ptr<QThread> ( QThread::create ( [ this ] () {
		try {
			work ();
		}
		catch (const std::exception& e) {
			Logger::instance ()->error ( QStringLiteral ( "[DetectionWorker]: 工作线程异常退出: " )
				+ QString::fromUtf8 ( e.what () ) );
			emit detectorFailed ( DetectionError (
				QStringLiteral ( "[DetectionWorker]: 工作线程异常: " ) + QString::fromUtf8 ( e.what () ),
				DetectionErrorCategory::Other, DetectionErrorCode::UnknownError ) );
		}
		catch (...) {
			Logger::instance ()->error ( QStringLiteral ( "[DetectionWorker]: 工作线程发生未知异常" ) );
			emit detectorFailed ( DetectionError (
				QStringLiteral ( "[DetectionWorker]: 工作线程发生未知异常" ),
				DetectionErrorCategory::Other, DetectionErrorCode::UnknownError ) );
		}
		// 线程结束: 复位状态
		m_running.store ( false, std::memory_order_release );
		} ) );
	// 启动线程
	if (m_thread)
		m_thread->start ();

	Logger::instance ()->info ( QStringLiteral ( "[DetectionWorker]: 工作线程已启动" ) );
	return true;
}

// 停止工作线程,会丢弃队列中还没有开始的task
void DetectionWorker::stop () {
	if (!m_thread)
		return;

	std::vector<quint64> dropped;	 // 丢弃的JobId
	m_running.store ( false, std::memory_order_release );
	{
		std::lock_guard<std::mutex> lock ( m_mutex );
		// 丢弃尚未开始的 Task,让 Manager 知道
		while (!m_queue.empty ()) {
			dropped.push_back ( m_queue.front ()->jobId );
			m_queue.pop ();
		}
	}
	m_cv.notify_all ();
	m_pauseCv.notify_all ();

	for (quint64 jobId : dropped)		// 信号在锁外发		
		emit taskCancelled ( jobId );

	// 释放内存
	m_thread->wait ();
	m_thread.reset ();
	m_session.reset ();

	Logger::instance ()->info ( QStringLiteral ( "[DetectionWorker]: 工作线程已停止" ) );
	emit stopped ();
}

// 提交任务
bool DetectionWorker::submit ( std::unique_ptr<DetectionTask> task ) {
	if (!task)
		return false;

	{
		std::lock_guard<std::mutex> lock ( m_mutex );
		if (!m_running.load ( std::memory_order_acquire ))
			return false;
		m_queue.push ( std::move ( task ) );
	}
	m_cv.notify_one ();	  // 通知一个工作线程
	return true;
}

// 在 worker 线程内创建检测会话（预热/警告日志由 Session 内部完成）
// 创建失败时把真实错误写入 m_lastError，供调用方上报
DetectionSession* DetectionWorker::createSession () {
	auto session = std::make_unique<DetectionSession> ( m_config, m_monitor );
	if (!session || !session->isValid ()) {
		// 设置错误
		m_lastError = session ? session->lastError () : DetectionError (
			QStringLiteral ( "[DetectionWorker]: 推理流程创建失败" ),
			DetectionErrorCategory::Detection, DetectionErrorCode::UnknownError );
		return nullptr;
	}
	return session.release ();
}
// 重建会话：fallback 时将配置中的 active_mode 更改为 CPU 后重建；已是 CPU 则不再重建（避免循环）
// 发送fallbackOccurred信号并记录日志,返回是否重建成功
bool DetectionWorker::rebuildSession () {
	Logger::instance ()->warning ( QStringLiteral ( "[DetectionWorker]: 会话/推理流程出现异常，开启 fallback 重建会话" ) );
	// 已是 CPU 不需要重建，上报 detectorFailed
	if (m_config.active_mode.has_value () && m_config.active_mode.value () == FlowMode::CPU) {
		Logger::instance ()->error ( QStringLiteral ( "[DetectionWorker]: 已处于 CPU 模式，放弃 fallback 重建" ) );
		return false;
	}
	// 发送fallbackOccurred信号
	emit fallbackOccurred ( m_session ? m_session->lastError () : DetectionError (
		QStringLiteral ( "[DetectionWorker]: 推理流程创建失败" ),
		DetectionErrorCategory::Detection, DetectionErrorCode::FallbackRequested ) );
	// 发送警告信号
	bool messsageEmpty = m_session ? m_session->lastError ().errorMessage.isEmpty () : true;
	emit detectorWarning ( DetectorWarning ( QStringLiteral ( "Fallback 已触发，当前的GPU模式不可用或异常，正在切换到 CPU 模式，发送者错误信息： " ) + (messsageEmpty ? QStringLiteral ( "无" ) : m_session->lastError ().errorMessage), DetectorWarning::Code::FallbackRequested ) );
	// 释放旧的 Session
	m_session.reset ();
	// 修改配置为 CPU 模式
	m_config.active_mode = FlowMode::CPU;
	// 创建新的 Session（内部按 active_mode=CPU 构建各组件，成功后写回 active_mode）
	m_session.reset ( createSession () );
	// 再次校验是否创建成功
	if (!m_session || !m_session->isValid ()) {
		Logger::instance ()->error ( QStringLiteral ( "[DetectionWorker]: fallback 重建会话失败" ) );
		return false;
	}
	// 同步实际生效的模式
	m_config.active_mode = m_session->currentMode ();
	Logger::instance ()->warning ( QStringLiteral ( "[DetectionWorker]: fallback 重建会话成功，已切换到 CPU 模式" ) );
	return true;
}

// 工作循环
void DetectionWorker::work () {
#ifdef YOLO_HAVE_CUDA
	// GPU模式：初始化进程级CUDA设备（幂等），并将当前线程绑定到该设备
	if (m_config.effectiveMode () == FlowMode::GPU
		&& !CudaDevice::instance ().init ( m_config.device_id )) {
		const DetectionError error = CudaDevice::instance ().lastError ();
		m_lastError = error.has_error () ? error : DetectionError (
			QStringLiteral ( "[DetectionWorker]: CUDA设备初始化失败" ),
			DetectionErrorCategory::CUDA, DetectionErrorCode::FallbackRequested );
		// 设备初始化失败，重建CPU会话
		fallbackIf ( m_lastError );
	}
	else {
		CudaDevice::instance ().use ();  // 使用当前的CUDA设备
	}
#endif
	// 在 worker 线程内创建检测会话：ONNX 会话构造较重,在worker线程进行构造
	m_session.reset ( createSession () );
	if (m_session) {
		//检查会话中产生的警告（预热产生的警告等）
		reportWarnings ();
	}

	// 如果创建失败尝试重建
	if (!m_session || !m_session->isValid ()) {
		// 重建会话，内部进行校验是否为CPU
		if (!rebuildSession ()) {
			// 仍然创建失败：m_lastError 已由 createSession() 填入真实错误，直接上报
			emit detectorFailed ( m_lastError );
			return;
		}
		// 创建成功，发送产生的警告
		reportWarnings ();
	}



	// 创建成功后从会话同步实际生效的模式
	m_config.active_mode = m_session->currentMode ();
	emit started ();
	//  开始工作循环
	while (true) {
		std::unique_ptr<DetectionTask> task;
		{
			std::unique_lock<std::mutex> lock ( m_mutex );
			m_cv.wait ( lock, [ this ] () {
				// 任务队列不为空或者停止时不阻塞
				return !m_running.load ( std::memory_order_acquire ) || (!m_queue.empty () && !m_paused.load ( std::memory_order_acquire ));
				} );
			// 如果停止,直接退出
			if (!m_running.load ( std::memory_order_acquire ))
				break;
			// 取任务
			task = std::move ( m_queue.front () );
			m_queue.pop ();
		}
		// 锁外执行耗时任务
		try {
			this->execute ( *task );
		}
		catch (const std::exception& e) {
			Logger::instance ()->error ( QStringLiteral ( "[DetectionWorker]: 任务执行异常: " )
				+ QString::fromUtf8 ( e.what () ) );
			m_lastError = DetectionError (
				QStringLiteral ( "[DetectionWorker]: 任务执行异常: " ) + QString::fromUtf8 ( e.what () ),
				DetectionErrorCategory::Other, DetectionErrorCode::UnknownError );
			failTaskIfUnfinished ( *task );
		}
		catch (...) {
			Logger::instance ()->error ( QStringLiteral ( "[DetectionWorker]: 任务执行发生未知异常" ) );
			m_lastError = DetectionError (
				QStringLiteral ( "[DetectionWorker]: 任务执行发生未知异常" ),
				DetectionErrorCategory::Other, DetectionErrorCode::UnknownError );
			failTaskIfUnfinished ( *task );
		}
	}
}

// 转发会话中产生的警告
void DetectionWorker::reportWarnings () {
	if (!m_session)
		return;
	for (const auto& war : m_session->warnings ()) {
		if (war.code == DetectorWarning::Code::InputSizeAligned) {
			m_config.input_height = war.toHeight ();
			m_config.input_width = war.toWidth ();
		}
		emit detectorWarning ( war );
	}

}

// 补发失败信号：只在任务还没落到终态时才
void DetectionWorker::failTaskIfUnfinished ( DetectionTask& task ) {
	const TaskSharedPtr shared = task.shared;
	if (!shared)
		return;
	const DetectionTaskStatus st = shared->status.load ( std::memory_order_acquire );
	if (st == DetectionTaskStatus::Completed || st == DetectionTaskStatus::Failed
		|| st == DetectionTaskStatus::Cancelled)
		return;
	// 失败计数由 Manager 在收到 taskFailed 时累加，这里不再自己加
	shared->status.store ( DetectionTaskStatus::Failed, std::memory_order_release );
	emit taskFailed ( task.jobId, m_lastError );
}

// 执行Task
void DetectionWorker::execute ( DetectionTask& task ) {
	const TaskSharedPtr shared = task.shared; // 获取共享信息
	if (!shared)
		return;
	// 如果Job取消,emit取消信号
	if (shared->cancelled ()) {
		emit taskCancelled ( task.jobId );
		return;
	}

	shared->status.store ( DetectionTaskStatus::Running, std::memory_order_release );
	shared->resetCurrentUnit ();			// 清掉上一个 Task 留下的单元进度
	emit taskStarted ( task.jobId );

	bool ok = false;	// 执行是否成功
	if (!m_session) {
		m_lastError = DetectionError ( QStringLiteral ( "[DetectionWorker]: 检测会话未初始化!" ),
			DetectionErrorCategory::Other, DetectionErrorCode::UnknownError );
	}
	// 创建帧源
	task.source = createFrameSource ( task.sourceDescription );
	if (!task.source) {
		m_lastError = DetectionError ( QStringLiteral ( "[DetectionWorker]: 帧源为空!" ),
			DetectionErrorCategory::Other, DetectionErrorCode::UnknownError );
	}
	// 打开帧源
	else if (!task.source->open ()) {
		const bool isImage = (task.source->type () == FrameSourceType::SingleImage);
		m_lastError = DetectionError ( QStringLiteral ( "[DetectionWorker]: " ) + task.source->lastError (),
			isImage ? DetectionErrorCategory::Image : DetectionErrorCategory::Detection,
			isImage ? DetectionErrorCode::InvalidImage : DetectionErrorCode::DetectionFailed );
	}
	else {
		switch (task.source->type ()) {
		case FrameSourceType::SingleImage:
			// 单图GPU模式下由Session层上传显存后走GPU流程，无需在此fallback
			ok = runImage ( task );  break;
		case FrameSourceType::VideoFile:
		case FrameSourceType::Camera:		ok = runStream ( task ); break;
		}
		// 显式地进行关闭帧源
		task.source->close ();
	}

	// 执行结束,更新共享状态并emit信号
	if (shared->cancelled ()) {
		shared->status.store ( DetectionTaskStatus::Cancelled, std::memory_order_release );
		emit taskCancelled ( task.jobId );
	}
	else if (!ok) {		 // 执行失败（失败计数由 Manager 在收到 taskFailed 时累加）
		shared->status.store ( DetectionTaskStatus::Failed, std::memory_order_release );

		emit taskFailed ( task.jobId, m_lastError );
	}
	else {
		shared->status.store ( DetectionTaskStatus::Completed, std::memory_order_release );
		emit taskCompleted ( task.jobId, task.results );
	}
}



// 单张图像
bool DetectionWorker::runImage ( DetectionTask& task ) {
	task.shared->currentUnitTotal.store ( 1, std::memory_order_release );

	// 广义端到端
	QElapsedTimer frameClock;
	frameClock.start ();
	m_frameStartNs = frameClockNs ();	// 全局的时钟从读帧开始计时 ，获取总的流程耗时

	// 开启保存，如果路径为空active返回false,静默跳过，如果开启失败进行警告
	DetectionResultSaver saver;
	const cv::Size size = task.source->frameSize ();
	if (!saver.begin ( task, size.width, size.height, task.source->fps () ) && !saver.lastError ().isEmpty ())
		Logger::instance ()->warning ( QStringLiteral ( "[DetectionWorker]: " ) + saver.lastError () );

	FrameHandlePtr handle;
	DetectionResult result;
	{
		// 端到端（读帧到推理流程结束）计时
		ScopedStageTimer endToEndTimer ( m_monitor, PerformanceStage::end2End );
		{
			// 读帧计时
			ScopedStageTimer readTimer ( m_monitor, PerformanceStage::ReadFrame );
			handle = task.source->getFrame ();
		}
		// 指针为空，出现读取错误
		if (!handle) {
			const QString message = task.source->lastError ().isEmpty ()
				? QStringLiteral ( "无法读取图像帧" )
				: task.source->lastError ();
			m_lastError = DetectionError ( QStringLiteral ( "[DetectionWorker]: " ) + message,
				DetectionErrorCategory::Image, DetectionErrorCode::InvalidImage );
			if (auto* mon = m_monitor)
				mon->recordFrameResult ( false, static_cast<quint64>(frameClock.nsecsElapsed ()) );
			return false;
		}
		// 执行完整的流程：预处理 + 推理 + 后处理
		if (!m_session->runFlow ( handle, result )) {
			m_lastError = result.error;	// 流程失败时错误已回填到 result
			fallbackIf ( m_lastError );
			if (auto* mon = m_monitor)
				mon->recordFrameResult ( false, static_cast<quint64>(frameClock.nsecsElapsed ()) );
			return false;
		}
	}
	result.taskId = task.taskId;
	result.source = task.source->displayName ();	  // 设置展示名称,例如文件路径/摄像头ID等

	finishUnit ( task, handle, result, saver );
	// 广义的端到端（包括渲染和保存时间）
	if (auto* mon = m_monitor)
		mon->recordFrameResult ( true, static_cast<quint64>(frameClock.nsecsElapsed ()) );
	reportSaveResult ( saver );
	return true;
}

// 视频文件 / 摄像头流：逐帧推进
bool DetectionWorker::runStream ( DetectionTask& task ) {
	FrameSource& source = *task.source;

	// 预读总帧数：摄像头返回 0，代表总量未知（UI 显示忙碌）
	task.shared->currentUnitTotal.store ( static_cast<int>(source.totalFrames ()), std::memory_order_release );

	DetectionResultSaver saver;
	const cv::Size size = source.frameSize ();
	if (!saver.begin ( task, size.width, size.height, source.fps () ) && !saver.lastError ().isEmpty ())
		Logger::instance ()->warning ( QStringLiteral ( "[DetectionWorker]: " ) + saver.lastError () );

	FrameHandlePtr handle; // 统一的帧句柄指针
	DetectionResult result;

	// 读失败/流结束都返回空指针，循环退出
	// 如果暂停，阻塞等待恢复
	while (true) {
		// 每次都需要检查是否暂停
		std::unique_lock<std::mutex> lock ( m_pauseMutex );
		m_pauseCv.wait ( lock, [ this ] {
			return !m_paused.load ( std::memory_order_acquire ) || !m_running.load ( std::memory_order_acquire );} );

		if (!m_running.load ( std::memory_order_acquire ))
			break;
		// 逐帧检查取消
		if (task.shared->cancelled ())
			break;								// 取消按正常结束处理，由 execute() 发 taskCancelled

		// 广义端到端：读帧起算，到 finishUnit 完成后随 recordFrameResult 上报
		QElapsedTimer frameClock;
		frameClock.start ();
		m_frameStartNs = frameClockNs ();	// 读帧开始
		// 读帧到完成推理
		{
			ScopedStageTimer endToEndTimer ( m_monitor, PerformanceStage::end2End );
			// 读帧计时
			{
				ScopedStageTimer readTimer ( m_monitor, PerformanceStage::ReadFrame );
				handle = source.getFrame ();
			}
			// 读失败/流结束：跳出循环不计入统计
			if (!handle)
				break;
			if (!m_session->runFlow ( handle, result )) {
				m_lastError = result.error;	// 流程失败时错误已回填到 result
				fallbackIf ( m_lastError );
				if (auto* mon = m_monitor)
					mon->recordFrameResult ( false, static_cast<quint64>(frameClock.nsecsElapsed ()) );
				return false;
			}
		}
		result.taskId = task.taskId;
		result.source = source.displayName ();
		finishUnit ( task, handle, result, saver );
		// 整体的端到端计时
		if (auto* mon = m_monitor)
			mon->recordFrameResult ( true, static_cast<quint64>(frameClock.nsecsElapsed ()) );
	}


	reportSaveResult ( saver );

	return true;
}


//   离线  画检测框和转QImage
//   叠加层  快照投递：互操作可用时 使用GPU 句柄
//   互操作不可用时下载CPU句柄用于上传
cv::Mat DetectionWorker::displayResult ( DetectionTask& task, const FrameHandlePtr& handle,
	const DetectionResult& result, const DetectionResultSaver& saver ) {
	const DisplaySaveStatus& status = task.shared->display_saveStatus;
	cv::Mat matWithBoxes;  // 带检测框的图片
	QImage image;	  // 回看需要的QImage
	cv::Mat cpuMat;	  // 下载的 CPU 像素（回退快照/画框）
	if (needCpuPixels ( task, saver, overlayNativeOk () )) {
		{
			// 计时：拷贝到CPU时间（CPU 句柄时为零拷贝引用，窗口内接近 0）
			ScopedStageTimer copyTimer ( m_monitor, PerformanceStage::Frame2Cpu );
			cpuMat = frameToCvMat ( handle );
		}
		// 如果需要画框 / 保存，那么需要渲染
		if (status.renderBoxes || saver.active ()) {
			// 渲染计时
			{
				ScopedStageTimer renderTimer ( m_monitor, PerformanceStage::RenderImage );
				matWithBoxes = DetectionRenderer::renderMat ( cpuMat, result.boxes, m_config.class_names );
			}
			if (status.needQImage) {
				// 转为QImage的计时
				ScopedStageTimer qimageTimer ( m_monitor, PerformanceStage::ToQImage );
				image = DetectionRenderer::toQImage ( matWithBoxes );
			}
		}
	}
	if (status.needSnapshot) {
		const quint64 seq = ++m_displaySeq;
		FrameHandlePtr snapHandle = handle;
		// GPU数据但是互操作失效，将其下载到CPU后打包
		if (handle->memoryType () == MemoryType::GPU && !overlayNativeOk ()) {
			if (cpuMat.empty ())
				return matWithBoxes;
			snapHandle = std::make_shared<CpuFrameHandle> ( cpuMat, static_cast<int>(seq) );
		}
		// 打包到快照（显示数据准备）
		{
			ScopedStageTimer prepareTimer ( m_monitor, PerformanceStage::DisplayPrepare );
			postOverlaySnapshot ( snapHandle, result.boxes, seq );
		}
	}
	emit taskResult ( task.jobId, result, image );		// 离线显示 / 回看缓冲
	return matWithBoxes;
}

// 把一帧快照投递到邮箱
void DetectionWorker::postOverlaySnapshot ( const FrameHandlePtr& handle, const QVector<Box>& boxes, quint64 seq ) {
	if (!m_mail || !handle)
		return;
	m_mail->post ( std::make_shared<const FrameSnapshot> ( handle, boxes, seq, m_frameStartNs, frameClockNs () ) );
	emit frameSnapshotPosted ();	// 只通知
}

// 一个Task完成：累积结果 + 推送即时结果 + 保存结果 + 上报进度
void DetectionWorker::finishUnit ( DetectionTask& task, const FrameHandlePtr& handle,
	DetectionResult& result, DetectionResultSaver& saver ) {
	// 累计结果(摄像头不累计)
	if (task.accumulateResults)
		task.results.push_back ( result );

	// 获取烧录检测框/检测框后的产物
	const cv::Mat canvas = displayResult ( task, handle, result, saver );  // 在未开启保存/实时模式并不开保存时会返回空

	// 保存产物
	if (saver.active ()) {
		// 保存计时
		ScopedStageTimer saveTimer ( m_monitor, PerformanceStage::Save );
		if (saver.write ( canvas )) {
			task.shared->savedFiles.fetch_add ( 1, std::memory_order_acq_rel );
		}
		else {
			// 写失败只报一次，然后停掉保存，避免逐帧刷屏
			Logger::instance ()->warning ( QStringLiteral ( "[DetectionWorker]: 写入结果失败，已停止保存: " )
				+ saver.lastError () );
			saver.end ();
		}
	}

	// 当前 Task 内部的单元进度（Job 级的 task 计数由 Manager 维护）
	const int done = task.shared->currentUnitDone.fetch_add ( 1, std::memory_order_acq_rel ) + 1;
	const int total = task.shared->currentUnitTotal.load ( std::memory_order_acquire );

	// 百分比变化才上报。摄像头 total 恒为 0，percent 恒为 -1，
	// 只会在第一个单元时上报一次（lastReportedPercent 初值 -2），用来通知上层"任务已开跑"。
	const int percent = total > 0
		? static_cast<int>(static_cast<long long>(done) * 100 / total)
		: -1;
	if (percent != task.lastReportedPercent) {
		task.lastReportedPercent = percent;
		emit taskProgress ( task.jobId, task.taskId, done, total );
	}
}

// 一个 Task 结束后统一上报保存结果（只报一次，避免逐帧刷屏）
void DetectionWorker::reportSaveResult ( const DetectionResultSaver& saver ) {
	if (saver.written () > 0) {
		Logger::instance ()->success ( QStringLiteral ( "[DetectionWorker]: 已保存 %1 个文件到 %2" )
			.arg ( saver.written () ).arg ( saver.dir () ) );
	}
	else if (!saver.lastError ().isEmpty ()) {
		Logger::instance ()->warning ( QStringLiteral ( "[DetectionWorker]: 结果保存失败: " ) + saver.lastError () );
	}
}

// 为任务创建帧源
// 会话不可用时返回nullptr,不记录错误
FrameSourcePtr DetectionWorker::createFrameSource ( const FrameSourceDescription& des ) {
	if (!m_session) {
		return nullptr;
	}
	// 如果是插件帧源创建插件帧源
	if (des.pluginId.has_value ()) {
		if (!des.serial.has_value ())
			return nullptr;
		FrameSourceDeviceInfo info;
		info.serial = des.serial.value ();
		info.triggerMode = des.triggerMode;
		return m_session->createFrameSourceByPlugin ( des.pluginId.value (), info );
	}
	switch (des.type)
	{
	case FrameSourceType::SingleImage:
		return des.filePath.has_value () ? m_session->createImageFrameSource ( des.filePath.value () ) : nullptr;
	case FrameSourceType::VideoFile:
		return des.filePath.has_value () ? m_session->createVideoFrameSource ( des.filePath.value () ) : nullptr;
	case FrameSourceType::Camera:
		return des.nameOrId.has_value () ? m_session->createCameraFrameSource ( des.nameOrId.value (),
			des.formatName.value_or ( QString () ) ) : nullptr;
	default:
		return nullptr;
	}

}
