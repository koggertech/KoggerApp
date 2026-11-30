import QtQuick 2.15
import kqml_types 1.0

Column {
    id: page

    required property var store

    width: parent ? parent.width : implicitWidth
    spacing: Tokens.spaceMd

    Component.onDestruction: if (store) store.quickActionDraggingKey = ""

    readonly property int rowH: Math.round(38 * AppPalette.scale)   // == KSwitch.rowHeight: aligns burger/switch/highlight
    readonly property int handleW: Math.round(28 * AppPalette.scale)

    function _label(key) {
        return key === "connections" ? qsTr("Connected devices")
             : key === "logging"     ? qsTr("Logging")
             : key === "layouts"   ? qsTr("Layouts")
             : key === "bottomTrack" ? qsTr("Bottom track editing")
             : key === "contact"     ? qsTr("Contact")
             : key === "mission"     ? qsTr("Mission planner")
             : key === "autopilot"   ? qsTr("Autopilot")
             : key === "widgets"     ? qsTr("Widget panels")
             : key === "console"     ? qsTr("Console")
             : key === "profiles"    ? qsTr("Profiles")
             : key === "nodes"       ? qsTr("Nodes-Configurator")
             : key === "inputLock"   ? qsTr("Lock input")
             : key === "secondWindow" ? qsTr("Second window")
             : key === "powerOff"    ? qsTr("Power off")
             : key === "tutorial"    ? qsTr("Tutorial")
             : key
    }
    function _checked(key) {
        if (!store) return false
        return key === "connections" ? store.quickActionConnectionStatusEnabled
             : key === "logging"     ? store.quickActionLoggingEnabled
             : key === "layouts"   ? store.quickActionLayoutsEnabled
             : key === "bottomTrack" ? store.quickActionBottomTrackEnabled
             : key === "contact"     ? store.quickActionContactEnabled
             : key === "mission"     ? store.quickActionMissionEnabled
             : key === "autopilot"   ? store.quickActionAutopilotEnabled
             : key === "widgets"     ? store.quickActionWidgetsEnabled
             : key === "console"     ? store.quickActionConsoleEnabled
             : key === "profiles"    ? store.quickActionProfilesEnabled
             : key === "nodes"       ? store.quickActionNodesEnabled
             : key === "inputLock"   ? store.quickActionInputLockEnabled
             : key === "secondWindow" ? store.quickActionSecondWindowEnabled
             : key === "powerOff"    ? store.quickActionPowerOffEnabled
             : key === "tutorial"    ? store.quickActionTutorialEnabled
             : false
    }
    function _toggle(key, v) {
        if (!store) return
        if (key === "connections") {
            store.quickActionConnectionStatusEnabled = v
            store.requestHotkeysReveal("connections")
        } else if (key === "logging") {
            store.quickActionLoggingEnabled = v
            store.requestHotkeysReveal("logging")
        } else if (key === "layouts") {
            store.quickActionLayoutsEnabled = v
            if (store.layouts && store.layouts.length > 0)
                store.requestHotkeysReveal("layouts")
        } else if (key === "bottomTrack") {
            store.quickActionBottomTrackEnabled = v
            store.requestHotkeysReveal("bottomTrack")
        } else if (key === "contact") {
            store.quickActionContactEnabled = v
            store.requestHotkeysReveal("contact")
        } else if (key === "mission") {
            store.quickActionMissionEnabled = v
            store.requestHotkeysReveal("mission")
        } else if (key === "autopilot") {
            store.quickActionAutopilotEnabled = v
            store.requestHotkeysReveal("autopilot")
        } else if (key === "widgets") {
            store.quickActionWidgetsEnabled = v
            store.requestHotkeysReveal("widgets")
        } else if (key === "console") {
            store.quickActionConsoleEnabled = v
            store.requestHotkeysReveal("console")
        } else if (key === "profiles") {
            store.quickActionProfilesEnabled = v
            store.requestHotkeysReveal("profiles")
        } else if (key === "nodes") {
            store.quickActionNodesEnabled = v
            store.requestHotkeysReveal("nodes")
        } else if (key === "inputLock") {
            store.quickActionInputLockEnabled = v
            store.requestHotkeysReveal("inputLock")
        } else if (key === "secondWindow") {
            store.quickActionSecondWindowEnabled = v
            store.requestHotkeysReveal("secondWindow")
        } else if (key === "powerOff") {
            store.quickActionPowerOffEnabled = v
            store.requestHotkeysReveal("powerOff")
        } else if (key === "tutorial") {
            store.quickActionTutorialEnabled = v
            store.requestHotkeysReveal("tutorial")
        }
    }

    Text {
        width: parent.width
        text: qsTr("Toggle which items appear and drag to reorder them.")
        color: AppPalette.textMuted
        font.pixelSize: Tokens.fontSm
        wrapMode: Text.WordWrap
        bottomPadding: Tokens.spaceXs
    }

    // Dragged row reparents into dragLayer (no positioner) to float above the list.
    Item {
        id: dragLayer
        readonly property int rowCount: page.store ? page.store.quickActionOrderModel.count : 0
        width: parent.width
        height: rowCount * page.rowH + Math.max(0, rowCount - 1) * list.spacing

        ListView {
            id: list
            anchors.fill: parent
            interactive: false
            spacing: Tokens.spaceMd
            model: page.store ? page.store.quickActionOrderModel : 0
            cacheBuffer: 10000

            moveDisplaced: Transition { NumberAnimation { properties: "y"; duration: 160; easing.type: Easing.OutCubic } }

            delegate: DropArea {
                id: dropArea
                required property string key
                required property int index
                width: list.width
                height: page.rowH
                property int visualIndex: index

                onEntered: function(drag) {
                    var from = drag.source.visualIndex
                    if (from !== dropArea.visualIndex && page.store)
                        page.store.moveQuickAction(from, dropArea.visualIndex)
                }

                Rectangle {
                    id: rowContent
                    width: dropArea.width
                    height: page.rowH
                    radius: Tokens.radiusLg
                    color: dragArea.drag.active ? AppPalette.cardHover : AppPalette.card
                    border.width: dragArea.drag.active ? 1 : 0
                    border.color: AppPalette.border
                    property int visualIndex: dropArea.visualIndex

                    readonly property bool dragActive: dragArea.drag.active
                    onDragActiveChanged: if (page.store) page.store.quickActionDraggingKey = dragActive ? key : ""

                    readonly property bool _hovered: dragArea.containsMouse || rowSwitch.hovered
                    scale: dragActive ? 1.0
                           : ((rowSwitch.pressed || dragArea.pressed) ? Anim.dipScale(width)
                              : (_hovered ? Anim.liftScale(width) : 1.0))

                    Behavior on scale { NumberAnimation { duration: Anim.controlMs; easing.type: Anim.controlEasing } }

                    Drag.active: dragArea.drag.active
                    Drag.source: rowContent
                    Drag.hotSpot.x: width / 2
                    Drag.hotSpot.y: height / 2

                    states: State {
                        when: dragArea.drag.active
                        ParentChange { target: rowContent; parent: dragLayer }
                    }

                    Row {
                        anchors.fill: parent
                        spacing: Tokens.spaceSm

                        Item {
                            width: page.handleW
                            height: parent.height
                            Column {
                                anchors.centerIn: parent
                                spacing: Math.round(3 * AppPalette.scale)
                                Repeater {
                                    model: 3
                                    Rectangle {
                                        width: Math.round(14 * AppPalette.scale)
                                        height: Math.max(2, Math.round(2 * AppPalette.scale))
                                        radius: height / 2
                                        color: dragArea.drag.active ? AppPalette.accentBar : AppPalette.textMuted
                                        Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
                                    }
                                }
                            }
                            MouseArea {
                                id: dragArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.SizeVerCursor
                                drag.target: rowContent
                                drag.axis: Drag.YAxis
                                onReleased: if (page.store) page.store.persistQuickActionOrder()
                            }
                        }

                        KSwitch {
                            id: rowSwitch
                            width: parent.width - page.handleW - parent.spacing
                            text: page._label(key)
                            backgroundColor: "transparent"   // row card provides the fill
                            checked: page._checked(key)
                            onToggled: page._toggle(key, checked)
                        }
                    }
                }
            }
        }
    }
}
