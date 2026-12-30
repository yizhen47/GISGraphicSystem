import QtQuick
import QtQuick.Layouts
import QSkin.Foundation 1.0
import QSkin.Contracts 1.0
import GISGraphicSystem

QSkinDialog {
    id: dialog
    required property var view
    property int layerId: -1
    property int geometryType: 0
    property color sample: "#2964d9"
    readonly property int defaultSize: [2, 3, 8][geometryType]
    readonly property var settings: ({
        color: uniform.checked ? picker.hex : "", size: sizeSlider.value === defaultSize ? 0 : sizeSlider.value,
        pattern: pattern.currentIndex, opacity: 100 - transparency.value, fill: fill.value,
        labels: labels.checked, fontSize: fontSlider.value
    })
    title: view.layerName(layerId) + " · 符号与标注"
    panelWidth: Math.min(420, view.Window.width - 20)
    function showLayer(index, ink) {
        layerId = index
        geometryType = view.layerGeometry(index)
        sample = ink
        load(view.layerStyle(index))
        open()
    }
    function load(style) {
        uniform.checked = !!style.color
        picker.value = style.color || sample
        pattern.currentIndex = style.pattern ?? 0
        sizeSlider.value = style.size || defaultSize
        transparency.value = 100 - (style.opacity ?? 100)
        fill.value = style.fill ?? 25
        labels.checked = style.labels ?? false
        fontSlider.value = style.fontSize ?? 13
        errorText.text = ""
    }
    QSkinScrollArea {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(form.implicitHeight + 6, Math.max(100, dialog.view.Window.height - 184))
        contentHeight: form.implicitHeight
        ColumnLayout {
            id: form
            width: parent.width - 10
            spacing: Theme.space.md
            Rectangle {
                Layout.fillWidth: true; implicitHeight: 76; radius: Theme.radius.md
                color: Theme.color.bgSubtle; border.color: Theme.color.border
                GISSymbolPreview {
                    anchors.left: parent.left; anchors.leftMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    width: 92; height: 48; geometryType: dialog.geometryType; symbol: dialog.settings; sourceColor: dialog.sample
                }
                Text {
                    anchors.left: parent.left; anchors.leftMargin: 124; anchors.verticalCenter: parent.verticalCenter
                    text: labels.checked ? ["示例地块", "示例道路", "测量点"][dialog.geometryType] : "符号预览"
                    font.family: Theme.font.family; font.pixelSize: labels.checked ? fontSlider.value : 13
                    font.weight: Font.Medium; color: labels.checked ? "#152a3d" : Theme.color.fgMuted
                }
            }
            GridLayout {
                Layout.fillWidth: true; columns: 3; columnSpacing: 10; rowSpacing: 10
                QSkinLabel { text: "颜色" }
                QSkinCheckBox { id: uniform; text: "图层统一色"; Layout.fillWidth: true }
                QSkinColorPicker {
                    id: picker; enabled: uniform.checked; showText: false
                    presets: ["#c45c39", "#d68b22", "#359577", "#088da5", "#2266c4", "#6755a4", "#912f62", "#334952"].map(hex => ({hex: hex}))
                }
                QSkinLabel { text: dialog.geometryType === 2 ? "点形" : "线型" }
                QSkinSelect {
                    id: pattern; Layout.fillWidth: true; Layout.columnSpan: 2; currentIndex: 0
                    model: dialog.geometryType === 2 ? ["圆形", "方形", "菱形"] : ["实线", "虚线", "点线"]
                }
                QSkinLabel { text: dialog.geometryType === 2 ? "半径" : dialog.geometryType === 1 ? "线宽" : "边界宽" }
                QSkinSlider { id: sizeSlider; Layout.fillWidth: true; Layout.minimumWidth: 60; from: 1; to: dialog.geometryType === 2 ? 18 : 10; stepSize: 1 }
                Caption { text: sizeSlider.value + " px"; Layout.preferredWidth: 44 }
                QSkinLabel { text: "透明度" }
                QSkinSlider { id: transparency; Layout.fillWidth: true; Layout.minimumWidth: 60; stepSize: 1 }
                Caption { text: transparency.value + "%" }
                QSkinLabel { visible: dialog.geometryType === 0; text: "填充强度" }
                QSkinSlider { visible: dialog.geometryType === 0; id: fill; Layout.fillWidth: true; Layout.minimumWidth: 60; stepSize: 1 }
                Caption { visible: dialog.geometryType === 0; text: fill.value + "%" }
                QSkinCheckBox { id: labels; text: "按要素名称标注"; Layout.columnSpan: 3 }
                QSkinLabel { text: "标注字号"; enabled: labels.checked }
                QSkinSlider { id: fontSlider; enabled: labels.checked; Layout.fillWidth: true; Layout.minimumWidth: 60; from: 10; to: 24; stepSize: 1 }
                Caption { text: fontSlider.value + " px" }
            }
            Caption { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "仅改变地图显示，不改写要素颜色。样式随工程保存。" }
            Caption { id: errorText; visible: text.length > 0; tone: "danger" }
        }
    }
    footer: RowLayout {
        Layout.fillWidth: true
        QSkinButton { size: "sm"; text: "恢复默认"; onClicked: dialog.load({}) }
        Item { Layout.fillWidth: true }
        QSkinButton { size: "sm"; text: "取消"; onClicked: dialog.close() }
        QSkinButton {
            size: "sm"; text: "应用"; variant: "primary"
            onClicked: {
                if (dialog.view.applyStyle(dialog.layerId, dialog.settings)) dialog.close()
                else errorText.text = "请检查颜色与符号参数。"
            }
        }
    }
}
