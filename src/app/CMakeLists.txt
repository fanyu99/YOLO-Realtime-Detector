# -----------------------------------------------------------------------------
# app 层：程序运行流程 + 程序运行组件
# -----------------------------------------------------------------------------
set(YOLO_APP_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/runtime")
set(YOLO_APP_COMPONENTS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/components")
set(YOLO_APP_QML_MODELS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/qml_models")
qt_add_library(DetectionRuntime STATIC
    # runtime/
    runtime/DetectionWorker.h
    runtime/DetectionWorker.cpp
    runtime/DetectionSession.h
    runtime/DetectionSession.cpp
    runtime/PluginManager.h
    runtime/PluginManager.cpp
    # components/
    components/ClassPalette.h
    components/ClassColorItem.h
    components/DetectionRenderer.h
    components/DetectionRenderer.cpp
    components/DetectionResultSaver.h
    components/DetectionResultSaver.cpp
    # configs/
    configs/AppConfig.h
    configs/AppConfigLoader.h
    configs/AppConfigWriter.h
    configs/AppConfigWriter.cpp
    # 性能监控
    components/PerformanceMonitor.h
    components/PerformanceMonitor.cpp
    # 后端的QMLTableModel
    qml_models/FrameResultTableModel.h
    qml_models/FrameResultTableModel.cpp
)

target_include_directories(DetectionRuntime PUBLIC
    "${YOLO_APP_RUNTIME_DIR}"
    "${YOLO_APP_COMPONENTS_DIR}"
    "${YOLO_APP_QML_MODELS_DIR}"
)
# 已经添加到了QMLSOURCE，跳过AUTOMOC
set_source_files_properties(configs/AppConfig.h PROPERTIES
    SKIP_AUTOMOC ON
    SKIP_AUTOGEN ON)

target_link_libraries(DetectionRuntime PUBLIC
    yolo_core
    Qt::Core
    Qt::Gui
    Qt::Quick
)
