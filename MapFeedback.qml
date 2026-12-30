import QtQuick
import QtQuick.Layouts
import QSkin.Foundation 1.0

// 画布上的临时提示均不接收鼠标事件，标记中心就是提交的地理位置。
Item {
    id: overlay
    required property var view
    readonly property var values: view.measurement
    readonly property bool area: view.tool === "测面"
    readonly property color teal: "#00796b"
    function lengthText(m) {
        return m >= 1000 ? (m / 1000).toFixed(3) + " km" : m.toFixed(m > 0 && m < 0.1 ? 4 : 2) + " m"
    }
    function areaText(m2) {
        return m2 >= 1000000 ? (m2 / 1000000).toFixed(4) + " km²" : m2.toFixed(m2 > 0 && m2 < 0.1 ? 4 : 2) + " m²"
    }
    Rectangle {
        id: readout
        visible: overlay.view.measuring
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 12
        width: Math.min(parent.width - 24, Math.max(196, labels.implicitWidth + 32))
        height: labels.implicitHeight + 20
        radius: 6
        color: "#f5ffffff"
        border.color: "#a7d8cf"
        Rectangle { width: 4; x: 1; radius: 2; height: parent.height - 16; y: 8; color: overlay.teal }
        ColumnLayout {
            id: labels
            x: 16; y: 10; width: parent.width - 28
            spacing: 3
            RowLayout {
                Layout.fillWidth: true
                Text { text: overlay.area ? "面积量测" : "距离量测"; color: overlay.teal; font.bold: true; font.pixelSize: 13 }
                Item { Layout.fillWidth: true }
                Text {
                    text: overlay.values.finished ? "已完成" : overlay.view.vertexCount ? "量测中" : "待起笔"
                    color: Theme.color.fgSecondary; font.pixelSize: 12
                }
            }
            Text {
                text: overlay.area ? overlay.areaText(overlay.values.area ?? 0) : overlay.lengthText(overlay.values.length ?? 0)
                color: Theme.color.fg; font.bold: true; font.pixelSize: 21
                Layout.fillWidth: true; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 12
            }
            Text {
                text: overlay.area ? "周长   " + overlay.lengthText(overlay.values.length ?? 0)
                     : (overlay.values.finished ? "末段   " : "当前段   ") + overlay.lengthText(overlay.values.segment ?? 0)
                color: Theme.color.fgSecondary; font.pixelSize: 13
            }
        }
    }
    Item {
        id: snap
        x: overlay.view.snapScreen.x; y: overlay.view.snapScreen.y
        visible: overlay.view.snapLabel !== ""
        Rectangle {
            width: 18; height: 18; anchors.centerIn: parent
            color: "transparent"; border.width: 4; border.color: "white"
            rotation: overlay.view.snapLabel.startsWith("边") ? 45 : 0
            Rectangle { anchors.fill: parent; anchors.margins: 1; color: "transparent"; border.width: 2; border.color: "#aa1479" }
        }
        Rectangle {
            x: snap.x + width + 20 > overlay.width ? -width - 15 : 15
            y: snap.y < height + 20 ? 16 : -height - 15
            color: "#861364"; radius: 4; width: hint.implicitWidth + 18; height: 26
            Text { id: hint; anchors.centerIn: parent; color: "white"; font.pixelSize: 13; text: overlay.view.snapLabel }
        }
    }
}
