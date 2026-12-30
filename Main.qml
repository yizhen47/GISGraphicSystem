import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as Controls
import QSkin.Foundation 1.0
import QSkin.Contracts 1.0
import QSkin.Theme.ArcoDesign 1.0
import GISGraphicSystem as GIS

QSkinWindow {
    id: window
    width: 1180
    height: 740
    visible: true
    title: (mapView.modified ? "* " : "") + (mapView.example ? "指导书示例" : "GIS 图形交互系统") + " — GIS"
    readonly property bool compact: width < 850
    readonly property alias mapCanvas: mapView
    property bool showLayers: true
    readonly property bool docked: !compact && showLayers
    readonly property bool editingText: photos.visible || layerDialog.opened || fieldDialog.opened || geoExport.opened || editor.opened || styleDialog.opened || tableDialog.opened || exchange.opened || result.opened || drawer.opened || menus.opened || context.opened || layerMenu.opened || replaceDialog.opened || deleteDialog.opened
    readonly property string icons: "qrc:/qt/qml/Lucide/"
    Component.onCompleted: {
        // Arco 默认的微软雅黑仅在 Windows 上可用。其他端使用应用字体。
        if (Qt.platform.os !== "windows") ArcoDesign.light.font.family = Qt.application.font.family
        ArcoDesign.apply()
        // Qt Preview 在创建窗口时强制置顶，等它设置完再恢复普通层级。
        Qt.callLater(function() {
            if (window.flags & Qt.WindowStaysOnTopHint)
                window.flags &= ~Qt.WindowStaysOnTopHint
        })
        mapView.forceActiveFocus()
    }

    function toggleLayers() {
        if (compact) drawer.open()
        else showLayers = !showLayers
    }
    function deleteSelection() {
        if (mapView.selectionCount > 1) deleteDialog.open()
        else mapView.deleteFeature()
    }
    function choose(kind) {
        mouseArea.boxing = false
        mapView.setTool(kind)
        mapView.forceActiveFocus()
    }
    function create(kind) {
        if (mapView.example) mapView.createSample(kind === "线段" ? "线" : kind)
        else choose(kind)
    }
    function project(action) {
        if (action === "工程") mapView.openProject()
        else if (action === "打开") mapView.load()
        else mapView.newProject(action === "示例")
        mapView.forceActiveFocus()
    }
    readonly property bool pendingEdits: photos.dirty || !!mapView.modified || (!mapView.measuring && mapView.vertexCount > 0)
    property bool discardOnClose: false
    onClosing: event => {
        if (discardOnClose || !pendingEdits) return
        event.accepted = false
        replaceDialog.action = "关闭"
        replaceDialog.open()
    }
    function requestProject(action) {
        if (!mapView.modified && !mapView.vertexCount && mapView.empty) project(action)
        else {
            replaceDialog.action = action
            replaceDialog.open()
        }
    }
    function dataDialog(exporting) {
        exchange.exporting = exporting
        exchange.open()
    }
    function iconLicense() {
        result.showText("绘制图标许可",
            "点、线、面图标来自 QGIS 3.44 默认主题 gis-0.2，原图未修改。\n\n"
            + "© 2011 Robert Szczepanek, Anita Graser\nhttp://robert.szczepanek.pl/\n\n"
            + "CC BY-SA 3.0（署名－相同方式共享）\nhttps://creativecommons.org/licenses/by-sa/3.0/")
    }
    function query() {
        const pairs = mapView.query()
        result.showText("空间查询", pairs.length ? "共 " + pairs.length + " 条结果，点击定位并高亮两个要素。"
            : "可见要素中没有点落在面内，也没有相交的线。", pairs)
    }
    readonly property bool single: mapView.selectionCount === 1
    readonly property bool drawing: mapView.measuring || ["点", "线段", "线", "面"].includes(mapView.tool)
    readonly property bool zooming: mapView.tool === "拉框放大" || mapView.tool === "拉框缩小"
    readonly property bool picking: ["选择", "移动", "顶点"].includes(mapView.tool)
    readonly property bool canInspect: !mapView.empty && !mapView.vertexCount
    readonly property bool sketch: mapView.measuring || mapView.tool === "线" || mapView.tool === "面"
    readonly property bool canFinish: mapView.vertexCount >= (mapView.tool === "面" || mapView.tool === "测面" ? 3 : 2)
    function zoom(factor) { mapView.zoomAt(factor, Qt.point(mapView.width/2, mapView.height/2)) }

    // 快捷键绑定到窗口。工具栏和图层树获得焦点后仍然可以使用。
    Shortcut { sequence: "B"; enabled: !window.editingText; onActivated: window.choose("框选") }
    Shortcut { sequence: "F8"; enabled: !window.editingText; onActivated: mapView.snapping = !mapView.snapping }
    Shortcut { sequence: "M"; enabled: !window.editingText; onActivated: window.choose("测距") }
    Shortcut { sequence: "A"; enabled: !window.editingText; onActivated: window.choose("测面") }
    Shortcut { sequence: "I"; enabled: !window.editingText && window.canInspect; onActivated: window.choose("识别") }
    Shortcut { sequence: "Alt+Left"; enabled: !window.editingText && mapView.canGoBack; onActivated: mapView.previousExtent() }
    Shortcut { sequence: "Alt+Right"; enabled: !window.editingText && mapView.canGoForward; onActivated: mapView.nextExtent() }
    Shortcut { sequence: "P"; enabled: !window.editingText; onActivated: window.create("点") }
    Shortcut { sequence: "S"; enabled: !window.editingText && !mapView.example; onActivated: window.create("线段") }
    Shortcut { sequence: "V"; enabled: !window.editingText; onActivated: window.choose("顶点") }
    Shortcut { sequence: "Ctrl+O"; enabled: !window.editingText; onActivated: window.requestProject("工程") }
    Shortcut { sequence: "Ctrl+S"; enabled: !window.editingText; onActivated: mapView.saveProject() }
    Shortcut { sequence: "L"; enabled: !window.editingText; onActivated: window.create("线") }
    Shortcut { sequence: "G"; enabled: !window.editingText; onActivated: window.create("面") }
    Shortcut { sequence: "Ctrl+Z"; enabled: !window.editingText && mapView.canUndo; onActivated: mapView.undo() }
    Shortcut { sequence: "Ctrl+Y"; enabled: !window.editingText && mapView.canRedo; onActivated: mapView.redo() }
    Shortcut { sequence: "Del"; enabled: !window.editingText && mapView.hasSelection; onActivated: window.deleteSelection() }

    Shortcut { sequence: "Esc"; enabled: !window.editingText; onActivated: window.choose("选择") }
    Shortcut { sequence: "Return"; enabled: !window.editingText && window.sketch; onActivated: mapView.finish() }
    Shortcut { sequence: "Backspace"; enabled: !window.editingText && mapView.vertexCount > 0; onActivated: mapView.undoVertex() }

    PhotoPage {
        id: photos
        enabled: !replaceDialog.opened
        anchors.fill: parent
        z: 5
        visible: false
        onBack: { visible = false; mapView.forceActiveFocus() }
    }
    QSkinLayout {
        visible: !photos.visible
        anchors.fill: parent
        siderWidth: 0
        headerPadding: 0
        headerColor: Theme.color.bgElevated
        footerPadding: Theme.space.sm
        footerColor: Theme.color.bgSunken

        header: QSkinColumn {
            fill: true
            gap: 0
            QSkinRow {
                fill: true
                padding: Theme.space.xs
                gap: Theme.space.sm
                Image { visible: window.width >= 410; source: window.icons + "map.svg"; sourceSize: Qt.size(22, 22); Layout.leftMargin: Theme.space.sm }
                Heading { visible: window.width >= 410; level: 4; text: window.compact ? "GIS" : "GIS 图形交互系统" }
                QSkinDivider { visible: window.width >= 410; orientation: "vertical"; fill: false }
                AppMenubar {
                    id: menus
                    // 每项直接绑定与按钮、快捷键相同的命令，调整菜单顺序不会改变行为。
                    model: [
                        {text: "文件", items: [
                            {text: "新建空白工程", run: () => window.requestProject("新建")},
                            {text: "打开工程…    Ctrl+O", run: () => window.requestProject("工程")},
                            {text: "保存工程…    Ctrl+S", run: () => mapView.saveProject()}, "separator",
                            {text: "添加数据…", enabled: !mapView.vertexCount, run: () => window.dataDialog(false)},
                            {text: "导出 CSV（WKT）…", enabled: !mapView.empty, run: () => window.dataDialog(true)},
                            {text: "打开 TXT（替换）", run: () => window.requestProject("打开")},
                            {text: "另存为 TXT…", run: () => mapView.save()}, "separator",
                            {text: "摄影测量…", run: () => photos.visible = true},
                            {text: "打开指导书示例", run: () => window.requestProject("示例")}]},
                        {text: "编辑", items: [
                            {text: "撤销    Ctrl+Z", enabled: mapView.canUndo, run: () => mapView.undo()},
                            {text: "重做    Ctrl+Y", enabled: mapView.canRedo, run: () => mapView.redo()}, "separator",
                            {text: "选择    Esc", run: () => window.choose("选择")},
                            {text: "矩形选择    B", run: () => window.choose("框选")},
                            {text: "移动要素", run: () => window.choose("移动")},
                            {text: "编辑顶点    V", run: () => window.choose("顶点")},
                            {text: "编辑自定义属性…", enabled: mapView.hasSelection, run: () => fieldDialog.showFields()},
                            {text: "要素属性", enabled: window.single, run: () => editor.edit()},
                            {text: "删除选中要素    Del", danger: true, enabled: mapView.hasSelection, run: () => window.deleteSelection()}]},
                        {text: "视图", items: [
                            {text: window.docked ? "隐藏图层面板" : "显示图层面板", run: () => window.toggleLayers()},
                            {text: "属性表", enabled: window.canInspect, run: () => tableDialog.showRows()}, "separator",
                            {text: "平移", run: () => window.choose("平移")},
                            {text: "拉框放大", enabled: !mapView.vertexCount, run: () => window.choose("拉框放大")},
                            {text: "拉框缩小", enabled: !mapView.vertexCount, run: () => window.choose("拉框缩小")},
                            {text: "放大", run: () => window.zoom(1.25)},
                            {text: "缩小", run: () => window.zoom(0.8)},
                            {text: "显示全部要素", run: () => mapView.fullExtent()},
                            {text: "缩放至选中要素", enabled: mapView.hasSelection, run: () => mapView.zoomSelected()},
                            {text: "上一范围    Alt+←", enabled: mapView.canGoBack, run: () => mapView.previousExtent()},
                            {text: "下一范围    Alt+→", enabled: mapView.canGoForward, run: () => mapView.nextExtent()}]},
                        {text: "绘制", items: [
                            {text: "点    P", run: () => window.create("点")},
                            {text: "线段    S", enabled: !mapView.example, run: () => window.create("线段")},
                            {text: "折线    L", run: () => window.create("线")},
                            {text: "面    G", run: () => window.create("面")}, "separator",
                            {text: mapView.snapping ? "关闭捕捉    F8" : "开启捕捉    F8", run: () => mapView.snapping = !mapView.snapping},
                            {text: "绘制图标许可", run: () => window.iconLicense()}]},
                        {text: "分析", items: [
                            {text: "识别要素    I", enabled: window.canInspect, run: () => window.choose("识别")},
                            {text: "测量距离    M", run: () => window.choose("测距")},
                            {text: "测量面积    A", run: () => window.choose("测面")},
                            {text: "空间查询", enabled: window.canInspect, run: () => window.query()}]}
                    ]
                }
                Spacer {}
                QSkinButton {
                    visible: window.compact && (window.width < 410 || window.width > 470)
                    size: "sm"; iconSource: window.icons + "magnet.svg"; accessibleName: "捕捉"
                    checked: mapView.snapping; variant: checked ? "primary" : "default"
                    onClicked: mapView.snapping = !mapView.snapping
                }
                QSkinButton { visible: !window.compact; text: "摄影测量"; size: "sm"; variant: "text"; onClicked: photos.visible = true }
                QSkinTag { visible: !window.compact; text: mapView.example ? "指导书示例 · 随机创建" : mapView.tool === "线" ? "折线" : mapView.tool; variant: "primary"; Layout.rightMargin: Theme.space.sm }
            }
            QSkinDivider {}
            QSkinRow {
                fill: true
                padding: Theme.space.xs
                gap: Theme.space.sm
                visible: !window.compact
                Caption { text: "工程"; Layout.leftMargin: Theme.space.sm }
                QSkinButtonGroup {
                    QSkinButton { id: newTool; accessibleName: "新建空白工程"; iconSource: window.icons + "file-pen-line.svg"; onClicked: window.requestProject("新建") }
                    QSkinButton { id: openTool; accessibleName: "打开工程"; iconSource: window.icons + "folder-open.svg"; onClicked: window.requestProject("工程") }
                    QSkinButton { id: saveTool; accessibleName: "保存工程"; iconSource: window.icons + "save.svg"; onClicked: mapView.saveProject() }
                    QSkinButton { text: "添加数据"; enabled: !mapView.vertexCount; onClicked: window.dataDialog(false) }
                }
                QSkinButtonGroup {
                    QSkinButton { text: "撤销"; enabled: mapView.canUndo; onClicked: mapView.undo() }
                    QSkinButton { text: "重做"; enabled: mapView.canRedo; onClicked: mapView.redo() }
                }
                QSkinDivider { orientation: "vertical"; fill: false }
                Caption { text: "视图"; visible: window.width >= 940 }
                QSkinButtonGroup {
                    QSkinButton { id: layerTool; accessibleName: "图层面板"; iconSource: window.icons + "layers.svg"; checked: window.docked; onClicked: window.toggleLayers() }
                    QSkinButton { id: panTool; accessibleName: "平移"; iconSource: window.icons + "move.svg"; checked: mapView.tool === "平移"; variant: checked ? "primary" : "default"; onClicked: window.choose("平移") }
                    QSkinButton { id: zoomIn; accessibleName: "放大"; iconSource: window.icons + "zoom-in.svg"; onClicked: window.zoom(1.25) }
                    QSkinButton { id: zoomOut; accessibleName: "缩小"; iconSource: window.icons + "zoom-out.svg"; onClicked: window.zoom(0.8) }
                    QSkinButton { id: backTool; visible: window.width >= 1030; accessibleName: "上一范围"; enabled: mapView.canGoBack; iconSource: window.icons + "arrow-left.svg"; onClicked: mapView.previousExtent() }
                    QSkinButton { id: forwardTool; visible: window.width >= 1030; accessibleName: "下一范围"; enabled: mapView.canGoForward; iconSource: window.icons + "arrow-right.svg"; onClicked: mapView.nextExtent() }
                    QSkinButton { id: fit; accessibleName: "显示全部要素"; iconSource: window.icons + "maximize.svg"; onClicked: mapView.fullExtent() }
                }
                Spacer {}
                QSkinButton { id: identifyTool; text: window.width >= 1080 ? "识别" : ""; accessibleName: "识别要素"; iconSource: window.icons + "info.svg"; enabled: window.canInspect; checked: mapView.tool === "识别"; variant: checked ? "primary" : "default"; onClicked: window.choose("识别") }
                QSkinButton { text: "属性表"; enabled: window.canInspect; onClicked: tableDialog.showRows() }
                QSkinButton { text: "空间查询"; enabled: window.canInspect; onClicked: window.query() }
            }
            QSkinRow {
                visible: window.compact
                fill: true
                padding: Theme.space.xs
                gap: Theme.space.xs
                QSkinButton { size: "sm"; accessibleName: "图层面板"; iconSource: window.icons + "layers.svg"; onClicked: window.toggleLayers() }
                QSkinButton { size: "sm"; text: "选择"; checked: mapView.tool === "选择"; variant: checked ? "primary" : "default"; onClicked: window.choose("选择") }
                QSkinButton { size: "sm"; text: "平移"; checked: mapView.tool === "平移"; variant: checked ? "primary" : "default"; onClicked: window.choose("平移") }
                QSkinButton { size: "sm"; visible: window.width >= 360; iconSource: window.icons + "square-dashed-mouse-pointer.svg"; accessibleName: "框选"; checked: mapView.tool === "框选"; variant: checked ? "primary" : "default"; onClicked: window.choose("框选") }
                QSkinButton { size: "sm"; text: "顶点"; checked: mapView.tool === "顶点"; variant: checked ? "primary" : "default"; onClicked: window.choose("顶点") }
                Spacer {}
                QSkinButton { size: "sm"; text: "撤销"; enabled: mapView.canUndo; onClicked: mapView.undo() }
                QSkinButton { size: "sm"; text: "重做"; enabled: mapView.canRedo; onClicked: mapView.redo() }
            }
            QSkinRow {
                fill: true
                padding: Theme.space.xs
                gap: window.compact ? Theme.space.xs : Theme.space.sm
                Caption { visible: !window.compact; text: "编辑"; Layout.leftMargin: Theme.space.sm }
                QSkinButtonGroup {
                    visible: !window.compact
                    QSkinButton { id: selectTool; text: "选择"; iconSource: window.icons + "mouse-pointer-2.svg"; checked: mapView.tool === "选择"; variant: checked ? "primary" : "default"; onClicked: window.choose("选择") }
                    QSkinButton { text: "移动"; checked: mapView.tool === "移动"; variant: checked ? "primary" : "default"; onClicked: window.choose("移动") }
                    QSkinButton { text: "编辑顶点"; checked: mapView.tool === "顶点"; variant: checked ? "primary" : "default"; onClicked: window.choose("顶点") }
                }
                QSkinDivider { visible: !window.compact; orientation: "vertical"; fill: false }
                Caption { visible: !window.compact && window.width >= 960; text: "绘制" }
                QSkinButtonGroup {
                    accessibleName: "绘制要素"
                    QSkinButton { id: addPoint; size: window.compact ? "sm" : "md"; text: window.compact ? "点" : "点  P"; checked: mapView.tool === "点"; variant: checked ? "primary" : "default"; iconSource: "qrc:/qt/qml/QGIS-Icons/mActionCapturePoint.svg"; iconSize: window.compact ? 16 : 20; onClicked: window.create("点") }
                    QSkinButton { id: addSegment; visible: !mapView.example; size: window.compact ? "sm" : "md"; text: window.compact ? "线段" : "线段  S"; checked: mapView.tool === "线段"; variant: checked ? "primary" : "default"; onClicked: window.create("线段") }
                    QSkinButton { id: addLine; size: window.compact ? "sm" : "md"; text: window.compact ? "折线" : "折线  L"; checked: mapView.tool === "线"; variant: checked ? "primary" : "default"; iconSource: "qrc:/qt/qml/QGIS-Icons/mActionCaptureLine.svg"; iconSize: window.compact ? 16 : 20; onClicked: window.create("线") }
                    QSkinButton { id: addPolygon; size: window.compact ? "sm" : "md"; text: window.compact ? "面" : "面  G"; checked: mapView.tool === "面"; variant: checked ? "primary" : "default"; iconSource: "qrc:/qt/qml/QGIS-Icons/mActionCapturePolygon.svg"; iconSize: window.compact ? 16 : 20; onClicked: window.create("面") }
                }
                QSkinDivider { visible: !window.compact; orientation: "vertical"; fill: false }
                QSkinButtonGroup {
                    visible: !window.compact
                    QSkinButton {
                        id: boxTool; accessibleName: "矩形选择"; text: window.width >= 1210 ? "框选" : ""
                        iconSource: window.icons + "square-dashed-mouse-pointer.svg"
                        checked: mapView.tool === "框选"; variant: checked ? "primary" : "default"
                        onClicked: window.choose("框选")
                    }
                    QSkinButton {
                        id: snapTool; accessibleName: "捕捉"; text: window.width >= 1160 ? "捕捉" : ""
                        iconSource: window.icons + "magnet.svg"
                        checked: mapView.snapping; variant: checked ? "primary" : "default"
                        onClicked: { mapView.snapping = !mapView.snapping; mapView.forceActiveFocus() }
                    }
                    QSkinButton {
                        id: distanceTool; visible: window.width >= 1030; accessibleName: "测量距离"; text: window.width >= 1160 ? "测距" : ""
                        iconSource: window.icons + "ruler.svg"; checked: mapView.tool === "测距"; variant: checked ? "primary" : "default"
                        onClicked: window.choose("测距")
                    }
                    QSkinButton {
                        id: areaTool; visible: window.width >= 1030; accessibleName: "测量面积"; text: window.width >= 1160 ? "测面" : ""
                        iconSource: window.icons + "scaling.svg"; checked: mapView.tool === "测面"; variant: checked ? "primary" : "default"
                        onClicked: window.choose("测面")
                    }
                }
                Spacer {}
                QSkinButtonGroup {
                    visible: !window.drawing && (!window.compact || mapView.hasSelection)
                    QSkinButton { id: editTool; size: window.compact ? "sm" : "md"; text: window.width >= 1160 ? "属性" : ""; accessibleName: "要素属性"; iconSource: window.icons + "square-pen.svg"; enabled: window.single; onClicked: editor.edit() }
                    QSkinButton { id: deleteTool; size: window.compact ? "sm" : "md"; text: window.width >= 1160 ? "删除" : ""; accessibleName: "删除要素"; iconSource: window.icons + "trash-2.svg"; enabled: mapView.hasSelection; onClicked: window.deleteSelection() }
                }
                QSkinButton { visible: window.sketch; text: "完成"; size: window.compact ? "sm" : "md"; enabled: window.canFinish; variant: "primary"; onClicked: mapView.finish() }
                QSkinButton { visible: window.drawing && !window.compact; text: mapView.measuring ? "退出量测" : "退出绘制"; onClicked: window.choose("选择") }
            }
            QSkinDivider {}
        }

        QSkinSplitter {
            id: split
            anchors.fill: parent
            property real panelWidth: 264
            minSize: window.docked ? 210 : 0
            handleSize: window.docked ? 8 : 0
            handleAlwaysVisible: window.docked
            resizable: window.docked
            resetRatio: 264 / Math.max(1, width)
            onResized: {
                if (window.docked) panelWidth = splitPos
                ratio = Qt.binding(() => window.docked ? panelWidth / Math.max(1, width) : 0)
            }
            ratio: window.docked ? panelWidth / Math.max(1, width) : 0

            first: Loader {
                anchors.fill: parent
                active: window.docked
                sourceComponent: layersPanel
            }
            second: GIS.GISView {
                id: mapView
                anchors.fill: parent
                clip: true
                focus: true
                onMessage: text => result.showText("提示", text)
                MouseArea {
                    id: mouseArea
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                    hoverEnabled: true
                    cursorShape: window.zooming || window.drawing || mapView.tool === "框选" || mapView.tool === "顶点" || mapView.tool === "识别" ? Qt.CrossCursor
                                 : mapView.tool === "移动" ? Qt.SizeAllCursor
                                 : mapView.tool === "平移" ? Qt.OpenHandCursor : Qt.ArrowCursor
                    property point previous
                    property bool straightLine: false
                    property bool panning: false
                    property bool boxing: false
                    property bool toggleBox: false
                    onExited: mapView.clearSnap()
                    onPressed: mouse => {
                        mapView.forceActiveFocus()
                        panning = false
                        previous = Qt.point(mouse.x, mouse.y)
                        straightLine = mouse.button === Qt.LeftButton && !mapView.vertexCount
                            && (mapView.tool === "线段" || (mapView.tool === "线" && mouse.source === Qt.MouseEventNotSynthesized))
                        if (mouse.button === Qt.MiddleButton) return
                        toggleBox = !!(mouse.modifiers & Qt.ShiftModifier)
                        boxing = mouse.button === Qt.LeftButton && (window.zooming || mapView.tool === "框选" || (mapView.tool === "选择" && toggleBox))
                        if (boxing) return
                        if (window.drawing && mouse.button === Qt.LeftButton) mapView.addVertex(previous, !!(mouse.modifiers & Qt.AltModifier))
                        else if (window.picking) mapView.selectAt(previous, mouse.button === Qt.RightButton)
                    }
                    onCanceled: { boxing = false; mapView.endDrag(true) }
                    onReleased: mouse => {
                        if (mouse.button !== Qt.LeftButton) return
                        const p = Qt.point(mouse.x, mouse.y)
                        if (boxing) {
                            boxing = false
                            if (window.zooming) mapView.zoomBox(previous, p, mapView.tool === "拉框缩小")
                            else mapView.selectBox(previous, p, toggleBox)
                        } else if (window.picking) mapView.endDrag(false)
                        else if (straightLine && mapView.vertexCount === 1 && Math.hypot(p.x-previous.x,p.y-previous.y) > 6) {
                            mapView.addVertex(p, !!(mouse.modifiers & Qt.AltModifier))
                            if (mapView.tool === "线") mapView.finish()
                        }
                        straightLine = false
                    }
                    onClicked: mouse => {
                        if (mapView.tool === "识别" && mouse.button === Qt.LeftButton) {
                            tableDialog.identifyAt(Qt.point(mouse.x, mouse.y))
                            return
                        }
                        if (mouse.button !== Qt.RightButton) return
                        if (mapView.tool === "线段" && mapView.vertexCount) window.choose("线段")
                        else if (window.sketch && mapView.vertexCount) mapView.finish()
                        else if (window.zooming || window.drawing || mapView.tool === "平移" || mapView.tool === "识别") window.choose("选择")
                        else if (mapView.hasSelection) context.openAt(mouse.x, mouse.y)
                        else if (mapView.tool === "框选") window.choose("选择")
                    }
                    onPositionChanged: mouse => {
                        const p = Qt.point(mouse.x, mouse.y)
                        if (boxing) return
                        if (mouse.buttons & Qt.MiddleButton || (mapView.tool === "平移" && mouse.buttons & Qt.LeftButton)) {
                            if (p.x === previous.x && p.y === previous.y) return
                            mapView.pan(Qt.point(p.x - previous.x, p.y - previous.y), panning)
                            panning = true
                            previous = p
                        } else if (window.drawing) mapView.preview(p, !!(mouse.modifiers & Qt.AltModifier))
                        else if (window.picking && mouse.buttons & Qt.LeftButton) mapView.dragTo(p, !!(mouse.modifiers & Qt.AltModifier))
                    }
                    onDoubleClicked: mouse => {
                        if (mouse.button !== Qt.LeftButton) return
                        if (window.sketch && mapView.vertexCount) mapView.finish()
                        else if (window.single && window.picking && !boxing) editor.edit()
                    }
                    onWheel: wheel => {
                        if (pressed) return
                        mapView.zoomAt(Math.pow(1.25, wheel.angleDelta.y / 120), Qt.point(wheel.x, wheel.y), true)
                        wheel.accepted = true
                    }
                }
                Rectangle {
                    visible: mouseArea.boxing
                    x: Math.min(mouseArea.previous.x, mouseArea.mouseX)
                    y: Math.min(mouseArea.previous.y, mouseArea.mouseY)
                    width: Math.abs(mouseArea.mouseX - mouseArea.previous.x)
                    height: Math.abs(mouseArea.mouseY - mouseArea.previous.y)
                    color: "#27165dff"; border.color: Theme.color.brand; border.width: 1
                }
                // 局部平面比例尺。取不超过目标宽度的 1、2、5 倍十进制整刻度。
                Rectangle {
                    id: scaleBar
                    anchors { left: parent.left; bottom: parent.bottom; margins: 12 }
                    readonly property real target: (window.compact ? 80 : 128) / mapView.pixelsPerMeter
                    readonly property real unit: Math.pow(10, Math.floor(Math.log10(target)))
                    readonly property real meters: (target >= 5 * unit ? 5 : target >= 2 * unit ? 2 : 1) * unit
                    readonly property real barWidth: meters * mapView.pixelsPerMeter
                    width: Math.max(barWidth, distanceLabel.implicitWidth) + 20
                    height: 38; radius: Theme.radius.md; color: "#e6ffffff"
                    visible: mapView.height > 100 && mapView.width > width + (mapView.measuring ? 248 : 24)
                    Text {
                        id: distanceLabel
                        anchors.horizontalCenter: parent.horizontalCenter; y: 2
                        text: scaleBar.meters >= 1000 ? Number((scaleBar.meters / 1000).toPrecision(3)) + " km"
                              : Number(scaleBar.meters.toPrecision(3)) + " m"
                        font.family: Theme.font.family; font.pixelSize: Theme.font.xs; color: Theme.color.fg
                    }
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter; y: 29
                        width: scaleBar.barWidth; height: 2; color: Theme.color.fg
                        Rectangle { anchors.bottom: parent.bottom; width: 2; height: 8; color: parent.color }
                        Rectangle { anchors.bottom: parent.bottom; anchors.right: parent.right; width: 2; height: 8; color: parent.color }
                        Rectangle { anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; width: 2; height: 5; color: parent.color }
                    }
                }
                MapFeedback { anchors.fill: parent; view: mapView }
                QSkinMenu {
                    id: context
                    model: [window.single ? "要素属性" : "查看选中记录", "缩放至选中要素", {text: "删除选中要素", danger: true}]
                    onTriggered: index => {
                        if (index === 0) { if (window.single) editor.edit(); else tableDialog.showRows(-2) }
                        else if (index === 1) mapView.zoomSelected()
                        else if (index === 2) window.deleteSelection()
                    }
                }
            }
        }

        footer: [
            Body {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                elide: Text.ElideRight; maximumLineCount: 1
                text: {
                    if (mapView.vertexCount && (mapView.tool === "线" || mapView.tool === "面"))
                        return mapView.status
                    if (mapView.selectionCount > 1) return "已选 " + mapView.selectionCount + " 个要素"
                    if (mapView.tool === "线") return "折线"
                    if (mapView.tool === "顶点") return "编辑顶点"
                    return mapView.tool
                }
            },
            Row {
                id: coordinates
                visible: !window.compact
                spacing: Theme.space.sm
                property point pos
                function refresh() { pos = mapView.coordinates(Qt.point(mouseArea.mouseX, mouseArea.mouseY)) }
                Connections { target: mouseArea; function onPositionChanged() { coordinates.refresh() } }
                Connections { target: mapView; function onViewChanged() { coordinates.refresh() } }
                Image { anchors.verticalCenter: parent.verticalCenter; source: window.icons + "crosshair.svg"; sourceSize: Qt.size(16,16) }
                Body { text: "X"; tone: "secondary" }
                Body {
                    width: 108; wrapMode: Text.NoWrap; elide: Text.ElideRight
                    text: mouseArea.containsMouse ? coordinates.pos.x.toFixed(2) : "—"
                    tone: "secondary"
                }
                Body { text: "Y"; tone: "secondary" }
                Body {
                    width: 108; wrapMode: Text.NoWrap; elide: Text.ElideRight
                    text: mouseArea.containsMouse ? coordinates.pos.y.toFixed(2) : "—"
                    tone: "secondary"
                }
                Body { text: "m"; tone: "secondary" }
            }
        ]
    }

    QSkinDialog {
        id: fieldDialog
        title: "自定义属性 · 已选 " + mapView.selectionCount + " 个要素"
        panelWidth: Math.min(420, window.width - 24)
        function showFields() {
            fieldName.text = ""
            fieldValue.text = ""
            fieldKind.currentIndex = 0
            fieldError.text = ""
            existing.model = ["新建字段"].concat(Array.from(mapView.fieldNames()))
            existing.currentIndex = 0
            open()
        }
        QSkinSelect {
            id: existing; Layout.fillWidth: true
            onCurrentIndexChanged: if (currentIndex >= 0) fieldName.text = currentIndex ? model[currentIndex] : ""
        }
        QSkinInput { id: fieldName; placeholderText: "字段名，如 管径"; Layout.fillWidth: true }
        QSkinSelect { id: fieldKind; Layout.fillWidth: true; model: ["文本", "数值", "布尔 · 真", "布尔 · 假", "删除字段"]; currentIndex: 0 }
        QSkinInput { id: fieldValue; visible: fieldKind.currentIndex < 2; Layout.fillWidth: true; placeholderText: "输入新的属性值" }
        Caption { Layout.fillWidth: true; wrapMode: Text.Wrap; text: fieldKind.currentIndex === 4 ? "将从全部选中要素移除此字段，可撤销。" : "同名属性将被覆盖。可用 Ctrl+Z 整批撤销。" }
        Body { id: fieldError; visible: !!text; Layout.fillWidth: true; wrapMode: Text.Wrap }
        footer: RowLayout {
            QSkinButton { text: "取消"; onClicked: fieldDialog.close() }
            QSkinButton {
                variant: "primary"; text: fieldKind.currentIndex === 4 ? "删除字段" : "应用"
                enabled: !!fieldName.text.trim()
                onClicked: {
                    fieldError.text = mapView.editField(fieldName.text, fieldKind.currentIndex, fieldValue.text)
                    if (!fieldError.text) fieldDialog.close()
                }
            }
        }
    }
    QSkinDialog {
        id: layerDialog
        property int layerId: -1
        title: layerId < 0 ? "新建图层" : "重命名图层"
        panelWidth: Math.min(380, window.width - 24)
        function show(id) {
            layerId = id
            layerInput.text = id < 0 ? "" : mapView.layerName(id)
            layerType.currentIndex = id < 0 ? 2 : mapView.layerGeometry(id)
            layerWarning.text = ""
            open()
            layerInput.forceActiveFocus()
        }
        QSkinLabel { text: "图层名称" }
        QSkinInput { id: layerInput; Layout.fillWidth: true }
        QSkinLabel { text: "几何类型"; visible: layerDialog.layerId < 0 }
        QSkinSelect { id: layerType; model: ["面", "线", "点"]; Layout.fillWidth: true; visible: layerDialog.layerId < 0 }
        Caption { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: layerDialog.layerId < 0; text: "创建后，同类型的绘制和数据导入将使用这个图层。" }
        Body { id: layerWarning; visible: !!text; Layout.fillWidth: true; wrapMode: Text.Wrap }
        footer: RowLayout {
            QSkinButton { text: "取消"; onClicked: layerDialog.close() }
            QSkinButton {
                variant: "primary"; text: layerDialog.layerId < 0 ? "创建" : "保存"
                enabled: !!layerInput.text.trim()
                onClicked: {
                    layerWarning.text = mapView.saveLayer(layerDialog.layerId, layerInput.text.trim(), layerType.currentIndex)
                    if (!layerWarning.text) layerDialog.close()
                }
            }
        }
    }
    QSkinAlertDialog {
        id: geoExport
        title: "导出 GeoJSON"
        description: "导出本层所有要素（含隐藏）。按指导书的示例公式换算经纬度，未进行真实投影转换。请勿用于测量交付。"
        panelWidth: Math.min(410, window.width - 24)
        confirmText: "导出"
        onConfirmed: mapView.exportGeoJson(layerMenu.layerNumber)
    }
    QSkinMenu {
        id: layerMenu
        property int layerNumber: -1
        property color sample
        property bool hasData: false
        readonly property int position: mapView.layerOrder.indexOf(layerNumber)
        readonly property bool editable: !mapView.vertexCount
        model: [{text: "缩放至图层", enabled: hasData}, {text: "打开属性表", enabled: hasData && editable}, "符号与标注…",
                {text: mapView.targets.includes(layerNumber) ? "当前绘制目标" : "设为绘制目标", enabled: editable && !mapView.targets.includes(layerNumber)},
                {text: "重命名…", enabled: editable},
                {text: "上移一层", enabled: editable && position < mapView.layerOrder.length - 1},
                {text: "下移一层", enabled: editable && position > 0},
                {text: "导出 GeoJSON…", enabled: hasData}]
        function showLayer(node, x, y) {
            hasData = node.visibilityState >= 0
            layerNumber = node.layerNumber
            sample = node.sourceColor
            const pos = node.mapToItem(window.contentItem, x, y)
            openAt(Math.min(pos.x, window.width - panelWidth - 8), Math.max(4, Math.min(pos.y, window.height - itemHeight * model.length - 20)))
        }
        onTriggered: index => {
            if (drawer.opened) drawer.close()
            if (index === 0) mapView.zoomLayer(layerNumber)
            else if (index === 1) tableDialog.showRows(layerNumber)
            else if (index === 2) styleDialog.showLayer(layerNumber, sample)
            else if (index === 3) mapView.targetLayer(layerNumber)
            else if (index === 4) layerDialog.show(layerNumber)
            else if (index === 5 || index === 6) mapView.moveLayer(layerNumber, position + (index === 5 ? 1 : -1))
            else if (index === 7) geoExport.open()
        }
    }
    Component {
        id: layersPanel
        ColumnLayout {
            spacing: Theme.space.md
            QSkinRow {
                Layout.leftMargin: Theme.space.md
                Layout.topMargin: Theme.space.md
                Image { source: window.icons + "layers.svg"; sourceSize: Qt.size(18, 18) }
                Heading { level: 4; text: "图层" }
                QSkinButton {
                    text: "+ 新建"; size: "sm"; enabled: !mapView.vertexCount
                    onClicked: { if (drawer.opened) drawer.close(); layerDialog.show(-1) }
                }
            }
            TreeView {
                id: tree
                clip: true
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 64
                model: mapView.layerModel
                columnWidthProvider: column => tree.width
                animate: false
                pointerNavigationEnabled: false
                keyNavigationEnabled: false
                Controls.ScrollBar.vertical: Controls.ScrollBar {}

                // 模型重建后按图层编号恢复折叠状态，不保存已经失效的行号。
                property int dropLayer: -1
                property var collapsedLayers: [false, false, false]
                function restoreGroups() {
                    for (let i = model.rowCount() - 1; i >= 0; --i) {
                        const layer = model.data(model.index(i, 0), Qt.UserRole + 1)
                        if (!collapsedLayers[layer]) expand(i)
                    }
                    revealSelection()
                }
                readonly property int currentId: mapView.selection.id ?? 0
                function revealSelection() {
                    if (!currentId) return
                    const idx = mapView.selectedLayerIndex()
                    if (!idx.valid) return
                    expandToIndex(idx)
                    forceLayout()
                    positionViewAtRow(rowAtIndex(idx), TableView.Contain)
                }
                onHeightChanged: if (currentId) Qt.callLater(revealSelection)
                onCurrentIdChanged: if (currentId) Qt.callLater(revealSelection)
                Component.onCompleted: Qt.callLater(restoreGroups)
                Connections {
                    target: mapView.layerModel
                    function onModelReset() { Qt.callLater(tree.restoreGroups) }
                }
                delegate: Rectangle {
                    id: node
                    required property int row
                    required property int depth
                    required property bool expanded
                    required property int layerNumber
                    readonly property int geometry: mapView.layerGeometry(layerNumber)
                    readonly property bool isTarget: mapView.targets.includes(layerNumber)
                    required property color sourceColor
                    required property var symbolStyle
                    required property int featureId
                    required property int visibilityState
                    required property string display
                    implicitHeight: window.compact ? 40 : 34
                    implicitWidth: tree.width
                    color: featureId && mapView.selectedIds.includes(featureId) ? Theme.color.brandSubtle
                           : hover.hovered ? Theme.color.bgSubtle : Theme.color.bg
                    Rectangle {
                        visible: !node.depth && tree.dropLayer === node.layerNumber
                        anchors.fill: parent; color: "transparent"; border.color: Theme.color.brand; border.width: 2
                    }
                    HoverHandler { id: hover }
                    MouseArea {
                        anchors.fill: parent
                        property real pressY: 0
                        property bool movingLayer: false
                        onPressed: mouse => { pressY = mouse.y; movingLayer = false }
                        onPositionChanged: mouse => {
                            if (node.depth || !(mouse.buttons & Qt.LeftButton) || mapView.vertexCount) return
                            if (Math.abs(mouse.y - pressY) < 6 && !movingLayer) return
                            movingLayer = true
                            const p = node.mapToItem(tree.contentItem, mouse.x, mouse.y)
                            const cell = tree.cellAtPosition(p, false)
                            const item = cell.y >= 0 ? tree.itemAtCell(cell) : null
                            tree.dropLayer = item && item.layerNumber !== node.layerNumber ? item.layerNumber : -1
                        }
                        onCanceled: { tree.dropLayer = -1; movingLayer = false }
                        onReleased: {
                            const dest = mapView.layerOrder.indexOf(tree.dropLayer)
                            tree.dropLayer = -1
                            if (movingLayer && dest >= 0) mapView.moveLayer(node.layerNumber, dest)
                        }
                        acceptedButtons: node.depth ? Qt.LeftButton : Qt.LeftButton | Qt.RightButton
                        onClicked: mouse => {
                            if (movingLayer) return
                            if (mouse.button === Qt.RightButton) {
                                layerMenu.showLayer(node, mouse.x, mouse.y)
                            } else if (!node.depth) {
                                tree.collapsedLayers[node.layerNumber] = node.expanded
                                tree.toggleExpanded(node.row)
                            } else {
                                mapView.selectRow(node.featureId, window.picking)
                                if (drawer.opened) drawer.close()
                            }
                        }
                    }
                    Text {
                        visible: !node.depth && node.visibilityState >= 0
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        text: ">"; rotation: node.expanded ? 90 : 0
                        font.bold: true; color: Theme.color.fgSecondary
                    }
                    QSkinCheckBox {
                        id: check
                        visible: node.visibilityState >= 0
                        x: 35 + node.depth * 16
                        anchors.verticalCenter: parent.verticalCenter
                        Binding on checked { value: node.visibilityState === Qt.Checked; delayed: true }
                        Binding on indeterminate { value: node.visibilityState === Qt.PartiallyChecked; delayed: true }
                        onToggled: tree.model.setData(tree.index(node.row, 0), checked ? Qt.Checked : Qt.Unchecked, Qt.CheckStateRole)
                    }
                    GIS.GISSymbolPreview {
                        visible: node.depth > 0
                        anchors.left: check.left; anchors.leftMargin: 20
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30; height: 20; geometryType: node.geometry
                        symbol: node.symbolStyle; sourceColor: node.sourceColor
                    }
                    Text {
                        anchors.left: check.left; anchors.leftMargin: node.depth ? 56 : 21
                        anchors.right: parent.right; anchors.rightMargin: node.depth ? 8 : 54
                        anchors.verticalCenter: parent.verticalCenter
                        text: node.depth ? node.display : ["面", "线", "点"][node.geometry] + "  " + node.display
                        font.bold: !node.depth && node.isTarget
                        textFormat: Text.PlainText; elide: Text.ElideRight
                        color: !node.depth && node.isTarget ? Theme.color.brand : Theme.color.fg; font.family: Theme.font.family; font.pixelSize: Theme.font.sm
                    }
                    QSkinButton {
                        visible: node.depth === 0
                        anchors.right: parent.right; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"; variant: "ghost"; text: "…"; accessibleName: "图层操作"
                        onClicked: layerMenu.showLayer(node, x, y + height)
                    }
                }
            }
            Caption { Layout.leftMargin: 12; text: "蓝色为绘制目标 · 拖动图层排序" }
            QSkinDivider { visible: mapView.hasSelection && parent.height > 400 }
            QSkinColumn {
                fill: true; padding: Theme.space.md; gap: Theme.space.sm
                visible: mapView.selectionCount > 1 && parent.height > 400
                Heading { level: 4; text: "已选择 " + mapView.selectionCount + " 个要素" }
                QSkinRow {
                    gap: Theme.space.sm
                    QSkinButton { size: "sm"; text: "选中记录"; onClicked: { if (drawer.opened) drawer.close(); tableDialog.showRows(-2) } }
                    QSkinButton { size: "sm"; text: "定位"; onClicked: { mapView.zoomSelected(); if (drawer.opened) drawer.close() } }
                    QSkinButton { size: "sm"; text: "清除"; onClicked: mapView.clearSelection() }
                }
            }
            QSkinColumn {
                fill: true
                padding: Theme.space.md
                gap: Theme.space.sm
                visible: window.single && parent.height > 400
                Heading { level: 4; text: "要素属性" }
                QSkinDescriptions {
                    visible: mapView.hasSelection
                    Layout.fillWidth: true
                    column: 1
                    gap: Theme.space.xs
                    labelWidth: 58
                    QSkinDescriptionsItem { label: "图层"; Body { text: mapView.selection.layerName ?? ""; elide: Text.ElideRight; maximumLineCount: 1; Layout.fillWidth: true } }
                    QSkinDescriptionsItem { label: "编号"; Body { text: mapView.selection.id ?? "" } }
                    QSkinDescriptionsItem { label: "名称"; Body { text: mapView.selection.name ?? ""; elide: Text.ElideRight; maximumLineCount: 1; Layout.fillWidth: true } }
                    QSkinDescriptionsItem { label: "颜色"; Body { text: mapView.selection.color ?? "" } }
                }
                Body {
                    visible: mapView.selection.length !== undefined
                    text: (mapView.selection.type === "面" ? "周长  " : "长度  ") + Number(mapView.selection.length ?? 0).toFixed(2) + " m"
                }
                Body {
                    visible: mapView.selection.area !== undefined
                    text: "面积  " + Number(mapView.selection.area ?? 0).toFixed(2) + " m²"
                }
                QSkinRow {
                    gap: Theme.space.sm
                    QSkinButton { text: "编辑属性"; onClicked: editor.edit() }
                    QSkinButton { text: "定位"; iconSource: window.icons + "locate-fixed.svg"; onClicked: { mapView.zoomSelected(); if (drawer.opened) drawer.close() } }
                }
            }
        }
    }
    QSkinDrawer {
        id: drawer
        edge: "left"
        onOpenedChanged: if (!opened) mapView.forceActiveFocus()
        panelWidth: Math.min(304, window.width - 36)
        Loader { Layout.fillWidth: true; Layout.preferredHeight: Math.max(160, window.height - 72); active: drawer.opened; sourceComponent: layersPanel }
    }
    AttributeTable { id: tableDialog; mapView: window.mapCanvas; onEditRequested: editor.edit(); onNoHits: result.showText("识别要素", "此处没有命中可见要素。") }
    LayerStyle { id: styleDialog; view: mapView; onOpenedChanged: if (!opened) mapView.forceActiveFocus() }
    QSkinDialog {
        id: exchange
        property bool exporting: false
        title: exporting ? "导出 CSV（WKT）" : "添加数据"
        panelWidth: Math.min(390, window.width - 24)
        onOpenedChanged: if (!opened) mapView.forceActiveFocus()
        Body {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: exchange.exporting
                ? "按几何类型合并导出所有同类图层的 WKT、编号、名称和颜色，包含隐藏要素。"
                : "按类型追加到蓝色目标图层。重复、非数字或超范围编号会重新分配，Ctrl+Z 可撤销本次添加。"
        }
        Repeater {
            model: exchange.exporting ? ["点", "线", "面"] : ["CSV", "SHP", "GeoJSON", "TXT"]
            QSkinButton {
                required property string modelData
                Layout.fillWidth: true
                text: exchange.exporting ? modelData + "要素.csv"
                    : modelData === "CSV" ? "CSV · X、Y 坐标点或 WKT"
                    : modelData === "GeoJSON" ? "GeoJSON · 二维点、线、单环面"
                    : modelData === "SHP" ? "SHP · 二维单部件，仅几何" : "TXT · 本程序保存的要素"
                enabled: !exchange.exporting || mapView.layerTypes.includes(modelData)
                onClicked: {
                    exchange.close()
                    if (exchange.exporting) mapView.exportCsv(modelData)
                    else mapView.addData(modelData)
                }
            }
        }
        Caption {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: exchange.exporting ? "坐标单位为米。单层 GeoJSON 请从图层菜单导出。" : "GeoJSON 经纬度按教学公式换算，不作真实投影转换。其他格式使用米制平面坐标。"
        }
        footer: QSkinButton { text: "取消"; onClicked: exchange.close() }
    }
    QSkinAlertDialog {
        id: deleteDialog
        title: "删除选中的 " + mapView.selectionCount + " 个要素？"
        description: "这次删除可以用一次撤销整体恢复。"
        panelWidth: Math.min(380, window.width - 24)
        confirmText: "删除"
        onConfirmed: mapView.deleteFeature()
    }
    QSkinAlertDialog {
        id: replaceDialog
        property string action
        readonly property bool exiting: action === "关闭"
        title: exiting ? "放弃更改并关闭？" : "替换当前工程？"
        description: exiting && photos.dirty ? "摄影测量数据独立于地图，请确认已保存摄影作业和地图修改。" : window.pendingEdits ? "未保存的修改将丢失。要保留修改，请取消并保存工程。" : "当前工程将被替换。"
        panelWidth: Math.min(380, window.width - 24)
        confirmText: exiting ? "放弃并关闭" : "继续"
        onConfirmed: {
            if (exiting) {
                window.discardOnClose = true
                window.close()
            } else window.project(action)
        }
    }
    FeatureEditor { id: editor; view: mapView; onOpenedChanged: if (!opened) mapView.forceActiveFocus() }
    QSkinDialog {
        id: result
        panelWidth: Math.min(380, window.width - 24)
        property var pairs: []
        function showText(heading, message, matches = []) {
            title = heading
            output.text = message
            pairs = matches
            open()
        }
        onOpenedChanged: if (opened) okButton.forceActiveFocus(); else mapView.forceActiveFocus()
        QSkinScrollArea {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(resultsColumn.implicitHeight + 8, window.height * 0.45)
            contentHeight: resultsColumn.implicitHeight
            ColumnLayout {
                id: resultsColumn
                width: parent.width - 12
                spacing: Theme.space.sm
                Body { id: output; Layout.fillWidth: true; wrapMode: Text.Wrap }
                Repeater {
                    model: result.pairs
                    QSkinButton {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData.label
                        onClicked: {
                            mapView.locatePair(modelData.first, modelData.second)
                            result.close()
                        }
                    }
                }
            }
        }
        footer: QSkinButton { id: okButton; text: "确定"; variant: "primary"; onClicked: result.close() }
    }
    QSkinTooltip { target: newTool; text: "新建空白工程" }
    QSkinTooltip { target: openTool; text: "打开工程 (Ctrl+O)" }
    QSkinTooltip { target: saveTool; text: "保存工程 (Ctrl+S)" }
    QSkinTooltip { target: layerTool; text: "显示或隐藏图层面板" }
    QSkinTooltip { target: boxTool; text: "矩形选择 (B) · Shift 增减选择" }
    QSkinTooltip { target: snapTool; text: (mapView.snapping ? "关闭" : "开启") + "捕捉 (F8) · 按住 Alt 临时忽略" }
    QSkinTooltip { target: distanceTool; text: "测量距离 (M)" }
    QSkinTooltip { target: areaTool; text: "测量面积 (A)" }
    QSkinTooltip { target: selectTool; text: "选择并拖动要素 (Esc)" }
    QSkinTooltip { target: panTool; text: "平移地图" }
    QSkinTooltip { target: zoomIn; text: "放大" }
    QSkinTooltip { target: zoomOut; text: "缩小" }
    QSkinTooltip { target: backTool; text: "上一范围 (Alt+←)" }
    QSkinTooltip { target: forwardTool; text: "下一范围 (Alt+→)" }
    QSkinTooltip { target: identifyTool; text: "识别此处所有可见要素 (I)" }
    QSkinTooltip { target: fit; text: "显示全部要素" }
    QSkinTooltip { target: addPoint; text: mapView.example ? "随机创建点 (P)" : "单击画布放置点 (P)" }
    QSkinTooltip { target: addSegment; text: "两次单击或拖出线段 (S)" }
    QSkinTooltip { target: addLine; text: mapView.example ? "随机创建线 (L)" : "拖出直线或逐点绘制折线 (L)" }
    QSkinTooltip { target: addPolygon; text: mapView.example ? "随机创建面 (G)" : "逐点绘制多边形 (G)" }
    QSkinTooltip { target: editTool; text: "编辑选中要素的属性" }
    QSkinTooltip { target: deleteTool; text: "删除选中要素 (Del)" }
}
