import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import QtQuick.Dialogs
import QtCore

import WaterFall 1.0
import kqml_types 1.0
import controls
import menus

WaterFall {
    id: plot

    property bool is3dVisible: false
    property rect controlsAvoidRect: Qt.rect(0, 0, 0, 0)
    readonly property real controlsTopClearance: {
        const r = controlsAvoidRect
        if (r.width <= 0 || r.height <= 0 || width <= 0 || height <= 0)
            return 0
        const origin = plot.mapToItem(null, 0, 0)
        const columnLeft = origin.x + Math.round(10 * AppPalette.scale) + edgeSafetyMargin
        const columnRight = columnLeft + controlButtonSize
        if (r.x >= columnRight || r.x + r.width <= columnLeft || r.y + r.height <= origin.y)
            return 0
        return r.y + r.height - origin.y
    }
    property bool scrollBarsShown: true
    property bool isLiveMode: core.openedFilePath.length === 0
    property bool pointerHeld: false
    property bool _holdBeforeTap: false
    property real _lastPressMs: 0
    liveHoldEnabled: isLiveMode
    liveHoldPaused: pointerHeld || pinchActive || scrollMouseH.pressed || scrollMouseV.pressed || contactDialog.visible
                    || (typeof core !== "undefined" && core && core.contactPlacementArmed)
    onLiveReturnRequested: {
        cancelSmoothScroll()
        if (plot.horizontal)
            snapToEndH.start()
        else
            snapToEndV.start()
    }
    onSmoothScrollStepped: function(horizontal, sync) {
        if (horizontal) {
            updateOtherPlot(indx)
            if (sync)
                syncTimeToOthers()
        }
        else {
            plotCursorChanged(indx, cursorFrom(), cursorTo())
            if (sync)
                syncVerticalToOthers()
        }
    }
    onLiveHoldChanged: {
        if (liveHoldActive) {
            snapToEndH.stop()
            snapToEndV.stop()
        }
    }
    onIsLiveModeChanged: {
        if (isLiveMode) {
            timelinePosition = 1.0
            updateOtherPlot(indx)
        }
    }

    Connections {
        target: core
        function onChannelListUpdated() {
            if (plot.isLiveMode) {
                plot.cancelLiveHold()
                plot.timelinePosition = 1.0
                updateOtherPlot(plot.indx)
            }
        }
    }

    Timer {
        id: scrollHideTimer
        interval: 5000
        repeat: false
        onTriggered: plot.scrollBarsShown = false
        Component.onCompleted: start()
    }

    Timer {
        id: echogramCaptureDebounce
        interval: 250
        repeat: false
        onTriggered: if (!plot.suspendCapture) plot.echogramStateChanged()
    }
    property int indx: 0
    property var instrumentsGradeList: null
    property int instruments: theme ? theme.instrumentsGrade
                              : ((instrumentsGradeList && typeof instrumentsGradeList.currentIndex === "number")
                                 ? instrumentsGradeList.currentIndex : 0)
    property bool settingsOpen: plotCheckButton.checked
    property bool hasTransientUi: contactDialog.visible
    property bool loupeZoomAdjusting: false
    property bool loupeZoomWasVisibleBeforeAdjust: false
    property int loupeZoomSavedAimEpoch: -1
    property real settingsMenuSpacer: Math.max(4, Math.round(theme.controlHeight * 0.2))
    readonly property real controlButtonSize: Math.round(40 * (theme ? theme.resCoeff : 1.0))
    // Keep inner edge-anchored widgets clear of the split-drag hit zone so a
    // touch near the pane border drags the split instead of jabbing a button.
    readonly property real edgeSafetyMargin: AppPalette.splitHitSizePx / 2
    readonly property int  scrollEdgeMargin: Math.round(6 * AppPalette.scale) + plot.edgeSafetyMargin
    readonly property int  liveEdgeGap: Math.round(6 * AppPalette.scale)
    readonly property color scrollThumbColor: theme.controlBorderColor   // цвет темы
    readonly property real scrollThumbOpacity: 0.7                        // resting; pressed → 1.0 (opaque)
    readonly property real scrollThumbRestingLen: Math.round(68 * AppPalette.scale)
    readonly property int  contactMarkThickness: Math.max(2, Math.round(2 * AppPalette.scale))
    readonly property color contactMarkColor: Qt.rgba(170 / 255, 30 / 255, 40 / 255, 0.85)
    property var contactMarkEpochs: []

    function refreshContactMarks() {
        contactMarkEpochs = dataset ? dataset.contactIndices() : []
    }

    function contactMarkProgress(epoch) {
        const range = 1.0 - viewportRatio
        if (epochCount <= 0 || range <= 0.0001)
            return -1
        return Math.max(0, Math.min(1, ((epoch + 0.5) / epochCount - viewportRatio / 2) / range))
    }
    property alias viewState: echoViewState
    signal echogramStateChanged()
    property bool suspendCapture: false
    property var inputState: null
    property bool externalInputRouting: false
    property int pointerLastMouseX: -1
    property int pointerLastMouseY: -1
    property int pinchThresholdXAxis: 15
    property int pinchThresholdYAxis: 15
    property double pinchZoomThreshold: 0.1
    property bool pinchMovementX: false
    property bool pinchMovementY: false
    property bool pinchZoomY: false
    property bool pinchZoomX: false
    property bool pinchAlongTime: false
    property point pinchStartPos: Qt.point(-1, -1)
    property bool pinchActive: false

    horizontal: horisontalVertical.checked

    function setLevels(low, high) {
        settingsRow.levelStart = low
        settingsRow.levelStop = high
    }

    function updateBottomTrackPresentation() {
        const showValue = bottomTrackValueVisible.checked
        const showLine = bottomTrackGraphicsVisible.checked

        plotBottomTrackDepthTextVisible(showValue)
        plotBottomTrackTheme(showLine ? (bottomTrackThemeList.currentIndex + 1) : 0)
        plotBottomTrackVisible(showValue || showLine)
    }

    function updateRangefinderPresentation() {
        const showValue = rangefinderValueVisible.checked
        const showLine = rangefinderGraphicsVisible.checked

        plotRangefinderDepthTextVisible(showValue)
        plotRangefinderTheme(showLine ? (rangefinderThemeList.currentIndex + 1) : 0)
        plotRangefinderVisible(showValue || showLine)
    }

    function beginLoupeZoomPreview() {
        if (loupeZoomAdjusting) {
            return
        }

        loupeZoomAdjusting = true
        loupeZoomWasVisibleBeforeAdjust = loupeVisible.checked
        loupeZoomSavedAimEpoch = getAimEpochIndex()

        if (!loupeVisible.checked) {
            loupeVisible.checked = true
        }

        const previewEpoch = getPreferredLoupeEpochIndex(loupeZoomSavedAimEpoch)
        setAimEpochIndex(previewEpoch)
    }

    function updateLoupeZoomPreview() {
        if (!loupeZoomAdjusting) {
            return
        }

        const previewEpoch = getPreferredLoupeEpochIndex(getAimEpochIndex())
        setAimEpochIndex(previewEpoch)
    }

    function endLoupeZoomPreview() {
        if (!loupeZoomAdjusting) {
            return
        }

        loupeZoomAdjusting = false
        if (loupeZoomSavedAimEpoch >= 0) {
            setAimEpochIndex(loupeZoomSavedAimEpoch)
        }
        else {
            setAimEpochIndex(-1)
            resetAim()
        }

        if (!loupeZoomWasVisibleBeforeAdjust) {
            loupeVisible.checked = false
        }

        loupeZoomSavedAimEpoch = -1
    }

    function closeSettings() {
        if (!plotCheckButton.checked) {
            return false
        }
        plotCheckButton.checked = false
        return true
    }

    function toggleEchogramType() {
        if (echogramTypesList.count <= 0) {
            return
        }

        echogramTypesList.currentIndex = (echogramTypesList.currentIndex + 1) % echogramTypesList.count
    }

    function stepEchogramTheme(delta) {
        if (echoTheme.count <= 0) {
            return
        }

        var next = echoTheme.currentIndex + delta
        if (next < 0) {
            next = 0
        } else if (next > echoTheme.count - 1) {
            next = echoTheme.count - 1
        }
        echoTheme.currentIndex = next
    }

    function closeTransientUi() {
        let handled = false

        if (contactDialog.visible) {
            contactDialog.visible = false
            handled = true
        }

        return handled
    }

    function setAim(mouseX, mouseY) {
        plotMousePosition(mouseX, mouseY, true)
    }
    function resetAim() {
        plotMousePosition(-1, -1)
    }
    function doVerZoomEvent(paramX) {
        verZoomEvent(paramX)
    }
    function doVerScrollEvent(paramX) {
        verScrollEvent(paramX)
    }

    function markMouseKeyboardInput() {
        if (inputState && typeof inputState.markMouseKeyboardInput === "function")
            inputState.markMouseKeyboardInput()
    }

    function markTouchInput() {
        if (inputState && typeof inputState.markTouchInput === "function")
            inputState.markTouchInput()
    }

    function clearPinchMovementState() {
        pinchMovementX = false
        pinchMovementY = false
        pinchZoomY = false
        pinchZoomX = false
    }

    function handlePointerClick(mouseButton, buttons, x, y, keyboardKey) {
        pointerLastMouseX = x
        pointerLastMouseY = y
        forceActiveFocus()

        if (mouseButton === Qt.LeftButton && typeof core !== "undefined" && core && core.contactPlacementArmed) {
            plot.simplePlotMousePosition(x, y)
            plot._placeContactDialog(x, y)
            contactDialog.indx = -1
            contactDialog.isActive = false
            contactDialog.visible = true
        }
    }

    function handlePointerPress(mouseButton, buttons, x, y, keyboardKey) {
        markMouseKeyboardInput()
        pointerHeld = true
        cancelSmoothScroll()
        const now = Date.now()
        if (now - _lastPressMs > 500)
            _holdBeforeTap = liveHoldActive
        _lastPressMs = now
        holdLiveView()
        scrollBarsShown = true
        scrollHideTimer.restart()
        pointerLastMouseX = x
        pointerLastMouseY = y
        forceActiveFocus()

        if (mouseButton === Qt.LeftButton) {
            plot.plotMousePosition(x, y)
            plotPressed(indx, x, y)
            if (typeof core !== "undefined" && core) core.requestDismissTransientUi()
        }
    }

    function handlePointerMove(buttons, x, y, keyboardKey) {
        markMouseKeyboardInput()
        plot.onCursorMoved(x, y)

        pointerLastMouseX = x
        pointerLastMouseY = y

        if (buttons & Qt.LeftButton) {
            plot.plotMousePosition(x, y)
            plotPressed(indx, x, y)
        }
    }

    function handlePointerRelease(mouseButton, buttons, x, y, keyboardKey) {
        markMouseKeyboardInput()
        pointerHeld = false
        pointerLastMouseX = -1
        pointerLastMouseY = -1

        if (mouseButton === Qt.LeftButton) {
            plot.plotMousePosition(-1, -1)
        }

        plotReleased(indx)
    }

    function handlePointerCancel() {
        markMouseKeyboardInput()
        pointerHeld = false
        pointerLastMouseX = -1
        pointerLastMouseY = -1

        plotReleased(indx)
    }

    function handlePointerWheel(buttons, x, y, angleDelta, modifiers, keyboardKey) {
        markMouseKeyboardInput()

        if (modifiers & Qt.AltModifier) {
            snapToEndH.stop()
            snapToEndV.stop()
            plot.smoothTimeZoom(angleDelta.y !== 0 ? angleDelta.y : angleDelta.x, x, y, true)
        }
        else if (modifiers & Qt.ControlModifier) {
            plot.smoothVerZoom(-angleDelta.y, true)
        }
        else if (modifiers & Qt.ShiftModifier) {
            plot.smoothVerScroll(-angleDelta.y, true)
        }
        else {
            snapToEndH.stop()
            snapToEndV.stop()
            plot.smoothHorScroll(angleDelta.y, true)
        }
    }

    function resetVerticalScaleFromUi() {
        resetVerticalScale()
        plotCursorChanged(indx, cursorFrom(), cursorTo())
        if (typeof core !== "undefined" && core)
            core.broadcastEchogramVerticalReset(plot)
    }

    function resetHorizontalScaleFromUi() {
        resetHorizontalScale()
        updateOtherPlot(indx)
        syncTimeToOthers()
    }

    function endScrollbarDrag(nearLiveEnd) {
        endTimelineDrag()
        finishScrollDrag(nearLiveEnd)
    }

    function releaseTapHold() {
        if (!_holdBeforeTap && liveHoldActive)
            resumeLiveScroll()
    }

    function finishScrollDrag(nearLiveEnd) {
        if (nearLiveEnd)
            returnToLiveNow()
        else
            holdLiveView()
    }

    function syncTimeToOthers() {
        if (typeof core !== "undefined" && core)
            core.broadcastEchogramTime(plot, plot.timelinePosition)
    }

    function syncVerticalToOthers() {
        if (typeof core !== "undefined" && core)
            core.broadcastEchogramVertical(plot, cursorFrom(), cursorTo())
    }

    function handlePinchStarted(centerX, centerY, fingersHorizontal) {
        markTouchInput()
        pinchActive = true
        cancelSmoothScroll()
        plot.plotMousePosition(-1, -1)
        clearPinchMovementState()
        pinchStartPos = Qt.point(centerX, centerY)
        pinchAlongTime = fingersHorizontal === true ? plot.horizontal : (fingersHorizontal === false && !plot.horizontal)
    }

    function handlePinchUpdated(prevCenterX, prevCenterY, currCenterX, currCenterY, prevScale, scale, prevAngle, angle) {
        markTouchInput()
        if (pinchMovementX) {
            let val = -(prevCenterX - currCenterX)
            plot.horScrollEvent(val)
            updateOtherPlot(indx)
            syncTimeToOthers()
        }
        else if (pinchMovementY) {
            let val = prevCenterY - currCenterY
            plot.verScrollEvent(val)
            plotCursorChanged(indx, cursorFrom(), cursorTo())
            syncVerticalToOthers()
        }
        else if (pinchZoomY) {
            let val = (prevScale - scale) * 500.0
            plot.verZoomEvent(val)
            plotCursorChanged(indx, cursorFrom(), cursorTo())
            syncVerticalToOthers()
        }
        else if (pinchZoomX) {
            if (prevScale > 0)
                plot.pinchTimeZoom(prevCenterX, prevCenterY, currCenterX, currCenterY, scale / prevScale)
            updateOtherPlot(indx)
            syncTimeToOthers()
        }
        else {
            if (Math.abs(pinchStartPos.x - currCenterX) > pinchThresholdXAxis) {
                pinchMovementX = true
            }
            else if (Math.abs(pinchStartPos.y - currCenterY) > pinchThresholdYAxis) {
                pinchMovementY = true
            }
            else if (scale > (1.0 + pinchZoomThreshold) || scale < (1.0 - pinchZoomThreshold)) {
                if (pinchAlongTime)
                    pinchZoomX = true
                else
                    pinchZoomY = true
            }
        }
    }

    function handlePinchFinished() {
        markTouchInput()
        if (pinchZoomX) {
            plot.settleTimeZoom()
            updateOtherPlot(indx)
            syncTimeToOthers()
        }
        pinchActive = false
        plot.plotMousePosition(-1, -1)
        clearPinchMovementState()
        pinchStartPos = Qt.point(-1, -1)
    }

    onEnabledChanged: {
        setPlotEnabled(enabled)
        if (enabled) {
            update();
        }
        else {
            pointerHeld = false
        }
    }

    onVisibleChanged: {
        if (!visible) {
            pointerHeld = false
            contactDialog.visible = false
        }
    }

    function _placeContactDialog(px, py) {
        var p = plot.mapToItem(contactDialog.parent, px, py)
        contactDialog.x = p.x
        contactDialog.y = p.y
    }

    Component.onCompleted: {
        setPlotEnabled(enabled)
        _applyBtTool()
        refreshContactMarks()
    }

    // Global bottom-track edit tool (core.bottomTrackEditTool) → per-plot mouse tool.
    // Unified enum 0=nav,1=pencil,2=up,3=down,4=erase → plotMouseTool 1/3/4/2/5.
    function _applyBtTool() {
        if (typeof core === "undefined" || !core)
            return
        var t = core.bottomTrackEditTool
        plot.plotMouseTool(t === 1 ? 3 : (t === 2 ? 4 : (t === 3 ? 2 : (t === 4 ? 5 : 1))))
    }

    Connections {
        target: core
        ignoreUnknownSignals: true
        function onBottomTrackEditToolChanged() { plot._applyBtTool() }
    }

    Connections {
        target: dataset
        function onContactsChanged() { plot.refreshContactMarks() }
    }

    signal plotCursorChanged(int indx, real from, real to)
    signal updateOtherPlot(int indx)
    signal plotPressed(int indx, int mousex, int mousey)
    signal plotReleased(int indx)
    signal settingsClicked()
    signal echogramThemeChanged(int themeId)

    Connections {
        target: core
        function onActiveTransientUiChanged(who) {
            if (who !== themeSwitcher) themeSwitcher.menuOpen = false
            if (who !== levelPill) levelPill.close()
            if (who !== scalePill) scalePill.close()
        }
    }

    PinchArea {
        id: pinch2D
        anchors.fill: parent
        enabled: !plot.externalInputRouting

        onPinchStarted: plot.handlePinchStarted(pinch.center.x, pinch.center.y,
                                                Math.abs(pinch.point1.x - pinch.point2.x) >= Math.abs(pinch.point1.y - pinch.point2.y))

        onPinchUpdated: plot.handlePinchUpdated(pinch.previousCenter.x, pinch.previousCenter.y,
                                                 pinch.center.x, pinch.center.y,
                                                 pinch.previousScale, pinch.scale,
                                                 pinch.previousAngle, pinch.angle)

        onPinchFinished: plot.handlePinchFinished()

        MouseArea {
            id: mousearea
            enabled: !plot.externalInputRouting && !plot.pinchActive
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton

            hoverEnabled: true

            onClicked: function(mouse) {
                plot.handlePointerClick(mouse.button, mouse.buttons, mouse.x, mouse.y, Qt.Key_unknown)
            }

            onPressed: function(mouse) {
                plot.handlePointerPress(mouse.button, mouse.buttons, mouse.x, mouse.y, Qt.Key_unknown)
            }

            onReleased: function(mouse) {
                plot.handlePointerRelease(mouse.button, mouse.buttons, mouse.x, mouse.y, Qt.Key_unknown)
            }

            onCanceled: {
                plot.handlePointerCancel()
            }

            onPositionChanged: function(mouse) {
                plot.handlePointerMove(mouse.buttons, mouse.x, mouse.y, Qt.Key_unknown)
            }

            onWheel: function(wheel) {
                plot.handlePointerWheel(wheel.buttons, wheel.x, wheel.y, wheel.angleDelta, wheel.modifiers, Qt.Key_unknown)
            }
        }
    }

    Item {
        id: controlsOverlay
        parent: plot.parent ? plot.parent : plot
        x: parent === plot ? 0 : plot.x
        y: parent === plot ? 0 : plot.y
        width: plot.width
        height: plot.height
        z: 20
        visible: plot.visible
        enabled: plot.enabled
    }

    KGlassBackdrop {
        parent: controlsOverlay.parent
        x: controlsOverlay.x
        y: controlsOverlay.y
        width: controlsOverlay.width
        height: controlsOverlay.height
        z: controlsOverlay.z - 0.5
        source: controlsOverlay.parent !== plot ? plot : null
        maskItem: controlsOverlay
        captureScale: 0.5
        visible: controlsOverlay.visible
    }

    ColumnLayout {
        id: settingsRow
        parent: controlsOverlay

        readonly property int _scrollClearance: Math.round(44 * AppPalette.scale)

        property int levelStart: 10
        property int levelStop: 100
        readonly property int  _levelReserve: 2 * plot.controlButtonSize + 2 * plot.edgeSafetyMargin
                                              + Math.round(122 * AppPalette.scale)
                                              + (scaleSlot.shown ? plot.controlButtonSize + spacing : 0)
                                              + Math.max(0, plot.controlsTopClearance - plot.edgeSafetyMargin)
        readonly property real _levelCtrlH: theme ? theme.controlHeight : 26
        readonly property int  _rawCoeff: Math.floor((plot.height - _levelReserve) / _levelCtrlH)
        readonly property bool sliderFits: _rawCoeff >= 3

        function _syncLevelEditors() {
            if (echogramLevelsSlider.startValue !== levelStart) echogramLevelsSlider.startValue = levelStart
            if (echogramLevelsSlider.stopValue  !== levelStop)  echogramLevelsSlider.stopValue  = levelStop
            if (levelPill.hStartValue !== levelStart) levelPill.hStartValue = levelStart
            if (levelPill.hStopValue  !== levelStop)  levelPill.hStopValue  = levelStop
        }

        onLevelStartChanged: { plot.plotEchogramSetLevels(levelStart, levelStop); themeSwitcher.menuOpen = false; _syncLevelEditors() }
        onLevelStopChanged:  { plot.plotEchogramSetLevels(levelStart, levelStop); themeSwitcher.menuOpen = false; _syncLevelEditors() }
        Component.onCompleted: { plot.plotEchogramSetLevels(levelStart, levelStop); _syncLevelEditors() }
        onSliderFitsChanged: if (sliderFits) levelPill.close()

        Settings {
            category: "scene2d/plot2d/" + plot.indx
            property alias echogramLevelsStart: settingsRow.levelStart
            property alias echogramLevelsStop:  settingsRow.levelStop
        }

        z: 20

        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.leftMargin: Math.round(10 * AppPalette.scale) + plot.edgeSafetyMargin
        anchors.bottomMargin: plot.edgeSafetyMargin + _scrollClearance
        spacing: Math.round(6 * AppPalette.scale)

        opacity: settingsFade.value
        Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
        HoverHandler { id: settingsHover }
        IdleFade { id: settingsFade; hovered: settingsHover.hovered || themeSwitcher.menuHovered || levelPill.open || scalePill.open }

        Item {
            id: scaleSlot
            readonly property bool vModified: plot.verticalScaleModified
            readonly property bool hModified: plot.horizontalScaleModified
            readonly property bool shown: plot.hasData && (vModified || hModified)
            readonly property int chipPad: Math.round(12 * AppPalette.scale)
            readonly property int chipFontSize: Math.round(14 * AppPalette.scale)

            function formatScale(value) {
                return value.toFixed(value < 10 ? 1 : 0) + "×"
            }

            function formatVertical() {
                const zoom = plot.verticalScale
                const shift = plot.verticalShift
                const nearOne = Math.abs(zoom - 1.0) < 0.05
                if (nearOne && Math.abs(shift) >= 0.05)
                    return (shift >= 0 ? "+" : "−") + Math.abs(shift).toFixed(1) + qsTr(" m")
                return nearOne ? zoom.toFixed(2) + "×" : formatScale(zoom)
            }

            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: plot.controlButtonSize
            Layout.preferredHeight: plot.controlButtonSize
            visible: shown
            onShownChanged: if (!shown) scalePill.close()

            KCircleIconButton {
                id: scaleBtn
                anchors.centerIn: parent
                width: plot.controlButtonSize
                height: plot.controlButtonSize
                glyph: (scaleSlot.vModified ? "V" : "") + (scaleSlot.hModified ? "H" : "")
                glyphPixelSize: Math.round((glyph.length > 1 ? 13 : 16) * AppPalette.scale)
                glyphColor: AppPalette.text
                fillColor: AppPalette.glassControl
                fillHoverColor: AppPalette.glassControlHover
                borderWidth: 0
                z: 16
                toolTipText: qsTr("Echogram scale changed")
                toolTipSuppressed: scalePill.open
                onClicked: scalePill.open ? scalePill.close() : scalePill.openPill()
            }

            Rectangle {
                id: scalePill
                property bool open: false
                readonly property int pad: Math.round(5 * AppPalette.scale)
                readonly property real fullW: pad + plot.controlButtonSize + Math.round(6 * AppPalette.scale)
                                              + scaleChips.implicitWidth + pad
                anchors.left: scaleBtn.left
                anchors.leftMargin: -pad
                anchors.verticalCenter: scaleBtn.verticalCenter
                height: plot.controlButtonSize + 2 * pad
                width: open ? fullW : 0
                radius: height / 2
                clip: true
                color: AppPalette.glassSurface
                border.width: 0
                opacity: open ? 1 : 0
                z: 15

                Behavior on width   { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }

                function openPill() { open = true; if (typeof core !== "undefined" && core) core.setActiveTransientUi(scalePill) }
                function close() { open = false }

                TextMetrics { id: vChipMetrics; font.pixelSize: scaleSlot.chipFontSize; font.bold: true; text: vChip.glyph }
                TextMetrics { id: hChipMetrics; font.pixelSize: scaleSlot.chipFontSize; font.bold: true; text: hChip.glyph }

                MouseArea {
                    anchors.fill: parent
                    enabled: scalePill.open
                    acceptedButtons: Qt.AllButtons
                    onPressed: function(m) { m.accepted = true }
                    onWheel: function(w) { w.accepted = true }
                }

                Row {
                    id: scaleChips
                    anchors.left: parent.left
                    anchors.leftMargin: scalePill.pad + plot.controlButtonSize + Math.round(6 * AppPalette.scale)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Math.round(6 * AppPalette.scale)

                    KCircleIconButton {
                        id: vChip
                        visible: scaleSlot.vModified
                        width: vChipMetrics.width + 2 * scaleSlot.chipPad
                        height: plot.controlButtonSize
                        glyph: "V  " + scaleSlot.formatVertical()
                        glyphPixelSize: scaleSlot.chipFontSize
                        glyphColor: AppPalette.text
                        fillColor: AppPalette.glassControl
                        fillHoverColor: AppPalette.glassControlHover
                        borderWidth: 0
                        toolTipText: qsTr("Reset vertical scale")
                        onClicked: { plot.resetVerticalScaleFromUi(); scalePill.close() }
                    }

                    KCircleIconButton {
                        id: hChip
                        visible: scaleSlot.hModified
                        width: hChipMetrics.width + 2 * scaleSlot.chipPad
                        height: plot.controlButtonSize
                        glyph: "H  " + scaleSlot.formatScale(plot.horizontalScale)
                        glyphPixelSize: scaleSlot.chipFontSize
                        glyphColor: AppPalette.text
                        fillColor: AppPalette.glassControl
                        fillHoverColor: AppPalette.glassControlHover
                        borderWidth: 0
                        toolTipText: qsTr("Reset horizontal scale")
                        onClicked: { plot.resetHorizontalScaleFromUi(); scalePill.close() }
                    }
                }
            }
        }

        KThemeSwitcher {
            id: themeSwitcher
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: plot.controlButtonSize
            Layout.preferredHeight: plot.controlButtonSize
            buttonSize: plot.controlButtonSize
            currentId: echoTheme.currentIndex
            themeNames: echoTheme.model
            maxStripWidth: Math.max(plot.controlButtonSize * 3,
                                    plot.width - Math.round(20 * AppPalette.scale) - plot.edgeSafetyMargin * 2)
            stopsFor: function(id) { return plot.echogramThemeStops(id) }
            onPicked: function(index) { echoTheme.currentIndex = index }
            onMenuOpenChanged: if (menuOpen && typeof core !== "undefined" && core) core.setActiveTransientUi(themeSwitcher)
        }

        Item {
            id: levelSlot
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: plot.controlButtonSize
            Layout.preferredHeight: settingsRow.sliderFits ? echogramLevelsSlider.implicitHeight
                                                           : plot.controlButtonSize
            Behavior on Layout.preferredHeight { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

            KChartLevelCapsule {
                id: echogramLevelsSlider
                fillColor: AppPalette.glassControl
                fillHoverColor: AppPalette.glassControlHover
                anchors.horizontalCenter: parent.horizontalCenter
                width: plot.controlButtonSize
                capsuleWidth: plot.controlButtonSize
                heightCoeff: Math.max(3, Math.min(5, settingsRow._rawCoeff))
                opacity: settingsRow.sliderFits ? 1 : 0
                scale:   settingsRow.sliderFits ? 1 : 0.85
                visible: opacity > 0.01
                enabled: settingsRow.sliderFits
                Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                Behavior on scale   { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                onStartValueChanged: if (startValue !== settingsRow.levelStart) settingsRow.levelStart = startValue
                onStopValueChanged:  if (stopValue  !== settingsRow.levelStop)  settingsRow.levelStop  = stopValue
            }

            KCircleIconButton {
                id: levelCollapsedBtn
                anchors.centerIn: parent
                width: plot.controlButtonSize
                height: plot.controlButtonSize
                iconSource: "qrc:/icons/ui/adjustments_horizontal.svg"
                iconTintColor: AppPalette.text
                fillColor: AppPalette.glassControl
                fillHoverColor: AppPalette.glassControlHover
                borderWidth: 0
                z: 16
                toolTipText: qsTr("Echogram levels")
                toolTipSuppressed: levelPill.open
                opacity: settingsRow.sliderFits ? 0 : 1
                scale:   settingsRow.sliderFits ? 0.85 : 1
                visible: opacity > 0.01
                enabled: !settingsRow.sliderFits
                Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                Behavior on scale   { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                onClicked: levelPill.open ? levelPill.close() : levelPill.openPill()
            }

            Rectangle {
                id: levelPill
                property bool open: false
                property alias hStartValue: hLevel.startValue
                property alias hStopValue:  hLevel.stopValue
                readonly property int pad: Math.round(5 * AppPalette.scale)
                readonly property real _minPillW: 2 * pad + plot.controlButtonSize
                                                  + Math.round(14 * AppPalette.scale)
                                                  + 2 * Math.round(8 * AppPalette.scale)
                                                  + 2 * lvlLabelMetrics.width
                                                  + Math.round(56 * AppPalette.scale)
                readonly property real fullW: Math.max(_minPillW, themeSwitcher.openWidth)

                anchors.left: levelCollapsedBtn.left
                anchors.leftMargin: -pad
                anchors.verticalCenter: levelCollapsedBtn.verticalCenter
                height: plot.controlButtonSize + 2 * pad
                width: open ? fullW : 0
                radius: height / 2
                clip: true
                color: AppPalette.glassSurface
                border.width: 0
                opacity: open ? 1 : 0
                z: 15

                Behavior on width   { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }

                function openPill() { open = true; if (typeof core !== "undefined" && core) core.setActiveTransientUi(levelPill) }
                function close() { open = false }

                TextMetrics { id: lvlLabelMetrics; font.pixelSize: Math.round(14 * AppPalette.scale); text: "120" }

                MouseArea {
                    anchors.fill: parent
                    enabled: levelPill.open
                    acceptedButtons: Qt.AllButtons
                    onPressed: function(m) { m.accepted = true }
                    onWheel: function(w) { w.accepted = true }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: levelPill.pad + plot.controlButtonSize + Math.round(4 * AppPalette.scale)
                    anchors.rightMargin: levelPill.pad + Math.round(10 * AppPalette.scale)
                    anchors.topMargin: levelPill.pad
                    anchors.bottomMargin: levelPill.pad
                    spacing: Math.round(8 * AppPalette.scale)

                    Text {
                        text: settingsRow.levelStart
                        color: AppPalette.text
                        font.pixelSize: Math.round(14 * AppPalette.scale)
                        horizontalAlignment: Text.AlignRight
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredWidth: lvlLabelMetrics.width
                    }
                    ChartLevel {
                        id: hLevel
                        orientation: Qt.Horizontal
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        onStartValueChanged: if (startValue !== settingsRow.levelStart) settingsRow.levelStart = startValue
                        onStopValueChanged:  if (stopValue  !== settingsRow.levelStop)  settingsRow.levelStop  = stopValue
                    }
                    Text {
                        text: settingsRow.levelStop
                        color: AppPalette.text
                        font.pixelSize: Math.round(14 * AppPalette.scale)
                        horizontalAlignment: Text.AlignLeft
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredWidth: lvlLabelMetrics.width
                    }
                }
            }
        }

        KCircleIconButton {
            id: plotCheckButton
            property bool checked: false   // vestigial — settingsOpen / closeSettings()
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: plot.controlButtonSize
            Layout.preferredHeight: plot.controlButtonSize
            width: plot.controlButtonSize
            height: plot.controlButtonSize
            iconSource: "qrc:/icons/ui/settings.svg"
            iconTintColor: AppPalette.text
            fillColor: AppPalette.glassControl
            fillHoverColor: AppPalette.glassControlHover
            borderWidth: 0
            toolTipText: qsTr("Echogram settings")
            onClicked: { if (typeof core !== "undefined" && core) core.requestDismissTransientUi(); settingsClicked() }
        }
    }
    KTutorialAnchor { key: "scene2d.controls"; target: settingsRow }
    Item {
        id: echoViewState
        visible: false
        width: 0
        height: 0

        property alias ch1Index:           channel1Combo.currentIndex
        property alias ch2Index:           channel2Combo.currentIndex
        property alias channelModel:       channel1Combo.model
        property alias echogramVisible:    echogramVisible.checked
        property alias echoThemeIndex:     echoTheme.currentIndex
        property alias compensationIndex:  echogramTypesList.currentIndex
        property alias bottomTrackValue:   bottomTrackValueVisible.checked
        property alias bottomTrackLine:    bottomTrackGraphicsVisible.checked
        property alias bottomTrackTheme:   bottomTrackThemeList.currentIndex
        property alias rangefinderValue:   rangefinderValueVisible.checked
        property alias rangefinderLine:    rangefinderGraphicsVisible.checked
        property alias rangefinderTheme:   rangefinderThemeList.currentIndex
        property alias ahrsVisible:        ahrsVisible.checked
        property alias temperatureVisible: temperatureVisible.checked
        property alias dopplerBeamVisible: dopplerBeamVisible.checked
        property alias dopplerBeam1A: dopplerBeam1A.checked
        property alias dopplerBeam1V: dopplerBeam1V.checked
        property alias dopplerBeam1M: dopplerBeam1M.checked
        property alias dopplerBeam2A: dopplerBeam2A.checked
        property alias dopplerBeam2V: dopplerBeam2V.checked
        property alias dopplerBeam2M: dopplerBeam2M.checked
        property alias dopplerBeam3A: dopplerBeam3A.checked
        property alias dopplerBeam3V: dopplerBeam3V.checked
        property alias dopplerBeam3M: dopplerBeam3M.checked
        property alias dopplerBeam4A: dopplerBeam4A.checked
        property alias dopplerBeam4V: dopplerBeam4V.checked
        property alias dopplerBeam4M: dopplerBeam4M.checked
        property alias dopplerInstrumentVisible: dopplerInstrumentVisible.checked
        property alias dopplerInstrumentX:   dopplerInstrumentXVisible.checked
        property alias dopplerInstrumentY:   dopplerInstrumentYVisible.checked
        property alias dopplerInstrumentZ:   dopplerInstrumentZVisible.checked
        property alias dopplerInstrumentA:   dopplerInstrumentAVisible.checked
        property alias dopplerInstrumentDst: dopplerInstrumentDstVisible.checked
        property alias dvlLegendVisible:   dvlLegendVisible.checked
        property alias dvlLegendPosition:  dvlLegendPosition.currentIndex
        property alias acousticAngleVisible: acousticAngleVisible.checked
        property alias gnssVisible:        gnssVisible.checked
        property alias gridVisible:        gridVisible.checked
        property alias gridFill:           fillWidthGrid.checked
        property alias gridInvert:         invertGrid.checked
        property alias gridLabelCasing:    labelCasingGrid.checked
        property alias gridNumber:         gridNumber.value
        property alias angleVisible:       angleVisible.checked
        property alias angleRange:         angleRange.value
        property alias velocityVisible:    velocityVisible.checked
        property alias velocityRange:      velocityRange.value
        property alias distanceAutoRange:  distanceAutoRange.checked
        property alias distanceAutoRangeIndex: distanceAutoRangeList.currentIndex
        property alias horizontalMode:     horisontalVertical.checked
        property alias loupeVisible:       loupeVisible.checked
        property alias loupeSize:          loupeSize.value
        property alias loupeZoom:          loupeZoom.value

        readonly property var _changeProbe: [
            ch1Index, ch2Index, echogramVisible, echoThemeIndex, compensationIndex,
            bottomTrackValue, bottomTrackLine, bottomTrackTheme,
            rangefinderValue, rangefinderLine, rangefinderTheme,
            ahrsVisible, temperatureVisible,
            dopplerBeamVisible, dopplerBeam1A, dopplerBeam1V, dopplerBeam1M,
            dopplerBeam2A, dopplerBeam2V, dopplerBeam2M,
            dopplerBeam3A, dopplerBeam3V, dopplerBeam3M,
            dopplerBeam4A, dopplerBeam4V, dopplerBeam4M,
            dopplerInstrumentVisible, dopplerInstrumentX, dopplerInstrumentY,
            dopplerInstrumentZ, dopplerInstrumentA, dopplerInstrumentDst,
            dvlLegendVisible, dvlLegendPosition, acousticAngleVisible, gnssVisible,
            gridVisible, gridFill, gridInvert, gridLabelCasing, gridNumber,
            angleVisible, angleRange, velocityVisible, velocityRange,
            distanceAutoRange, distanceAutoRangeIndex, horizontalMode,
            settingsRow.levelStart, settingsRow.levelStop
        ]
        on_ChangeProbeChanged: if (!plot.suspendCapture) echogramCaptureDebounce.restart()

        function reloadFromPlot() {
            plot.suspendCapture = true
            try {
                var m = channel1Combo.model
                if (m) {
                    var i1 = m.indexOf(plot.plotDatasetChannelName())
                    var i2 = m.indexOf(plot.plotDatasetChannel2Name())
                    channel1Combo.suppressTextSignal = true
                    channel2Combo.suppressTextSignal = true
                    if (i1 >= 0) channel1Combo.currentIndex = i1
                    if (i2 >= 0) channel2Combo.currentIndex = i2
                    channel1Combo.suppressTextSignal = false
                    channel2Combo.suppressTextSignal = false
                    rowDataset.setChannelNamesToBackend()   // render-kick (see scene2d.md); NOT redundant
                }

                echogramVisible.checked        = plot.getEchogramVisible()
                echoTheme.currentIndex         = plot.getThemeId()
                echogramTypesList.currentIndex = plot.getEchogramCompensation()
                plot.setLevels(plot.getLowEchogramLevel(), plot.getHighEchogramLevel())

                bottomTrackValueVisible.checked    = plot.getBottomTrackDepthTextVisible()
                bottomTrackGraphicsVisible.checked = plot.getBottomTrackVisible()
                bottomTrackThemeList.currentIndex  = Math.max(0, plot.getBottomTrackThemeId() - 1)
                rangefinderValueVisible.checked    = plot.getRangefinderDepthTextVisible()
                rangefinderGraphicsVisible.checked = plot.getRangefinderVisible()
                rangefinderThemeList.currentIndex  = Math.max(0, plot.getRangefinderThemeId() - 1)

                ahrsVisible.checked        = plot.getAttitudeVisible()
                temperatureVisible.checked = plot.getTemperatureVisible()

                var bf = plot.getDopplerBeamFilter()
                dopplerBeamVisible.checked = plot.getDopplerBeamVisible()
                dopplerBeam1V.checked = (bf & 1)    !== 0; dopplerBeam1A.checked = (bf & 2)    !== 0; dopplerBeam1M.checked = (bf & 4)    !== 0
                dopplerBeam2V.checked = (bf & 8)    !== 0; dopplerBeam2A.checked = (bf & 16)   !== 0; dopplerBeam2M.checked = (bf & 32)   !== 0
                dopplerBeam3V.checked = (bf & 64)   !== 0; dopplerBeam3A.checked = (bf & 128)  !== 0; dopplerBeam3M.checked = (bf & 256)  !== 0
                dopplerBeam4V.checked = (bf & 512)  !== 0; dopplerBeam4A.checked = (bf & 1024) !== 0; dopplerBeam4M.checked = (bf & 2048) !== 0

                var lf = plot.getDopplerInstrumentFilter()
                dopplerInstrumentVisible.checked    = plot.getDopplerInstrumentVisible()
                dopplerInstrumentXVisible.checked   = (lf & 1)  !== 0
                dopplerInstrumentYVisible.checked   = (lf & 2)  !== 0
                dopplerInstrumentZVisible.checked   = (lf & 4)  !== 0
                dopplerInstrumentAVisible.checked   = (lf & 8)  !== 0
                dopplerInstrumentDstVisible.checked = (lf & 16) !== 0

                dvlLegendVisible.checked       = plot.getDVLLegendVisible()
                dvlLegendPosition.currentIndex = plot.getDVLLegendPosition()
                acousticAngleVisible.checked   = plot.getAcousticAngleVisible()
                gnssVisible.checked            = plot.getGNSSVisible()

                var gn = plot.getGridVerticalNumber()
                gridVisible.checked = gn > 0
                if (gn > 0) gridNumber.value = gn
                fillWidthGrid.checked = plot.getGridFillWidth()
                invertGrid.checked    = plot.getGridInvert()
                labelCasingGrid.checked = plot.getGridLabelCasing()

                angleVisible.checked    = plot.getAngleVisibility()
                angleRange.value        = plot.getAngleRange()
                velocityVisible.checked = plot.getVelocityVisible()
                velocityRange.value     = Math.round(plot.getVelocityRange() * 1000)

                var dm = plot.getDistanceAutoRange()
                distanceAutoRange.checked = dm >= 0
                if (dm >= 0) distanceAutoRangeList.currentIndex = dm

                horisontalVertical.checked = plot.horizontal
            } finally {
                plot.suspendCapture = false
            }
        }

        ColumnLayout {

                    RowLayout {
                        id: rowDataset
                        Layout.fillWidth: true
                        visible: instruments > 1
                        //CCombo  {
                        //    id: datasetCombo
                        //    Layout.fillWidth: true
                        //      Layout.preferredWidth: columnItem.width/3
                        //    visible: true
                        //    onPressedChanged: {
                        //    }

                        //    Component.onCompleted: {
                        //        model = [qsTr("Dataset #1")]
                        //    }
                        //}

                        CText {
                            text: qsTr("Channels:")
                        }

                        function setChannelNamesToBackend() {
                            plotDatasetChannelFromStrings(channel1Combo.currentText, channel2Combo.currentText)
                            plotCursorChanged(indx, cursorFrom(), cursorTo())
                        }

                        CCombo  {
                            id: channel1Combo

                            property bool suppressTextSignal: false

                            Layout.fillWidth: true
                            visible: true

                            onCurrentTextChanged: {
                                if (suppressTextSignal) {
                                    return
                                }

                                rowDataset.setChannelNamesToBackend()
                            }

                            Component.onCompleted: {
                                model = dataset.channelsNameList()

                                let index = model.indexOf(core.ch1Name)
                                if (index >= 0) {
                                    channel1Combo.currentIndex = index
                                }
                            }

                            Connections {
                                target: core
                                function onChannelListUpdated() {
                                    let list = dataset.channelsNameList()

                                    channel1Combo.suppressTextSignal = true

                                    channel1Combo.model = []
                                    channel1Combo.model = list

                                    let newIndex = list.indexOf(core.ch1Name)
                                    if (newIndex >= 0) {
                                        channel1Combo.currentIndex = newIndex
                                    }
                                    else {
                                        channel1Combo.currentIndex = 0
                                    }

                                    channel1Combo.suppressTextSignal = false
                                    rowDataset.setChannelNamesToBackend()
                                }
                            }
                        }

                        CCombo  {
                            id: channel2Combo

                            property bool suppressTextSignal: false

                            Layout.fillWidth: true
                            visible: true

                            onCurrentTextChanged: {
                                if (suppressTextSignal) {
                                    return
                                }

                                rowDataset.setChannelNamesToBackend()
                            }


                            Component.onCompleted: {
                                model = dataset.channelsNameList()

                                let index = model.indexOf(core.ch2Name)
                                if (index >= 0) {
                                    channel2Combo.currentIndex = index
                                }
                            }

                            Connections {
                                target: core
                                function onChannelListUpdated() {
                                    let list = dataset.channelsNameList()

                                    channel2Combo.suppressTextSignal = true

                                    channel2Combo.model = []
                                    channel2Combo.model = list

                                    let newIndex = list.indexOf(core.ch2Name)

                                    if (newIndex >= 0) {
                                        channel2Combo.currentIndex = newIndex
                                    }
                                    else {
                                        channel2Combo.currentIndex = 0
                                    }

                                    channel2Combo.suppressTextSignal = false
                                    rowDataset.setChannelNamesToBackend()
                                }
                            }
                        }
                    }

                    RowLayout {
                        CCheck {
                            id: echogramVisible
                            Layout.fillWidth: true
                            //                        Layout.preferredWidth: 150
                            checked: true
                            text: qsTr("Echogram")
                            onCheckedChanged: plotEchogramVisible(checked)
                            Component.onCompleted: plotEchogramVisible(checked)
                        }

                        CCombo  {
                            id: echoTheme
                            //                        Layout.fillWidth: true
                            Layout.preferredWidth: 150
                            model: [qsTr("Blue"), qsTr("Sepia"), qsTr("Sepia New"), qsTr("WRGBD"), qsTr("WhiteBlack"), qsTr("BlackWhite"), qsTr("DeepBlue"), qsTr("Ice"), qsTr("Green"), qsTr("Midnight")]
                            currentIndex: 0

                            onCurrentIndexChanged: {
                                plotEchogramTheme(currentIndex)
                                echogramThemeChanged(currentIndex)
                            }
                            Component.onCompleted: {
                                plotEchogramTheme(currentIndex)
                                echogramThemeChanged(currentIndex)
                            }

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias waterfallThemeId: echoTheme.currentIndex
                            }
                        }

                        CCombo  {
                            id: echogramTypesList
                            //                        Layout.fillWidth: true
                            Layout.preferredWidth: 150
                            model: [qsTr("Raw"), qsTr("Side-Scan"), qsTr("TGC")]
                            currentIndex: 0

                            onCurrentIndexChanged: plotEchogramCompensation(currentIndex) // TODO
                            Component.onCompleted: plotEchogramCompensation(currentIndex) // TODO

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias echogramTypesList: echogramTypesList.currentIndex
                            }
                        }
                    }

                    RowLayout {
                        visible: instruments > 0
                        CText {
                            Layout.fillWidth: true
                            text: qsTr("Bottom-Track")
                        }

                        CCheck {
                            id: bottomTrackValueVisible
                            text: qsTr("Value")
                            checked: true

                            onCheckedChanged: plot.updateBottomTrackPresentation()
                            Component.onCompleted: plot.updateBottomTrackPresentation()
                        }

                        CCheck {
                            id: bottomTrackGraphicsVisible
                            text: qsTr("Line")
                            checked: true

                            onCheckedChanged: plot.updateBottomTrackPresentation()
                            Component.onCompleted: plot.updateBottomTrackPresentation()
                        }

                        CCombo  {
                            id: bottomTrackThemeList
                            model: [qsTr("Line"), qsTr("Points")]
                            currentIndex: 0

                            onCurrentIndexChanged: plot.updateBottomTrackPresentation()
                            Component.onCompleted: plot.updateBottomTrackPresentation()

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias bottomTrackThemeList: bottomTrackThemeList.currentIndex
                            }
                        }
                    }

                    RowLayout {
                        CText {
                            Layout.fillWidth: true
                            text: qsTr("Rangefinder")
                        }

                        CCheck {
                            id: rangefinderValueVisible
                            text: qsTr("Value")
                            checked: true

                            onCheckedChanged: plot.updateRangefinderPresentation()
                            Component.onCompleted: plot.updateRangefinderPresentation()
                        }

                        CCheck {
                            id: rangefinderGraphicsVisible
                            text: qsTr("Line")
                            checked: false

                            onCheckedChanged: plot.updateRangefinderPresentation()
                            Component.onCompleted: plot.updateRangefinderPresentation()
                        }

                        CCombo  {
                            id: rangefinderThemeList
                            model: [qsTr("Line"), qsTr("Points")]
                            currentIndex: 0

                            onCurrentIndexChanged: plot.updateRangefinderPresentation()
                            Component.onCompleted: plot.updateRangefinderPresentation()

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias rangefinderThemeList: rangefinderThemeList.currentIndex
                            }
                        }
                    }


                    CCheck {
                        visible: instruments > 1
                        id: ahrsVisible
                        text: qsTr("Attitude")
                        onCheckedChanged: plotAttitudeVisible(checked)
                        Component.onCompleted: plotAttitudeVisible(checked)
                    }

                    CCheck {
                        visible: instruments > 1
                        id: temperatureVisible
                        text: qsTr("Temperature")
                        onCheckedChanged: plotTemperatureVisible(checked)
                        Component.onCompleted: plotTemperatureVisible(checked)
                    }

                    ColumnLayout {
                        visible: instruments > 1
                        id: dopplerBeamVisibleGroup
                        spacing: 0
                        function updateDopplerBeamVisible() {
                            // 3 bits per beam: V=bit(i*3), A=bit(i*3+1), M=bit(i*3+2)
                            var beamfilter =
                                dopplerBeam1V.checked*1    + dopplerBeam1A.checked*2    + dopplerBeam1M.checked*4 +
                                dopplerBeam2V.checked*8    + dopplerBeam2A.checked*16   + dopplerBeam2M.checked*32 +
                                dopplerBeam3V.checked*64   + dopplerBeam3A.checked*128  + dopplerBeam3M.checked*256 +
                                dopplerBeam4V.checked*512  + dopplerBeam4A.checked*1024 + dopplerBeam4M.checked*2048
                            plotDopplerBeamVisible(dopplerBeamVisible.checked, beamfilter)
                        }

                        RowLayout {
                            spacing: 0
                            CCheck {
                                id: dopplerBeamVisible
                                Layout.fillWidth: true
                                text: qsTr("Doppler Beams")
                                onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible()
                                Component.onCompleted: dopplerBeamVisibleGroup.updateDopplerBeamVisible()
                            }
                        }

                        RowLayout {
                            visible: dopplerBeamVisible.checked
                            spacing: 4
                            Item { width: 8 }
                            CCheck { id: dopplerBeam1A; checked: true; text: "1 " + qsTr("Depth");    onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                            CCheck { id: dopplerBeam1V; checked: true; text: "1 " + qsTr("Velocity"); onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                            CCheck { id: dopplerBeam1M; checked: true; text: "1 " + qsTr("Mode");     onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                        }

                        RowLayout {
                            visible: dopplerBeamVisible.checked
                            spacing: 4
                            Item { width: 8 }
                            CCheck { id: dopplerBeam2A; checked: true; text: "2 " + qsTr("Depth");    onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                            CCheck { id: dopplerBeam2V; checked: true; text: "2 " + qsTr("Velocity"); onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                            CCheck { id: dopplerBeam2M; checked: true; text: "2 " + qsTr("Mode");     onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                        }

                        RowLayout {
                            visible: dopplerBeamVisible.checked
                            spacing: 4
                            Item { width: 8 }
                            CCheck { id: dopplerBeam3A; checked: true; text: "3 " + qsTr("Depth");    onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                            CCheck { id: dopplerBeam3V; checked: true; text: "3 " + qsTr("Velocity"); onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                            CCheck { id: dopplerBeam3M; checked: true; text: "3 " + qsTr("Mode");     onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                        }

                        RowLayout {
                            visible: dopplerBeamVisible.checked
                            spacing: 4
                            Item { width: 8 }
                            CCheck { id: dopplerBeam4A; checked: true; text: "4 " + qsTr("Depth");    onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                            CCheck { id: dopplerBeam4V; checked: true; text: "4 " + qsTr("Velocity"); onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                            CCheck { id: dopplerBeam4M; checked: true; text: "4 " + qsTr("Mode");     onCheckedChanged: dopplerBeamVisibleGroup.updateDopplerBeamVisible() }
                        }
                    }

                    ColumnLayout {
                        visible: instruments > 1
                        id: dopplerInstrumentVisibleGroup
                        spacing: 0
                        function updateDopplerInstrumentVisible() {
                            var linefilter = dopplerInstrumentXVisible.checked*1 +
                                             dopplerInstrumentYVisible.checked*2 +
                                             dopplerInstrumentZVisible.checked*4 +
                                             dopplerInstrumentAVisible.checked*8 +
                                             dopplerInstrumentDstVisible.checked*16
                            plotDopplerInstrumentVisible(dopplerInstrumentVisible.checked, linefilter)
                        }

                        RowLayout {
                            spacing: 0
                            CCheck {
                                id: dopplerInstrumentVisible
                                Layout.fillWidth: true
                                text: qsTr("Doppler Instrument")
                                onCheckedChanged: dopplerInstrumentVisibleGroup.updateDopplerInstrumentVisible()
                                Component.onCompleted: dopplerInstrumentVisibleGroup.updateDopplerInstrumentVisible()
                            }
                        }

                        RowLayout {
                            visible: dopplerInstrumentVisible.checked
                            spacing: 4
                            Item { width: 8 }
                            CCheck { id: dopplerInstrumentXVisible;   checked: true; text: "X";                   onCheckedChanged: dopplerInstrumentVisibleGroup.updateDopplerInstrumentVisible() }
                            CCheck { id: dopplerInstrumentYVisible;   checked: true; text: "Y";                   onCheckedChanged: dopplerInstrumentVisibleGroup.updateDopplerInstrumentVisible() }
                            CCheck { id: dopplerInstrumentZVisible;   checked: true; text: "Z";                   onCheckedChanged: dopplerInstrumentVisibleGroup.updateDopplerInstrumentVisible() }
                            CCheck { id: dopplerInstrumentAVisible;   checked: true; text: qsTr("Abs. Velocity"); onCheckedChanged: dopplerInstrumentVisibleGroup.updateDopplerInstrumentVisible() }
                            CCheck { id: dopplerInstrumentDstVisible; checked: true; text: qsTr("Depth");         onCheckedChanged: dopplerInstrumentVisibleGroup.updateDopplerInstrumentVisible() }
                        }
                    }

                    RowLayout {
                        visible: instruments > 1
                        spacing: 0

                        CCheck {
                            id: dvlLegendVisible
                            Layout.fillWidth: true
                            text: qsTr("DVL Legend")
                            checked: true
                            onCheckedChanged: plotDVLLegendVisible(checked)
                            Component.onCompleted: plotDVLLegendVisible(checked)
                        }

                        CCombo {
                            visible: dvlLegendVisible.checked
                            id: dvlLegendPosition
                            enabled: dvlLegendVisible.checked
                            model: [qsTr("Top"), qsTr("Center"), qsTr("Bottom")]
                            currentIndex: 0
                            onCurrentIndexChanged: plotDVLLegendPosition(currentIndex)
                            Component.onCompleted: plotDVLLegendPosition(currentIndex)

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx
                                property alias dvlLegendPosition: dvlLegendPosition.currentIndex
                            }
                        }
                    }

                    RowLayout {
                        visible: instruments > 1
                        id: acousticAngleGroup
                        spacing: 0

                        CCheck {
                            id: acousticAngleVisible
                            Layout.fillWidth: true
                            text: qsTr("Acoustic angle")
                            onCheckedChanged: plotAcousticAngleVisible(checked);
                            Component.onCompleted: plotAcousticAngleVisible(checked);
                        }
                    }

                    RowLayout {
                        visible: instruments > 1
                        CCheck {
                            id: adcpVisible
                            enabled: false
                            Layout.fillWidth: true
                            text: qsTr("Doppler Profiler")
                        }
                    }

                    RowLayout {
                        visible: instruments > 1
                        CCheck {
                            id: gnssVisible
                            checked: false
                            Layout.fillWidth: true
                            text: qsTr("GNSS data")

                            onCheckedChanged: plotGNSSVisible(checked, 1)
                            Component.onCompleted: plotGNSSVisible(checked, 1)

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias gnssVisible: gnssVisible.checked
                            }
                        }
                    }


                    RowLayout {
                        RowLayout {
                            CCheck {
                                id: gridVisible
                                Layout.fillWidth: true
                                text: qsTr("Grid")
                                onCheckedChanged: plotGridVerticalNumber(gridNumber.value*gridVisible.checked)
                            }
                            CCheck {
                                id: fillWidthGrid
                                Layout.fillWidth: true
                                text: qsTr("fill")
                                onCheckedChanged: plotGridFillWidth(checked)
                                visible: gridVisible.checked

                                Component.onCompleted: {
                                    plotGridFillWidth(checked)
                                }
                                Settings {
                                    category: "scene2d/plot2d/" + plot.indx

                                    property alias fillWidthGrid: fillWidthGrid.checked
                                }
                            }
                            CCheck {
                                id: invertGrid
                                Layout.fillWidth: true
                                text: qsTr("invert")
                                onCheckedChanged: plotGridInvert(checked)
                                visible: gridVisible.checked

                                Component.onCompleted: {
                                    plotGridInvert(checked)
                                }
                                Settings {
                                    category: "scene2d/plot2d/" + plot.indx
                                    property alias invertGrid: invertGrid.checked
                                }
                            }
                            CCheck {
                                id: labelCasingGrid
                                Layout.fillWidth: true
                                checked: true
                                visible: false

                                onCheckedChanged: plotGridLabelCasing(checked)

                                Component.onCompleted: {
                                    plotGridLabelCasing(checked)
                                }
                                Settings {
                                    category: "scene2d/plot2d/" + plot.indx
                                    property alias labelCasingGrid: labelCasingGrid.checked
                                }
                            }
                        }

                        SpinBoxCustom {
                            id: gridNumber
                            from: 1
                            to: 24
                            stepSize: 1
                            value: 5

                            onValueChanged: plotGridVerticalNumber(gridNumber.value*gridVisible.checked)
                            Component.onCompleted: plotGridVerticalNumber(gridNumber.value*gridVisible.checked)

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias gridNumber: gridNumber.value
                            }
                        }
                    }

                    RowLayout {
                        visible: instruments > 1

                        CCheck {
                            id: angleVisible
                            Layout.fillWidth: true
                            text: qsTr("Angle range, °")
                            onCheckedChanged: plotAngleVisibility(checked)
                            Component.onCompleted: plotAngleVisibility(checked)

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias angleVisible: angleVisible.checked
                            }
                        }

                        SpinBoxCustom {
                            id: angleRange
                            from: 1
                            to: 360
                            stepSize: 1
                            value: 45

                            onValueChanged: plotAngleRange(angleRange.currValue)
                            Component.onCompleted: plotAngleRange(angleRange.currValue)

                            property int currValue: value

                            validator: DoubleValidator {
                                bottom: Math.min(angleRange.from, angleRange.to)
                                top:  Math.max(angleRange.from, angleRange.to)
                            }

                            textFromValue: function(value, locale) {
                                return Number(value).toLocaleString(locale, 'f', 0)
                            }

                            valueFromText: function(text, locale) {
                                return Number.fromLocaleString(locale, text)
                            }

                            onCurrValueChanged: plotAngleRange(currValue)

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias angleRange: angleRange.value
                            }
                        }
                    }


                    RowLayout {
                        visible: instruments > 1
                        CCheck {
                            id: velocityVisible
                            Layout.fillWidth: true
                            text: qsTr("Velocity range, m/s")
                            onCheckedChanged: plotVelocityVisible(checked)
                            Component.onCompleted: plotVelocityVisible(checked)

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias velocityVisible: velocityVisible.checked
                            }
                        }

                        SpinBoxCustom {
                            id: velocityRange
                            from: 500
                            to: 1000*8
                            stepSize: 500
                            value: 5

                            onValueChanged: plotVelocityRange(velocityRange.realValue)
                            Component.onCompleted: plotVelocityRange(velocityRange.realValue)

                            property int decimals: 1
                            property real realValue: value / 1000

                            validator: DoubleValidator {
                                bottom: Math.min(velocityRange.from, velocityRange.to)
                                top:  Math.max(velocityRange.from, velocityRange.to)
                            }

                            textFromValue: function(value, locale) {
                                return Number(value / 1000).toLocaleString(locale, 'f', decimals)
                            }

                            valueFromText: function(text, locale) {
                                return Number.fromLocaleString(locale, text) * 1000
                            }

                            onRealValueChanged: plotVelocityRange(realValue)

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias velocityRange: velocityRange.value
                            }
                        }
                    }

                    RowLayout {
                        id: distanceAutoRangeRow
                        function distanceAutorangeMode() {
                            plotDistanceAutoRange(distanceAutoRange.checked ? distanceAutoRangeList.currentIndex : -1)
                        }

                        CCheck {
                            id: distanceAutoRange
                            checked: true
                            Layout.fillWidth: true
                            text: qsTr("Distance auto range")

                            onCheckedChanged: {
                                distanceAutoRangeRow.distanceAutorangeMode()
                            }
                            Component.onCompleted: distanceAutoRangeRow.distanceAutorangeMode()

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias distanceAutoRange: distanceAutoRange.checked
                            }
                        }

                        CCombo  {
                            id: distanceAutoRangeList
                            model: [qsTr("Last data       "), qsTr("Last on screen"), qsTr("Max on screen")]
                            currentIndex: 0
                            onCurrentIndexChanged: distanceAutoRangeRow.distanceAutorangeMode()
                            Component.onCompleted: distanceAutoRangeRow.distanceAutorangeMode()

                            Settings {
                                category: "scene2d/plot2d/" + plot.indx

                                property alias distanceAutoRangeList: distanceAutoRangeList.currentIndex
                            }
                        }
                    }

                    CCheck {
                        id: horisontalVertical
                        checked: true
                        text: qsTr("Horizontal")
                    }

                    RowLayout {
                        CCheck {
                            id: loupeVisible
                            Layout.fillWidth: true
                            checked: false
                            text: qsTr("Loupe")

                            onCheckedChanged: plotLoupeVisible(checked)
                        }

                        RowLayout {
                            visible: loupeVisible.checked

                            CText {
                                text: qsTr("size")
                            }
                            SpinBoxCustom {
                                id: loupeSize
                                from: 1
                                to: 3
                                stepSize: 1
                                value: 1

                                onValueChanged: plotLoupeSize(value)
                            }
                        }
                        RowLayout {
                            visible: loupeVisible.checked
                            spacing: Math.max(6, Math.round(theme.controlHeight * 0.2))

                            CText {
                                text: qsTr("zoom")
                            }

                            ChartLevelSingle {
                                id: loupeZoom
                                Layout.fillWidth: true
                                Layout.preferredWidth: theme.controlHeight * 5
                                from: 0
                                to: 300
                                stepSize: 1
                                value: 100

                                onValueChanged: plotLoupeZoom(Math.round(value))

                                onPressedChanged: {
                                    if (pressed) {
                                        plot.beginLoupeZoomPreview()
                                    }
                                    else {
                                        plot.endLoupeZoomPreview()
                                    }
                                }

                                onMoved: {
                                    plot.updateLoupeZoomPreview()
                                }
                            }

                            CText {
                                text: Math.round(loupeZoom.value) + "%"
                                small: true
                                horizontalAlignment: Text.AlignRight
                                Layout.preferredWidth: theme.controlHeight * 1.7
                            }
                        }
                    }

                    Settings {
                        category: "scene2d/plot2d/" + plot.indx

                        property alias echogramVisible: echogramVisible.checked
                        property alias rangefinderVisible: rangefinderGraphicsVisible.checked
                        property alias rangefinderValueVisible: rangefinderValueVisible.checked
                        property alias postProcVisible: bottomTrackGraphicsVisible.checked
                        property alias bottomTrackValueVisible: bottomTrackValueVisible.checked
                        property alias rangefinderGraphicsVisible: rangefinderGraphicsVisible.checked
                        property alias bottomTrackGraphicsVisible: bottomTrackGraphicsVisible.checked
                        property alias ahrsVisible: ahrsVisible.checked
                        property alias temperatureVisible: temperatureVisible.checked
                        property alias gridVisible: gridVisible.checked
                        property alias dopplerBeamVisible: dopplerBeamVisible.checked
                        property alias dopplerBeam1A: dopplerBeam1A.checked
                        property alias dopplerBeam1V: dopplerBeam1V.checked
                        property alias dopplerBeam1M: dopplerBeam1M.checked
                        property alias dopplerBeam2A: dopplerBeam2A.checked
                        property alias dopplerBeam2V: dopplerBeam2V.checked
                        property alias dopplerBeam2M: dopplerBeam2M.checked
                        property alias dopplerBeam3A: dopplerBeam3A.checked
                        property alias dopplerBeam3V: dopplerBeam3V.checked
                        property alias dopplerBeam3M: dopplerBeam3M.checked
                        property alias dopplerBeam4A: dopplerBeam4A.checked
                        property alias dopplerBeam4V: dopplerBeam4V.checked
                        property alias dopplerBeam4M: dopplerBeam4M.checked
                        property alias dopplerInstrumentVisible: dopplerInstrumentVisible.checked
                        property alias dopplerInstrumentX: dopplerInstrumentXVisible.checked
                        property alias dopplerInstrumentY: dopplerInstrumentYVisible.checked
                        property alias dopplerInstrumentZ: dopplerInstrumentZVisible.checked
                        property alias dopplerInstrumentA: dopplerInstrumentAVisible.checked
                        property alias dopplerInstrumentDst: dopplerInstrumentDstVisible.checked
                        property alias dvlLegendVisible: dvlLegendVisible.checked
                        property alias horisontalVertical: horisontalVertical.checked
                    }
        }   // ColumnLayout (relocated settings controls)
    }   // echoViewState

    EchogramContactPopup {
        id: contactDialog
        parent: plot.parent ? plot.parent : plot
        glassSource: parent !== plot ? plot : null

        onVisibleChanged: {
            if (!visible) {
                plot.focus = true

                if (accepted) {
                    plot.setContact(contactDialog.indx, contactDialog.inputFieldText)
                    updateOtherPlot(plot.indx)
                    accepted = false
                }
                contactDialog.info = ""
                contactDialog.inputFieldText = ""
                if (contactDialog.indx === -1 && typeof core !== "undefined" && core && core.contactPlacementArmed)
                    core.setContactPlacementArmed(false)
            }
        }

        onDeleteButtonClicked: {
            plot.deleteContact(contactDialog.indx)
            updateOtherPlot(plot.indx)
        }

        onCopyButtonClicked: {
            plot.updateContact()
        }

        onSetActiveButtonClicked: {
            plot.setActiveContact(contactDialog.indx)
        }

        onInputAccepted: {
            contactDialog.visible = false
            plot.updateContact()
        }

        onSetButtonClicked: {
            contactDialog.visible = false
            plot.updateContact()
        }
    }

    onContactVisibleChanged: {
        contactDialog.visible = plot.contactVisible;

        if (contactDialog.visible) {
            contactDialog.info = plot.contactInfo
            contactDialog.inputFieldText =  plot.contactInfo
        }
        else {
            contactDialog.info = ""
            contactDialog.inputFieldText = ""
        }

        plot._placeContactDialog(plot.contactPositionX, plot.contactPositionY)
        contactDialog.indx = plot.contactIndx
        contactDialog.lat = plot.contactLat
        contactDialog.lon = plot.contactLon
        contactDialog.depth = plot.contactDepth
        contactDialog.isActive = plot.contactIsActive
    }

    // Horizontal mode scroll bookmark (bottom edge)
    Item {
        id: echoScrollBarH

        property bool isScrolling: false
        property real grabOffsetX: 0
        property real prevTimelinePos: -1

        readonly property bool trackVisible: scrollMouseH.pressed || isScrolling
        readonly property bool scrolledBackLive: plot.isLiveMode && scrollThumbH.progress < 0.999
        readonly property real thumbW: Math.round(((scrollMouseH.pressed || isScrolling) ? 96 : 68) * AppPalette.scale)
        readonly property real thumbH: Math.round(((scrollMouseH.pressed || isScrolling) ? 28 : 20) * AppPalette.scale)
        readonly property bool nearLiveEnd: plot.isLiveMode && scrollThumbH.x + scrollThumbH.width > width - thumbW * 0.5

        visible: plot.horizontal && plot.hasData
        opacity: (plot.scrollBarsShown || trackVisible || scrolledBackLive) ? 1.0 : 0.0

        onTrackVisibleChanged: {
            if (trackVisible) {
                plot.scrollBarsShown = true
                scrollHideTimer.restart()
            }
        }

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: plot.scrollEdgeMargin
        anchors.rightMargin: plot.scrollEdgeMargin + liveEdgeControls.extent
        anchors.bottomMargin: plot.scrollEdgeMargin
        height: thumbH
        z: 10

        Behavior on anchors.rightMargin { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        Behavior on height   { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        Behavior on opacity  { NumberAnimation { duration: 400 } }

        Timer {
            id: scrollFadeH
            interval: 250
            repeat: false
            onTriggered: echoScrollBarH.isScrolling = false
        }

        Connections {
            target: plot
            function onTimelinePositionChanged() {
                if (scrollMouseH.pressed) {
                    if (plot.timelinePosition !== echoScrollBarH.prevTimelinePos) {
                        echoScrollBarH.prevTimelinePos = plot.timelinePosition
                        syncTimeToOthers()
                    }
                    return
                }
                const pos = plot.timelinePosition
                if (echoScrollBarH.scrolledBackLive) {
                    echoScrollBarH.prevTimelinePos = pos
                    return
                }
                if (Math.abs(pos - echoScrollBarH.prevTimelinePos) > 0.00005) {
                    echoScrollBarH.isScrolling = true
                    scrollFadeH.restart()
                }
                echoScrollBarH.prevTimelinePos = pos
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: parent.height / 2
            color: Qt.rgba(0, 0, 0, 0.25)
            opacity: echoScrollBarH.trackVisible ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: 200 } }
        }

        Rectangle {
            id: snapTrailH
            x: scrollThumbH.x
            width: Math.max(0, echoScrollBarH.width - x)
            height: parent.height
            radius: height / 2
            color: theme.controlBorderColor
            opacity: (scrollMouseH.pressed && echoScrollBarH.nearLiveEnd) ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: 150 } }
        }

        Rectangle {
            id: ghostThumbH
            x: echoScrollBarH.width - width
            width: echoScrollBarH.thumbW
            height: parent.height
            radius: height / 2
            color: "transparent"
            border.color: theme.controlBorderColor
            border.width: 2
            opacity: (scrollMouseH.pressed && echoScrollBarH.nearLiveEnd) ? 0.65 : 0.0
            Behavior on opacity { NumberAnimation { duration: 150 } }
        }

        Rectangle {
            id: scrollThumbH

            readonly property real progress: plot.timelineProgress

            x: {
                const restingW = plot.scrollThumbRestingLen
                const center = progress * (echoScrollBarH.width - restingW) + restingW / 2
                return Math.max(0, Math.min(echoScrollBarH.width - width, center - width / 2))
            }
            width: echoScrollBarH.thumbW
            height: parent.height
            radius: height / 2
            color: plot.scrollThumbColor
            opacity: scrollMouseH.pressed ? 1.0 : plot.scrollThumbOpacity

            Behavior on opacity { NumberAnimation { duration: 150 } }
            Behavior on width   { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }

        Repeater {
            model: plot.horizontal ? plot.contactMarkEpochs : []

            Rectangle {
                required property var modelData
                readonly property real progress: plot.contactMarkProgress(modelData)

                visible: progress >= 0
                x: Math.round(progress * (echoScrollBarH.width - plot.scrollThumbRestingLen)
                              + (plot.scrollThumbRestingLen - width) / 2)
                anchors.verticalCenter: parent.verticalCenter
                width: plot.contactMarkThickness
                height: Math.round(echoScrollBarH.height * 0.6)
                radius: width / 2
                color: plot.contactMarkColor
            }
        }

        NumberAnimation {
            id: snapToEndH
            target: plot
            property: "timelinePosition"
            to: 1.0
            duration: 380
            easing.type: Easing.OutCubic
            onStopped: updateOtherPlot(indx)
        }

        MouseArea {
            id: scrollMouseH
            anchors.fill: parent
            enabled: plot.scrollBarsShown || echoScrollBarH.trackVisible || echoScrollBarH.scrolledBackLive

            onPressed: function(mouse) {
                snapToEndH.stop()
                plot.cancelSmoothScroll()
                plot.beginTimelineDrag()
                echoScrollBarH.grabOffsetX = mouse.x - scrollThumbH.x
                if (echoScrollBarH.grabOffsetX < 0 || echoScrollBarH.grabOffsetX > echoScrollBarH.thumbW)
                    echoScrollBarH.grabOffsetX = echoScrollBarH.thumbW / 2
                plot.holdLiveView()
                syncTimeToOthers()
            }
            onReleased: plot.endScrollbarDrag(echoScrollBarH.nearLiveEnd)
            onCanceled: plot.endScrollbarDrag(echoScrollBarH.nearLiveEnd)
            onPositionChanged: function(mouse) {
                if (!pressed) return
                const trackPx = echoScrollBarH.width - echoScrollBarH.thumbW
                if (trackPx <= 0) return
                const prog = Math.max(0, Math.min(1, (mouse.x - echoScrollBarH.grabOffsetX) / trackPx))
                plot.setTimelineProgress(prog)
                plot.holdLiveView()
                updateOtherPlot(indx)
                syncTimeToOthers()
            }
        }
    }

    // Vertical mode scroll bookmark (right edge)
    Item {
        id: echoScrollBarV

        property bool isScrolling: false
        property real grabOffsetY: 0
        property real prevTimelinePos: -1

        readonly property bool trackVisible: scrollMouseV.pressed || isScrolling
        readonly property bool scrolledBackLive: plot.isLiveMode && scrollThumbV.progress < 0.999
        readonly property real thumbH: Math.round(((scrollMouseV.pressed || isScrolling) ? 96 : 68) * AppPalette.scale)
        readonly property real thumbW: Math.round(((scrollMouseV.pressed || isScrolling) ? 28 : 20) * AppPalette.scale)
        readonly property bool nearLiveEnd: plot.isLiveMode && scrollThumbV.y < thumbH * 0.5

        visible: !plot.horizontal && plot.hasData
        opacity: (plot.scrollBarsShown || trackVisible || scrolledBackLive) ? 1.0 : 0.0

        onTrackVisibleChanged: {
            if (trackVisible) {
                plot.scrollBarsShown = true
                scrollHideTimer.restart()
            }
        }

        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.topMargin: plot.scrollEdgeMargin + liveEdgeControls.extent
        anchors.bottomMargin: plot.scrollEdgeMargin
        anchors.rightMargin: plot.scrollEdgeMargin
        width: thumbW
        z: 10

        Behavior on anchors.topMargin { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        Behavior on width    { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        Behavior on opacity  { NumberAnimation { duration: 400 } }

        Timer {
            id: scrollFadeV
            interval: 250
            repeat: false
            onTriggered: echoScrollBarV.isScrolling = false
        }

        Connections {
            target: plot
            function onTimelinePositionChanged() {
                if (scrollMouseV.pressed) {
                    if (plot.timelinePosition !== echoScrollBarV.prevTimelinePos) {
                        echoScrollBarV.prevTimelinePos = plot.timelinePosition
                        syncTimeToOthers()
                    }
                    return
                }
                const pos = plot.timelinePosition
                if (echoScrollBarV.scrolledBackLive) {
                    echoScrollBarV.prevTimelinePos = pos
                    return
                }
                if (Math.abs(pos - echoScrollBarV.prevTimelinePos) > 0.00005) {
                    echoScrollBarV.isScrolling = true
                    scrollFadeV.restart()
                }
                echoScrollBarV.prevTimelinePos = pos
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: parent.width / 2
            color: Qt.rgba(0, 0, 0, 0.25)
            opacity: echoScrollBarV.trackVisible ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: 200 } }
        }

        Rectangle {
            id: snapTrailV
            y: 0
            height: Math.max(0, scrollThumbV.y + scrollThumbV.height)
            width: parent.width
            radius: width / 2
            color: theme.controlBorderColor
            opacity: (scrollMouseV.pressed && echoScrollBarV.nearLiveEnd) ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: 150 } }
        }

        Rectangle {
            id: ghostThumbV
            y: 0
            width: parent.width
            height: echoScrollBarV.thumbH
            radius: width / 2
            color: "transparent"
            border.color: theme.controlBorderColor
            border.width: 2
            opacity: (scrollMouseV.pressed && echoScrollBarV.nearLiveEnd) ? 0.65 : 0.0
            Behavior on opacity { NumberAnimation { duration: 150 } }
        }

        Rectangle {
            id: scrollThumbV

            readonly property real progress: plot.timelineProgress

            y: {
                const restingH = plot.scrollThumbRestingLen
                const vp = 1.0 - progress
                const center = vp * (echoScrollBarV.height - restingH) + restingH / 2
                return Math.max(0, Math.min(echoScrollBarV.height - height, center - height / 2))
            }
            width: parent.width
            height: echoScrollBarV.thumbH
            radius: width / 2
            color: plot.scrollThumbColor
            opacity: scrollMouseV.pressed ? 1.0 : plot.scrollThumbOpacity

            Behavior on opacity { NumberAnimation { duration: 150 } }
            Behavior on height  { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }

        Repeater {
            model: plot.horizontal ? [] : plot.contactMarkEpochs

            Rectangle {
                required property var modelData
                readonly property real progress: plot.contactMarkProgress(modelData)

                visible: progress >= 0
                y: Math.round((1.0 - progress) * (echoScrollBarV.height - plot.scrollThumbRestingLen)
                              + (plot.scrollThumbRestingLen - height) / 2)
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.round(echoScrollBarV.width * 0.6)
                height: plot.contactMarkThickness
                radius: height / 2
                color: plot.contactMarkColor
            }
        }

        NumberAnimation {
            id: snapToEndV
            target: plot
            property: "timelinePosition"
            to: 1.0
            duration: 380
            easing.type: Easing.OutCubic
            onStopped: updateOtherPlot(indx)
        }

        MouseArea {
            id: scrollMouseV
            anchors.fill: parent
            enabled: plot.scrollBarsShown || echoScrollBarV.trackVisible || echoScrollBarV.scrolledBackLive

            onPressed: function(mouse) {
                snapToEndV.stop()
                plot.cancelSmoothScroll()
                plot.beginTimelineDrag()
                echoScrollBarV.grabOffsetY = mouse.y - scrollThumbV.y
                if (echoScrollBarV.grabOffsetY < 0 || echoScrollBarV.grabOffsetY > echoScrollBarV.thumbH)
                    echoScrollBarV.grabOffsetY = echoScrollBarV.thumbH / 2
                plot.holdLiveView()
                syncTimeToOthers()
            }
            onReleased: plot.endScrollbarDrag(echoScrollBarV.nearLiveEnd)
            onCanceled: plot.endScrollbarDrag(echoScrollBarV.nearLiveEnd)
            onPositionChanged: function(mouse) {
                if (!pressed) return
                const trackPx = echoScrollBarV.height - echoScrollBarV.thumbH
                if (trackPx <= 0) return
                const visualProg = Math.max(0, Math.min(1, (mouse.y - echoScrollBarV.grabOffsetY) / trackPx))
                const prog = 1.0 - visualProg
                plot.setTimelineProgress(prog)
                plot.holdLiveView()
                updateOtherPlot(indx)
                syncTimeToOthers()
            }
        }
    }

    Item {
        id: liveEdgeControls

        readonly property int size: Tokens.controlHMd
        readonly property bool dragging: scrollMouseH.pressed || scrollMouseV.pressed
        readonly property bool endWanted: plot.hasData && plot.isLiveMode
                                          && (plot.liveHoldActive
                                              || (plot.horizontal ? echoScrollBarH.scrolledBackLive : echoScrollBarV.scrolledBackLive))
        readonly property bool countWanted: plot.hasData && plot.liveHoldActive
        property bool endShown: false
        property bool countShown: false
        readonly property real endExtent: endShown ? size + plot.liveEdgeGap : 0
        readonly property real extent: endExtent + (countShown ? size + plot.liveEdgeGap : 0)

        function syncShown() {
            if (dragging)
                return
            endShown = endWanted
            countShown = countWanted
        }

        onEndWantedChanged: syncShown()
        onCountWantedChanged: syncShown()
        onDraggingChanged: syncShown()
        Component.onCompleted: syncShown()

        function edgeX(offset) {
            return plot.horizontal ? plot.width - plot.scrollEdgeMargin - offset - size
                                   : echoScrollBarV.x + (echoScrollBarV.width - size) / 2
        }
        function edgeY(offset) {
            return plot.horizontal ? echoScrollBarH.y + (echoScrollBarH.height - size) / 2
                                   : plot.scrollEdgeMargin + offset
        }

        anchors.fill: parent
        z: 11

        KCountdownButton {
            id: liveHoldCountButton
            objectName: "echogramLiveHoldCount"
            width: liveEdgeControls.size
            height: liveEdgeControls.size
            x: Math.round(liveEdgeControls.edgeX(liveEdgeControls.endExtent))
            y: Math.round(liveEdgeControls.edgeY(liveEdgeControls.endExtent))
            hitPadding: plot.liveEdgeGap / 2
            deadlineMs: plot.liveHoldDeadlineMs
            remainingMs: plot.liveHoldRemainingMs
            running: plot.liveHoldRunning
            toolTipText: qsTr("Resume scrolling now")
            opacity: liveEdgeControls.countShown ? 1.0 : 0.0
            scale: liveEdgeControls.countShown ? 1.0 : 0.6
            visible: opacity > 0.01
            onClicked: if (liveEdgeControls.countShown) plot.resumeLiveScroll()

            Behavior on x       { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
            Behavior on y       { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
            Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
            Behavior on scale   { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        }

        KCircleIconButton {
            id: liveEndButton
            objectName: "echogramLiveEndButton"
            width: liveEdgeControls.size
            height: liveEdgeControls.size
            x: liveEdgeControls.edgeX(0)
            y: liveEdgeControls.edgeY(0)
            hitPadding: plot.liveEdgeGap / 2
            iconSource: "qrc:/icons/ui/arrow_bar_to_up.svg"
            iconRotation: plot.horizontal ? 90 : 0
            iconTintColor: AppPalette.text
            fillColor: AppPalette.card
            fillHoverColor: AppPalette.cardHover
            borderWidth: 0
            toolTipText: qsTr("Scroll to the newest data")
            opacity: liveEdgeControls.endShown ? 1.0 : 0.0
            scale: liveEdgeControls.endShown ? 1.0 : 0.6
            visible: opacity > 0.01
            onClicked: if (liveEdgeControls.endShown) plot.returnToLiveNow()

            Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
            Behavior on scale   { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        }
    }
}
