import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Window 2.15
import Qt5Compat.GraphicalEffects
import kqml_types 1.0
import "RecorderStatus.js" as RecorderStatus

Item {
    id: root

    required property var store
    property bool layoutsEnabled: true
    property bool expanded: false
    property bool showToggleButton: true
    property int revealShiftX: 0
    readonly property real _s: AppPalette.appScale
    readonly property int _windowW: store ? store.windowWidth : 1440
    readonly property int _leadOffset: showToggleButton ? toggleButtonSize + Math.round(8 * root._s) : 0
    readonly property real maxExpandedWidth: Math.max(2 * panelPaddingX + _arrowSlotW + 2 * controlHeight + quickActionSpacing,
                                             Math.min(620 * root._s,
                                                      _windowW - root.x - _leadOffset - Math.round(16 * root._s)))
    property int controlHeight: Math.round(36 * root._s)
    property int panelPaddingX: Math.round(3 * root._s)
    readonly property int quickActionSpacing: Math.round(8 * root._s)
    property int triggerButtonWidth: 2 * controlHeight + quickActionSpacing
    readonly property int toggleButtonSize: root.controlHeight
    property KGlassBackdrop glass: null
    readonly property color hotkeysLayerColor: glass ? glass.tint(AppPalette.bg, AppPalette.glassAlpha) : AppPalette.bg
    readonly property color hotkeysPopupLayerColor: AppPalette.bg
    readonly property color buttonFillColor: glass ? glass.tint(AppPalette.card, AppPalette.glassControlAlpha) : AppPalette.card
    readonly property color buttonHoverColor: glass ? glass.tint(AppPalette.cardHover, AppPalette.glassAlpha) : AppPalette.cardHover
    readonly property color buttonPressedColor: glass ? glass.tint(AppPalette.bgDeep, AppPalette.glassAlpha) : AppPalette.bgDeep
    readonly property color buttonBorderColor: AppPalette.border
    readonly property color buttonHoverBorderColor: AppPalette.borderHover
    readonly property int panelHeight: controlHeight + panelPaddingX * 2
    readonly property int _arrowSlotW: showToggleButton ? toggleButtonSize + Math.round(8 * root._s) : 0
    readonly property int _stripMaxW: Math.max(root.controlHeight,
                                                  root.maxExpandedWidth - 2 * root.panelPaddingX - root._arrowSlotW)
    readonly property int _stripFadeW: Math.round(controlHeight / 2) + panelPaddingX
    readonly property int _stripInset: panelPaddingX
    readonly property real _stripLiveW: Math.max(0, Math.min(strip.width, panel.width - strip.x - panelPaddingX + _stripInset))
    readonly property int _comboPad: Math.round(3 * root._s)
    readonly property color _stripBgClear: Qt.rgba(hotkeysLayerColor.r, hotkeysLayerColor.g, hotkeysLayerColor.b, 0)
    readonly property bool _stripCanBack: strip.contentX > 0.5
    readonly property bool _stripCanForward: strip.contentX < strip.contentWidth - strip.width - 0.5
    readonly property int _bgAdjustMs: 190
    // While the "layouts" reveal sequence is active we keep showing the icons
    // even if the user just disabled them — so they're visible during the
    // whole open → pulse → close cycle instead of disappearing instantly.
    readonly property bool _favoritesRevealOverride: _revealActiveKey === "layouts"
    readonly property bool hasFavoriteLayouts: (layoutsEnabled || _favoritesRevealOverride)
                                              && store
                                              && store.layouts
                                              && store.layouts.length > 0
    readonly property int favoriteCount: hasFavoriteLayouts ? store.layouts.length : 0
    property bool layoutsMenuOpen: false
    property bool bottomTrackEditorEnabled: true
    readonly property bool _btEditRevealOverride: _revealActiveKey === "bottomTrack"
    readonly property bool showBtEdit: bottomTrackEditorEnabled || _btEditRevealOverride
    readonly property int btTool: (typeof core !== "undefined" && core) ? core.bottomTrackEditTool : 0
    property bool missionEnabled: true
    readonly property bool _missionRevealOverride: _revealActiveKey === "mission"
    readonly property bool showMission: missionEnabled || _missionRevealOverride
    property bool autopilotEnabled: true
    readonly property bool _autopilotRevealOverride: _revealActiveKey === "autopilot"
    readonly property bool showAutopilot: autopilotEnabled || _autopilotRevealOverride
    property bool contactEnabled: true
    readonly property bool _contactRevealOverride: _revealActiveKey === "contact"
    readonly property bool showContact: contactEnabled || _contactRevealOverride
    readonly property bool contactArmed: (typeof core !== "undefined" && core) ? core.contactPlacementArmed : false
    readonly property bool contactAvailable: _hasConnectedDevice
                                             || (typeof core !== "undefined" && core && core.fileOpened)
    onContactAvailableChanged: {
        if (!contactAvailable && contactArmed && typeof core !== "undefined" && core)
            core.setContactPlacementArmed(false)
    }
    property bool profilesEnabled: true
    readonly property bool _profilesRevealOverride: _revealActiveKey === "profiles"
    readonly property bool showProfiles: profilesEnabled || _profilesRevealOverride
    property bool nodesEnabled: true
    property bool nodesRunning: false
    readonly property bool _nodesRevealOverride: _revealActiveKey === "nodes"
    readonly property bool showNodes: nodesEnabled || _nodesRevealOverride
    property bool widgetsEnabled: true
    readonly property bool _widgetsRevealOverride: _revealActiveKey === "widgets"
    readonly property bool showWidgets: widgetsEnabled || _widgetsRevealOverride
    // Counted, not measured: a stand panel with no stand behind it is in store.widgets but is
    // not offered, so the menu must not size itself for it. The servo card is not in
    // store.widgets at all and is offered only in developer mode, so it is counted separately.
    readonly property int widgetCardCount: (store ? store.listedWidgetCount : 0)
                                           + ((store && store.usblPanelListed) ? 1 : 0)
                                           + ((store && store.servoPanelListed) ? 1 : 0)
                                           + ((store && store.standPanelListed) ? 1 : 0)
    property bool widgetsMenuOpen: false
    property var _widgetsSlot: null
    property bool consoleButtonEnabled: true
    readonly property bool _consoleRevealOverride: _revealActiveKey === "console"
    readonly property bool showConsole: consoleButtonEnabled || _consoleRevealOverride
    property int favoriteItemSpacing: Math.round(6 * root._s)
    property int favoriteListMaxHeight: Math.round(244 * root._s)
    property bool connectionsOnline: true
    property bool connectionStatusToolVisible: true
    property bool layoutEditing: false
    property string highlightedQuickActionKey: ""
    property int highlightPulseToken: 0
    readonly property string draggingKey: store ? store.quickActionDraggingKey : ""
    // Tracks the active reveal for the whole sequence — set when reveal fires,
    // cleared only when the panel actually collapses. Used to keep the
    // about-to-disappear icons visible until the very end of the close.
    property string _revealActiveKey: ""
    property string inputDeviceLabel: ""
    property color inputDeviceColor: "#2563EB"
    readonly property int inputDeviceStackSpacing: Math.round(8 * root._s)

    readonly property int favoriteCardMargin: Math.round(7 * root._s)
    readonly property int favoritePreviewWidth: Math.round(root.triggerButtonWidth * 0.66)
    readonly property int favoritePreviewHeight: Math.round(root.favoritePreviewWidth * 16 / 21)
    readonly property int favoriteItemHeight: favoritePreviewHeight + 2 * favoriteCardMargin
    readonly property int favoriteListContentHeight: favoriteCount > 0
                                                     ? favoriteCount * favoriteItemHeight + (favoriteCount - 1) * favoriteItemSpacing
                                                     : 0
    readonly property int favoriteListViewportHeight: Math.min(favoriteListMaxHeight, favoriteListContentHeight)
    readonly property bool inputDeviceBadgeVisible:
        root.showToggleButton
        && root.inputDeviceLabel !== ""
        && (typeof manualTesting !== "undefined" && manualTesting === true)
    readonly property int inputDeviceBadgeWidth: inputDeviceBadgeVisible ? inputDeviceBadge.implicitWidth : 0

    signal stripUserScrolled()
    signal settingsTriggered()
    signal connectionsTriggered()
    signal loggingIndicatorTriggered()
    signal connectionStatusChanged(bool connected)
    signal openFileTriggered()
    signal closeFileTriggered()
    signal updateBottomTrackTriggered()
    signal updateMosaicTriggered()
    signal mode3DTriggered()
    signal mode2DTriggered()
    signal legacyRequested()
    signal secondWindowToggleRequested()
    property bool secondWindowOpen: false
    property bool secondWindowButtonEnabled: true
    readonly property bool _secondWindowAvailable: Qt.platform.os !== "android" && Qt.platform.os !== "ios"
    readonly property bool _secondWindowRevealOverride: _revealActiveKey === "secondWindow"
    readonly property bool _showSecondWindow: _secondWindowAvailable && (secondWindowButtonEnabled || _secondWindowRevealOverride)

    property bool inputLocked: false
    property bool inputLockEnabled: true
    property bool inputLockKeyHeld: false
    readonly property bool _inputLockRevealOverride: _revealActiveKey === "inputLock"
    readonly property bool _showInputLock: inputLockEnabled || _inputLockRevealOverride

    property bool powerOffEnabled: false
    signal powerOffTriggered()
    readonly property bool _powerOffRevealOverride: _revealActiveKey === "powerOff"
    readonly property bool _showPowerOff: (Qt.platform.os === "linux" || _manualTesting) && (powerOffEnabled || _powerOffRevealOverride)

    property bool tutorialEnabled: true
    readonly property bool _tutorialRevealOverride: _revealActiveKey === "tutorial"
    readonly property bool showTutorial: tutorialEnabled || _tutorialRevealOverride

    // Devices bound from MainWindow (deviceManagerWrapper.devs).
    // Status colors mirror ConnectionViewer link-row palette.
    property var devices: []
    // Index into `devices` (= deviceManagerWrapper.devs) — devSN can collide.
    signal deviceTriggered(int devIndex)

    readonly property bool _hasConnectedDevice: {
        var ds = root.effectiveDevices
        if (!ds) return false
        for (var i = 0; i < ds.length; ++i)
            if (ds[i] && ds[i].isBoardInited) return true
        return false
    }
    property var _favSlot: null
    property var _btSlot: null

    readonly property bool _loggingActive: typeof core !== "undefined" && core && (core.loggingKlf || core.loggingCsv)
    property bool loggingButtonEnabled: true
    readonly property bool _loggingRevealOverride: _revealActiveKey === "logging"
    readonly property bool _loggingBadgeVisibleCollapsed: (loggingButtonEnabled && _loggingActive) || _loggingRevealOverride
    readonly property bool _loggingBadgeVisibleExpanded: loggingButtonEnabled || _loggingRevealOverride

    readonly property bool _manualTesting: typeof manualTesting !== "undefined" && manualTesting === true

    QtObject {
        id: fakeDevice
        property int devType: 1
        property bool isBoardInited: true
        property string devName: "Echosounder"
        property string fwVersion: "0.0"
        property int devSN: 0
        property bool isSonar: true
        property bool isDoppler: false
        property bool isUSBL: false
        property bool isUSBLBeacon: false
        property bool isRecorder: false
        property bool isTransducerSupport: true
        property int transFreq: 700
        property bool linkConnected: true
        property bool linkReceivesData: true
        property bool linkNotAvailable: false
    }

    readonly property var effectiveDevices: (devices && devices.length > 0)
                                            ? devices
                                            : (_manualTesting ? [fakeDevice] : [])

    QtObject {
        id: placeholderDevice
        property int devType: 1
        property bool isBoardInited: true
        property string devName: qsTr("Device")
        property string fwVersion: ""
        property int devSN: 0
        property bool isSonar: true
        property bool isDoppler: false
        property bool isUSBL: false
        property bool isUSBLBeacon: false
        property bool isRecorder: false
        property bool isTransducerSupport: true
        property int transFreq: 700
        property bool linkConnected: true
        property bool linkReceivesData: true
        property bool linkNotAvailable: false
    }

    // While editing the layout: show a single device slot (first real device, or
    // a neutral placeholder if none). Otherwise the full device list.
    readonly property int _connGap: Math.round(9 * root._s)

    function _linkLabelOf(g) {
        if (!g) return ""
        var detail = ""
        if (g.portName && g.portName.length > 0)
            detail = g.baudrate > 0 ? g.portName + " " + g.baudrate : g.portName
        else if (g.address && g.address.length > 0)
            detail = g.address
        if (!g.customName || !g.customName.length)
            return detail
        return detail.length > 0 ? g.customName + " · " + detail : g.customName
    }

    function _devIndex(dev) {
        if (!dev || !devices) return -1
        for (var i = 0; i < devices.length; ++i)
            if (devices[i] === dev) return i
        return -1
    }

    readonly property var _connItems: {
        if (layoutEditing) {
            var d0 = effectiveDevices.length > 0 ? effectiveDevices[0] : placeholderDevice
            return [{ device: d0, port: -1, linkLabel: "", groupFirst: true }]
        }
        var groups = (typeof deviceTopology !== "undefined" && deviceTopology) ? deviceTopology.groups : []
        if (groups && groups.length > 0) {
            var items = []
            for (var gi = 0; gi < groups.length; ++gi) {
                var g = groups[gi]
                var label = _linkLabelOf(g)
                var masterDev = g.master ? g.master.device : null
                var mem = g.members || []
                for (var mi = 0; mi < mem.length; ++mi) {
                    var n = mem[mi]
                    items.push({ device: n.device,
                                 port: (n.port !== undefined ? n.port : -1),
                                 linkLabel: label,
                                 master: masterDev,
                                 groupFirst: mi === 0 })
                }
            }
            return items
        }
        var flat = []
        for (var k = 0; k < effectiveDevices.length; ++k)
            flat.push({ device: effectiveDevices[k], port: -1, linkLabel: "", groupFirst: true })
        return flat
    }

    function iconForDevice(d) {
        if (!d) return "qrc:/icons/ui/device-unknown.svg"
        if (d.isSonar)                  return "qrc:/icons/ui/device-transducer.svg"
        if (d.isDoppler)                return "qrc:/icons/ui/device-doppler.svg"
        if (d.isUSBLBeacon || d.isUSBL) return "qrc:/icons/ui/device-usbl.svg"
        if (d.isRecorder)               return "qrc:/icons/ui/device-recorder.svg"
        return "qrc:/icons/ui/device-unknown.svg"
    }

    function recorderSeverity(d) {
        return (d && d.isRecorder && d.recorderStatusValid) ? RecorderStatus.severity(d) : ""
    }

    function pillFillColor(state) {
        if (state === "ok")   return AppPalette.linkOkBg
        if (state === "warn") return AppPalette.linkIdleBg
        if (state === "down") return AppPalette.linkDownBg
        return buttonFillColor
    }

    function pillBorderColor(state) {
        if (state === "ok")   return AppPalette.linkOkBorder
        if (state === "warn") return AppPalette.linkIdleBorder
        if (state === "down") return AppPalette.linkDownBorder
        return buttonBorderColor
    }

    Component {
        id: layoutsPopupContentComponent

        Column {
            id: popupColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Math.round(7 * root._s)
            spacing: Math.round(7 * root._s)

            Flickable {
                id: favoritesFlick
                width: parent.width
                height: root.favoriteListViewportHeight
                contentWidth: favoritesList.width
                contentHeight: favoritesList.implicitHeight
                clip: true
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds

                ScrollBar.vertical: ScrollBar {
                    id: favScrollBar
                    policy: ScrollBar.AsNeeded
                    width: Math.round(6 * root._s)
                }

                Column {
                    id: favoritesList
                    width: favoritesFlick.width
                           - (favoritesFlick.interactive ? favScrollBar.width + Math.round(4 * root._s) : 0)
                    spacing: root.favoriteItemSpacing

                    Repeater {
                        model: root.favoriteCount

                        delegate: FavoriteLayoutCard {
                            required property int index
                            readonly property int favoriteEntryIndex: index
                            readonly property var favoriteEntry: (root.store
                                                                 && root.store.layouts
                                                                 && favoriteEntryIndex < root.store.layouts.length)
                                                             ? root.store.layouts[favoriteEntryIndex]
                                                             : null
                            readonly property var snapshotData: favoriteEntry && favoriteEntry.layout ? favoriteEntry.layout : favoriteEntry
                            readonly property var popupLinksData: favoriteEntry && favoriteEntry.popupLinks ? favoriteEntry.popupLinks : []

                            width: favoritesList.width
                            height: root.favoriteItemHeight
                            contentMargin: root.favoriteCardMargin
                            previewWidth:  root.favoritePreviewWidth
                            previewHeight: root.favoritePreviewHeight
                            snapshot: snapshotData
                            popupLinks: popupLinksData
                            favoriteIndex: favoriteEntryIndex
                            selected: !!root.store && favoriteEntryIndex === root.store.activeLayoutIndex
                            showText: false

                            onClicked: {
                                if (root.store && root.store.applyLayout)
                                    root.store.applyLayout(favoriteEntryIndex)
                                root.layoutsMenuOpen = false
                                root.expanded = false
                            }
                        }
                    }
                }
            }

            Item {
                width: parent.width
                height: root.controlHeight

                SettingsGearButton {
                    anchors.centerIn: parent
                    width: root.controlHeight
                    height: root.controlHeight
                    modeTag: "app"
                    toolTipText: qsTr("Open layout settings")
                    onClicked: {
                        if (root.store && typeof root.store.openAppLayoutSettings === "function")
                            root.store.openAppLayoutSettings()
                        else
                            root.settingsTriggered()
                        root.layoutsMenuOpen = false
                        root.expanded = false
                    }
                }
            }
        }
    }

    Component {
        id: widgetsPopupContentComponent

        Column {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Math.round(7 * root._s)
            spacing: Math.round(7 * root._s)

            Flickable {
                id: widgetsFlick
                width: parent.width
                height: Math.min(root.favoriteListMaxHeight, widgetsList.implicitHeight)
                contentWidth: widgetsList.width
                contentHeight: widgetsList.implicitHeight
                clip: true
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds

                ScrollBar.vertical: ScrollBar {
                    id: widgetsScrollBar
                    policy: ScrollBar.AsNeeded
                    width: Math.round(6 * root._s)
                }

                Column {
                    id: widgetsList
                    width: widgetsFlick.width
                           - (widgetsFlick.interactive ? widgetsScrollBar.width + Math.round(4 * root._s) : 0)
                    spacing: root.favoriteItemSpacing

                    WidgetCard {
                        visible: !!(root.store && root.store.usblPanelListed)
                        width: widgetsList.width
                        height: visible ? root.favoriteItemHeight : 0
                        contentMargin: root.favoriteCardMargin
                        previewWidth: root.favoritePreviewWidth
                        previewHeight: root.favoritePreviewHeight
                        def: root.store ? root.store.usblPanelDef : null
                        showText: false
                        selectionMode: true
                        selected: !!(root.store && root.store.usblPanelShown)
                        onToggled: function(value) { if (root.store) root.store.setUsblPanelShown(value) }
                    }

                    WidgetCard {
                        visible: !!(root.store && root.store.standPanelListed)
                        width: widgetsList.width
                        height: visible ? root.favoriteItemHeight : 0
                        contentMargin: root.favoriteCardMargin
                        previewWidth: root.favoritePreviewWidth
                        previewHeight: root.favoritePreviewHeight
                        def: root.store ? root.store.standPanelDef : null
                        showText: false
                        selectionMode: true
                        selected: !!(root.store && root.store.standPanelShown)
                        onToggled: function(value) { if (root.store) root.store.setStandPanelShown(value) }
                    }

                    WidgetCard {
                        visible: !!(root.store && root.store.servoPanelListed)
                        width: widgetsList.width
                        height: visible ? root.favoriteItemHeight : 0
                        contentMargin: root.favoriteCardMargin
                        previewWidth: root.favoritePreviewWidth
                        previewHeight: root.favoritePreviewHeight
                        def: root.store ? root.store.servoPanelDef : null
                        showText: false
                        selectionMode: true
                        selected: !!(root.store && root.store.servoPanelShown)
                        onToggled: function(value) { if (root.store) root.store.setServoPanelShown(value) }
                    }

                    Repeater {
                        model: root.store ? root.store.widgets.length : 0
                        delegate: WidgetCard {
                            required property int index
                            readonly property var widgetDef: (root.store && index < root.store.widgets.length)
                                                             ? root.store.widgets[index] : null
                            width: widgetsList.width
                            height: root.favoriteItemHeight
                            contentMargin: root.favoriteCardMargin
                            previewWidth: root.favoritePreviewWidth
                            previewHeight: root.favoritePreviewHeight
                            def: widgetDef
                            title: qsTr("Panel %1").arg(index + 1)
                            visible: !!(root.store && root.store.widgetListed(widgetDef))
                            showText: false
                            selectionMode: true
                            selected: !!(root.store && widgetDef && root.store.widgetShown(widgetDef.id))
                            onToggled: function(value) {
                                if (root.store && widgetDef)
                                    root.store.setWidgetShown(widgetDef.id, value)
                            }
                        }
                    }
                }
            }

            Item {
                width: parent.width
                height: root.controlHeight

                SettingsGearButton {
                    anchors.centerIn: parent
                    width: root.controlHeight
                    height: root.controlHeight
                    modeTag: "app"
                    toolTipText: qsTr("Open panel settings")
                    onClicked: {
                        if (root.store && typeof root.store.openWidgetSettings === "function")
                            root.store.openWidgetSettings()
                        else
                            root.settingsTriggered()
                        root.widgetsMenuOpen = false
                        root.expanded = false
                    }
                }
            }
        }
    }

    // Stage 1: open the panel and make the about-to-flash icons visible
    // (via _revealActiveKey override). No pulse yet — see pulseRevealedAction.
    function revealQuickAction(key) {
        var k = typeof key === "string" ? key : ""
        _revealActiveKey = k
        highlightedQuickActionKey = ""
        expanded = true
    }

    // Stage 2: bump flashToken so icons (already rendered) start pulsing.
    function pulseRevealedAction() {
        if (_revealActiveKey === "")
            return
        highlightedQuickActionKey = _revealActiveKey
        highlightPulseToken += 1
        _showInStrip(_stripItemForKey(_revealActiveKey))
    }

    function clearQuickActionReveal() {
        highlightedQuickActionKey = ""
        // Clear the override too so disabled icons VANISH at this point
        // (while the panel is still open). Panel closure follows a moment
        // later via the close timer in MainWindow.
        _revealActiveKey = ""
    }

    function _clampStripX(x) {
        return Math.max(0, Math.min(x, strip.contentWidth - strip.width))
    }

    function _stripTargetX() {
        return stripScrollAnim.running ? stripScrollAnim.to : strip.contentX
    }

    function _scrollStripTo(x) {
        stripScrollAnim.to = _clampStripX(x)
        stripScrollAnim.restart()
    }

    function _reclampStrip() {
        stripScrollAnim.stop()
        strip.contentX = _clampStripX(strip.contentX)
    }

    function _userScrollsStrip() {
        layoutsMenuOpen = false
        widgetsMenuOpen = false
        stripUserScrolled()
    }

    function _wheelStrip(event) {
        _userScrollsStrip()
        var px = event.pixelDelta.y !== 0 ? event.pixelDelta.y : event.pixelDelta.x
        var touchpad = event.phase !== Qt.NoScrollPhase
                    || (event.device && event.device.type === PointerDevice.TouchPad)
        if (touchpad && px !== 0) {
            stripScrollAnim.stop()
            strip.contentX = _clampStripX(strip.contentX - px)
            return
        }
        var d = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
        _scrollStripTo(_stripTargetX() - d)
    }

    function _pageStrip(direction) {
        _userScrollsStrip()
        _scrollStripTo(_stripTargetX() + direction * Math.max(controlHeight, strip.width - 2 * controlHeight))
    }

    function _isStripItem(item) {
        for (var p = item; p; p = p.parent)
            if (p === topRow)
                return true
        return false
    }

    function _stripItemForKey(key) {
        for (var i = 0; i < topRow.children.length; ++i) {
            var c = topRow.children[i]
            if (c.key === key && c.visible)
                return c
        }
        return null
    }

    function _showInStrip(item) {
        if (!item || !strip.interactive || !_isStripItem(item))
            return
        var left = item.mapToItem(strip.contentItem, 0, 0).x - _stripFadeW
        var right = left + item.width + 2 * _stripFadeW
        var target = _stripTargetX()
        if (right > target + strip.width)
            target = right - strip.width
        if (left < target)
            target = left
        if (target !== _stripTargetX())
            _scrollStripTo(target)
    }

    Connections {
        target: root.Window.window
        function onActiveFocusItemChanged() { root._showInStrip(root.Window.activeFocusItem) }
    }

    onLayoutsMenuOpenChanged: if (layoutsMenuOpen) _showInStrip(_favSlot)
    onWidgetsMenuOpenChanged: if (widgetsMenuOpen) _showInStrip(_widgetsSlot)

    NumberAnimation {
        id: stripScrollAnim
        target: strip
        property: "contentX"
        duration: 220
        easing.type: Easing.OutCubic
    }

    onExpandedChanged: {
        if (!expanded) {
            layoutsMenuOpen = false
            widgetsMenuOpen = false
            _revealActiveKey = ""
        }
    }

    onInputLockedChanged: if (inputLocked) expanded = false

    onHasFavoriteLayoutsChanged: {
        if (!hasFavoriteLayouts)
            layoutsMenuOpen = false
    }

    readonly property int leadingClusterWidth: root.showToggleButton
                                               ? Math.max(toggleButton.width, inputDeviceBadgeVisible ? inputDeviceBadgeWidth : 0)
                                               : 0
    readonly property int leadingClusterHeight: root.showToggleButton
                                                ? toggleButton.height
                                                  + (inputDeviceBadgeVisible ? inputDeviceStackSpacing + inputDeviceBadge.height : 0)
                                                : 0
    readonly property int panelOffsetX: root._leadOffset + root.revealShiftX

    width: Math.max(leadingClusterWidth,
                    root.expanded
                    ? panelOffsetX + panel.width
                    : root.panelPaddingX + 2 * root.toggleButtonSize + Math.round(8 * root._s)
                      + (collapsedDeviceRow.visible ? Math.round(8 * root._s) + collapsedDeviceRow.width : 0))
    height: Math.max(leadingClusterHeight, panel.height, layoutsCombo.y + backing.height, btEditCombo.y + btEditCombo.height, widgetsCombo.y + widgetsBacking.height)
    // The button bar alone, without open dropdowns: what a window docked under the bar must clear.
    readonly property real barHeight: Math.max(leadingClusterHeight, panel.height)

    component LayoutsTriggerButton: Rectangle {
        id: button

        property bool open: false
        property bool dropped: false       // dropdown open/animating → merge into container
        property bool highlighted: false   // "look here" reveal hint (layouts hotkey)
        property int flashToken: 0
        property bool highlightHold: false
        signal clicked()

        readonly property var currentEntry: root.store && root.store.favoriteLayoutEntryFromCurrent
                                            ? root.store.favoriteLayoutEntryFromCurrent()
                                            : null
        readonly property int iconH: root.controlHeight - Math.round(12 * root._s)
        readonly property int iconW: Math.round(button.iconH * 21 / 16)

        implicitWidth: root.triggerButtonWidth
        implicitHeight: root.controlHeight
        radius: height / 2
        color: button.dropped ? "transparent"
               : button.highlightHold ? AppPalette.accentBgStrong
               : (buttonMouse.containsMouse ? root.buttonHoverColor : root.buttonFillColor)
        border.width: 0
        border.color: button.highlightHold ? AppPalette.accentBorder
                      : (buttonMouse.containsMouse ? root.buttonHoverBorderColor : root.buttonBorderColor)

        Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

        // Hover whiteness — same feel as KCircleIconButton (the pencil trigger).
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "#FFFFFF"
            opacity: buttonMouse.containsMouse ? 0.12 : 0.0
            visible: opacity > 0.001
            Behavior on opacity { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
        }

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: AppPalette.accentBgStrong
            opacity: revealPulse.opacity
            visible: button.highlighted
        }

        LayoutSnapshotPreview {
            id: iconPreview
            width: button.iconW
            height: button.iconH
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: -Math.round(6 * root._s)
            layoutSnapshot: button.currentEntry ? button.currentEntry.layout : null
            popupLinks: button.currentEntry && button.currentEntry.popupLinks
                        ? button.currentEntry.popupLinks : []
        }

        DisclosureIndicator {
            anchors.right: parent.right
            anchors.rightMargin: Math.round(10 * root._s)
            anchors.verticalCenter: parent.verticalCenter
            width: Math.round(10 * root._s)
            height: Math.round(10 * root._s)
            expanded: button.open
            indicatorColor: AppPalette.textSecond
        }

        MouseArea {
            id: buttonMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: button.clicked()
        }

        KLazyToolTip {
            text: qsTr("Layouts")
            targetItem: button
            shown: buttonMouse.containsMouse && !button.open
        }

        Rectangle {
            id: revealPulse
            anchors.fill: parent
            radius: button.radius
            color: "transparent"
            border.width: Math.max(2, Math.round(2 * root._s))
            border.color: AppPalette.accentBorder
            opacity: 0
            visible: button.highlighted
            z: 10
        }

        SequentialAnimation {
            id: revealPulseAnim
            running: false
            NumberAnimation { target: revealPulse; property: "opacity"; to: 0.95; duration: 90;  easing.type: Easing.OutCubic }
            NumberAnimation { target: revealPulse; property: "opacity"; to: 0.30; duration: 180; easing.type: Easing.OutCubic }
            NumberAnimation { target: revealPulse; property: "opacity"; to: 0.0;  duration: 280; easing.type: Easing.OutCubic }
        }

        onFlashTokenChanged: if (button.highlighted) revealPulseAnim.restart()
        onHighlightedChanged: if (!button.highlighted) revealPulse.opacity = 0.0
        Component.onCompleted: if (button.highlighted) revealPulseAnim.restart()
    }

    component WidgetsTriggerButton: Rectangle {
        id: wbutton

        property bool open: false
        property bool dropped: false
        property bool highlighted: false
        property int flashToken: 0
        property bool highlightHold: false
        signal clicked()

        implicitWidth: root.triggerButtonWidth
        implicitHeight: root.controlHeight
        radius: height / 2
        color: wbutton.dropped ? "transparent"
               : wbutton.highlightHold ? AppPalette.accentBgStrong
               : (wbuttonMouse.containsMouse ? root.buttonHoverColor : root.buttonFillColor)
        border.width: 0

        Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "#FFFFFF"
            opacity: wbuttonMouse.containsMouse ? 0.12 : 0.0
            visible: opacity > 0.001
            Behavior on opacity { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
        }

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: AppPalette.accentBgStrong
            opacity: wRevealPulse.opacity
            visible: wbutton.highlighted
        }

        Rectangle {
            id: wIcon
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: -Math.round(6 * root._s)
            height: root.controlHeight - Math.round(12 * root._s)
            width: Math.round(height * 21 / 16)
            radius: Math.round(6 * root._s)
            color: AppPalette.bgDeep
            border.width: 1
            border.color: AppPalette.border

            Text {
                anchors.centerIn: parent
                text: "info"
                color: AppPalette.text
                font.pixelSize: Math.round(10 * root._s)
            }
        }

        DisclosureIndicator {
            anchors.right: parent.right
            anchors.rightMargin: Math.round(10 * root._s)
            anchors.verticalCenter: parent.verticalCenter
            width: Math.round(10 * root._s)
            height: Math.round(10 * root._s)
            expanded: wbutton.open
            indicatorColor: AppPalette.textSecond
        }

        MouseArea {
            id: wbuttonMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: wbutton.clicked()
        }

        KLazyToolTip {
            text: qsTr("Widget panels")
            targetItem: wbutton
            shown: wbuttonMouse.containsMouse && !wbutton.open
        }

        Rectangle {
            id: wRevealPulse
            anchors.fill: parent
            radius: wbutton.radius
            color: "transparent"
            border.width: Math.max(2, Math.round(2 * root._s))
            border.color: AppPalette.accentBorder
            opacity: 0
            visible: wbutton.highlighted
            z: 10
        }

        SequentialAnimation {
            id: wRevealPulseAnim
            running: false
            NumberAnimation { target: wRevealPulse; property: "opacity"; to: 0.95; duration: 90;  easing.type: Easing.OutCubic }
            NumberAnimation { target: wRevealPulse; property: "opacity"; to: 0.30; duration: 180; easing.type: Easing.OutCubic }
            NumberAnimation { target: wRevealPulse; property: "opacity"; to: 0.0;  duration: 280; easing.type: Easing.OutCubic }
        }

        onFlashTokenChanged: if (wbutton.highlighted) wRevealPulseAnim.restart()
        onHighlightedChanged: if (!wbutton.highlighted) wRevealPulse.opacity = 0.0
        Component.onCompleted: if (wbutton.highlighted) wRevealPulseAnim.restart()
    }

    component PulseSlot: Item {
        id: slot

        property bool highlighted: false
        property int pulseToken: 0
        property color pulseColor: AppPalette.accentBorder
        property color pulseBorderColor: "#BFDBFE"
        property int cornerRadius: 18
        default property alias contentData: contentHolder.data

        Item {
            id: contentHolder
            anchors.fill: parent
        }

        Rectangle {
            id: pulseRing
            anchors.fill: parent
            radius: slot.cornerRadius
            color: "transparent"
            border.width: 2
            border.color: slot.pulseBorderColor
            opacity: 0
            visible: slot.highlighted
        }

        SequentialAnimation {
            id: pulseAnim
            running: false
            NumberAnimation { target: pulseRing; property: "opacity"; to: 0.95; duration: 90;  easing.type: Easing.OutCubic }
            NumberAnimation { target: pulseRing; property: "opacity"; to: 0.32; duration: 180; easing.type: Easing.OutCubic }
            NumberAnimation { target: pulseRing; property: "opacity"; to: 0.0; duration: 280; easing.type: Easing.OutCubic }
        }

        onPulseTokenChanged: {
            if (highlighted)
                pulseAnim.restart()
        }

        onHighlightedChanged: {
            if (!highlighted)
                pulseRing.opacity = 0.0
        }
    }

    component LoggingBadge: Item {
        id: logBadge
        width: root.controlHeight
        height: root.controlHeight

        activeFocusOnTab: true
        Keys.onReturnPressed: logBadge.toggleRecording()
        Keys.onEnterPressed:  logBadge.toggleRecording()
        Keys.onSpacePressed:  logBadge.toggleRecording()
        Keys.onDownPressed:   pill.opened ? pill.close() : pill.open()

        readonly property int _holdMs: 500

        function toggleRecording() {
            if (root.store)
                root.store.setRecording(!logBadge._active)
        }

        readonly property bool _active: root._loggingActive
        readonly property bool _klf: typeof core !== "undefined" && core && core.loggingKlf
        readonly property bool _csv: typeof core !== "undefined" && core && core.loggingCsv
        property real holdScale: 1.0
        readonly property real _hoverScale: (badgeMa.pressed ? Anim.dipScale(logBadge.width)
                                             : (badgeMa.containsMouse ? Anim.liftScale(logBadge.width) : 1.0))
                                            * logBadge.holdScale
        readonly property bool _dragHold: root.draggingKey === "logging"

        onVisibleChanged: if (!visible && pill.opened) pill.close()
        Connections {
            target: root
            function onExpandedChanged() { if (pill.opened) pill.close() }   // collapse menu → close record pill
            function onStripUserScrolled() { if (pill.opened) pill.close() }
        }

        Rectangle {
            id: badgeCircle
            anchors.fill: parent
            radius: width / 2
            scale: logBadge._hoverScale
            color: logBadge._dragHold ? AppPalette.accentBgStrong
                   : (badgeMa.containsMouse ? root.buttonHoverColor : root.buttonFillColor)
            border.width: (logBadge._active || logBadge._dragHold) ? 1 : 0
            border.color: logBadge._dragHold ? AppPalette.accentBorder
                          : logBadge._active ? (badgeMa.containsMouse ? Qt.lighter("#EF4444", 1.15) : "#EF4444")
                          : "transparent"
            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
            Behavior on border.color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
            Behavior on scale { enabled: !holdRingAnim.running; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }

        Rectangle {
            id: holdRing
            anchors.fill: parent
            radius: width / 2
            scale: logBadge._hoverScale
            color: "transparent"
            border.width: Math.max(2, Math.round(2 * root._s))
            border.color: AppPalette.accentBorder
            opacity: 0

            ParallelAnimation {
                id: holdRingAnim
                NumberAnimation {
                    target: holdRing; property: "opacity"
                    from: 0; to: 0.9
                    duration: logBadge._holdMs; easing.type: Easing.InQuad
                }
                NumberAnimation {
                    target: logBadge; property: "holdScale"
                    from: 1.0; to: 1.14
                    duration: logBadge._holdMs; easing.type: Easing.InQuad
                }
            }

            function reset() {
                holdRingAnim.stop()
                holdRing.opacity = 0
                logBadge.holdScale = 1.0
            }
        }

        Column {
            anchors.centerIn: parent
            visible: logBadge._active
            scale: logBadge._hoverScale
            spacing: Math.round(1 * root._s)
            Behavior on scale { enabled: !holdRingAnim.running; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.round(8 * root._s)
                height: width
                radius: width / 2
                color: "#EF4444"

                SequentialAnimation on opacity {
                    running: logBadge.visible && logBadge._active
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.3; duration: 650; easing.type: Easing.InOutQuad }
                    NumberAnimation { to: 1.0; duration: 650; easing.type: Easing.InOutQuad }
                }
            }

            Column {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 0

                Text {
                    visible: logBadge._klf
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "KLF"
                    color: "#EF4444"
                    font.pixelSize: Math.round(9 * root._s)
                    font.bold: true
                    lineHeight: 0.82
                    lineHeightMode: Text.ProportionalHeight
                }
                Text {
                    visible: logBadge._csv
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "CSV"
                    color: "#EF4444"
                    font.pixelSize: Math.round(9 * root._s)
                    font.bold: true
                    lineHeight: 0.82
                    lineHeightMode: Text.ProportionalHeight
                }
            }
        }

        Text {
            anchors.centerIn: parent
            visible: !logBadge._active
            scale: logBadge._hoverScale
            text: "REC"
            color: AppPalette.textSecond
            font.pixelSize: Math.round(10 * root._s)
            font.bold: true
            Behavior on scale { enabled: !holdRingAnim.running; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }

        MouseArea {
            id: badgeMa
            anchors.fill: parent
            enabled: logBadge.visible
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            pressAndHoldInterval: logBadge._holdMs
            onPressed: { logFocusRing.suppress(); holdRingAnim.restart() }
            onReleased: holdRing.reset()
            onCanceled: holdRing.reset()
            onPressAndHold: {
                holdRing.reset()
                logBadge.forceActiveFocus()
                pill.opened ? pill.close() : pill.open()
            }
            onClicked: function(mouse) {
                logBadge.forceActiveFocus()
                if (mouse.wasHeld)
                    return
                logBadge.toggleRecording()
            }
        }

        KFocusRing { id: logFocusRing; target: badgeCircle; focusItem: logBadge }

        KLazyToolTip {
            text: logBadge._active ? qsTr("Stop recording · hold for options")
                                   : qsTr("Start recording · hold for options")
            shown: badgeMa.containsMouse && !pill.opened
        }

        readonly property bool _highlighted: root.highlightedQuickActionKey === "logging"

        Rectangle {
            id: logPulse
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.width: Math.max(2, Math.round(2 * root._s))
            border.color: AppPalette.accentBorder
            opacity: 0
            visible: logBadge._highlighted
            z: 10
        }

        SequentialAnimation {
            id: logPulseAnim
            NumberAnimation { target: logPulse; property: "opacity"; to: 0.95; duration: 90;  easing.type: Easing.OutCubic }
            NumberAnimation { target: logPulse; property: "opacity"; to: 0.30; duration: 180; easing.type: Easing.OutCubic }
            NumberAnimation { target: logPulse; property: "opacity"; to: 0.0;  duration: 280; easing.type: Easing.OutCubic }
        }

        Connections {
            target: root
            function onHighlightPulseTokenChanged() { if (logBadge._highlighted) logPulseAnim.restart() }
        }

        Timer {
            running: pill.visible && logBadge._active
            interval: 1000
            repeat: true
            onTriggered: pill.refresh()
        }

        Popup {
            id: pill
            readonly property int pad: Math.round(2 * root._s)
            x: -pad
            y: -pad
            width: logBadge.width + 2 * pad
            padding: pad
            closePolicy: Popup.CloseOnEscape   // stays open independently of other pills
            onAboutToShow: root._showInStrip(logBadge)

            property int sizeB: 0
            property int secs: 0
            function refresh() {
                if (typeof core === "undefined" || !core) return
                pill.sizeB = core.activeLogSizeBytes()
                pill.secs  = core.activeLogDurationSecs()
            }
            function fmtSize(b) {
                if (b < 1024) return b + " B"
                var kb = b / 1024
                if (kb < 1024) return (kb < 10 ? kb.toFixed(1) : Math.round(kb)) + " KB"
                var mb = kb / 1024
                if (mb < 1024) return (mb < 10 ? mb.toFixed(1) : Math.round(mb)) + " MB"
                var gb = mb / 1024
                return (gb < 10 ? gb.toFixed(1) : Math.round(gb)) + " GB"
            }
            function fmtTime(s) {
                var h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), ss = s % 60
                function p(n) { return (n < 10 ? "0" : "") + n }
                return h > 0 ? (h + ":" + p(m) + ":" + p(ss)) : (p(m) + ":" + p(ss))
            }
            onOpened: refresh()

            background: KGlassPanel {
                id: recPillGlass
                source: root.glass ? root.glass.source : null
                originSpace: parent ? parent.parent : null
                origin: parent ? Qt.point(parent.x + x, parent.y + y) : Qt.point(0, 0)
                radius: width / 2
                borderWidth: 1
                borderColor: logBadge._active ? "#EF4444" : AppPalette.border
            }

            contentItem: Column {
                spacing: Math.round(5 * root._s)

                Rectangle {
                    id: pillHead
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: logBadge.width; height: width
                    radius: width / 2
                    color: recPillGlass.tint(AppPalette.card, AppPalette.glassControlAlpha)
                    border.width: 0

                    Column {
                        anchors.centerIn: parent
                        visible: logBadge._active
                        spacing: Math.round(1 * root._s)

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Math.round(8 * root._s); height: width
                            radius: width / 2
                            color: "#EF4444"
                            SequentialAnimation on opacity {
                                running: pill.visible && logBadge._active
                                loops: Animation.Infinite
                                NumberAnimation { to: 0.3; duration: 650; easing.type: Easing.InOutQuad }
                                NumberAnimation { to: 1.0; duration: 650; easing.type: Easing.InOutQuad }
                            }
                        }
                        Column {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 0
                            Text {
                                visible: logBadge._klf
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "KLF"; color: "#EF4444"
                                font.pixelSize: Math.round(9 * root._s); font.bold: true
                                lineHeight: 0.82; lineHeightMode: Text.ProportionalHeight
                            }
                            Text {
                                visible: logBadge._csv
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "CSV"; color: "#EF4444"
                                font.pixelSize: Math.round(9 * root._s); font.bold: true
                                lineHeight: 0.82; lineHeightMode: Text.ProportionalHeight
                            }
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: !logBadge._active
                        text: "REC"
                        color: AppPalette.textSecond
                        font.pixelSize: Math.round(10 * root._s); font.bold: true
                    }

                    Rectangle {
                        id: pillHeadHoldRing
                        anchors.fill: parent
                        radius: width / 2
                        color: "transparent"
                        border.width: Math.max(2, Math.round(2 * root._s))
                        border.color: AppPalette.accentBorder
                        opacity: 0

                        ParallelAnimation {
                            id: pillHeadHoldAnim
                            NumberAnimation {
                                target: pillHeadHoldRing; property: "opacity"
                                from: 0; to: 0.9
                                duration: logBadge._holdMs; easing.type: Easing.InQuad
                            }
                            NumberAnimation {
                                target: pillHead; property: "scale"
                                from: 1.0; to: 1.14
                                duration: logBadge._holdMs; easing.type: Easing.InQuad
                            }
                        }

                        function reset() {
                            pillHeadHoldAnim.stop()
                            pillHeadHoldRing.opacity = 0
                            pillHead.scale = 1.0
                        }
                    }

                    MouseArea {
                        id: pillHeadMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        pressAndHoldInterval: logBadge._holdMs
                        onPressed: pillHeadHoldAnim.restart()
                        onReleased: pillHeadHoldRing.reset()
                        onCanceled: pillHeadHoldRing.reset()
                        onPressAndHold: {
                            pillHeadHoldRing.reset()
                            pill.close()
                        }
                        onClicked: function(mouse) {
                            if (mouse.wasHeld)
                                return
                            logBadge.toggleRecording()
                        }
                    }

                    KLazyToolTip {
                        text: logBadge._active ? qsTr("Stop recording · hold to collapse")
                                               : qsTr("Start recording · hold to collapse")
                        shown: pillHeadMa.containsMouse
                    }
                }

                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: logBadge._active
                    spacing: 0
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: pill.fmtSize(pill.sizeB)
                        color: AppPalette.text
                        font.pixelSize: Math.round(9 * root._s)
                        font.bold: true
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: pill.fmtTime(pill.secs)
                        color: AppPalette.textMuted
                        font.pixelSize: Math.round(9 * root._s)
                    }
                }

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: logBadge.width; height: width
                    radius: width / 2
                    color: logBadge._active ? (actionMa.containsMouse ? "#991B1B" : "#7F1D1D")
                                            : (actionMa.containsMouse ? root.buttonHoverColor : root.buttonFillColor)
                    border.width: 0
                    Rectangle {
                        visible: logBadge._active
                        anchors.centerIn: parent
                        width: Math.round(logBadge.width * 0.3); height: width
                        radius: Math.round(2 * root._s)
                        color: "#FFFFFF"
                    }
                    Rectangle {
                        visible: !logBadge._active
                        anchors.centerIn: parent
                        width: Math.round(logBadge.width * 0.34); height: width
                        radius: width / 2
                        color: "#EF4444"
                    }
                    MouseArea {
                        id: actionMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (root.store) root.store.setRecording(!logBadge._active)
                            pill.close()
                        }
                    }
                    KLazyToolTip { text: logBadge._active ? qsTr("Stop recording") : qsTr("Start recording"); shown: actionMa.containsMouse }
                }

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: logBadge.width; height: width
                    radius: width / 2
                    color: gearMa.containsMouse ? recPillGlass.tint(AppPalette.cardHover, AppPalette.glassAlpha)
                                                : recPillGlass.tint(AppPalette.card, AppPalette.glassControlAlpha)
                    border.width: 0
                    Image {
                        anchors.centerIn: parent
                        width: Math.round(logBadge.width * 0.5); height: width
                        source: "qrc:/icons/ui/settings.svg"
                        fillMode: Image.PreserveAspectFit
                        opacity: 0.85
                    }
                    MouseArea {
                        id: gearMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.loggingIndicatorTriggered()
                            pill.close()
                            root.expanded = false
                        }
                    }
                    KLazyToolTip { text: qsTr("Recording settings"); shown: gearMa.containsMouse }
                }
            }
        }
    }

    component InputLockBadge: Item {
        id: lockBadge
        width: root.controlHeight
        height: root.controlHeight

        activeFocusOnTab: true
        Keys.onReturnPressed: lockBadge.lock()
        Keys.onEnterPressed:  lockBadge.lock()
        Keys.onSpacePressed:  lockBadge.lock()

        readonly property int _holdMs: 500
        readonly property bool _locked: root.inputLocked
        readonly property bool _dragHold: root.draggingKey === "inputLock"
        readonly property bool _highlighted: root.highlightedQuickActionKey === "inputLock"
        property bool _holdHandled: false

        property bool pointerHold: false
        property real holdScale: 1.0
        readonly property bool holdActive: lockBadge._locked
                                           && (lockBadge.pointerHold || root.inputLockKeyHeld)

        readonly property real _hoverScale: (lockBadge.holdActive ? 1.0
                                             : (lockMa.pressed ? Anim.dipScale(lockBadge.width)
                                                : (lockMa.containsMouse ? Anim.liftScale(lockBadge.width) : 1.0)))
                                            * lockBadge.holdScale

        onHoldActiveChanged: {
            if (lockBadge.holdActive)
                lockHoldAnim.restart()
            else
                lockBadge.resetHold()
        }

        function resetHold() {
            lockHoldAnim.stop()
            lockHintAnim.stop()
            lockHoldRing.opacity = 0
            lockBadge.holdScale = 1.0
        }

        function lock() {
            if (root.store && !lockBadge._locked)
                root.store.setInputLocked(true)
        }

        Rectangle {
            id: lockCircle
            anchors.fill: parent
            radius: width / 2
            scale: lockBadge._hoverScale
            color: lockBadge._locked || lockBadge._dragHold ? AppPalette.accentBgStrong
                   : (lockMa.containsMouse ? root.buttonHoverColor : root.buttonFillColor)
            border.width: lockBadge._locked || lockBadge._dragHold ? 1 : 0
            border.color: AppPalette.accentBorder
            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
            Behavior on scale { enabled: !lockHoldAnim.running; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }

        Rectangle {
            id: lockHoldRing
            anchors.fill: parent
            radius: width / 2
            scale: lockBadge._hoverScale
            color: "transparent"
            border.width: Math.max(2, Math.round(2.5 * root._s))
            border.color: "#FFFFFF"
            opacity: 0
            z: 5

            ParallelAnimation {
                id: lockHoldAnim
                NumberAnimation {
                    target: lockHoldRing; property: "opacity"
                    from: 0; to: 0.9
                    duration: lockBadge._holdMs; easing.type: Easing.InQuad
                }
                NumberAnimation {
                    target: lockBadge; property: "holdScale"
                    from: 1.0; to: 1.14
                    duration: lockBadge._holdMs; easing.type: Easing.InQuad
                }
            }

            SequentialAnimation {
                id: lockHintAnim
                NumberAnimation { target: lockHoldRing; property: "opacity"; to: 0.9; duration: 90;  easing.type: Easing.OutCubic }
                NumberAnimation { target: lockHoldRing; property: "opacity"; to: 0.0; duration: 260; easing.type: Easing.OutCubic }
            }
        }

        Item {
            anchors.centerIn: parent
            width: Math.round(lockBadge.width * 0.52)
            height: width
            scale: lockBadge._hoverScale
            Behavior on scale { enabled: !lockHoldAnim.running; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

            Image {
                id: lockIcon
                anchors.fill: parent
                source: lockBadge._locked ? "qrc:/icons/ui/lock.svg" : "qrc:/icons/ui/lock-open.svg"
                sourceSize.width: Math.max(1, Math.round(width * Screen.devicePixelRatio))
                sourceSize.height: Math.max(1, Math.round(height * Screen.devicePixelRatio))
                fillMode: Image.PreserveAspectFit
                visible: false
                layer.enabled: true
                layer.smooth: true
            }

            ColorOverlay {
                anchors.fill: lockIcon
                source: lockIcon
                color: AppPalette.text
                smooth: true
                cached: true
            }
        }

        MouseArea {
            id: lockMa
            anchors.fill: parent
            enabled: lockBadge.visible
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            pressAndHoldInterval: lockBadge._holdMs
            onPressed: {
                lockFocusRing.suppress()
                lockBadge._holdHandled = false
                lockBadge.pointerHold = true
            }
            onReleased: lockBadge.pointerHold = false
            onCanceled: lockBadge.pointerHold = false
            onPressAndHold: {
                if (!lockBadge._locked)
                    return
                lockBadge._holdHandled = true
                lockBadge.forceActiveFocus()
                if (root.store)
                    root.store.setInputLocked(false)
            }
            onClicked: {
                lockBadge.forceActiveFocus()
                if (lockBadge._holdHandled)
                    return
                if (lockBadge._locked) {
                    lockHintAnim.restart()
                    return
                }
                lockBadge.lock()
            }
        }

        KFocusRing { id: lockFocusRing; target: lockCircle; focusItem: lockBadge }

        KLazyToolTip {
            text: lockBadge._locked ? qsTr("Input locked · hold to unlock")
                                    : qsTr("Lock input")
            shown: lockMa.containsMouse
        }

        Rectangle {
            id: lockPulse
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.width: Math.max(2, Math.round(2 * root._s))
            border.color: AppPalette.accentBorder
            opacity: 0
            visible: lockBadge._highlighted
            z: 10
        }

        SequentialAnimation {
            id: lockPulseAnim
            NumberAnimation { target: lockPulse; property: "opacity"; to: 0.95; duration: 90;  easing.type: Easing.OutCubic }
            NumberAnimation { target: lockPulse; property: "opacity"; to: 0.30; duration: 180; easing.type: Easing.OutCubic }
            NumberAnimation { target: lockPulse; property: "opacity"; to: 0.0;  duration: 280; easing.type: Easing.OutCubic }
        }

        Connections {
            target: root
            function onHighlightPulseTokenChanged() { if (lockBadge._highlighted) lockPulseAnim.restart() }
        }
    }

    component StripEdge: Item {
        id: edge

        property bool active: false
        property bool forward: true

        width: Math.min(root._stripFadeW, Math.round(strip.width / 4))
        height: strip.height
        visible: active || fade.opacity > 0.01

        Rectangle {
            id: fade
            anchors.fill: parent
            opacity: edge.active ? 1 : 0
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: edge.forward ? root._stripBgClear : root.hotkeysLayerColor }
                GradientStop { position: 1.0; color: edge.forward ? root.hotkeysLayerColor : root._stripBgClear }
            }
            Behavior on opacity { NumberAnimation { duration: 120 } }
        }

        Item {
            width: Math.round(root.controlHeight * 0.4)
            height: width
            x: Math.round((edge.width - width) / 2)
            y: Math.round((edge.height - height) / 2)
            rotation: edge.forward ? 0 : 180
            opacity: edge.active ? (edgeMouse.containsMouse ? 0.95 : 0.6) : 0.0
            Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

            Image {
                id: edgeArrow
                anchors.fill: parent
                source: "qrc:/icons/ui/chevron-right.svg"
                fillMode: Image.PreserveAspectFit
                sourceSize.width: width
                sourceSize.height: height
                visible: false
            }
            ColorOverlay {
                anchors.fill: edgeArrow
                source: edgeArrow
                color: AppPalette.text
            }
        }

        MouseArea {
            id: edgeMouse
            anchors.fill: parent
            enabled: edge.active
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root._pageStrip(edge.forward ? 1 : -1)
            onWheel: function(wheel) {
                root._wheelStrip(wheel)
                wheel.accepted = true
            }
        }
    }

    Component {
        id: deviceShortcutDelegate

        Row {
            id: devCell
            required property var modelData
            required property int index
            readonly property var _dev: modelData ? modelData.device : null
            spacing: 0
            z: -index

            Item {
                visible: devCell.index > 0
                width: visible ? (devCell.modelData && devCell.modelData.groupFirst
                                  ? root.quickActionSpacing : root._connGap)
                               : 0
                height: root.controlHeight

                Rectangle {
                    id: connBar
                    readonly property int hairline: Math.max(1, Math.round(root._s))
                    readonly property int over: Math.max(2, Math.round(2 * root._s))
                    visible: !!(devCell.modelData && !devCell.modelData.groupFirst)
                    anchors.centerIn: parent
                    width: parent.width + 2 * over
                    height: Math.max(2, Math.round(2 * root._s))
                    color: AppPalette.textMuted

                    Rectangle {
                        anchors { left: parent.left; right: parent.right; bottom: parent.top }
                        height: connBar.hairline
                        color: "#000000"
                    }
                    Rectangle {
                        anchors { left: parent.left; right: parent.right; top: parent.bottom }
                        height: connBar.hairline
                        color: "#000000"
                    }
                }
            }

            Item {
                id: devBadge
                readonly property var _dev: devCell._dev
                readonly property string _sev: root.recorderSeverity(_dev)
                readonly property string _state: RecorderStatus.pillState(
                    _dev,
                    devCell.modelData ? devCell.modelData.master : null,
                    devCell.modelData ? devCell.modelData.port : -1)
                readonly property color _fill:   root.pillFillColor(_state)
                readonly property color _border: root.pillBorderColor(_state)
                readonly property bool _transducer: !!(_dev
                                                       && _dev.isSonar
                                                       && _dev.isTransducerSupport
                                                       && !_dev.isDoppler
                                                       && !_dev.isRecorder
                                                       && !_dev.isUSBL
                                                       && !_dev.isUSBLBeacon)
                readonly property string _tip: {
                    if (!_dev) return ""
                    var t = _dev.devName
                    var p = devCell.modelData ? devCell.modelData.port : -1
                    if (p >= 0) {
                        t += " · " + qsTr("Port %1").arg(p)
                    } else {
                        var lbl = devCell.modelData ? devCell.modelData.linkLabel : ""
                        if (lbl && lbl.length > 0)
                            t += " · " + lbl
                    }
                    if (RecorderStatus.imuDegraded(_dev))
                        t += " · " + qsTr("IMU fault")
                    return t
                }

                visible: !!(_dev && _dev.isBoardInited)
                width: visible ? root.controlHeight : 0
                height: root.controlHeight

                onVisibleChanged: if (!visible && devPill.opened) devPill.close()
                Connections {
                    target: root
                    function onExpandedChanged() { if (devPill.opened) devPill.close() }
                    function onStripUserScrolled() { if (devPill.opened) devPill.close() }
                }

                KCircleIconButton {
                    anchors.fill: parent
                    iconSource: root.iconForDevice(devBadge._dev)
                    iconTintColor: AppPalette.text
                    toolTipText: devBadge._tip
                    toolTipSuppressed: devPill.opened
                    fillColor:        devBadge._fill
                    fillHoverColor:   devBadge._fill
                    fillPressedColor: root.buttonPressedColor
                    borderColor:      devBadge._border
                    borderHoverColor: devBadge._border
                    borderWidth:      1

                    highlighted: root.highlightedQuickActionKey === "connections"
                    flashToken: root.highlightPulseToken
                    highlightHold: root.draggingKey === "connections"

                    onClicked: devPill.opened ? devPill.close() : devPill.open()

                    Text {
                        visible: !!(devBadge._dev && devBadge._dev.isTransducerSupport && devBadge._dev.transFreq > 0)
                        anchors.bottom: parent.bottom
                        anchors.right: parent.right
                        anchors.bottomMargin: Math.round(2 * root._s)
                        anchors.rightMargin: Math.round(4 * root._s)
                        text: (devBadge._dev && devBadge._dev.transFreq > 0) ? String(devBadge._dev.transFreq) : ""
                        color: AppPalette.text
                        font.pixelSize: Math.round(9 * root._s)
                        font.bold: true
                        style: Text.Outline
                        styleColor: "#000000B0"
                    }
                }

                Popup {
                    id: devPill
                    readonly property int pad: Math.round(2 * root._s)
                    readonly property bool _isRec: devBadge._sev !== ""
                    x: -pad
                    y: -pad
                    width: devBadge.width + 2 * pad
                    padding: pad
                    closePolicy: Popup.CloseOnEscape
                    onAboutToShow: root._showInStrip(devBadge)

                    background: KGlassPanel {
                        id: devPillGlass
                        source: root.glass ? root.glass.source : null
                        originSpace: parent ? parent.parent : null
                        origin: parent ? Qt.point(parent.x + x, parent.y + y) : Qt.point(0, 0)
                        radius: width / 2
                        borderWidth: 1
                        borderColor: devBadge._border
                    }

                    contentItem: Column {
                        spacing: Math.round(5 * root._s)

                        KCircleIconButton {
                            width: devBadge.width; height: width
                            iconSource: root.iconForDevice(devBadge._dev)
                            iconTintColor: AppPalette.text
                            toolTipSuppressed: true
                            fillColor:        devBadge._fill
                            fillHoverColor:   devBadge._fill
                            borderColor:      devBadge._border
                            borderHoverColor: devBadge._border
                            onClicked: devPill.close()

                            Text {
                                visible: !!(devBadge._dev && devBadge._dev.isTransducerSupport && devBadge._dev.transFreq > 0)
                                anchors.bottom: parent.bottom
                                anchors.right: parent.right
                                anchors.bottomMargin: Math.round(2 * root._s)
                                anchors.rightMargin: Math.round(4 * root._s)
                                text: (devBadge._dev && devBadge._dev.transFreq > 0) ? String(devBadge._dev.transFreq) : ""
                                color: AppPalette.text
                                font.pixelSize: Math.round(9 * root._s)
                                font.bold: true
                                style: Text.Outline
                                styleColor: "#000000B0"
                            }
                        }

                        Column {
                            visible: devPill._isRec
                            width: devBadge.width
                            spacing: Math.round(1 * root._s)
                            readonly property var d: devBadge._dev

                            Text {
                                width: parent.width; horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                                text: (parent.d && parent.d.recorderCurrentLogId > 0) ? "#" + parent.d.recorderCurrentLogId : "—"
                                color: AppPalette.text; font.pixelSize: Math.round(12 * root._s); font.bold: true
                            }
                            Text {
                                width: parent.width; horizontalAlignment: Text.AlignHCenter
                                text: RecorderStatus.elapsed(parent.d ? parent.d.recorderDurationSeconds : 0)
                                color: AppPalette.textSecond; font.pixelSize: Math.round(11 * root._s)
                            }
                            Text {
                                width: parent.width; horizontalAlignment: Text.AlignHCenter
                                text: RecorderStatus.fmtSizeShort(parent.d ? (parent.d.recorderRecordedSize64k || 0) * 65536 : 0)
                                color: AppPalette.textSecond; font.pixelSize: Math.round(11 * root._s)
                            }
                            Text {
                                width: parent.width; horizontalAlignment: Text.AlignHCenter
                                text: RecorderStatus.fmtSizeShort(parent.d ? (parent.d.recorderFreeSpace1m || 0) * 1000000 : 0)
                                color: AppPalette.textMuted; font.pixelSize: Math.round(11 * root._s)
                            }
                        }

                        KCircleIconButton {
                            visible: devBadge._transducer
                            width: devBadge.width; height: width
                            glyph: "700"
                            glyphPixelSize: Math.round(11 * root._s)
                            readonly property bool _active: devBadge._dev && devBadge._dev.transFreq === 700
                            fillColor:      _active ? AppPalette.accentBgStrong : devPillGlass.tint(AppPalette.card, AppPalette.glassControlAlpha)
                            fillHoverColor: _active ? AppPalette.accentBgHover : devPillGlass.tint(AppPalette.cardHover, AppPalette.glassAlpha)
                            fillPressedColor: _active ? AppPalette.accentBgPressed : devPillGlass.tint(AppPalette.bgDeep, AppPalette.glassAlpha)
                            borderColor:    _active ? AppPalette.accentBorder : AppPalette.border
                            toolTipText: qsTr("Set 700 kHz")
                            onClicked: {
                                if (devBadge._dev) devBadge._dev.transFreq = 700
                                devPill.close()
                            }
                        }

                        KCircleIconButton {
                            visible: devBadge._transducer
                            width: devBadge.width; height: width
                            glyph: "450"
                            glyphPixelSize: Math.round(11 * root._s)
                            readonly property bool _active: devBadge._dev && devBadge._dev.transFreq === 450
                            fillColor:      _active ? AppPalette.accentBgStrong : devPillGlass.tint(AppPalette.card, AppPalette.glassControlAlpha)
                            fillHoverColor: _active ? AppPalette.accentBgHover : devPillGlass.tint(AppPalette.cardHover, AppPalette.glassAlpha)
                            fillPressedColor: _active ? AppPalette.accentBgPressed : devPillGlass.tint(AppPalette.bgDeep, AppPalette.glassAlpha)
                            borderColor:    _active ? AppPalette.accentBorder : AppPalette.border
                            toolTipText: qsTr("Set 450 kHz")
                            onClicked: {
                                if (devBadge._dev) devBadge._dev.transFreq = 450
                                devPill.close()
                            }
                        }

                        KCircleIconButton {
                            width: devBadge.width; height: width
                            iconSource: "qrc:/icons/ui/settings.svg"
                            iconTintColor: AppPalette.text
                            fillColor: devPillGlass.tint(AppPalette.card, AppPalette.glassControlAlpha)
                            fillHoverColor: devPillGlass.tint(AppPalette.cardHover, AppPalette.glassAlpha)
                            borderColor: AppPalette.border
                            toolTipText: qsTr("Device settings")
                            onClicked: {
                                root.deviceTriggered(root._devIndex(devBadge._dev))
                                devPill.close()
                                root.expanded = false
                            }
                        }
                    }
                }
            }
        }
    }

    Component {
        id: qaConnectionsComp
        Row {
            spacing: 0
            height: root.controlHeight
            Repeater {
                model: root._connItems
                delegate: deviceShortcutDelegate
            }
        }
    }

    Component {
        id: qaLoggingComp
        LoggingBadge {}
    }

    Component {
        id: qaInputLockComp
        InputLockBadge {}
    }

    Component {
        id: qaSecondWindowComp
        KCircleIconButton {
            width: root.controlHeight
            height: root.controlHeight
            iconSource: "qrc:/icons/ui/external-link.svg"
            iconTintColor: AppPalette.text
            toolTipText: root.secondWindowOpen
                         ? qsTr("Close second window")
                         : qsTr("Open second window")
            fillColor:        root.secondWindowOpen ? AppPalette.accentBgStrong : root.buttonFillColor
            fillHoverColor:   root.secondWindowOpen ? AppPalette.accentBorder : root.buttonHoverColor
            fillPressedColor: root.buttonPressedColor
            borderColor:      root.secondWindowOpen ? AppPalette.accentBorder : root.buttonBorderColor
            borderHoverColor: root.secondWindowOpen ? AppPalette.accentBorder : root.buttonHoverBorderColor
            highlighted: root.highlightedQuickActionKey === "secondWindow"
            flashToken: root.highlightPulseToken
            highlightHold: root.draggingKey === "secondWindow"
            onClicked: {
                root.secondWindowToggleRequested()
                root.expanded = false
            }
        }
    }

    Component {
        id: qaPowerOffComp
        KCircleIconButton {
            width: root.controlHeight
            height: root.controlHeight
            iconSource: "qrc:/icons/ui/plug_off.svg"
            iconTintColor: AppPalette.dangerText
            toolTipText: qsTr("Power off")
            fillColor:        root.buttonFillColor
            fillHoverColor:   root.buttonHoverColor
            fillPressedColor: root.buttonPressedColor
            borderColor:      root.buttonBorderColor
            borderHoverColor: root.buttonHoverBorderColor
            highlighted: root.highlightedQuickActionKey === "powerOff"
            flashToken: root.highlightPulseToken
            highlightHold: root.draggingKey === "powerOff"
            onClicked: {
                root.powerOffTriggered()
                root.expanded = false
            }
        }
    }

    Component {
        id: qaFavoritesComp
        Rectangle {
            id: favSlotItem
            width: root.triggerButtonWidth
            height: root.controlHeight
            color: "transparent"
            radius: height / 2
            activeFocusOnTab: true
            function _grab() { favSlotItem.forceActiveFocus(); favRing.suppress() }
            Keys.onReturnPressed: root.layoutsMenuOpen = !root.layoutsMenuOpen
            Keys.onEnterPressed:  root.layoutsMenuOpen = !root.layoutsMenuOpen
            Keys.onSpacePressed:  root.layoutsMenuOpen = !root.layoutsMenuOpen
            Component.onCompleted: root._favSlot = favSlotItem
            Component.onDestruction: if (root._favSlot === favSlotItem) root._favSlot = null
            KFocusRing { id: favRing; inset: 3 }
        }
    }

    Component {
        id: qaBottomTrackComp
        Rectangle {
            id: btSlotItem
            width: root.controlHeight
            height: root.controlHeight
            color: "transparent"
            radius: height / 2
            activeFocusOnTab: true
            function _grab() { btSlotItem.forceActiveFocus(); btRing.suppress() }
            Keys.onReturnPressed: if (root.store) root.store.bottomTrackEditorOpen = !root.store.bottomTrackEditorOpen
            Keys.onEnterPressed:  if (root.store) root.store.bottomTrackEditorOpen = !root.store.bottomTrackEditorOpen
            Keys.onSpacePressed:  if (root.store) root.store.bottomTrackEditorOpen = !root.store.bottomTrackEditorOpen
            Component.onCompleted: root._btSlot = btSlotItem
            Component.onDestruction: if (root._btSlot === btSlotItem) root._btSlot = null
            KFocusRing { id: btRing; inset: 3 }
        }
    }

    Component {
        id: qaWidgetsComp
        Rectangle {
            id: widgetsSlotItem
            width: root.triggerButtonWidth
            height: root.controlHeight
            color: "transparent"
            radius: height / 2
            activeFocusOnTab: true
            function _grab() { widgetsSlotItem.forceActiveFocus(); widgetsRing.suppress() }
            Keys.onReturnPressed: root.widgetsMenuOpen = !root.widgetsMenuOpen
            Keys.onEnterPressed:  root.widgetsMenuOpen = !root.widgetsMenuOpen
            Keys.onSpacePressed:  root.widgetsMenuOpen = !root.widgetsMenuOpen
            Component.onCompleted: root._widgetsSlot = widgetsSlotItem
            Component.onDestruction: if (root._widgetsSlot === widgetsSlotItem) root._widgetsSlot = null
            KFocusRing { id: widgetsRing; inset: 3 }
        }
    }

    Component {
        id: qaConsoleComp
        KCircleIconButton {
            id: consoleBtn
            readonly property bool _open: typeof theme !== "undefined" && theme && theme.consoleVisible
            width: root.controlHeight
            height: root.controlHeight
            iconSource: "qrc:/icons/ui/terminal.svg"
            iconTintColor: AppPalette.text
            toolTipText: _open ? qsTr("Hide console") : qsTr("Console")
            fillColor:        _open ? AppPalette.accentBgStrong : root.buttonFillColor
            fillHoverColor:   _open ? AppPalette.accentBorder : root.buttonHoverColor
            fillPressedColor: root.buttonPressedColor
            borderColor:      _open ? AppPalette.accentBorder : root.buttonBorderColor
            borderHoverColor: _open ? AppPalette.accentBorder : root.buttonHoverBorderColor
            highlighted: root.highlightedQuickActionKey === "console"
            flashToken: root.highlightPulseToken
            highlightHold: root.draggingKey === "console"
            onClicked: if (typeof theme !== "undefined" && theme) theme.consoleVisible = !theme.consoleVisible

            KCloseBadge { visible: consoleBtn._open }
        }
    }

    Component {
        id: qaContactComp
        KCircleIconButton {
            id: contactBtn
            readonly property bool _armed: root.contactArmed
            width: root.controlHeight
            height: root.controlHeight
            iconSource: "qrc:/icons/ui/map-pin-plus.svg"
            iconTintColor: AppPalette.text
            enabled: _armed || root.contactAvailable
            toolTipText: _armed ? qsTr("Cancel contact") : qsTr("Set contact")
            fillColor:        _armed ? AppPalette.accentBgStrong : root.buttonFillColor
            fillHoverColor:   _armed ? AppPalette.accentBorder : root.buttonHoverColor
            fillPressedColor: root.buttonPressedColor
            borderColor:      _armed ? AppPalette.accentBorder : root.buttonBorderColor
            borderHoverColor: _armed ? AppPalette.accentBorder : root.buttonHoverBorderColor
            highlighted: root.highlightedQuickActionKey === "contact"
            flashToken: root.highlightPulseToken
            highlightHold: root.draggingKey === "contact"
            onClicked: if (typeof core !== "undefined" && core) core.setContactPlacementArmed(!core.contactPlacementArmed)

            KCloseBadge { visible: contactBtn._armed }
        }
    }

    Component {
        id: qaMissionComp
        KCircleIconButton {
            width: root.controlHeight
            height: root.controlHeight
            iconSource: "qrc:/icons/ui/map_route.svg"
            iconTintColor: AppPalette.text
            toolTipText: qsTr("Mission planner")
            fillColor:        root.buttonFillColor
            fillHoverColor:   root.buttonHoverColor
            fillPressedColor: root.buttonPressedColor
            borderColor:      root.buttonBorderColor
            borderHoverColor: root.buttonHoverBorderColor
            highlighted: root.highlightedQuickActionKey === "mission"
            flashToken: root.highlightPulseToken
            highlightHold: root.draggingKey === "mission"
            onClicked: if (typeof core !== "undefined" && core) core.setMissionEditorActive(true)
        }
    }

    Component {
        id: qaAutopilotComp
        KCircleIconButton {
            id: autopilotBtn
            readonly property bool _open: root.store && root.store.autopilotPopupOpen
            readonly property bool _online: (typeof deviceManagerWrapper !== "undefined" && deviceManagerWrapper) ? deviceManagerWrapper.autopilotOnline : false
            width: root.controlHeight
            height: root.controlHeight
            iconSource: "qrc:/icons/ui/speedboat.svg"
            iconTintColor: _online ? AppPalette.missionRally : AppPalette.text
            toolTipText: _open ? qsTr("Close autopilot") : qsTr("Autopilot")
            fillColor:        _open ? AppPalette.accentBgStrong : root.buttonFillColor
            fillHoverColor:   _open ? AppPalette.accentBorder : root.buttonHoverColor
            fillPressedColor: root.buttonPressedColor
            borderColor:      _open ? AppPalette.accentBorder : root.buttonBorderColor
            borderHoverColor: _open ? AppPalette.accentBorder : root.buttonHoverBorderColor
            highlighted: root.highlightedQuickActionKey === "autopilot"
            flashToken: root.highlightPulseToken
            highlightHold: root.draggingKey === "autopilot"
            onClicked: if (root.store) root.store.autopilotPopupOpen = !root.store.autopilotPopupOpen

            KCloseBadge { visible: autopilotBtn._open }
        }
    }

    Component {
        id: qaProfilesComp
        KCircleIconButton {
            id: profilesBtn
            readonly property bool _open: root.store && root.store.profilesPopupOpen
            width: root.controlHeight
            height: root.controlHeight
            iconSource: "qrc:/icons/ui/file_settings.svg"
            iconTintColor: AppPalette.text
            toolTipText: _open ? qsTr("Close profiles") : qsTr("Settings profiles")
            fillColor:        _open ? AppPalette.accentBgStrong : root.buttonFillColor
            fillHoverColor:   _open ? AppPalette.accentBorder : root.buttonHoverColor
            fillPressedColor: root.buttonPressedColor
            borderColor:      _open ? AppPalette.accentBorder : root.buttonBorderColor
            borderHoverColor: _open ? AppPalette.accentBorder : root.buttonHoverBorderColor
            highlighted: root.highlightedQuickActionKey === "profiles"
            flashToken: root.highlightPulseToken
            highlightHold: root.draggingKey === "profiles"
            onClicked: if (root.store) root.store.profilesPopupOpen = !root.store.profilesPopupOpen

            KCloseBadge { visible: profilesBtn._open }
        }
    }

    Component {
        id: qaNodesComp
        KCircleIconButton {
            id: nodesBtn
            readonly property bool _open: root.store && root.store.nodesConfiguratorOpen
            width: root.controlHeight
            height: root.controlHeight
            iconSource: "qrc:/icons/ui/device-usbl.svg"
            iconTintColor: AppPalette.text
            toolTipText: _open ? qsTr("Close Nodes-Configurator") : qsTr("Nodes-Configurator")
            fillColor:        _open ? AppPalette.accentBgStrong : root.buttonFillColor
            fillHoverColor:   _open ? AppPalette.accentBorder : root.buttonHoverColor
            fillPressedColor: root.buttonPressedColor
            borderColor:      _open ? AppPalette.accentBorder : root.buttonBorderColor
            borderHoverColor: _open ? AppPalette.accentBorder : root.buttonHoverBorderColor
            highlighted: root.highlightedQuickActionKey === "nodes"
            flashToken: root.highlightPulseToken
            highlightHold: root.draggingKey === "nodes"
            onClicked: if (root.store) root.store.nodesConfiguratorOpen = !root.store.nodesConfiguratorOpen

            KCloseBadge { visible: nodesBtn._open }
            Rectangle {
                visible: root.nodesRunning
                anchors.top: parent.top
                anchors.right: parent.right
                width: Math.round(9 * AppPalette.scale); height: width; radius: width / 2
                color: AppPalette.linkOkBorder
                border.width: 1
                border.color: AppPalette.bg
            }
        }
    }

    Component {
        id: qaTutorialComp
        KCircleIconButton {
            width: root.controlHeight
            height: root.controlHeight
            iconSource: "qrc:/icons/ui/question-mark.svg"
            iconTintColor: AppPalette.text
            toolTipText: qsTr("Tutorial")
            fillColor:        root.buttonFillColor
            fillHoverColor:   root.buttonHoverColor
            fillPressedColor: root.buttonPressedColor
            borderColor:      root.buttonBorderColor
            borderHoverColor: root.buttonHoverBorderColor
            highlighted: root.highlightedQuickActionKey === "tutorial"
            flashToken: root.highlightPulseToken
            highlightHold: root.draggingKey === "tutorial"
            onClicked: if (typeof tutorial !== "undefined" && tutorial) tutorial.start("overview")
        }
    }

    Connections {
        target: core
        function onActiveTransientUiChanged(who) {
            if (who !== root && root.showToggleButton) {
                root.expanded = false
                root.layoutsMenuOpen = false
            }
        }
    }

    // "K" — opens app settings.
    KCircleIconButton {
        id: toggleButton
        anchors.left: parent.left
        anchors.leftMargin: root.panelPaddingX  // equal top/left inset: matches the centered y-offset (== panelPaddingX)
        visible: root.showToggleButton
        // Icon-sized (matches the row's icon buttons), vertically centered in the panel band.
        width: visible ? root.toggleButtonSize : 0
        height: visible ? root.toggleButtonSize : 0
        y: Math.round((root.panelHeight - height) / 2)
        iconSource: "qrc:/icons/app/kogger_app.png"
        iconTintColor: AppPalette.brandK
        iconPixelSize: Math.round(root.toggleButtonSize * 0.7)
        fillColor: root.buttonFillColor
        fillHoverColor: root.buttonHoverColor
        fillPressedColor: root.buttonPressedColor
        borderColor: root.buttonBorderColor
        borderHoverColor: root.buttonHoverBorderColor
        toolTipText: qsTr("Open settings")

        KTutorialAnchor { key: "hotActions.settings" }

        onClicked: {
            if (!root.showToggleButton)
                return
            if (typeof core !== "undefined" && core) core.requestDismissTransientUi()
            root.settingsTriggered()
        }
    }

    KCircleIconButton {
        id: expandButton
        anchors.left: toggleButton.right
        anchors.leftMargin: Math.round(8 * root._s)
        y: toggleButton.y
        z: 2   // above the panel background so it sits inside the wrap when expanded
        visible: root.showToggleButton
        width: visible ? root.toggleButtonSize : 0
        height: visible ? root.toggleButtonSize : 0
        iconSource: "qrc:/icons/ui/chevron-right.svg"
        iconTintColor: AppPalette.text
        iconPixelSize: Math.round(root.toggleButtonSize * 0.55)
        iconRotation: root.expanded ? 0 : 90   // collapsed → down, expanded → toward the menu (right)
        fillColor: root.buttonFillColor
        fillHoverColor: root.buttonHoverColor
        fillPressedColor: root.buttonPressedColor
        borderColor: root.buttonBorderColor
        borderHoverColor: root.buttonHoverBorderColor
        toolTipText: root.expanded ? qsTr("Collapse hotkeys") : qsTr("Open hotkeys")

        KTutorialAnchor { key: "hotActions.expand" }

        onClicked: {
            if (!root.showToggleButton)
                return
            if (root.expanded) {
                root.expanded = false
            } else {
                if (typeof core !== "undefined" && core) core.setActiveTransientUi(root)
                root.expanded = true
            }
        }
    }

    MouseArea {
        id: panelInputBlocker
        anchors.fill: parent
        z: 99
        visible: root.inputLocked
        enabled: visible
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        preventStealing: true
        propagateComposedEvents: false
        onPressed:       function(mouse) { mouse.accepted = true }
        onReleased:      function(mouse) { mouse.accepted = true }
        onClicked:       function(mouse) { mouse.accepted = true }
        onDoubleClicked: function(mouse) { mouse.accepted = true }
        onPressAndHold:  function(mouse) { mouse.accepted = true }
        onWheel:         function(wheel) { wheel.accepted = true }
    }

    InputLockBadge {
        id: lockedBadge
        x: collapsedDeviceRow.x
        y: collapsedDeviceRow.y
        z: 100
        visible: root.inputLocked
    }

    Item {
        id: inputDeviceBadge
        anchors.left: parent.left
        anchors.top: toggleButton.bottom
        anchors.topMargin: root.inputDeviceStackSpacing
        visible: root.inputDeviceBadgeVisible
        implicitWidth: Math.max(Math.round(76 * root._s),
                                inputDeviceText.implicitWidth + Math.round(34 * root._s))
        implicitHeight: Math.round(26 * root._s)
        width: implicitWidth
        height: implicitHeight

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: root.buttonFillColor
            border.width: 1
            border.color: root.inputDeviceColor
            opacity: 0.96
        }

        Rectangle {
            id: inputDeviceDot
            anchors.left: parent.left
            anchors.leftMargin: Math.round(12 * root._s)
            anchors.verticalCenter: parent.verticalCenter
            width: Math.round(8 * root._s)
            height: width
            radius: width / 2
            color: root.inputDeviceColor
        }

        Text {
            id: inputDeviceText
            anchors.left: inputDeviceDot.right
            anchors.leftMargin: Math.round(8 * root._s)
            anchors.verticalCenter: parent.verticalCenter
            text: root.inputDeviceLabel
            color: AppPalette.text
            font.pixelSize: Math.round(12 * root._s)
            font.bold: true
        }
    }

    Row {
        id: collapsedDeviceRow
        anchors.left: parent.left
        anchors.leftMargin: root.panelPaddingX + 2 * root.toggleButtonSize + 2 * Math.round(8 * root._s)
        anchors.verticalCenter: toggleButton.verticalCenter
        spacing: root.quickActionSpacing
        visible: root.showToggleButton && !root.expanded
                 && (root.connectionStatusToolVisible || root._loggingBadgeVisibleCollapsed || root.inputLocked)
        opacity: visible ? 1 : 0

        Behavior on opacity {
            NumberAnimation { duration: 170; easing.type: Easing.OutCubic }
        }

        Item {
            width: visible ? root.controlHeight : 0
            height: root.controlHeight
            visible: root.inputLocked
        }

        Repeater {
            model: root.store ? root.store.quickActionOrderModel : 0
            delegate: Loader {
                required property string key
                height: root.controlHeight
                visible: key === "connections" ? (root.connectionStatusToolVisible && root._hasConnectedDevice)
                       : key === "logging"     ? root._loggingBadgeVisibleCollapsed
                       : false
                active: visible
                sourceComponent: key === "connections" ? qaConnectionsComp
                               : key === "logging"      ? qaLoggingComp
                               : null
            }
        }
    }

    Rectangle {
        id: panel
        anchors.left: parent.left
        anchors.leftMargin: panelOffsetX
        anchors.top: parent.top
        width: root.expanded ? Math.min(root.maxExpandedWidth,
                                        2 * root.panelPaddingX + root._arrowSlotW + topRow.implicitWidth)
                             : 0
        height: root.panelHeight
        radius: height / 2
        clip: true
        color: root.hotkeysLayerColor
        border.width: 0
        opacity: root.expanded ? 1 : 0

        KTutorialAnchor { key: "hotActions.strip" }

        Behavior on width {
            NumberAnimation {
                duration: root._bgAdjustMs
                easing.type: Easing.OutCubic
            }
        }

        Behavior on opacity {
            NumberAnimation {
                duration: 170
                easing.type: Easing.OutCubic
            }
        }

        MouseArea {
            anchors.fill: parent
            enabled: root.expanded
            acceptedButtons: Qt.AllButtons
            hoverEnabled: false
            onPressed: function(mouse) {
                if (typeof core !== "undefined" && core) core.setActiveTransientUi(root)
                mouse.accepted = true
            }
            onWheel: function(wheel) {
                root._wheelStrip(wheel)
                wheel.accepted = true
            }
        }

        Flickable {
            id: strip
            x: root.panelPaddingX + root._arrowSlotW - root._stripInset
            y: 0
            width: Math.min(topRow.implicitWidth, root._stripMaxW) + 2 * root._stripInset
            height: root.panelHeight
            contentWidth: topRow.implicitWidth + 2 * root._stripInset
            contentHeight: root.panelHeight
            interactive: contentWidth > width + 0.5
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            enabled: root.expanded
            onMovementStarted: {
                stripScrollAnim.stop()
                root._userScrollsStrip()
            }
            onContentWidthChanged: root._reclampStrip()
            onWidthChanged: root._reclampStrip()
            layer.enabled: strip.interactive && panel.opacity > 0.01
            layer.effect: OpacityMask {
                maskSource: ShaderEffectSource {
                    hideSource: true
                    sourceItem: Rectangle {
                        width: strip.width
                        height: strip.height
                        radius: strip.height / 2
                    }
                }
            }

            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: function(event) { root._wheelStrip(event) }
            }

            Row {
                id: topRow
                x: root._stripInset
                y: root.panelPaddingX
                spacing: root.quickActionSpacing

                move: Transition {
                    SequentialAnimation {
                        PauseAnimation { duration: root._bgAdjustMs }
                        NumberAnimation { properties: "x"; duration: 200; easing.type: Easing.OutCubic }
                    }
                }

                Repeater {
                    model: root.store ? root.store.quickActionOrderModel : 0
                    delegate: Loader {
                        required property string key
                        height: root.controlHeight
                        visible: key === "connections" ? ((root.connectionStatusToolVisible || root._revealActiveKey === "connections") && (root._hasConnectedDevice || root.layoutEditing))
                               : key === "logging"     ? root._loggingBadgeVisibleExpanded
                               : key === "layouts"   ? root.hasFavoriteLayouts
                               : key === "bottomTrack" ? root.showBtEdit
                               : key === "contact"     ? root.showContact
                               : key === "mission"     ? root.showMission
                               : key === "autopilot"   ? root.showAutopilot
                               : key === "widgets"     ? root.showWidgets
                               : key === "console"      ? root.showConsole
                               : key === "profiles"     ? root.showProfiles
                               : key === "nodes"        ? root.showNodes
                               : key === "inputLock"    ? root._showInputLock
                               : key === "secondWindow" ? root._showSecondWindow
                               : key === "powerOff"     ? root._showPowerOff
                               : key === "tutorial"     ? root.showTutorial
                               : false
                        active: visible
                        sourceComponent: key === "connections" ? qaConnectionsComp
                                       : key === "logging"      ? qaLoggingComp
                                       : key === "layouts"    ? qaFavoritesComp
                                       : key === "bottomTrack"  ? qaBottomTrackComp
                                       : key === "contact"      ? qaContactComp
                                       : key === "mission"      ? qaMissionComp
                                       : key === "autopilot"    ? qaAutopilotComp
                                       : key === "widgets"      ? qaWidgetsComp
                                       : key === "console"      ? qaConsoleComp
                                       : key === "profiles"     ? qaProfilesComp
                                       : key === "nodes"        ? qaNodesComp
                                       : key === "inputLock"    ? qaInputLockComp
                                       : key === "secondWindow" ? qaSecondWindowComp
                                       : key === "powerOff"     ? qaPowerOffComp
                                       : key === "tutorial"     ? qaTutorialComp
                                       : null
                    }
                }

            }
        }
    }

    Item {
        id: comboViewport
        x: panel.x + strip.x - root._comboPad
        y: 0
        width: root._stripLiveW + 2 * root._comboPad
        height: root.height
        z: panel.z + 1
        clip: true
        layer.enabled: strip.interactive && panel.opacity > 0.01
                       && !layoutsCombo.dropped && !widgetsCombo.dropped
        layer.effect: OpacityMask {
            maskSource: ShaderEffectSource {
                hideSource: true
                sourceItem: Item {
                    width: comboViewport.width
                    height: comboViewport.height
                    Rectangle {
                        x: root._comboPad
                        width: root._stripLiveW
                        height: root.panelHeight
                        radius: root.panelHeight / 2
                    }
                }
            }
        }

        Item {
            id: layoutsCombo
            readonly property int comboW: root.triggerButtonWidth
            readonly property int gap: Math.round(6 * root._s)
            readonly property int sidePad: root._comboPad
            readonly property int dropBodyH: root.favoriteListViewportHeight
                                             + root.controlHeight + Math.round(22 * root._s)
            readonly property bool dropped: root.layoutsMenuOpen
                                            || backing.height > root.controlHeight + layoutsCombo.sidePad * 2 + 1
            visible: root.hasFavoriteLayouts && panel.opacity > 0.01
            opacity: panel.opacity         // fade in/out together with the pill
            x: topRow.x + (root._favSlot && root._favSlot.parent ? root._favSlot.parent.x : 0) - strip.contentX
            y: panel.y + strip.y + topRow.y + (root._favSlot && root._favSlot.parent ? root._favSlot.parent.y : 0) - layoutsCombo.sidePad
            width: comboW + layoutsCombo.sidePad * 2
            height: backing.height

            Rectangle {
                id: backing
                width: parent.width
                y: 0
                height: layoutsCombo.sidePad + root.controlHeight
                        + (root.layoutsMenuOpen ? layoutsCombo.gap + layoutsCombo.dropBodyH : layoutsCombo.sidePad)
                radius: btEditCombo.width / 2   // не больше скругления задника bottom-track
                color: layoutsCombo.dropped ? root.hotkeysLayerColor : "transparent"
                border.width: layoutsCombo.dropped ? 1 : 0
                border.color: AppPalette.border
                clip: true

                Behavior on height {
                    NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.AllButtons
                    onPressed: function(mouse) { mouse.accepted = true }
                    onClicked: function(mouse) { mouse.accepted = true }
                    onWheel: function(wheel) {
                        if (wheel.y < layoutsCombo.sidePad + root.controlHeight)
                            root._wheelStrip(wheel)
                        wheel.accepted = true
                    }
                }

                Loader {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.topMargin: layoutsCombo.sidePad + root.controlHeight + layoutsCombo.gap   // below the head
                    sourceComponent: layoutsPopupContentComponent
                }
            }

            LayoutsTriggerButton {
                id: layoutsTrigger
                anchors.top: parent.top
                anchors.topMargin: layoutsCombo.sidePad
                anchors.horizontalCenter: parent.horizontalCenter
                width: layoutsCombo.comboW
                height: root.controlHeight
                open: root.layoutsMenuOpen
                dropped: layoutsCombo.dropped
                highlighted: root.highlightedQuickActionKey === "layouts"
                flashToken: root.highlightPulseToken
                highlightHold: root.draggingKey === "layouts"
                onClicked: {
                    if (root._favSlot && root._favSlot._grab) root._favSlot._grab()
                    root.layoutsMenuOpen = !root.layoutsMenuOpen
                }
            }
        }

        Item {
            id: btEditCombo
            readonly property int sidePad: root._comboPad
            visible: root.showBtEdit && panel.opacity > 0.01
            opacity: panel.opacity
            x: topRow.x + (root._btSlot && root._btSlot.parent ? root._btSlot.parent.x : 0) - strip.contentX
            y: panel.y + strip.y + topRow.y + (root._btSlot && root._btSlot.parent ? root._btSlot.parent.y : 0) - btEditCombo.sidePad
            width: root.controlHeight + btEditCombo.sidePad * 2
            height: root.controlHeight + btEditCombo.sidePad * 2

            KCircleIconButton {
                id: btEditTrigger
                anchors.centerIn: parent
                width: root.controlHeight
                height: root.controlHeight
                activeFocusOnTab: false
                readonly property bool _open: root.store && root.store.bottomTrackEditorOpen
                readonly property bool _accent: root.btTool !== 0 || _open
                iconSource: "qrc:/icons/ui/pencil.svg"
                iconTintColor: AppPalette.text
                toolTipText: _open ? qsTr("Close bottom track editing")
                                   : qsTr("Bottom track editing")
                fillColor:        _accent ? AppPalette.accentBgStrong : root.buttonFillColor
                fillHoverColor:   _accent ? AppPalette.accentBorder : root.buttonHoverColor
                fillPressedColor: root.buttonPressedColor
                borderColor:      _accent ? AppPalette.accentBorder : root.buttonBorderColor
                borderHoverColor: _accent ? AppPalette.accentBorder : root.buttonHoverBorderColor
                highlighted: root.highlightedQuickActionKey === "bottomTrack"
                flashToken: root.highlightPulseToken
                highlightHold: root.draggingKey === "bottomTrack"
                onClicked: {
                    if (root._btSlot && root._btSlot._grab) root._btSlot._grab()
                    if (!root.store) return
                    root.store.bottomTrackEditorOpen = !root.store.bottomTrackEditorOpen   // keep the menu open
                }

                KCloseBadge { visible: btEditTrigger._open }
            }
        }

        Item {
            id: widgetsCombo
            readonly property int comboW: root.triggerButtonWidth
            readonly property int gap: Math.round(6 * root._s)
            readonly property int sidePad: root._comboPad
            readonly property int _listContentH: root.widgetCardCount * root.favoriteItemHeight
                + Math.max(0, root.widgetCardCount - 1) * root.favoriteItemSpacing
            readonly property int _bodyContentH: Math.min(root.favoriteListMaxHeight, _listContentH)
            readonly property int dropBodyH: (widgetsBodyLoader.item ? widgetsBodyLoader.item.implicitHeight
                                                                      : _bodyContentH + root.controlHeight)
                                             + Math.round(14 * root._s)
            readonly property bool dropped: root.widgetsMenuOpen
                                            || widgetsBacking.height > root.controlHeight + widgetsCombo.sidePad * 2 + 1
            visible: root.showWidgets && panel.opacity > 0.01
            opacity: panel.opacity
            x: topRow.x + (root._widgetsSlot && root._widgetsSlot.parent ? root._widgetsSlot.parent.x : 0) - strip.contentX
            y: panel.y + strip.y + topRow.y + (root._widgetsSlot && root._widgetsSlot.parent ? root._widgetsSlot.parent.y : 0) - widgetsCombo.sidePad
            width: comboW + widgetsCombo.sidePad * 2
            height: widgetsBacking.height

            Rectangle {
                id: widgetsBacking
                width: parent.width
                y: 0
                height: widgetsCombo.sidePad + root.controlHeight
                        + (root.widgetsMenuOpen ? widgetsCombo.gap + widgetsCombo.dropBodyH : widgetsCombo.sidePad)
                radius: btEditCombo.width / 2
                color: widgetsCombo.dropped ? root.hotkeysLayerColor : "transparent"
                border.width: widgetsCombo.dropped ? 1 : 0
                border.color: AppPalette.border
                clip: true

                Behavior on height {
                    NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.AllButtons
                    onPressed: function(mouse) { mouse.accepted = true }
                    onClicked: function(mouse) { mouse.accepted = true }
                    onWheel: function(wheel) {
                        if (wheel.y < widgetsCombo.sidePad + root.controlHeight)
                            root._wheelStrip(wheel)
                        wheel.accepted = true
                    }
                }

                Loader {
                    id: widgetsBodyLoader
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.topMargin: widgetsCombo.sidePad + root.controlHeight + widgetsCombo.gap
                    sourceComponent: widgetsPopupContentComponent
                }
            }

            WidgetsTriggerButton {
                id: widgetsTrigger
                anchors.top: parent.top
                anchors.topMargin: widgetsCombo.sidePad
                anchors.horizontalCenter: parent.horizontalCenter
                width: widgetsCombo.comboW
                height: root.controlHeight
                open: root.widgetsMenuOpen
                dropped: widgetsCombo.dropped
                highlighted: root.highlightedQuickActionKey === "widgets"
                flashToken: root.highlightPulseToken
                highlightHold: root.draggingKey === "widgets"
                onClicked: {
                    if (root._widgetsSlot && root._widgetsSlot._grab) root._widgetsSlot._grab()
                    root.widgetsMenuOpen = !root.widgetsMenuOpen
                }
            }
        }
    }

    Item {
        id: stripEdges
        x: panel.x + strip.x
        y: panel.y + strip.y
        width: root._stripLiveW
        height: strip.height
        z: panel.z + 2
        opacity: panel.opacity
        visible: strip.interactive && opacity > 0.01
        layer.enabled: visible
        layer.effect: OpacityMask {
            maskSource: ShaderEffectSource {
                hideSource: true
                sourceItem: Rectangle {
                    width: stripEdges.width
                    height: stripEdges.height
                    radius: stripEdges.height / 2
                }
            }
        }

        StripEdge {
            anchors.left: parent.left
            forward: false
            active: root.expanded && root._stripCanBack
        }

        StripEdge {
            anchors.right: parent.right
            forward: true
            active: root.expanded && root._stripCanForward
        }
    }

    MouseArea {
        anchors.fill: panel
        z: panel.z + 2
        visible: !root.showToggleButton && panel.opacity > 0.01
        enabled: visible
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        cursorShape: Qt.ArrowCursor
        preventStealing: true
        onPressed: function(mouse) { mouse.accepted = true }
        onReleased: function(mouse) { mouse.accepted = true }
        onClicked: function(mouse) { mouse.accepted = true }
        onDoubleClicked: function(mouse) { mouse.accepted = true }
        onWheel: function(wheel) { wheel.accepted = true }
    }

}

