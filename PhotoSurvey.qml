import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as C
import QSkin.Foundation 1.0
import QSkin.Contracts 1.0

Rectangle {
    id: panel
    required property var desk
    required property var raster
    property var features: []
    property var current: null
    property bool parallel: false
    readonly property bool road: drawing && !!current?.road
    property bool rectangular: false
    readonly property bool drawing: desk.mode === "survey"
    readonly property bool area: drawing && current?.kind === "area"
    readonly property bool rectangleMode: area && rectangular
    readonly property bool available: raster.metric && !desk.busy
    // EPS 6.0 三维测图 · 常用编码工具条（节选）
    readonly property var codes: [
        {name:"建成房屋", code:3103013, kind:"area", ink:"#ff956e"},
        {name:"简易房屋", code:3103015, kind:"area", ink:"#ffbc8e"},
        {name:"主干道边线", code:4305014, road:true, kind:"line", ink:"#ffde59"},
        {name:"次干道边线", code:4305024, road:true, kind:"line", ink:"#ffde59"},
        {name:"支路边线", code:4305034, road:true, kind:"line", ink:"#ffde59"},
        {name:"小路", code:4403002, kind:"line", ink:"#ffde59"},
        {name:"地面河流面", code:2101013, kind:"area", ink:"#54dfff"},
        {name:"池塘", code:2301023, kind:"area", ink:"#54dfff"},
        {name:"配电线架空线", code:5102012, kind:"line", ink:"#ff97ea"},
        {name:"路灯", code:3805011, kind:"point", ink:"#ff97ea"},
        {name:"旱地", code:8103023, kind:"area", ink:"#8bfd80"},
        {name:"稻田", code:8103013, kind:"area", ink:"#8bfd80"}
    ]
    function start(item) {
        if (drawing && current.code === item.code) return
        if (drawing && desk.trace.length) {
            desk.problem("请先完成当前地物或按 Esc 取消草稿")
            return
        }
        parallel = false
        current = item
        desk.tool("survey")
        desk.marks = false
        rectangular = item.code === 3103013 || item.code === 3103015
    }
    function pick(p) {
        const points = desk.trace
        if (points.length && points[points.length-1].x === p.x && points[points.length-1].y === p.y)
            return
        desk.trace = points.concat([p])
        if (current.kind === "point" || (rectangleMode && desk.trace.length === 3))
            finish()
    }
    function undoFeature() {
        features = features.slice(0, features[features.length-1]?.secondEdge ? -2 : -1)
    }
    function finish(cursor) {
        if (!drawing || !available) return
        let vertices = desk.trace
        if (vertices.length < (area ? 3 : current.kind === "line" ? 2 : 1)) {
            desk.problem("顶点不足，请继续采集或按 Esc 取消")
            return
        }
        if (rectangleMode) {
            vertices = desk.session.rectangle(vertices)
            if (!vertices.length || vertices.some(p => p.x < 0 || p.y < 0 || p.x > raster.pixels.width || p.y > raster.pixels.height)) {
                desk.trace = desk.trace.slice(0, 2)
                desk.problem("矩形退化或越出影像，请重选第三点")
                return
            }
        }
        if (area && !desk.session.validBoundary(vertices)) {
            desk.problem("边界自交或退化，按 Ctrl+Z 回退顶点")
            return
        }
        const batch = [Object.assign({}, current, {vertices: vertices})]
        if (road && parallel) {
            if (!cursor) {
                desk.problem("在 B 图道路对侧右键指定宽度")
                return
            }
            const side = desk.session.parallelEdge(vertices, cursor)
            if (!side.length) {
                desk.problem("无法生成平行线，请检查宽度、转角及影像边界")
                return
            }
            batch.push(Object.assign({}, current, {vertices:side, secondEdge:true}))
        }
        features = features.concat(batch)
        desk.trace = []
    }
    color: Theme.color.bgElevated
    border.color: Theme.color.border
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space.xs
        spacing: Theme.space.xs
        RowLayout {
            Body { text: "常用编码"; Layout.fillWidth: true; leftPadding: 5 }
            QSkinTag { text: panel.features.length + " 个"; variant: "primary" }
        }
        QSkinDivider {}
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: panel.codes
            C.ScrollBar.vertical: C.ScrollBar {}
            delegate: QSkinButton {
                required property var modelData
                width: ListView.view.width
                size: "sm"
                enabled: panel.available
                text: modelData.name
                checked: panel.drawing && panel.current?.code === modelData.code
                variant: checked ? "primary" : "text"
                iconSource: "qrc:/qt/qml/QGIS-Icons/mActionCapture" + ({point:"Point", line:"Line", area:"Polygon"})[modelData.kind] + ".svg"
                onClicked: panel.start(modelData)
            }
        }
        QSkinDivider {}
        Caption {
            Layout.fillWidth: true
            text: !raster.metric ? "B 图需米制正射影像" : panel.drawing ? panel.current.name + "  " + panel.current.code : "选择地物开始采集"
            horizontalAlignment: Text.AlignHCenter
        }
        QSkinButton {
            Layout.fillWidth: true
            size: "sm"; text: "导出地物 CSV"
            enabled: panel.available && panel.features.length > 0
            onClicked: desk.session.exportFeatures(panel.features)
        }
    }
}
