import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as C
import QSkin.Foundation 1.0
import QSkin.Contracts 1.0
import GISGraphicSystem as GIS

Rectangle {
    id: page
    objectName: "photoPage"
    color: Theme.color.bgElevated
    signal back
    property alias session: job
    property bool linked: true
    property bool activeA: true
    property bool outside: false
    property var trace: []
    readonly property bool measuring: mode === "length" || mode === "area"
    property bool tracking: false
    property bool showCodes: width >= 960
    property bool showTable: false
    property alias survey: codes
    readonly property bool editingHouse: mode === "house"
    property bool snappingHouse: true
    readonly property bool canUndo: !busy && (editingHouse ? b.raster.canUndoHouse : measuring ? trace.length > 0 : codes.drawing ? trace.length > 0 || codes.features.length > 0 : previous !== null || pendingSide > 0)
    property bool marks: true
    property bool swipe: false
    property real fraction: 0.5
    property string mode: "pan"
    property int pendingSide: 0
    property point pending
    property point cursorA
    property point cursorB
    property int current: -1
    property var previous: null
    property string requestName
    readonly property bool ready: a.ready && b.ready
    readonly property bool busy: job.busy || a.raster.busy || b.raster.busy
    readonly property int checks: job.pairs.filter(p => p.check).length
    readonly property int controls: job.pairs.length - checks
    readonly property var selected: current >= 0 ? job.pairs[current] : null
    readonly property bool narrow: width < 760
    readonly property bool dirty: b.raster.drawingDirty || codes.features.length > 0 || job.pairs.length > 0 || pendingSide !== 0 || trace.length > 0
    readonly property bool shortcuts: visible && enabled && !confirm.opened && !help.opened && !menus.opened
    onVisibleChanged: if (visible)
        forceActiveFocus()
    Shortcut {
        sequence: "Esc"
        enabled: page.shortcuts
        onActivated: page.cancelPick()
    }
    Shortcut {
        sequence: "Ctrl+Z"
        enabled: page.shortcuts && !busy
        onActivated: page.undo()
    }
    Shortcut {
        sequence: "F"
        enabled: page.shortcuts
        onActivated: page.full()
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: page.shortcuts && codes.drawing && !page.busy
        onActivated: codes.finish()
    }
    Shortcut {
        sequence: "C"
        enabled: page.shortcuts && codes.area && !codes.rectangleMode && !page.busy
        onActivated: codes.finish()
    }
    Shortcut {
        sequence: "Ctrl+S"
        enabled: page.shortcuts && job.desktop && !page.busy && (a.ready || b.ready)
        onActivated: page.saveWork()
    }
    Shortcut {
        sequence: "F8"
        enabled: page.shortcuts && page.editingHouse
        onActivated: page.snappingHouse = !page.snappingHouse
    }
    GIS.PhotoSession {
        id: job
        left: a.raster
        right: b.raster
        onNotice: message => page.problem(message)
        onChanged: {
            if (!valid)
                page.swipe = false;
            page.outside = false;
            if (page.current >= pairs.length)
                page.current = pairs.length - 1;
        }
        onProjectRestored: state => page.restoreWork(state)
        onImported: {
            page.cancelPick();
            page.current = -1;
            page.previous = null;
            page.full();
        }
    }
    function saveWork(file = "") {
        const state = {
            drawingPath: b.raster.drawingPath, showDrawing: b.raster.showDrawing,
            features: codes.features, code: codes.current?.code ?? 0,
            rectangular: codes.rectangular, parallel: codes.parallel, trace, mode, current,
            pendingSide, pending, linked, marks, showTable, showCodes, fraction, swipe,
            centerA: a.raster.center, centerB: b.raster.center,
            zoomA: a.raster.zoom, zoomB: b.raster.zoom
        };
        const saved = job.saveProject(state, file);
        if (saved) {
            b.raster.markDrawingSaved();
            problem("摄影作业已保存");
        }
        return saved;
    }
    function restoreWork(state) {
        cancelPick();
        previous = null;
        tracking = false;
        b.raster.showDrawing = state.showDrawing !== false;
        codes.features = Array.from(state.features ?? []);
        codes.current = codes.codes.find(c => c.code === state.code) ?? null;
        codes.rectangular = !!state.rectangular;
        codes.parallel = !!state.parallel;
        current = state.current >= 0 && state.current < job.pairs.length ? state.current : -1;
        const valid = ["pan", "length", "area", "check", "control"];
        if (codes.current) valid.push("survey");
        if (current >= 0) valid.push("edit");
        if (b.raster.drawingCount) valid.push("house");
        mode = valid.includes(state.mode) ? state.mode : "pan";
        trace = Array.from(state.trace ?? []);
        pendingSide = state.pendingSide ?? 0;
        if (pendingSide) pending = state.pending;
        linked = state.linked !== false;
        marks = state.marks !== false;
        showTable = !!state.showTable;
        showCodes = state.showCodes ?? (width >= 960);
        fraction = state.fraction ?? 0.5;
        swipe = !!state.swipe && job.valid;
        if (state.zoomA > 0) a.raster.look(state.centerA, state.zoomA);
        if (state.zoomB > 0) b.raster.look(state.centerB, state.zoomB);
    }
    function loaded(first) {
        if (!first) codes.features = [];
        cancelPick();
        previous = null;
        current = -1;
        tracking = false;
        job.imageReady();
    }
    function problem(message) {
        toast.show(message, "info", 4800);
    }
    function request(action) {
        if (busy)
            return;
        if (b.raster.drawingDirty && action === "drawing" && !b.raster.saveDrawing()) return;
        if (dirty && ["project", "left", "right", "demo", "import", "match"].includes(action)) {
            requestName = action;
            confirm.open();
        } else
            execute(action);
    }
    function execute(action) {
        if (action === "project") job.openProject();
        else if (action === "drawing") b.raster.openDrawing();
        else if (action === "left")
            a.raster.open();
        else if (action === "right")
            b.raster.open();
        else if (action === "demo")
            job.demo();
        else if (action === "import")
            job.importCsv();
        else
            job.process(action);
    }
    function cancelPick() {
        pendingSide = 0;
        trace = [];
        mode = "pan";
    }
    function zoomBy(factor) {
        const p = activeA ? a : b;
        if (p.ready) p.aim(p.raster.center, p.raster.zoom * factor);
    }
    function full() {
        outside = false;
        a.raster.fit();
        b.raster.fit();
        tracking = false;
    }
    function track(first, p) {
        tracking = true;
        if (first) {
            cursorA = p;
            cursorB = job.project(true, p);
        } else {
            cursorB = p;
            cursorA = job.project(false, p);
        }
    }
    function sync(first) {
        if (!linked || !ready)
            return;
        const src = first ? a.raster : b.raster, dst = first ? b.raster : a.raster;
        const p = src.center, q = job.project(first, p);
        // 单应变换没有全图统一比例，在中心取局部面积比例来同步放大率。
        const u = job.project(first, Qt.point(p.x + 1, p.y)), v = job.project(first, Qt.point(p.x, p.y + 1));
        const ratio = Math.sqrt(Math.abs((u.x - q.x) * (v.y - q.y) - (u.y - q.y) * (v.x - q.x)));
        outside = !(ratio > 1e-8 && q.x >= 0 && q.y >= 0 && q.x <= dst.pixels.width && q.y <= dst.pixels.height);
        if (!outside)
            dst.look(q, src.zoom / ratio);
    }
    function locate(i) {
        if (mode === "edit" || pendingSide)
            cancelPick();
        outside = false;
        current = i;
        marks = true;
        const r = job.pairs[i];
        if (!r)
            return;
        a.raster.look(Qt.point(r.ax, r.ay), Math.max(a.raster.zoom, 1));
        b.raster.look(Qt.point(r.bx, r.by), Math.max(b.raster.zoom, 1));
    }
    function change(list) {
        previous = job.pairs.slice();
        job.replace(list);
    }
    function undo() {
        if (editingHouse) { b.raster.undoHouse(); return; }
        if (codes.drawing) {
            if (trace.length) trace = trace.slice(0,-1);
            else codes.undoFeature();
            return;
        }
        if (measuring) {
            trace = trace.slice(0, -1);
            return;
        }
        if (pendingSide) {
            pendingSide = 0;
            return;
        }
        if (mode === "edit")
            cancelPick();
        if (previous !== null) {
            const old = previous;
            previous = null;
            job.replace(old);
        }
    }
    function pick(first, p) {
        if (editingHouse) {
            if (!first) b.raster.selectHouse(p);
            return;
        }
        if (codes.drawing) {
            if (first) problem("请在 B 图采集地物");
            else codes.pick(p);
            return;
        }
        if (measuring) {
            if (first) {
                problem("请在 B 图采集，A 图用于联动核对");
                return;
            }
            trace = trace.concat([p]);
            return;
        }
        if (!ready)
            return;
        if (mode === "pan") {
            if (linked)
                (first ? a : b).aim(p, (first ? a : b).raster.zoom);
            return;
        }
        const side = first ? 1 : 2;
        if (!pendingSide || pendingSide === side) {
            pendingSide = side;
            pending = p;
            return;
        }
        const l = first ? p : pending, r = first ? pending : p;
        const list = job.pairs.slice();
        const record = {
            ax: l.x,
            ay: l.y,
            bx: r.x,
            by: r.y,
            check: mode === "check"
        };
        if (mode === "edit" && selected) {
            record.check = selected.check;
            list[current] = record;
            mode = "pan";
        } else {
            list.push(record);
            current = list.length - 1;
        }
        pendingSide = 0;
        change(list);
        ledger.positionViewAtIndex(current, ListView.Contain);
    }
    function switchRole() {
        const list = job.pairs.slice();
        list[current] = Object.assign({}, selected, {
            check: !selected.check
        });
        change(list);
    }
    function removeRow() {
        const list = job.pairs.slice();
        list.splice(current, 1);
        cancelPick();
        change(list);
    }
    function tool(value) {
        if (codes.drawing && trace.length) {
            problem("请先完成当前地物或按 Esc 取消草稿");
            return;
        }
        trace = [];
        pendingSide = 0;
        if (value === "house") b.raster.showDrawing = true;
        mode = value;
        showTable = ["control", "check", "edit"].includes(value);
        swipe = false;
        if (value !== "pan")
            marks = true;
    }

    function statusText() {
        if (busy) return "正在处理影像…";
        if (editingHouse) return b.raster.selectedHouse ? "房屋  " + b.raster.selectedHouse + "  ·  拖动顶点，Alt 暂停捕捉" : "在 B 图点选房屋，拖动外环顶点";
        if (codes.rectangleMode) return ["B 图 · 指定第一角点", "指定相邻角点", "指定对边位置"][trace.length] ?? "";
        if (codes.road && codes.parallel) return "B 图 · 沿一侧采集，在对侧右键生成平行线";
        if (codes.drawing) return codes.current.kind === "point" ? "B 图 · 指定位置" : "B 图 · 已采 " + trace.length + " 点 · 右键或 Enter 完成";
        if (measuring) return job.measure(trace, mode === "area", false);
        if (pendingSide) return "请在 " + (pendingSide === 1 ? "B" : "A") + " 图点击同一地物 · Esc 取消";
        if (outside && linked) return "超出另一幅影像范围 · 暂停跟随";
        if (mode !== "pan") return "两图依次点击同一地物 · 拖动平移";
        if (b.raster.drawingCount) return "点选“修房屋”编辑原图稿 · 地物 CSV 仅含新采集内容";
        if (!ready) return "打开两张影像，或载入本机示例";
        return job.valid ? "已配准 · 平面近似，地形和楼高可产生视差" : job.error;
    }
    component Label: Body {
        wrapMode: Text.NoWrap
        verticalAlignment: Text.AlignVCenter
    }
    component Strip: Flickable {
        Layout.fillWidth: true
        Layout.preferredHeight: Theme.size.controlMd + 2
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: line.width
        contentHeight: height
        default property alias tools: line.data
        Row {
            id: line
            spacing: Theme.space.xs
            height: parent.height
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space.xs
        spacing: Theme.space.xs
        RowLayout {
            Layout.fillWidth: true
            QSkinButton { text: "‹ 地图"; size: "sm"; variant: "text"; onClicked: page.back() }
            Heading { visible: !page.narrow; level: 4; text: "摄影测量" }
            QSkinDivider { visible: !page.narrow; orientation: "vertical"; fill: false }
            AppMenubar {
                id: menus
                model: [
                    {text:"文件", items:[
                        {text:"打开摄影作业…", enabled:job.desktop && !busy, run:()=>page.request("project")},
                        {text:"保存摄影作业…    Ctrl+S", enabled:job.desktop && !busy && (a.ready || b.ready), run:()=>page.saveWork()},
                        {text:"另存完整图稿…", enabled:b.raster.drawingCount>0 && !busy, run:()=>b.raster.saveDrawing()}, "separator",
                        {text:"打开 A 影像…", enabled:!busy, run:()=>page.request("left")},
                        {text:"打开 B 影像…", enabled:!busy, run:()=>page.request("right")},
                        {text:"叠加工作台图稿…", enabled:b.raster.metric && !busy, run:()=>page.request("drawing")},
                        {text:"太白实景示例", enabled:job.demoAvailable && !busy, run:()=>page.request("demo")}, "separator",
                        {text:"导入点对…", enabled:ready && !busy, run:()=>page.request("import")},
                        {text:"导出点对 CSV…", enabled:job.pairs.length>0 && !busy, run:()=>job.exportCsv()},
                        {text:"导出地物 CSV…", enabled:codes.features.length>0 && !busy, run:()=>job.exportFeatures(codes.features)}]},
                    {text:"视图", items:[
                        {text:"实景三维 · B 图中心", enabled:job.desktop && b.raster.crs==="EPSG:32648" && !busy, run:()=>job.openScene()},
                        {text:"全图    F", run:()=>page.full()},
                        {text:showCodes?"隐藏常用编码":"显示常用编码", run:()=>showCodes=!showCodes},
                        {text:showTable?"隐藏点对表":"显示点对表", run:()=>showTable=!showTable},
                        {text:marks?"隐藏点号":"显示点号", run:()=>marks=!marks}]},
                    {text:"配准", items:[
                        {text:"自动匹配…", enabled:job.desktop && ready && !busy, run:()=>page.request("match")},
                        {text:"前方交会…", enabled:job.desktop && job.pairs.length>0 && !pendingSide && !busy, run:()=>job.process("stereo")},
                        {text:"平面纠正导出…", enabled:job.desktop && job.valid && !busy, run:()=>job.process("warp")}]},
                    {text:"测图", items:[
                        {text:"常用编码", run:()=>showCodes=true},
                        {text:"结束采集    Enter", enabled:codes.drawing && !busy, run:()=>codes.finish()},
                        {text:"撤销    Ctrl+Z", enabled:canUndo, run:()=>page.undo()},
                        {text:"取消    Esc", run:()=>page.cancelPick()},
                        {text:"作业帮助", run:()=>help.open()}]}
                ]
            }
            Item { Layout.fillWidth: true }
            QSkinButton { visible: job.demoAvailable && !page.narrow; size:"sm"; variant:"text"; text:"太白实景示例"; enabled:!busy; onClicked:page.request("demo") }
            QSkinTag { visible: page.width>900; variant:"primary"; text:!ready ? "等待影像" : job.valid ? "平面配准" : "相对位置" }
        }
        QSkinDivider {}
        Strip {
            QSkinButtonGroup {
                QSkinButton { text:"编码"; iconSource:"qrc:/qt/qml/Lucide/layers.svg"; variant:showCodes?"primary":"default"; onClicked:showCodes=!showCodes }
                QSkinButton {
                    visible: job.desktop
                    text: b.raster.drawingCount ? "图稿 " + b.raster.drawingCount : "叠加图稿"
                    enabled: b.raster.metric && !page.busy
                    variant: b.raster.drawingCount && b.raster.showDrawing ? "primary" : "default"
                    onClicked: {
                        if (b.raster.drawingCount) {
                            if (page.editingHouse) page.cancelPick();
                            b.raster.showDrawing = !b.raster.showDrawing;
                        }
                        else b.raster.openDrawing();
                    }
                }
                QSkinButton {
                    visible: b.raster.drawingCount > 0
                    text: "修房屋"
                    enabled: !page.busy
                    variant: page.editingHouse ? "primary" : "default"
                    onClicked: page.tool("house")
                }
                QSkinButton { text:"点对表"; variant:showTable?"primary":"default"; onClicked:showTable=!showTable }
            }
            QSkinButtonGroup {
                QSkinButton { text:"平移"; iconSource:"qrc:/qt/qml/Lucide/move.svg"; variant:mode==="pan"?"primary":"default"; onClicked:page.tool("pan") }
                QSkinButton { text:"全图"; iconSource:"qrc:/qt/qml/Lucide/maximize.svg"; onClicked:page.full() }
                QSkinButton { text:"−"; onClicked:page.zoomBy(1/1.5) }
                QSkinButton { text:"+"; onClicked:page.zoomBy(1.5) }
            }
            QSkinButtonGroup {
                QSkinButton { text:linked?"LINK  已联动":"LINK  独立"; variant:linked?"primary":"default"; onClicked:{linked=!linked; page.sync(activeA)} }
                QSkinButton { text:"卷帘"; enabled:job.valid && !(codes.drawing && trace.length); variant:swipe?"primary":"default"; onClicked:{page.cancelPick(); swipe=!swipe} }
            }
            QSkinButtonGroup {
                QSkinButton { text:"控制点"; enabled:ready && !busy; variant:mode==="control"?"primary":"default"; onClicked:page.tool("control") }
                QSkinButton { text:"检查点"; enabled:ready && !busy; variant:mode==="check"?"primary":"default"; onClicked:page.tool("check") }
                QSkinButton { text:"点号"; variant:marks?"primary":"default"; onClicked:marks=!marks }
            }
            QSkinButtonGroup {
                QSkinButton { text:"测距"; iconSource:"qrc:/qt/qml/Lucide/ruler.svg"; enabled:b.ready && !busy; variant:mode==="length"?"primary":"default"; onClicked:page.tool("length") }
                QSkinButton { text:"测面"; iconSource:"qrc:/qt/qml/Lucide/scaling.svg"; enabled:b.ready && !busy; variant:mode==="area"?"primary":"default"; onClicked:page.tool("area") }
                QSkinButton { text:"撤销"; enabled:page.canUndo; onClicked:page.undo() }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            PhotoSurvey {
                id: codes
                desk: page
                raster: b.raster
                Layout.preferredWidth: 156
                Layout.fillHeight: true
                visible: page.showCodes
            }
            GridLayout {
                columns: page.narrow && page.height > 540 ? 1 : 2
                rowSpacing: 6
                columnSpacing: 6
                Layout.fillWidth: true
                Layout.fillHeight: true
                uniformCellWidths: true
                uniformCellHeights: true
                PhotoPane {
                    id: a
                    first: true
                    desk: page
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                }
                PhotoPane {
                    id: b
                    first: false
                    desk: page
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                }
            }
        }
        Strip {
            visible: page.editingHouse
            QSkinButton { text: "捕捉  F8"; variant: page.snappingHouse ? "primary" : "default"; onClicked: page.snappingHouse = !page.snappingHouse }
            QSkinButton { text: "撤销修编"; enabled: page.canUndo; onClicked: page.undo() }
            QSkinButton { text: "另存图稿"; enabled: !page.busy; onClicked: b.raster.saveDrawing() }
            QSkinButton { text: "实景三维"; enabled: b.raster.crs === "EPSG:32648" && !page.busy; onClicked: job.openScene() }
            QSkinButton { text: "结束修编"; onClicked: page.cancelPick() }
        }
        Strip {
            visible: codes.drawing
            QSkinButtonGroup {
                visible: codes.area
                QSkinButton { text:"三点矩形"; variant:codes.rectangular?"primary":"default"; enabled:!trace.length; onClicked:codes.rectangular=true }
                QSkinButton { text:"多边形"; variant:!codes.rectangular?"primary":"default"; enabled:!trace.length; onClicked:codes.rectangular=false }
            }
            QSkinButton {
                visible: codes.road
                text: "结束生成平行线"
                variant: codes.parallel ? "primary" : "default"
                onClicked: codes.parallel = !codes.parallel
            }
            QSkinButton { visible: !codes.road || !codes.parallel; text:"完成"; enabled:trace.length>0 && !busy; onClicked:codes.finish() }
            QSkinButton { text:"取消"; onClicked:page.cancelPick() }
        }
        Strip {
            visible: showTable || measuring
            QSkinButton {
                text: "导出线面"
                visible: measuring
                enabled: b.raster.metric && trace.length >= (mode === "area" ? 3 : 2)
                variant: "primary"
                onClicked: job.measure(trace, mode === "area", true)
            }
            QSkinButton {
                visible: showTable
                text: "导入点对"
                enabled: ready && !busy
                onClicked: page.request("import")
            }
            QSkinButton {
                visible: showTable
                text: "导出 CSV"
                variant: "primary"
                enabled: job.pairs.length > 0 && !busy
                onClicked: job.exportCsv()
            }
            QSkinButton {
                visible: showTable
                text: "重采"
                variant: checked ? "primary" : "default"
                checked: mode === "edit"
                enabled: !!selected && !busy
                onClicked: page.tool("edit")
            }
            QSkinButton {
                visible: showTable
                text: selected?.check ? "转控制点" : "转检查点"
                enabled: !!selected && !busy && !pendingSide
                onClicked: page.switchRole()
            }
            QSkinButton {
                visible: showTable
                text: "移除"
                enabled: !!selected && !busy
                onClicked: page.removeRow()
            }
            Label {
                visible: showTable
                leftPadding: 8
                height: 31
                color: Theme.color.fgSecondary
                text: selected?.xyz ? "ECEF  " + [selected.xyz.x, selected.xyz.y, selected.xyz.z].map(x => x.toFixed(3)).join("   ") + " m   ∠ " + selected.xyz.angle.toFixed(2) + "°" : "点对记录   /   点击行同步定位"
            }
        }
        Rectangle {
            Layout.fillWidth: true
            visible: showTable && page.height > 490
            Layout.preferredHeight: page.narrow ? 92 : Math.min(180, page.height * 0.225)
            color: Theme.color.bgSunken
            clip: true
            radius: 4
            Cells {
                width: parent.width
                height: 27
                ink: Theme.color.fgSecondary
                values: ["ID", "类型", "A  /  x, y", "B  /  x, y", "残差 px", "重投影 px"]
            }
            ListView {
                id: ledger
                clip: true
                anchors.fill: parent
                anchors.topMargin: 27
                model: job.pairs
                currentIndex: page.current
                C.ScrollBar.vertical: C.ScrollBar {}
                delegate: Rectangle {
                    required property int index
                    required property var modelData
                    width: ledger.width
                    height: 28
                    color: page.current === index ? Theme.color.brandSubtle : hover.hovered ? Theme.color.bgSunken : index % 2 ? Theme.color.bgElevated : Theme.color.bgSubtle
                    HoverHandler {
                        id: hover
                    }
                    Cells {
                        width: parent.width
                        height: parent.height
                        values: [String(index + 1).padStart(2, "0"), modelData.check ? "检查" : "控制", modelData.ax.toFixed(2) + ", " + modelData.ay.toFixed(2), modelData.bx.toFixed(2) + ", " + modelData.by.toFixed(2), modelData.residual?.toFixed(2) ?? "—", modelData.xyz?.reproj.toFixed(2) ?? "—"]
                    }
                    TapHandler {
                        onTapped: page.locate(index)
                    }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: !job.pairs.length
                color: Theme.color.fgMuted
                text: "暂无点对 · 至少 4 对分散的控制点可启用平面配准"
            }
        }
        QSkinDivider {}
        RowLayout {
            Layout.fillWidth: true
            QSkinTag { variant:"primary"; text:page.editingHouse ? "修房屋" : codes.drawing ? codes.current.name : measuring ? mode==="area"?"测面":"测距" : mode==="pan"?"平移":"点对" }
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                color: pendingSide ? Theme.color.brand : Theme.color.fgSecondary
                text: page.statusText()
            }
            Label {
                visible: !page.narrow
                text: "控制  " + controls + "   " + (job.valid ? job.rms.toFixed(2) + " px" : "—")
                color: Theme.color.brand
            }
            Label {
                visible: !page.narrow
                text: "检查  " + checks + "   " + (job.valid && checks ? job.checkRms.toFixed(2) + " px" : "—")
                color: Theme.color.warning
            }
        }
    }
    component Cells: Row {
        property var values
        property color ink: Theme.color.fg
        Repeater {
            model: parent.values
            Label {
                required property var modelData
                required property int index
                width: parent.width * [.09, .13, .26, .26, .13, .13][index]
                height: parent.height
                elide: Text.ElideRight
                leftPadding: 6
                font.pixelSize: page.narrow ? 10 : 12
                color: index === 1 && modelData === "检查" ? Theme.color.warning : parent.ink
                text: modelData
            }
        }
    }
    QSkinToast {
        id: toast
        anchors.fill: parent
    }
    QSkinAlertDialog {
        id: confirm
        title: "替换当前作业？"
        description: "打开作业会替换当前摄影数据。更换影像会清空点对和草稿，更换 B 图还会清除地物。请先保存需要的内容。"
        panelWidth: Math.min(390, page.width - 24)
        confirmText: "继续"
        onConfirmed: page.execute(page.requestName)
    }
    QSkinDialog {
        id: help
        title: "双视图作业"
        panelWidth: Math.min(510, page.width - 24)
        QSkinScrollArea {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(page.height * 0.6, instructions.implicitHeight + 8)
            contentHeight: instructions.implicitHeight
            Body {
                id: instructions
                width: parent.width
                text: "01    A 打开倾斜航片，B 打开正射影像。滚轮缩放，拖动平移，单击居中。LINK 未配准时仅按相对位置同步。\n\n" + "02    在两图依次点同一处路面细节，至少四对控制点。检查点不参与拟合。像素从左上外角起，首像素中心为 (0.5, 0.5)。\n\n" + "03    点行同步定位。卷帘在 B 图对照，误差以 B 像素计。平面纠正不能消除地形与建筑高差。测距、测面在 B 图逐点采集，米制投影可导出 WKT。\n\n" + "04    Windows 前方交会需两张原始航片和对应 CC 空三 XML，输出 EPSG:4978 地心坐标。\n\n05    常用编码在米制 B 图上采集。房屋三点定矩形，折线和多边形右键完成。Ctrl+Z 退点，草稿为空时撤销上一地物。\n\nWindows 可用 Ctrl+S 保存摄影作业。作业包含图稿快照，请保留源影像。工作台图稿可单独另存。"
            }
        }
        footer: QSkinButton {
            text: "知道了"
            variant: "primary"
            onClicked: help.close()
        }
    }
}
