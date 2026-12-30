import QtQuick
import QtQuick.Layouts
import QSkin.Foundation 1.0
import QSkin.Contracts 1.0

QSkinDialog {
    id: editor
    required property var view
    title: "要素属性"
    panelWidth: Math.min(390, view.Window.width - 20)

    function edit() {
        if (!view.hasSelection) return
        const f = view.selection
        numberField.text = String(f.id)
        nameField.text = f.name
        colorField.text = f.color
        lonField.text = f.lon.toFixed(9)
        latField.text = f.lat.toFixed(9)
        warning.text = ""
        open()
        cancelButton.forceActiveFocus()
    }

    function submit() {
        const id = Number(numberField.text)
        if (!Number.isInteger(id) || id < 1 || id > 2147483646) {
            warning.text = "请输入有效的正整数 ID"
            return
        }
        if (!lonField.text.trim() || !latField.text.trim()) {
            warning.text = "请填写经纬度"
            return
        }
        warning.text = view.editFeature(id, nameField.text, colorField.text,
                                        Number(lonField.text), Number(latField.text))
        if (!warning.text) close()
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: Theme.space.md
        rowSpacing: Theme.space.sm
        QSkinLabel { text: "要素 ID" }
        QSkinInput { id: numberField; Layout.fillWidth: true }
        QSkinLabel { text: "名称" }
        QSkinInput { id: nameField; Layout.fillWidth: true }
        QSkinLabel { text: "颜色" }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space.sm
            QSkinColorPicker {
                id: picker
                showText: false
                presets: ["#ff0000", "#00ff00", "#0000ff", "#d54a32", "#13825d", "#2964d9", "#f59e0b", "#843cbb"]
                    .map(hex => ({hex: hex}))
                onColorChanged: colorField.text = hex
            }
            QSkinInput {
                id: colorField
                Layout.fillWidth: true
                placeholderText: "#0088ff"
                // 只有输入完整色值时才同步色块，避免影响取色器拖动。
                onTextChanged: {
                    if (/^#[0-9a-fA-F]{6}$/.test(text) && text.toUpperCase() !== picker.hex)
                        picker.value = text
                }
            }
        }
        QSkinLabel { text: "经度" }
        QSkinInput { id: lonField; Layout.fillWidth: true }
        QSkinLabel { text: "纬度" }
        QSkinInput { id: latField; Layout.fillWidth: true; onAccepted: editor.submit() }
    }
    Caption {
        Layout.fillWidth: true; visible: !!text; wrapMode: Text.WrapAnywhere
        text: view.selection.fields ?? ""; maximumLineCount: 4; elide: Text.ElideRight
    }
    Caption { Layout.fillWidth: true; text: "经纬度按指导书示例换算，线和面取首顶点。" }
    Caption { id: warning; visible: text.length > 0; tone: "danger" }
    footer: [
        QSkinButton { id: cancelButton; text: "取消"; onClicked: editor.close() },
        QSkinButton { text: "确定"; variant: "primary"; onClicked: editor.submit() }
    ]
}
