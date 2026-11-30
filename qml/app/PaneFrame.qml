import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Window 2.15
import Qt5Compat.GraphicalEffects
import QtQuick.Effects
import kqml_types 1.0
import "LayoutRules.js" as Rules

Item {
    id: paneItem

    property var paneRect: ({
        leafId: -1,
        x: 0,
        y: 0,
        width: 0,
        height: 0,
        pane: {
            title: "",
            color: "transparent",
            mode: "2D"
        }
    })
    required property var store
    required property Item workspaceItem

    property int leafId: paneRect && paneRect.leafId !== undefined ? paneRect.leafId : -1
    property var paneData: paneRect && paneRect.pane ? paneRect.pane : ({
        title: "",
        color: "transparent",
        mode: "2D"
    })
    property string hoveredEdge: ""
    property bool canAddPane: store.leafCount() < store.maxPaneCount
    property bool isMaximized: store.maximizedLeafId === paneItem.leafId
    property bool hiddenByMaximizedPane: store.maximizedLeafId !== -1 && !isMaximized
    property bool isModeSelecting: store.isLeafModeSelecting(paneItem.leafId)
    property bool paneRotateEnabled: store.paneRotateEnabledByLeafId(paneItem.leafId)
    property bool popupChooserOpen: false
    property int popupSourceLeafId: store.popupSourceLeafIdForHost(paneItem.leafId)
    property var popupCandidates: store.popupCandidateItemsForHost(paneItem.leafId)
    readonly property bool _editing: !!store.editableMode
    readonly property bool _solePane: paneItem.isMaximized
                                      || (store.leafRectModel && store.leafRectModel.count === 1)
    readonly property bool _workspaceFillsWindow: workspaceItem.width >= Window.width - 0.5
                                                  && workspaceItem.height >= Window.height - 0.5
    readonly property bool _edgeToEdge: _solePane && _workspaceFillsWindow
    readonly property real cornerRadius: (_editing || _edgeToEdge) ? 0 : Tokens.paneRadiusPx
    readonly property real paneGap: _editing ? 0 : Tokens.paneGapPx
    readonly property real dimBleed: Math.max(2, Math.round(2 * AppPalette.scale))
    property int shadowSize: 30
    property real shadowOpacity: 0.72
    readonly property bool _outerRight: (x + width) >= (workspaceItem.width - 0.5)
    readonly property bool _outerBottom: (y + height) >= (workspaceItem.height - 0.5)
    readonly property real _leftInset: _editing ? 0 : (Math.floor(x) - x)
    readonly property real _topInset: _editing ? 0 : (Math.floor(y) - y)
    readonly property real _rightInset: (_editing || _outerRight) ? 0
                                        : ((x + width) - Math.floor(x + width) + paneGap)
    readonly property real _bottomInset: (_editing || _outerBottom) ? 0
                                         : ((y + height) - Math.floor(y + height) + paneGap)
    readonly property int centerQuickIconSize: Math.round(66 * AppPalette.scale)
    readonly property int edgeAddButtonSize: Math.round(42 * AppPalette.scale)
    readonly property real edgeSafetyMargin: AppPalette.splitHitSizePx / 2
    readonly property color menuPanelColor: AppPalette.bg
    readonly property color menuButtonFillColor: AppPalette.card
    readonly property color menuButtonHoverColor: AppPalette.cardHover
    readonly property color menuButtonPressedColor: AppPalette.bgDeep
    readonly property color menuButtonBorderColor: AppPalette.border
    readonly property color menuButtonHoverBorderColor: AppPalette.borderHover

    x: isMaximized ? 0 : (paneRect && paneRect.x !== undefined ? paneRect.x : 0)
    y: isMaximized ? 0 : (paneRect && paneRect.y !== undefined ? paneRect.y : 0)
    width: isMaximized ? workspaceItem.width : (paneRect && paneRect.width !== undefined ? paneRect.width : 0)
    height: isMaximized ? workspaceItem.height : (paneRect && paneRect.height !== undefined ? paneRect.height : 0)
    visible: !hiddenByMaximizedPane
    z: isMaximized ? ZOrder.maximizedPane : (isModeSelecting ? ZOrder.maximizingPane : ZOrder.workspacePane)

    Behavior on x { enabled: store.edgeResizeMovingSplitId < 0 && !store.layoutTransitionSuspended; NumberAnimation { duration: Anim.paneResizeMs; easing.type: Anim.paneResizeEasing } }
    Behavior on y { enabled: store.edgeResizeMovingSplitId < 0 && !store.layoutTransitionSuspended; NumberAnimation { duration: Anim.paneResizeMs; easing.type: Anim.paneResizeEasing } }
    Behavior on width { enabled: store.edgeResizeMovingSplitId < 0 && !store.layoutTransitionSuspended; NumberAnimation { duration: Anim.paneResizeMs; easing.type: Anim.paneResizeEasing } }
    Behavior on height { enabled: store.edgeResizeMovingSplitId < 0 && !store.layoutTransitionSuspended; NumberAnimation { duration: Anim.paneResizeMs; easing.type: Anim.paneResizeEasing } }

    onVisibleChanged: {
        if (!visible) {
            popupChooserOpen = false
            hoveredEdge = ""
        }
    }

    onPopupChooserOpenChanged: {
        if (!popupChooserOpen && store.hoveredPopupCandidateLeafId !== -1)
            store.hoveredPopupCandidateLeafId = -1
    }

    Connections {
        target: paneItem.store
        ignoreUnknownSignals: true

        function onEditableModeChanged() {
            if (!paneItem.store.editableMode) {
                paneItem.popupChooserOpen = false
                paneItem.hoveredEdge = ""
            }
        }

        function onModePickerLeafIdChanged() {
            if (paneItem.store.modePickerLeafId !== -1) {
                paneItem.popupChooserOpen = false
                paneItem.hoveredEdge = ""
            }
        }

        function onMaximizedLeafIdChanged() {
            if (paneItem.store.maximizedLeafId !== -1) {
                paneItem.popupChooserOpen = false
                paneItem.hoveredEdge = ""
            }
        }

        function onLayoutTransitionSuspendedChanged() {
            if (paneItem.store.layoutTransitionSuspended)
                paneItem.hoveredEdge = ""
        }
    }

    Item {
        parent: paneItem.parent
        x: paneItem.x + paneSurface.x
        y: paneItem.y + paneSurface.y
        width: paneSurface.width
        height: paneSurface.height
        z: ZOrder.paneShadow
        opacity: paneItem.opacity
        visible: paneItem.visible && !paneItem._editing && !paneItem._edgeToEdge
                 && width > 1 && height > 1

        Rectangle {
            id: paneShadowSource
            anchors.fill: parent
            radius: paneItem.cornerRadius
            color: AppPalette.headerBg
            visible: false
        }

        MultiEffect {
            anchors.fill: paneShadowSource
            source: paneShadowSource
            shadowEnabled: true
            shadowColor: AppPalette.shadow0
            shadowBlur: 1.0
            blurMax: paneItem.shadowSize
            shadowOpacity: paneItem.shadowOpacity
        }
    }

    Rectangle {
            id: paneSurface
            anchors.fill: parent
            anchors.leftMargin: paneItem._leftInset
            anchors.topMargin: paneItem._topInset
            anchors.rightMargin: paneItem._rightInset
            anchors.bottomMargin: paneItem._bottomInset
            radius: paneItem.cornerRadius
            color: "transparent"
            border.width: store.editableMode ? 1 : 0
            border.color: paneItem.isModeSelecting ? AppPalette.text : paneItem.paneData.color

            KTutorialAnchor { key: "workspace.pane." + Rules.normalizedPaneMode(paneItem.paneData.mode) }

            Item {
                id: paneCanvas
                anchors.fill: parent
                z: 3

                layer.enabled: paneItem.cornerRadius > 0
                layer.smooth: true
                layer.effect: OpacityMask {
                    maskSource: ShaderEffectSource {
                        hideSource: true
                        sourceItem: Rectangle {
                            width: paneSurface.width
                            height: paneSurface.height
                            radius: paneItem.cornerRadius
                        }
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    color: paneItem.isModeSelecting ? "#111827" : "#09111F"
                }

                PaneContentLoader {
                    anchors.fill: parent
                    paneData: paneItem.paneData
                    leafId: paneItem.leafId
                    rotateEnabled: paneItem.paneRotateEnabled
                    workspaceRoot: paneItem.workspaceItem
                    visible: !paneItem.isModeSelecting
                    active: paneItem.visible && !paneItem.isModeSelecting
                }
            }

            Rectangle {
                id: titleBadge
                // Идентификатор панели нужен только при редактировании раскладки;
                // в обычном просмотре «Pane N» не показываем (как и остальной chrome).
                visible: store.editableMode && !paneItem.isModeSelecting
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.leftMargin: 8
                anchors.bottomMargin: 8
                height: 28
                width: titleRow.implicitWidth + 12
                radius: 8
                color: paneItem.menuButtonFillColor
                border.width: 1
                border.color: paneItem.menuButtonBorderColor

                Row {
                    id: titleRow
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: 6
                    spacing: 0

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: paneItem.paneData.title
                        color: AppPalette.text
                        font.bold: true
                        font.pixelSize: 14
                    }
                }
            }

            TapHandler {
                id: paneTap
                enabled: store.modePickerLeafId === -1 && !store.editableMode
                gesturePolicy: TapHandler.ReleaseWithinBounds

                // Manual double-tap detection — same recipe as KTapArea but
                // here directly inside the TapHandler that already owns the
                // pane's touch stream (otherwise PaneInputBridge MouseArea
                // never sees these taps under TapHandler's grab).
                property real _lastTapMs: 0
                property point _lastTapPos: Qt.point(-10000, -10000)

                onTapped: function(eventPoint) {
                    store.handleLeafTap(paneItem.leafId)

                    var now = Date.now()
                    var pos = eventPoint && eventPoint.position
                              ? eventPoint.position
                              : Qt.point(0, 0)
                    var dx = pos.x - _lastTapPos.x
                    var dy = pos.y - _lastTapPos.y
                    var distSq = dx * dx + dy * dy
                    var maxDist = AppPalette.doubleTapDistancePx

                    if ((now - _lastTapMs) <= store.doubleTapIntervalMs && distSq <= maxDist * maxDist) {
                        _lastTapMs = 0
                        _lastTapPos = Qt.point(-10000, -10000)
                        if (store && typeof store.toggleLeafMaximize === "function") {
                            store.activeLeafId = paneItem.leafId
                            store.toggleLeafMaximize(paneItem.leafId)
                        }
                        return
                    }
                    _lastTapMs = now
                    _lastTapPos = pos
                }
            }
        }

    Item {
        anchors.fill: parent
        clip: true
        z: 35
        visible: editDimOverlay.opacity > 0.001

        Rectangle {
            id: editDimOverlay
            anchors.fill: parent
            anchors.margins: -paneItem.dimBleed
            radius: paneItem.cornerRadius + paneItem.dimBleed
            color: "#020617"
            opacity: store.editableMode ? 0.72 : 0.0
            Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        }
    }

    Item {
        id: editSeams

        readonly property color lineColor: paneItem.isModeSelecting ? AppPalette.text : AppPalette.accentBorder
        readonly property real lineWidth: Math.max(2, Math.round(2 * AppPalette.scale))

        anchors.fill: paneSurface
        visible: store.editableMode || paneItem.isModeSelecting
        z: 36

        Rectangle {
            visible: !paneItem._outerRight
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: editSeams.lineWidth
            color: editSeams.lineColor
        }

        Rectangle {
            visible: !paneItem._outerBottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: editSeams.lineWidth
            color: editSeams.lineColor
        }
    }

    Loader {
        id: paneEditorChromeLoader
        anchors.fill: paneSurface
        z: 40
        active: paneItem.visible
                && !store.layoutTransitionSuspended
                && (store.editableMode || paneItem.isModeSelecting || paneItem.popupChooserOpen)
        sourceComponent: PaneEditorChrome {
            paneFrame: paneItem
        }
    }

    Rectangle {
        id: flashOverlay
        anchors.fill: paneSurface
        radius: paneItem.cornerRadius
        color: paneItem.paneData.color
        opacity: 0
        z: 53
        visible: opacity > 0

        SequentialAnimation {
            id: flashAnim
            NumberAnimation { target: flashOverlay; property: "opacity"; to: 0.5; duration: 80 }
            NumberAnimation { target: flashOverlay; property: "opacity"; to: 0.0; duration: 500; easing.type: Easing.OutCubic }
            ScriptAction { script: { if (paneItem.store.flashingLeafId === paneItem.leafId) paneItem.store.flashingLeafId = -1 } }
        }
    }

    Rectangle {
        id: highlightOverlay
        anchors.fill: paneSurface
        radius: paneItem.cornerRadius
        color: "#FFFFFF"
        opacity: (paneItem.store.highlightedLeafId === paneItem.leafId
                  || paneItem.store.hoveredPopupCandidateLeafId === paneItem.leafId
                  || paneItem.store.dropTargetLeafId === paneItem.leafId) ? 0.16 : 0.0
        z: 54
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
    }

    Rectangle {
        id: settingsDimOverlay
        anchors.fill: paneSurface
        radius: paneItem.cornerRadius
        color: "black"
        readonly property int _focus: paneItem.store.settingsFocusLeafId
        opacity: (_focus !== -1 && _focus !== paneItem.leafId) ? 0.55 : 0.0
        z: 55
        visible: opacity > 0.001
        Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
    }

    Connections {
        target: paneItem.store
        function onFlashingLeafIdChanged() {
            if (paneItem.store.flashingLeafId === paneItem.leafId)
                flashAnim.restart()
        }
    }
}
