import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import QtCore
import kqml_types 1.0
import controls
import menus

Item {
    id: root

    property var geo: null
    property var view: null
    property var store: null
    property bool geometryOpen: false
    property real buttonSize: Math.round(40 * (theme ? theme.resCoeff : 1.0))
    property bool toolbarHovered: buttonColumnHoverHandler.hovered
    property bool toolbarPressed: rulerToolButton.pressed || navArrowButton.pressed || vScaleToolButton.pressed
    property bool menuOpened: root.geometryOpen || vScaleControl.menuOpen

    property bool layersOpen: false
    function toggleLayers() { layersOpen = false }
    function toggleGeometry() { geometryOpen = !geometryOpen }

    readonly property bool anyPillOpen: vScaleControl.menuOpen
    function closePills() { vScaleControl._setOpen(false) }

    function dismissRuler() {
        if (!rulerControl.menuOpen) return
        if (rulerControl.hasGeometry) { if (root.view && root.view.ruler) root.view.ruler.finishDrawing() }
        else                         { if (root.view && root.view.ruler) root.view.ruler.clear() }
        rulerControl._setOpen(false)
    }

    Connections {
        target: core
        function onActiveTransientUiChanged(who) {
            if (who === root)
                return
            root.dismissRuler()
            root.closePills()
        }
    }

    width: buttonColumn.width + 8

    HoverHandler {
        onHoveredChanged: {
            if (hovered && root.view && root.view.resetScenePointerState) {
                root.view.resetScenePointerState()
            }
        }
    }

    function _zoom(steps) {
        if (!root.view)
            return
        if (root.view.zoomButtonAnimated) {
            root.view.zoomButtonAnimated(steps)
            return
        }
        if (typeof root.view.mouseWheelTrigger !== "function")
            return
        var cx = root.view.width  / 2
        var cy = root.view.height / 2
        root.view.mouseWheelTrigger(Qt.NoButton, cx, cy, Qt.point(0, steps * 120), 0)
    }

    function cancelRuler() {
        if (root.view && root.view.ruler && root.view.ruler.enabled) {
            root.view.ruler.clear()
            Scene3dToolBarController.onRulerModeChanged(false)
        }
    }

    MouseArea {
        anchors.fill: buttonColumn
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        z: 2
    }

    KTutorialAnchor { key: "scene3d.toolbar"; target: buttonColumn }

    ColumnLayout {
        id: buttonColumn
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.rightMargin: 12 + AppPalette.splitHitSizePx / 2
        spacing: Math.round(6 * AppPalette.scale)
        z: 3

        opacity: buttonColumnFade.value
        Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
        IdleFade { id: buttonColumnFade; hovered: buttonColumnHoverHandler.hovered || rulerControl.menuOpen || vScaleControl.menuOpen || (root.view && root.view.followReturnPending) }

        HoverHandler {
            id: buttonColumnHoverHandler
        }

        Item {
            id: vScaleControl
            width: root.buttonSize
            height: root.buttonSize
            Layout.preferredWidth: root.buttonSize
            Layout.preferredHeight: root.buttonSize

            property bool menuOpen: false

            readonly property real _s: theme ? theme.resCoeff : 1.0
            readonly property int _pad: Math.round(5 * _s)
            readonly property int _gap: Math.round(6 * AppPalette.scale)
            readonly property int _sliderW: Math.round(180 * AppPalette.scale)
            readonly property int _valueW: Math.round(48 * AppPalette.scale)
            readonly property real _openW: _pad * 2 + root.buttonSize * 2 + _gap * 3 + _sliderW + _valueW
            readonly property real vScale: root.view ? root.view.verticalScale : 1.0
            readonly property bool active: Math.abs(vScale - 1.0) > 0.001

            readonly property real _vMin: 0.05
            readonly property real _vMax: 10.0
            readonly property real _onePos: 1.0 / 3.0
            readonly property real _span: Math.log(_vMax / _vMin)
            readonly property real _warp: Math.log(Math.log(1.0 / _vMin) / _span) / Math.log(_onePos)

            function _posToScale(p) {
                return _vMin * Math.exp(Math.pow(Math.max(0, Math.min(1, p)), _warp) * _span)
            }

            function _scaleToPos(v) {
                var g = Math.log(v / _vMin) / _span
                return Math.pow(Math.max(0, Math.min(1, g)), 1.0 / _warp)
            }

            function _setOpen(open) {
                if (menuOpen === open)
                    return
                menuOpen = open
                if (!open)
                    return
                root.dismissRuler()
                if (typeof core !== "undefined" && core)
                    core.setActiveTransientUi(root)
            }

            Rectangle {
                id: vScaleBacking
                z: -1
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.rightMargin: -vScaleControl._pad
                height: root.buttonSize + vScaleControl._pad * 2
                width: vScaleControl.menuOpen ? vScaleControl._openW : 0
                radius: height / 2
                color: AppPalette.glassSurface
                border.width: 0
                opacity: vScaleControl.menuOpen ? 1 : 0
                visible: opacity > 0.01
                clip: true

                Behavior on width   { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.AllButtons
                    hoverEnabled: true
                }

                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: vScaleControl._pad + root.buttonSize + vScaleControl._gap
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: vScaleControl._gap

                    KCircleIconButton {
                        width: root.buttonSize
                        height: root.buttonSize
                        iconSource: "qrc:/icons/ui/zoom_cancel.svg"
                        iconTintColor: AppPalette.text
                        fillColor: AppPalette.glassControl
                        fillHoverColor: AppPalette.glassControlHover
                        borderColor: AppPalette.border
                        toolTipText: qsTr("Reset scaling coefficient")
                        enabled: vScaleControl.active
                        onClicked: if (root.view) root.view.resetVerticalScale()
                    }

                    KSlider {
                        id: vScaleSlider
                        width: vScaleControl._sliderW
                        height: root.buttonSize
                        showValueTip: false
                        from: 0.0
                        to: 1.0
                        stepSize: 0.002
                        value: vScaleControl._scaleToPos(vScaleControl.vScale)
                        onValueModified: function(v) { if (root.view) root.view.setVerticalScale(vScaleControl._posToScale(v)) }
                        onPressedChanged: if (!pressed && root.view) value = vScaleControl._scaleToPos(root.view.verticalScale)

                        Connections {
                            target: root.view
                            function onVerticalScaleChanged() {
                                if (!vScaleSlider.pressed)
                                    vScaleSlider.value = vScaleControl._scaleToPos(root.view.verticalScale)
                            }
                        }
                    }

                    Text {
                        width: vScaleControl._valueW
                        height: root.buttonSize
                        horizontalAlignment: Text.AlignRight
                        verticalAlignment: Text.AlignVCenter
                        text: (vScaleControl.vScale < 10 ? vScaleControl.vScale.toFixed(2)
                                                         : vScaleControl.vScale.toFixed(1)) + "×"
                        color: AppPalette.text
                        font: theme.textFont
                    }
                }
            }

            KCircleIconButton {
                id: vScaleToolButton
                objectName: "verticalScaleToolButton"
                anchors.fill: parent
                iconSource: "qrc:/icons/ui/line-height.svg"
                iconTintColor: AppPalette.text
                fillHoverColor: vScaleControl.active ? AppPalette.accentBgHover : AppPalette.glassControlHover
                fillPressedColor: vScaleControl.active ? AppPalette.accentBgPressed : AppPalette.glassControlPressed
                fillColor: vScaleControl.active ? AppPalette.accentBgStrong : AppPalette.glassControl
                borderColor: vScaleControl.active ? AppPalette.accentBorder : AppPalette.border
                borderWidth: vScaleControl.active ? 2 : 0
                toolTipText: qsTr("Vertical scale")
                onClicked: vScaleControl._setOpen(!vScaleControl.menuOpen)
            }
        }

        KCircleIconButton {
            id: zoomInButton
            width: root.buttonSize
            height: root.buttonSize
            Layout.preferredWidth: root.buttonSize
            Layout.preferredHeight: root.buttonSize
            iconSource: "qrc:/icons/ui/zoom-in.svg"
            iconTintColor: AppPalette.text
            fillColor: AppPalette.glassControl
            fillHoverColor: AppPalette.glassControlHover
            borderColor: AppPalette.border
            toolTipText: qsTr("Zoom in")
            onClicked: { root.cancelRuler(); root.closePills(); root._zoom(+4) }
        }

        KCircleIconButton {
            id: zoomOutButton
            width: root.buttonSize
            height: root.buttonSize
            Layout.preferredWidth: root.buttonSize
            Layout.preferredHeight: root.buttonSize
            iconSource: "qrc:/icons/ui/zoom-out.svg"
            iconTintColor: AppPalette.text
            fillColor: AppPalette.glassControl
            fillHoverColor: AppPalette.glassControlHover
            borderColor: AppPalette.border
            toolTipText: qsTr("Zoom out")
            onClicked: { root.cancelRuler(); root.closePills(); root._zoom(-4) }
        }

        Item { Layout.preferredHeight: Tokens.spaceLg; Layout.preferredWidth: 1 }

        Item {
            id: navArrowControl
            width: root.buttonSize
            height: root.buttonSize
            Layout.preferredWidth: root.buttonSize
            Layout.preferredHeight: root.buttonSize

            readonly property real _s: theme ? theme.resCoeff : 1.0
            readonly property int _pad: Math.round(5 * _s)
            readonly property int _gap: Math.round(6 * AppPalette.scale)
            readonly property bool pending: navArrowButton.checked && root.view && root.view.followReturnPending
            readonly property real _openW: _pad * 2 + root.buttonSize * 2 + _gap

            Rectangle {
                id: followBacking
                z: -1
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.rightMargin: -navArrowControl._pad
                height: root.buttonSize + navArrowControl._pad * 2
                width: navArrowControl.pending ? navArrowControl._openW : 0
                radius: height / 2
                color: AppPalette.glassSurface
                border.width: 0
                opacity: navArrowControl.pending ? 1 : 0
                visible: opacity > 0.01
                clip: true

                Behavior on width   { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.AllButtons
                    hoverEnabled: true
                }

                KCountdownButton {
                    id: frDigit
                    anchors.right: parent.right
                    anchors.rightMargin: navArrowControl._pad + root.buttonSize + navArrowControl._gap
                    anchors.verticalCenter: parent.verticalCenter
                    width: root.buttonSize
                    height: root.buttonSize
                    deadlineMs: root.view ? root.view.followReturnDeadlineMs : 0
                    remainingMs: root.view ? root.view.followReturnRemainingMs : 0
                    running: navArrowControl.pending
                    onClicked: if (root.view) root.view.returnToBoatNow()
                }
            }

            KCircleIconButton {
                id: navArrowButton
                objectName: "followBoatButton"
                anchors.fill: parent
                iconSource: "qrc:/icons/ui/location.svg"
                iconTintColor: AppPalette.text
                fillHoverColor: checked ? AppPalette.accentBgHover : AppPalette.glassControlHover
                fillPressedColor: checked ? AppPalette.accentBgPressed : AppPalette.glassControlPressed
                toolTipText: qsTr("Follow boat")

                readonly property bool checked: root.store ? root.store.trackLastDataEnabled : false
                fillColor: checked ? AppPalette.accentBgStrong : AppPalette.glassControl
                borderColor: checked ? AppPalette.accentBorder : AppPalette.border
                borderWidth: checked ? 2 : 0

                onClicked: {
                    root.cancelRuler(); root.closePills()
                    if (!root.store) return
                    root.store.trackLastDataEnabled = !root.store.trackLastDataEnabled
                    Scene3dToolBarController.onTrackLastDataCheckButtonCheckedChanged(root.store.trackLastDataEnabled)
                    if (root.store.trackLastDataEnabled && root.view && root.view.flyToLastPosition)
                        root.view.flyToLastPosition()
                }

                Component.onCompleted: {
                    Scene3dToolBarController.onTrackLastDataCheckButtonCheckedChanged(checked)
                }
            }
        }

        Item {
            id: rulerControl
            width: root.buttonSize
            height: root.buttonSize
            Layout.preferredWidth: root.buttonSize
            Layout.preferredHeight: root.buttonSize

            readonly property bool menuOpen: (root.view && root.view.ruler) ? root.view.ruler.enabled : false
            readonly property real _s: theme ? theme.resCoeff : 1.0
            readonly property int _pad: Math.round(5 * _s)
            readonly property int _gap: Math.round(6 * AppPalette.scale)
            readonly property real _openW: _pad * 2 + root.buttonSize * 2 + _gap
            readonly property bool hasGeometry: (root.view && root.view.ruler) ? root.view.ruler.hasGeometry : false

            function _setOpen(open) {
                Scene3dToolBarController.onRulerModeChanged(open)
            }

            onMenuOpenChanged: {
                if (!menuOpen)
                    return
                root.closePills()
                if (typeof core !== "undefined" && core)
                    core.setActiveTransientUi(root)
            }

            Rectangle {
                id: rulerBacking
                z: -1
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.rightMargin: -rulerControl._pad
                height: root.buttonSize + rulerControl._pad * 2
                width: rulerControl.menuOpen ? rulerControl._openW : 0
                radius: height / 2
                color: AppPalette.glassSurface
                border.width: 0
                opacity: rulerControl.menuOpen ? 1 : 0
                visible: opacity > 0.01
                clip: true

                Behavior on width   { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.AllButtons
                    hoverEnabled: true
                }

                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: rulerControl._pad
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: rulerControl._gap

                    KCircleIconButton {
                        width: root.buttonSize
                        height: root.buttonSize
                        iconSource: "qrc:/icons/ui/check.svg"
                        iconTintColor: AppPalette.text
                        fillColor: AppPalette.glassControl
                        fillHoverColor: AppPalette.glassControlHover
                        borderColor: AppPalette.border
                        toolTipText: qsTr("Save ruler")
                        enabled: rulerControl.hasGeometry
                        onClicked: {
                            if (root.view && root.view.ruler) root.view.ruler.finishDrawing()
                            rulerControl._setOpen(false)
                        }
                    }

                    KCircleIconButton {
                        width: root.buttonSize
                        height: root.buttonSize
                        iconSource: "qrc:/icons/ui/x.svg"
                        iconTintColor: AppPalette.text
                        fillColor: AppPalette.glassControl
                        fillHoverColor: AppPalette.glassControlHover
                        borderColor: AppPalette.border
                        toolTipText: qsTr("Delete ruler")
                        onClicked: {
                            if (root.view && root.view.ruler) root.view.ruler.clear()
                            rulerControl._setOpen(false)
                        }
                    }
                }
            }

            KCircleIconButton {
                id: rulerToolButton
                objectName: "rulerToolButton"
                anchors.fill: parent
                visible: !rulerControl.menuOpen
                iconSource: "qrc:/icons/ui/ruler_measure.svg"
                iconTintColor: AppPalette.text
                fillHoverColor: rulerControl.hasGeometry ? AppPalette.accentBgHover : AppPalette.glassControlHover
                fillPressedColor: rulerControl.hasGeometry ? AppPalette.accentBgPressed : AppPalette.glassControlPressed
                fillColor:   rulerControl.hasGeometry ? AppPalette.accentBgStrong : AppPalette.glassControl
                borderColor: rulerControl.hasGeometry ? AppPalette.accentBorder : AppPalette.border
                borderWidth: rulerControl.hasGeometry ? 2 : 0
                toolTipText: qsTr("Ruler")
                onClicked: rulerControl._setOpen(true)
            }
        }

        Item { Layout.preferredHeight: Tokens.spaceLg; Layout.preferredWidth: 1 }

        KCircleIconButton {
            id: settingsGearButton
            objectName: "settingsGearButton"
            width: root.buttonSize
            height: root.buttonSize
            Layout.preferredWidth: root.buttonSize
            Layout.preferredHeight: root.buttonSize
            iconSource: "qrc:/icons/ui/settings.svg"
            iconTintColor: AppPalette.text
            fillColor: AppPalette.glassControl
            fillHoverColor: AppPalette.glassControlHover
            borderColor: AppPalette.border
            toolTipText: qsTr("3D scene settings")
            visible: root.store !== null

            KTutorialAnchor { key: "scene3d.settingsGear" }

            onClicked: {
                root.cancelRuler(); root.closePills()
                if (root.store && typeof root.store.openAppSettingsAtGroup === "function")
                    root.store.toggleAppSettingsAtGroup("app.scene3d")
            }
        }

        ColumnLayout {
            spacing: Math.round(6 * AppPalette.scale)
            visible: root.geometryOpen || (root.geo && root.geo.tool !== 0)

            KCircleIconButton {
                width: root.buttonSize
                height: root.buttonSize
                Layout.preferredWidth: root.buttonSize
                Layout.preferredHeight: root.buttonSize
                iconSource: "qrc:/icons/ui/point.svg"
                iconTintColor: AppPalette.text
                fillHoverColor: checked ? AppPalette.accentBgHover : AppPalette.glassControlHover
                fillPressedColor: checked ? AppPalette.accentBgPressed : AppPalette.glassControlPressed
                toolTipText: qsTr("Point")
                property bool checked: root.geo ? root.geo.tool === 1 : false
                fillColor: checked ? AppPalette.accentBgStrong : AppPalette.glassControl
                borderColor: checked ? AppPalette.accentBorder : AppPalette.border
                borderWidth: checked ? 2 : 0
                onClicked: { root.cancelRuler(); root.closePills(); if (root.geo) root.geo.tool = (root.geo.tool === 1 ? 0 : 1) }
            }

            KCircleIconButton {
                width: root.buttonSize
                height: root.buttonSize
                Layout.preferredWidth: root.buttonSize
                Layout.preferredHeight: root.buttonSize
                iconSource: "qrc:/icons/ui/line.svg"
                iconTintColor: AppPalette.text
                fillHoverColor: checked ? AppPalette.accentBgHover : AppPalette.glassControlHover
                fillPressedColor: checked ? AppPalette.accentBgPressed : AppPalette.glassControlPressed
                toolTipText: qsTr("Line")
                property bool checked: root.geo ? root.geo.tool === 2 : false
                fillColor: checked ? AppPalette.accentBgStrong : AppPalette.glassControl
                borderColor: checked ? AppPalette.accentBorder : AppPalette.border
                borderWidth: checked ? 2 : 0
                onClicked: { root.cancelRuler(); root.closePills(); if (root.geo) root.geo.tool = (root.geo.tool === 2 ? 0 : 2) }
            }

            KCircleIconButton {
                width: root.buttonSize
                height: root.buttonSize
                Layout.preferredWidth: root.buttonSize
                Layout.preferredHeight: root.buttonSize
                iconSource: "qrc:/icons/ui/polygon.svg"
                iconTintColor: AppPalette.text
                fillHoverColor: checked ? AppPalette.accentBgHover : AppPalette.glassControlHover
                fillPressedColor: checked ? AppPalette.accentBgPressed : AppPalette.glassControlPressed
                toolTipText: qsTr("Polygon")
                property bool checked: root.geo ? root.geo.tool === 3 : false
                fillColor: checked ? AppPalette.accentBgStrong : AppPalette.glassControl
                borderColor: checked ? AppPalette.accentBorder : AppPalette.border
                borderWidth: checked ? 2 : 0
                onClicked: { root.cancelRuler(); root.closePills(); if (root.geo) root.geo.tool = (root.geo.tool === 3 ? 0 : 3) }
            }
        }

        ColumnLayout {
            spacing: Math.round(6 * AppPalette.scale)
            visible: root.geo ? root.geo.drawing : false

            KCircleIconButton {
                width: root.buttonSize
                height: root.buttonSize
                Layout.preferredWidth: root.buttonSize
                Layout.preferredHeight: root.buttonSize
                iconSource: "qrc:/icons/ui/file-check.svg"
                iconTintColor: AppPalette.text
                fillColor: AppPalette.glassControl
                fillHoverColor: AppPalette.glassControlHover
                toolTipText: qsTr("Finish drawing")
                enabled: root.geo ? root.geo.drawing : false
                onClicked: if (root.geo) root.geo.finishDrawing()
            }

            KCircleIconButton {
                width: root.buttonSize
                height: root.buttonSize
                Layout.preferredWidth: root.buttonSize
                Layout.preferredHeight: root.buttonSize
                iconSource: "qrc:/icons/ui/repeat.svg"
                iconTintColor: AppPalette.text
                fillColor: AppPalette.glassControl
                fillHoverColor: AppPalette.glassControlHover
                toolTipText: qsTr("Undo")
                enabled: root.geo ? root.geo.drawing : false
                onClicked: if (root.geo) root.geo.undoLastVertex()
            }

            KCircleIconButton {
                width: root.buttonSize
                height: root.buttonSize
                Layout.preferredWidth: root.buttonSize
                Layout.preferredHeight: root.buttonSize
                iconSource: "qrc:/icons/ui/x.svg"
                iconTintColor: AppPalette.text
                fillColor: AppPalette.glassControl
                fillHoverColor: AppPalette.glassControlHover
                toolTipText: qsTr("Cancel drawing")
                enabled: root.geo ? root.geo.drawing : false
                onClicked: if (root.geo) root.geo.cancelDrawing()
            }
        }
    }

    Scene3DGeometryPanel {
        id: geometryPanel
        expanded: root.geometryOpen
        geo: root.geo
        view: root.view
        anchors.right: buttonColumn.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        z: 2
    }
}
