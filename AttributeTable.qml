import QtQuick
import QtQuick as Quick
import QtQuick.Layouts
import QtQuick.Controls as Controls
import QSkin.Foundation 1.0
import QSkin.Contracts 1.0

QSkinDialog {
    id: tableDialog
    required property var mapView
    signal editRequested()
    signal noHits()
    title: "要素属性表"
    panelWidth: Math.min(880, mapView.Window.width - 24)
    property string hitLocation: ""
    readonly property bool narrow: panelWidth < 700
    property int sortColumn: -1
    property bool descending: false
    property int sourceCount: 0
    readonly property bool useRange: metric.currentIndex > 0
    function validNumber(value) {
        return value === "" || (/^(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)$/.test(value) && isFinite(Number(value)))
    }
    readonly property bool invalid: useRange && (!validNumber(low.text) || !validNumber(high.text)
                    || (low.text !== "" && high.text !== "" && Number(low.text) > Number(high.text)))
    function resetInputs() {
        search.text = ""
        stateFilter.currentIndex = 0
        selectionMode.currentIndex = 0
        metric.currentIndex = 0
        low.text = ""
        high.text = ""
        sortColumn = -1
        descending = false
    }
    function refine() {
        if (!opened || invalid) return
        current.clearCurrentIndex()
        mapView.filterRows(search.text, stateFilter.currentIndex, useRange ? metric.currentIndex + 4 : -1, low.text, high.text)
        table.contentY = 0
    }
    function sortBy(col) {
        if (sortColumn === col && descending) col = -1
        descending = col >= 0 && sortColumn === col
        sortColumn = col
        mapView.sortRows(col, descending)
        table.contentY = 0
    }
    function showRows(layer = -1) {
        resetInputs()
        title = layer === -2 ? "选中要素 · 属性表" : layer < 0 ? "要素属性表" : mapView.layerName(layer) + " · 属性表"
        hitLocation = ""
        showIndex(mapView.filterTable(layer))
    }
    function identifyAt(screen) {
        resetInputs()
        if (!mapView.identify(screen)) {
            noHits()
            return
        }
        const p = mapView.coordinates(screen)
        title = "识别结果"
        hitLocation = "X  " + p.x.toFixed(2) + " m    Y  " + p.y.toFixed(2) + " m"
        showIndex(mapView.attributeModel.index(0, 0))
    }
    function showIndex(idx) {
        sourceCount = mapView.attributeModel.rowCount()
        current.setCurrentIndex(idx, ItemSelectionModel.NoUpdate)
        open()
        Qt.callLater(function() {
            table.contentX = 0
            table.positionViewAtRow(Math.max(0, current.currentIndex.row), TableView.AlignTop)
        })
    }
    function applyRow(action) {
        if (!current.currentIndex.valid) return
        const id = mapView.attributeModel.data(current.currentIndex, Qt.DisplayRole)
        close()
        mapView.selectRow(id)
        if (action === "编辑") editRequested()
        if (action === "定位") mapView.zoomSelected()
    }
    onOpenedChanged: if (!opened) mapView.forceActiveFocus()
    GridLayout {
        Layout.fillWidth: true
        columns: tableDialog.narrow ? 2 : 4
        columnSpacing: 8; rowSpacing: 6
        QSkinInput {
            id: search; objectName: "attributeSearch"; Layout.fillWidth: true; Layout.minimumWidth: 80
            placeholderText: "搜索编号、名称、图层或属性"; onTextChanged: tableDialog.refine()
            Keys.onDownPressed: grid.focusRow(0)
        }
        QSkinSelect {
            id: stateFilter; objectName: "attributeVisibility"; Layout.preferredWidth: 118
            model: ["全部状态", "仅显示", "仅隐藏"]; currentIndex: 0; onCurrentIndexChanged: tableDialog.refine()
        }
        QSkinSelect {
            id: metric; objectName: "attributeMetric"; Layout.preferredWidth: 148; Layout.fillWidth: tableDialog.narrow
            model: ["不限数值", "长度/周长 (m)", "面积 (m²)"]; currentIndex: 0
            onCurrentIndexChanged: tableDialog.refine()
        }
        QSkinButton {
            text: "重置"; onClicked: { tableDialog.resetInputs(); tableDialog.mapView.sortRows(-1, false); tableDialog.refine() }
        }
    }
    RowLayout {
        visible: tableDialog.useRange; Layout.fillWidth: true; spacing: 8
        QSkinInput { id: low; objectName: "lowerLimit"; Layout.fillWidth: true; Layout.minimumWidth: 70; placeholderText: "最小值（含）"; onTextChanged: tableDialog.refine() }
        Caption { text: "至" }
        QSkinInput { id: high; objectName: "upperLimit"; Layout.fillWidth: true; Layout.minimumWidth: 70; placeholderText: "最大值（含）"; onTextChanged: tableDialog.refine() }
    }
    Item {
        id: grid
        Layout.fillWidth: true
        implicitHeight: Math.min(Math.max(90, Math.min(360, mapView.Window.height - (tableDialog.narrow ? 380 : 325))), 36 * (Math.max(2, tableDialog.sourceCount) + 1))
        clip: true
        readonly property var labels: ["编号", "名称", "类型", "颜色", "顶点数", "长度/周长 (m)", "面积 (m²)", "状态", "图层", "自定义属性"]
        readonly property var widths: [80, 126, 68, 100, 84, 148, 116, 84, 150, 320]
        onWidthChanged: table.forceLayout()
        ItemSelectionModel { id: current; model: mapView.attributeModel }
        function focusRow(row) {
            if (tableDialog.invalid || row < 0 || row >= table.rows) return
            grid.forceActiveFocus()
            current.setCurrentIndex(mapView.attributeModel.index(row, 0), ItemSelectionModel.NoUpdate)
            table.positionViewAtRow(row, TableView.Contain)
        }
        Keys.onUpPressed: grid.focusRow(current.currentIndex.row - 1)
        Keys.onDownPressed: grid.focusRow(current.currentIndex.row + 1)
        Keys.onReturnPressed: if (!tableDialog.invalid) tableDialog.applyRow("定位")
        Keys.onEnterPressed: if (!tableDialog.invalid) tableDialog.applyRow("定位")
        component Cell: Rectangle {
            property alias label: cellText.text
            implicitHeight: 36
            color: Theme.color.bgSubtle
            Text {
                id: cellText
                anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 6
                verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight; textFormat: Text.PlainText
                color: Theme.color.fg; font.family: Theme.font.family; font.pixelSize: Theme.font.sm
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.color.divider }
        }
        component HeaderCell: Cell {
            required property int section
            width: grid.widths[section]
            color: tableDialog.sortColumn === section ? Theme.color.brandSubtle : Theme.color.bgSunken
            label: grid.labels[section] + (tableDialog.sortColumn === section ? (tableDialog.descending ? " ↓" : " ↑") : "")
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: tableDialog.sortBy(parent.section) }
        }
        Quick.Row {
            x: -table.contentX
            Repeater {
                model: grid.labels
                HeaderCell { required property int index; section: index }
            }
        }
        HeaderCell { section: 0 }
        Component {
            id: attributeCell
            Cell {
                required property int row
                required property var display
                label: display ?? ""
                color: row === current.currentIndex.row ? Theme.color.brandSubtle : Theme.color.bg
                TapHandler {
                    onTapped: current.setCurrentIndex(mapView.attributeModel.index(parent.row, 0), ItemSelectionModel.NoUpdate)
                }
            }
        }
        TableView {
            id: table
            anchors { top: parent.top; topMargin: 36; bottom: parent.bottom; right: parent.right; left: pinned.right }
            clip: true
            model: mapView.attributeModel
            columnWidthProvider: col => col === 0 ? 0 : grid.widths[col]
            delegate: attributeCell
            Controls.ScrollBar.vertical: Controls.ScrollBar {}
            Controls.ScrollBar.horizontal: Controls.ScrollBar {}
        }
        Rectangle {
            visible: table.rows === 0 || tableDialog.invalid
            anchors.fill: parent; anchors.topMargin: 36; color: Theme.color.bg; z: 2
            Caption {
                anchors.centerIn: parent
                text: tableDialog.invalid ? "请输入有效数值，最小值不能大于最大值" : "没有匹配记录，请调整筛选条件"
            }
        }
        // 编号列与其余列共享模型、选择和垂直滚动位置。
        TableView {
            id: pinned
            anchors { top: table.top; bottom: table.bottom; left: parent.left }
            width: grid.widths[0]
            clip: true
            syncView: table
            syncDirection: Qt.Vertical
            model: mapView.attributeModel
            columnWidthProvider: col => col === 0 ? grid.widths[0] : 0
            delegate: attributeCell
        }
    }
    GridLayout {
        Layout.fillWidth: true
        columns: tableDialog.narrow ? 2 : 3
        Caption {
            Layout.columnSpan: tableDialog.narrow ? 2 : 1
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: tableDialog.invalid ? "筛选范围无效" : (tableDialog.hitLocation ? tableDialog.hitLocation + "    " : "")
                + table.rows + " / " + tableDialog.sourceCount + " 条  ·  点击列名排序"
        }
        QSkinSelect {
            id: selectionMode; objectName: "attributeSelectionMode"
            Layout.preferredWidth: 178; Layout.fillWidth: tableDialog.narrow
            model: ["新建选择", "添加到当前选择", "从当前选择中移除", "从当前选择中筛选"]
            currentIndex: 0
        }
        QSkinButton {
            text: selectionMode.currentIndex === 0 ? "定位全部结果" : "应用选择"
            size: "sm"
            enabled: !tableDialog.invalid && (table.rows > 0 || selectionMode.currentIndex === 3)
                     && (selectionMode.currentIndex < 2 || tableDialog.mapView.hasSelection)
            onClicked: { tableDialog.close(); tableDialog.mapView.selectResults(selectionMode.currentIndex) }
        }
    }
    Caption {
        visible: !tableDialog.hitLocation && stateFilter.currentIndex !== 1
        Layout.fillWidth: true; wrapMode: Text.Wrap; text: selectionMode.currentIndex < 2
                ? "定位或选中时会显示相应的隐藏要素。" : "批量移除或筛选不会改变要素的显隐状态。"
    }
    footer: RowLayout {
        spacing: 6
        QSkinButton { size: "sm"; text: "关闭"; onClicked: tableDialog.close() }
        QSkinButton { size: "sm"; text: "编辑"; enabled: current.currentIndex.valid && !tableDialog.invalid; onClicked: tableDialog.applyRow("编辑") }
        QSkinButton { size: "sm"; text: "定位"; enabled: current.currentIndex.valid && !tableDialog.invalid; onClicked: tableDialog.applyRow("定位") }
        QSkinButton { size: "sm"; text: "选中"; variant: "primary"; enabled: current.currentIndex.valid && !tableDialog.invalid; onClicked: tableDialog.applyRow("选中") }
    }
}
