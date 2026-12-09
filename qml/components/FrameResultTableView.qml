pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

//  当前帧检测结果表格
Item {
    id: root

    property var tableModel: null // 注入
    property var theme: null

    readonly property var columnRatios: [0.30, 0.16, 0.26, 0.14, 0.14]

    function columnAlign(column) {
        return column >= 1 ? Text.AlignRight : Text.AlignLeft;
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 4

        // 帧号 + 目标数
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 30
            radius: 4
            color: root.theme ? root.theme.base : "#2a2a2b"
            border.color: root.theme ? root.theme.border : "#3d3d3d"
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 12

                Label {
                    text: root.tableModel ? "帧号：%1".arg(root.tableModel.currentFrameSeq) : "帧号：—"
                    font.pixelSize: 12
                }
                Label {
                    text: root.tableModel ? "目标数：%1".arg(root.tableModel.objectCount) : "目标数：—"
                    font.pixelSize: 12
                    font.bold: true
                }
                Item {
                    Layout.fillWidth: true
                }
            }
        }

        // 表格
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            HorizontalHeaderView {
                id: headerView
                Layout.fillWidth: true
                syncView: tableView
                clip: true

                delegate: Rectangle {
                    required property string display

                    implicitHeight: 28
                    color: root.theme ? root.theme.panel : "#e8e8e8"
                    border.color: root.theme ? root.theme.border : "#c9c9c9"
                    border.width: 1

                    Text {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        font.bold: true
                        font.pixelSize: 12
                        text: parent.display
                        color: root.theme ? root.theme.text : "#1a1a1a"
                    }
                }
            }

            TableView {
                id: tableView
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: root.tableModel
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                ScrollBar.horizontal: ScrollBar {}

                // 列宽按比例分配可用宽度，窗口缩放时跟着变
                columnWidthProvider: function (column) {
                    var ratio = root.columnRatios[column] !== undefined ? root.columnRatios[column] : 0.2;
                    return Math.max(56, Math.floor(tableView.width * ratio));
                }
                onWidthChanged: forceLayout()

                delegate: Rectangle {
                    required property int row
                    required property int column
                    required property string display

                    implicitHeight: 26
                    // 斑马纹：奇偶行交替，便于横向读数
                    color: (row % 2 === 0)
                        ? (root.theme ? root.theme.base : "#ffffff")
                        : (root.theme ? root.theme.panel : "#f0f0f0")
                    border.color: root.theme ? root.theme.border : "#dddddd"
                    border.width: 1

                    Text {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: root.columnAlign(parent.column)
                        elide: Text.ElideRight
                        font.pixelSize: 12
                        text: parent.display
                        color: root.theme ? root.theme.text : "#1a1a1a"
                    }
                }
            }
        }

        // 空状态提示：无数据时在表格下方显示一行说明
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            visible: !root.tableModel || root.tableModel.objectCount === 0
            text: root.tableModel ? "当前帧无检测目标" : "暂无检测数据"
            color: root.theme ? root.theme.muted : "#7a7a7a"
            font.pixelSize: 12
        }
    }
}
