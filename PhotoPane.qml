import QtQuick
import QtQuick.Layouts
import QSkin.Foundation 1.0
import QSkin.Contracts 1.0
import GISGraphicSystem as GIS

Rectangle {
    id: pane
    required property var desk
    required property bool first
    property alias raster: image
    readonly property bool ready: image.pixels.width > 0
    readonly property color accent: Theme.color.brand
    readonly property point cursor: first ? desk.cursorA : desk.cursorB
    readonly property point screenCursor: screen(cursor)
    color: Theme.color.bgElevated
    border.color: Theme.color.border
    clip: true
    function screen(p) {
        return Qt.point((p.x - image.center.x) * image.zoom + image.width / 2, (p.y - image.center.y) * image.zoom + image.height / 2);
    }
    function aim(p, z) {
        image.look(Qt.point(Math.max(0, Math.min(image.pixels.width, p.x)), Math.max(0, Math.min(image.pixels.height, p.y))), z);
        desk.sync(first);
    }
    function zoomAt(x, y, factor) {
        const p = image.pixel(Qt.point(x, y));
        const z = Math.min(64, Math.max(0.1 * Math.min(image.width / image.pixels.width, image.height / image.pixels.height), image.zoom * factor));
        aim(Qt.point(p.x - (x - image.width / 2) / z, p.y - (y - image.height / 2) / z), z);
    }
    RowLayout {
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            margins: 4
        }
        height: 26
        spacing: 8
        QSkinTag {
            text: pane.first ? "A" : "B"
            variant: desk.activeA === pane.first ? "primary" : "default"
        }
        Body {
            Layout.fillWidth: true
            elide: Text.ElideMiddle
            maximumLineCount: 1
            text: pane.ready ? image.name : pane.first ? "倾斜影像" : "正射影像 / 航片"
        }
        QSkinButton {
            size: "sm"; variant: "text"
            visible: pane.ready && pane.width > 280
            text: (image.zoom * 100).toFixed(1) + "%"
            accessibleName: "原始像素 1:1"
            onClicked: pane.aim(image.center, 1)
        }
        QSkinButton {
            size: "sm"; variant: "text"
            text: pane.ready ? "替换" : "打开"
            enabled: !desk.busy
            onClicked: desk.request(first ? "left" : "right")
        }
    }
    GIS.PhotoRaster {
        id: image
        objectName: pane.first ? "photoA" : "photoB"
        anchors {
            fill: parent
            topMargin: 34
            bottomMargin: 23
        }
        clip: true
        onLoaded: desk.loaded(pane.first)
        onFailed: message => {
            desk.session.cancelDemo();
            desk.problem(message);
        }
        reveal: !pane.first && desk.swipe ? desk.fraction : 0
        Rectangle {
            anchors.fill: parent
            z: -1
            color: Theme.color.bgSunken
        }
        Column {
            anchors.centerIn: parent
            spacing: 12
            visible: !pane.ready || image.busy
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 50
                height: 42
                radius: 6
                color: Theme.color.brandSubtle
                Text {
                    anchors.centerIn: parent
                    color: pane.accent
                    text: image.busy ? "···" : "+"
                    font.pixelSize: 25
                }
            }
            Body {
                anchors.horizontalCenter: parent.horizontalCenter
                text: image.busy ? "读取影像…" : pane.first ? "打开倾斜航片" : "打开正射图或第二张航片"
            }
            Caption {
                anchors.horizontalCenter: parent.horizontalCenter
                text: desk.session.desktop ? "GeoTIFF  /  JPEG  /  PNG" : "JPEG  /  PNG"
            }
        }
        // 手柄按屏幕大小绘制，释放时才修改图稿，取消拖动不会污染撤销记录。
        Item {
            id: handles
            anchors.fill: parent
            z: 5
            visible: !pane.first && desk.editingHouse && image.showDrawing
            property int moving: -1
            property point target
            property bool snapped: false
            onVisibleChanged: moving = -1
            function preview(e) {
                const p = image.pixel(Qt.point(e.x,e.y));
                target = desk.snappingHouse && !(e.modifiers & Qt.AltModifier) ? image.snapHouse(p) : p;
                snapped = target.x !== p.x || target.y !== p.y;
            }
            Canvas {
                id: outline
                anchors.fill: parent
                property var points: handles.visible ? image.houseVertices : []
                onPointsChanged: requestPaint()
                Connections {
                    target: image
                    function onMoved() { if (handles.visible) outline.requestPaint() }
                }
                Connections {
                    target: handles
                    function onMovingChanged() { outline.requestPaint() }
                    function onTargetChanged() { outline.requestPaint() }
                }
                onPaint: {
                    const c = getContext("2d");
                    c.clearRect(0,0,width,height);
                    if (!points.length) return;
                    c.beginPath();
                    for (let i=0; i<points.length; ++i) {
                        const p = pane.screen(i === handles.moving ? handles.target : points[i]);
                        if (!i) c.moveTo(p.x,p.y);
                        else c.lineTo(p.x,p.y);
                    }
                    c.closePath();
                    c.lineWidth = 3;
                    c.strokeStyle = "#38ffd5";
                    c.stroke();
                }
            }
            Repeater {
                model: outline.points
                Rectangle {
                    required property int index
                    required property var modelData
                    readonly property bool active: index === handles.moving
                    readonly property point pos: pane.screen(active ? handles.target : modelData)
                    x: pos.x-width/2
                    y: pos.y-height/2
                    width: active ? 13 : 9
                    height: width
                    border.color: "#142839"
                    color: active && handles.snapped ? "#ffdd46" : "#38ffd5"
                }
            }
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            cursorShape: pressed ? Qt.ClosedHandCursor : desk.mode === "pan" ? Qt.OpenHandCursor : Qt.CrossCursor
            property point pressAt
            property point base
            property bool dragged
            onPressed: e => {
                pressAt = Qt.point(e.x, e.y);
                base = image.center;
                dragged = false;
                desk.activeA = pane.first;
                if (handles.visible && !desk.busy && e.button === Qt.LeftButton) {
                    let distance = 9;
                    for (let i=0; i<outline.points.length; ++i) {
                        const p = pane.screen(outline.points[i]);
                        const d = Math.hypot(e.x-p.x, e.y-p.y);
                        if (d < distance) {
                            distance = d;
                            handles.target = outline.points[i];
                            handles.snapped = false;
                            handles.moving = i;
                        }
                    }
                }
            }
            onCanceled: handles.moving = -1
            onPositionChanged: e => {
                if (!pane.ready)
                    return;
                const dx = e.x - pressAt.x, dy = e.y - pressAt.y;
                if (handles.moving >= 0) {
                    handles.preview(e);
                    return;
                }
                if (pressed && (dragged || Math.hypot(dx, dy) > 4)) {
                    dragged = true;
                    pane.aim(Qt.point(base.x - dx / image.zoom, base.y - dy / image.zoom), image.zoom);
                }
                desk.track(pane.first, image.pixel(Qt.point(e.x, e.y)));
            }
            onExited: desk.tracking = false
            onReleased: e => {
                if (handles.moving >= 0) {
                    const index = handles.moving;
                    handles.preview(e);
                    handles.moving = -1;
                    if (!desk.busy && Math.hypot(e.x-pressAt.x,e.y-pressAt.y)>1)
                        image.moveHouseVertex(index,handles.target);
                    return;
                }
                if (dragged || desk.busy)
                    return;
                if (e.button === Qt.RightButton) {
                    if (desk.survey.drawing && pane.first) return;
                    if (desk.survey.drawing && desk.trace.length) desk.survey.finish(image.pixel(Qt.point(e.x,e.y)));
                    else desk.cancelPick();
                    return;
                }
                if (e.button !== Qt.LeftButton)
                    return;
                if (!pane.ready) {
                    desk.request(first ? "left" : "right");
                    return;
                }
                let p = image.pixel(Qt.point(e.x, e.y));
                if (p.x >= 0 && p.y >= 0 && p.x < image.pixels.width && p.y < image.pixels.height)
                    desk.pick(pane.first, !pane.first && desk.survey.drawing && desk.snappingHouse && image.showDrawing && image.drawingCount && !(e.modifiers & Qt.AltModifier) ? image.snapHouse(p) : p);
            }
            onWheel: e => {
                if (pane.ready) {
                    desk.activeA = pane.first;
                    pane.zoomAt(e.x, e.y, Math.pow(1.24, e.angleDelta.y / 120));
                    desk.track(pane.first, image.pixel(Qt.point(e.x, e.y)));
                }
            }
        }
        Canvas {
            id: survey
            anchors.fill: parent
            visible: !pane.first && (desk.measuring || desk.survey.drawing || features.length > 0)
            property var vertices: desk.trace
            property var features: desk.survey.features
            property point hoverPoint: desk.cursorB
            property bool preview: desk.survey.drawing && mouse.containsMouse && desk.tracking && !mouse.pressed
            onVerticesChanged: requestPaint()
            onFeaturesChanged: requestPaint()
            onHoverPointChanged: if (preview && vertices.length) requestPaint()
            onPreviewChanged: requestPaint()
            Connections {
                target: image
                function onMoved() { if (survey.visible) survey.requestPaint() }
            }
            function draw(c, points, area, ink, draft) {
                c.strokeStyle = ink
                c.fillStyle = ink
                c.lineWidth = 2
                c.beginPath()
                for (let i = 0; i < points.length; ++i) {
                    const p = pane.screen(points[i])
                    if (i === 0) c.moveTo(p.x, p.y)
                    else c.lineTo(p.x, p.y)
                    if (draft || points.length === 1) c.fillRect(p.x-3,p.y-3,6,6)
                }
                if (area && points.length > 2) {
                    c.closePath()
                    c.globalAlpha = 0.18
                    c.fill()
                    c.globalAlpha = 1
                }
                c.stroke()
            }
            onPaint: {
                const c = getContext("2d")
                c.clearRect(0,0,width,height)
                for (const feature of features)
                    draw(c, feature.vertices, feature.kind === "area", feature.ink, false)
                if (!vertices.length) return
                let path = vertices
                if (preview) {
                    if (desk.survey.road && desk.survey.parallel && vertices.length >= 2) {
                        draw(c, desk.session.parallelEdge(vertices,hoverPoint), false, "#ffda56", false)
                    } else path = vertices.concat([hoverPoint])
                    if (desk.survey.rectangleMode && path.length === 3)
                        path = desk.session.rectangle(path)
                }
                draw(c, path, desk.mode === "area" || desk.survey.area, "#ffda56", true)
            }
        }
        Repeater {
            model: desk.marks ? desk.session.pairs : []
            delegate: Item {
                required property int index
                required property var modelData
                readonly property point at: pane.screen(pane.first ? Qt.point(modelData.ax, modelData.ay) : Qt.point(modelData.bx, modelData.by))
                readonly property color ink: modelData.check ? "#ffbf59" : "#5bffdf"
                x: at.x
                y: at.y
                z: index === desk.current ? 2 : 1
                Rectangle {
                    x: -7
                    y: -7
                    width: 14
                    height: 14
                    radius: 7
                    border.width: 2
                    border.color: parent.ink
                    color: "#57101a26"
                }
                Rectangle {
                    x: -1
                    y: -1
                    width: 3
                    height: 3
                    color: "white"
                }
                Rectangle {
                    x: 8
                    y: -21
                    radius: 3
                    color: index === desk.current ? ink : "#dc0c1825"
                    width: num.width + 8
                    height: 18
                    Text {
                        id: num
                        anchors.centerIn: parent
                        color: index === desk.current ? "#0a1c2b" : ink
                        text: String(index + 1).padStart(2, "0")
                        font.pixelSize: 11
                        font.bold: true
                    }
                }
                MouseArea {
                    x: -8
                    y: -8
                    width: 32
                    height: 23
                    enabled: desk.mode === "pan"
                    onClicked: desk.locate(index)
                }
            }
        }
        Rectangle {
            visible: desk.pendingSide === (pane.first ? 1 : 2)
            readonly property point at: pane.screen(desk.pending)
            x: at.x - 9
            y: at.y - 9
            width: 18
            height: 18
            radius: 9
            color: "transparent"
            border.width: 2
            border.color: "#ffe082"
        }
        Item {
            visible: desk.tracking && (mouse.containsMouse || desk.linked)
            x: pane.screenCursor.x
            y: pane.screenCursor.y
            z: 3
            Repeater {
                model: 4
                Item {
                    required property int index
                    rotation: 90 * index
                    Rectangle {
                        x: 4
                        y: -1.5
                        width: 15
                        height: 3
                        color: "#aa071a24"
                        Rectangle {
                            anchors.centerIn: parent
                            width: 14
                            height: 1
                            color: "#ffea8d"
                        }
                    }
                }
            }
        }
        Rectangle {
            visible: !pane.first && desk.swipe
            x: desk.fraction * image.width
            height: image.height
            width: 2
            color: Theme.color.bgElevated
            z: 4
            Rectangle {
                anchors.centerIn: parent
                width: 28
                height: 44
                radius: 12
                color: Theme.color.bgElevated
                Text {
                    anchors.centerIn: parent
                    text: "◀ ▶"
                    color: Theme.color.brand
                    font.pixelSize: 10
                }
            }
            MouseArea {
                anchors.fill: parent
                anchors.margins: -14
                cursorShape: Qt.SplitHCursor
                onPositionChanged: e => {
                    if (pressed)
                        desk.fraction = Math.max(.03, Math.min(.97, mapToItem(image, e.x, e.y).x / image.width));
                }
            }
        }
    }
    RowLayout {
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            margins: 5
        }
        height: 14
        Caption {
            text: pane.ready ? image.pixels.width + " × " + image.pixels.height : "—"
        }
        Caption {
            Layout.fillWidth: true
            elide: Text.ElideRight
            color: pane.accent
            text: image.crs
        }
        Caption {
            readonly property point p: image.referenced ? image.world(pane.cursor) : pane.cursor
            tone: "default"
            visible: pane.ready && pane.width > 300
            text: desk.tracking && (mouse.containsMouse || desk.linked) ? p.x.toFixed(2) + "   " + p.y.toFixed(2) + (image.referenced ? "" : " px") : "—"
        }
    }
}
