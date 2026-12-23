pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia

// main显示主区
ColumnLayout {
    id: mainRoot

    // 对外接口
    property var theme: null
    property var app: null
    property var perfWindow: null

    //  界面状态
    property string selectedFileName: ""		// 已选文件名(仅显示)
    property url selectedFileUrl: ""			// 已选文件 url(供视频预览)
    property bool videoMode: false				// 当前选择模式：false=图片, true=视频
    property bool logVisible: true				// 日志面板

    signal configRequested
    signal ffmpegDeviceRequested
    signal hikCameraRequested
    signal perfRequested

    spacing: 0

    //  左列：工具栏 + 显示区 + 日志
    ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 0

        //  工具栏
        ToolBar {
            Layout.fillWidth: true
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 8

                // 文件选择按钮(弹出菜单选择图片 / 视频)
                Button {
                    id: fileSelectBtn
                    text: "选择文件  ▾"
                    enabled: !mainRoot.app.busy
                    onClicked: fileMenu.open()
                }
                // 已选文件名
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 120
                    elide: Text.ElideMiddle
                    text: mainRoot.selectedFileName.length > 0 ? "已选文件：" + mainRoot.selectedFileName : "未选择文件"
                    opacity: mainRoot.selectedFileName.length > 0 ? 1.0 : 0.55
                }

                // 摄像头检测(先弹对话框选设备
                Button {
                    id: deviceBtn
                    text: "摄像头检测"
                    enabled: !mainRoot.app.busy
                    onClicked: mainRoot.ffmpegDeviceRequested()
                }

                // 海康工业相机检测
                Button {
                    text: "海康相机检测"
                    enabled: !mainRoot.app.busy && mainRoot.app.PluginExists("Hik") // 海康插件存在且已经加载了才显示
                    onClicked: mainRoot.hikCameraRequested()
                }

                // 批量检测
                Button {
                    text: "批量检测"
                    enabled: !mainRoot.app.busy
                    onClicked: batchDialog.open()
                }

                // 修改配置(弹出模态配置对话框)
                Button {
                    text: "修改检测配置"
                    highlighted: true
                    enabled: !mainRoot.app.busy
                    onClicked: mainRoot.configRequested()
                }

                // 性能监控页(非模态窗口)
                Button {
                    text: "性能监控"
                    highlighted: true
                    onClicked: {
                        mainRoot.logVisible = false; // 打开后关闭日志
                        mainRoot.perfRequested();
                    }
                }
                Item {
                    Layout.rightMargin: 8
                }
            }

            // 文件选择菜单
            Menu {
                id: fileMenu
                parent: fileSelectBtn
                y: fileSelectBtn.height
                MenuItem {
                    text: "选择图片…"
                    onTriggered: {
                        mainRoot.videoMode = false;
                        fileDialog.open();
                    }
                }
                MenuItem {
                    text: "选择视频…"
                    onTriggered: {
                        mainRoot.videoMode = true;
                        fileDialog.open();
                    }
                }
            }
        }

        //  显示区 + 日志区
        SplitView {
            id: splitView
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Vertical

            //  检测结果显示区
            Frame {
                SplitView.fillHeight: true
                SplitView.minimumHeight: 220
                padding: 8

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Item {
                            Layout.leftMargin: 3
                        }

                        Label {
                            text: "检测结果显示"
                            font.bold: true
                            font.pixelSize: 15
                        }

                        Label {
                            elide: Text.ElideNone
                            text: (mainRoot.perfWindow && mainRoot.perfWindow.isSummary && mainRoot.perfWindow.hasData ? "汇总 · " : "") + "整体帧率：%1".arg(mainRoot.perfWindow && mainRoot.perfWindow.displaySnapshot ? Number(mainRoot.perfWindow.displaySnapshot.overall.overallFPS).toFixed(1) : "0.0")
                            font.bold: true
                            visible: mainRoot.perfWindow && mainRoot.perfWindow.perf ? mainRoot.perfWindow.perf.levelIndex > 0 : false
                            color: "#d8249e13"
                            wrapMode: Text.WordWrap
                        }
                        Label {
                            elide: Text.ElideNone
                            visible: mainRoot.perfWindow && mainRoot.perfWindow.perf ? mainRoot.perfWindow.perf.levelIndex > 0 : false
                            text: "端到端耗时：%1".arg(mainRoot.perfWindow && mainRoot.perfWindow.displaySnapshot ? Number(mainRoot.perfWindow.displaySnapshot.overall.broadEndToEndMs).toFixed(1) + "ms" : "无效")
                            color: "#d8249e13"
                            font.bold: true
                            wrapMode: Text.WordWrap
                        }

                        // 进度条
                        ThemedProgressBar {
                            Layout.fillWidth: true
                            Layout.leftMargin: 12
                            value: mainRoot.app.progress
                            indeterminate: mainRoot.app.progressIndeterminate
                            visible: mainRoot.app.busy
                            theme: mainRoot.theme
                        }

                        //  结果回看
                        Label {
                            text: mainRoot.app.resultInfo
                            opacity: 0.6
                            font.pixelSize: 12
                            visible: detectionImage.visible
                        }

                        Button {
                            text: "上一个"
                            enabled: mainRoot.app.resultCount > 0 && (!mainRoot.app.reviewing || mainRoot.app.resultIndex > 0)
                            onClicked: mainRoot.app.prevResult()
                            visible: detectionImage.visible
                        }

                        Button {
                            text: "下一个"
                            enabled: mainRoot.app.resultCount > 0 && (!mainRoot.app.reviewing || mainRoot.app.resultIndex < mainRoot.app.resultCount - 1)
                            onClicked: mainRoot.app.nextResult()
                            visible: detectionImage.visible
                        }

                        Button {
                            text: "回到实时"
                            visible: mainRoot.app.reviewing && mainRoot.app.busy
                            onClicked: mainRoot.app.followLatest()
                        }
                        Item {
                            Layout.rightMargin: 3
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        color: mainRoot.theme.base
                        border.color: mainRoot.theme.border
                        border.width: 1
                        radius: 4
                        clip: true

                        // 画面区 + 结果表格
                        RowLayout {
                            anchors.fill: parent
                            spacing: 0

                            SplitView {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                orientation: Qt.Horizontal

                                // 视频画面区
                                Item {
                                    id: videoArea
                                    SplitView.fillWidth: true
                                    clip: true

                                    // 检测结果画面
                                    Image {
                                        id: detectionImage
                                        anchors.fill: parent
                                        anchors.margins: 4
                                        fillMode: Image.PreserveAspectFit
                                        cache: false
                                        asynchronous: false
                                        visible: mainRoot.app.frameRevision > 0 && !detectionOverlay.active
                                        source: visible ? mainRoot.app.frameSource : ""
                                    }

                                    // 实时叠加层
                                    DetectionOverlayItem {
                                        id: detectionOverlay
                                        anchors.fill: parent
                                        anchors.margins: 4
                                        readonly property bool active: frameReady && !mainRoot.app.reviewing
                                        visible: active
                                    }

                                    // 尚未开始检测时的图片预览
                                    Image {
                                        id: resultImage
                                        anchors.fill: parent
                                        anchors.margins: 4
                                        fillMode: Image.PreserveAspectFit
                                        cache: false
                                        asynchronous: true
                                        visible: !mainRoot.videoMode && mainRoot.app.frameRevision === 0 && !detectionOverlay.active
                                    }

                                    // 尚未开始检测时的视频预览
                                    VideoOutput {
                                        id: videoOutput
                                        anchors.fill: parent
                                        anchors.margins: 4
                                        fillMode: VideoOutput.PreserveAspectFit
                                        visible: mainRoot.videoMode && mainRoot.app.frameRevision === 0 && !detectionOverlay.active
                                    }

                                    // 占位提示
                                    Label {
                                        anchors.centerIn: parent
                                        horizontalAlignment: Text.AlignHCenter
                                        text: "尚无检测结果\n请选择图片 / 视频，或启动摄像头检测"
                                        color: mainRoot.theme.muted
                                        visible: mainRoot.selectedFileName.length === 0 && mainRoot.app.frameRevision === 0 && !detectionOverlay.active
                                    }
                                }

                                // 检测结果表格
                                FrameResultTableView {
                                    id: frameResultTableView
                                    SplitView.fillHeight: true
                                    SplitView.preferredWidth: 400
                                    visible: mainRoot.app.tableVisible
                                    theme: mainRoot.theme
                                    tableModel: mainRoot.app.frameResultModel
                                }
                            }

                            // 表格显隐按钮
                            Button {
                                id: showTableBtn
                                text: mainRoot.app.tableVisible ? "隐\n藏\n检\n测\n结\n果\n" : "显\n示\n检\n测\n结\n果\n"
                                font.bold: true
                                Layout.fillHeight: true
                                Layout.preferredWidth: 30
                                topPadding: 0
                                bottomPadding: 0
                                leftPadding: 0
                                rightPadding: 0
                                highlighted: true
                                onClicked: mainRoot.app.tableVisible = !mainRoot.app.tableVisible
                            }
                        }
                    }
                }
            }

            //  日志
            LogView {
                id: logView
                theme: mainRoot.theme
                SplitView.preferredHeight: 190
                SplitView.minimumHeight: 90
                // 打开性能窗口关闭
                visible: mainRoot.logVisible && (!mainRoot.perfWindow || !mainRoot.perfWindow.visible)
                onCloseRequested: mainRoot.logVisible = false
            }
            Button {
                id: openLogBtn
                text: "打开日志"
                visible: !mainRoot.logVisible && (!mainRoot.perfWindow || !mainRoot.perfWindow.visible)
                onClicked: mainRoot.logVisible = true
            }
        }

        // 视频播放器
        MediaPlayer {
            id: mediaPlayer
            loops: MediaPlayer.Infinite
            source: mainRoot.selectedFileUrl
            videoOutput: videoOutput
            onErrorOccurred: function (error, errorString) {
                Logger.warning("[UI]: 视频播放失败: " + errorString);
            }
        }

        // 检测开始后暂停原始视频预览
        Connections {
            target: mainRoot.app
            function onBusyChanged() {
                if (mainRoot.app.busy && mainRoot.videoMode)
                    mediaPlayer.pause();
            }
        }

        //  文件选择对话框
        MediaFileDialog {
            id: fileDialog
            category: mainRoot.videoMode ? "video" : "image"
            onAccepted: {
                mainRoot.selectedFileName = fileDialog.selectedFileName;
                mainRoot.app.setFilePath(fileDialog.selectedFile);
                if (mainRoot.videoMode) {
                    mainRoot.selectedFileUrl = fileDialog.selectedFile;
                    mediaPlayer.play();
                } else {
                    mainRoot.selectedFileUrl = "";
                    resultImage.source = fileDialog.selectedFile;
                }
                Logger.info("[UI]: 已选择" + (mainRoot.videoMode ? "视频" : "图片") + "：" + mainRoot.selectedFileName);
            }
            onRejected: Logger.info("[UI]: 已取消选择文件")
        }

        // 批量检测
        MediaFileDialog {
            id: batchDialog
            category: "av"
            multiSelect: true
            dialogTitle: "选择要批量检测的文件（可多选）"
            onAccepted: {
                if (batchDialog.selectedFiles.length === 0)
                    return;
                Logger.info("[UI]: 提交批量检测，文件数：" + batchDialog.selectedFiles.length);
                mainRoot.app.submitBatch(batchDialog.selectedFiles);
            }
            onRejected: Logger.info("[UI]: 已取消批量选择")
        }
    }
}