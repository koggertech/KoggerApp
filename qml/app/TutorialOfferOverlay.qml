import QtQuick 2.15
import kqml_types 1.0

Item {
    id: root

    property string scenarioId: "overview"
    property bool active: false
    readonly property bool _fileOpening: (typeof core !== "undefined" && core) ? core.isFileOpening : false
    readonly property bool _scenarioLoaded: (typeof tutorial !== "undefined" && tutorial)
                                            ? tutorial.scenarios.some(function (s) { return s.id === root.scenarioId })
                                            : false

    function open() {
        if (_scenarioLoaded)
            active = true
    }

    function dismiss() {
        active = false
    }

    function startTour() {
        if (_fileOpening)
            return
        active = false
        if (typeof tutorial !== "undefined" && tutorial)
            tutorial.start(root.scenarioId)
    }

    anchors.fill: parent
    z: ZOrder.tutorialOffer
    visible: opacity > 0.01
    enabled: active
    opacity: active ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: Anim.popupMs; easing.type: Easing.OutCubic } }

    Rectangle {
        anchors.fill: parent
        color: "#000000B0"

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onWheel: function(wheel) { wheel.accepted = true }
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(Math.round(440 * AppPalette.scale), parent.width - Math.round(40 * AppPalette.scale))
        height: offerCol.implicitHeight + 2 * Tokens.spaceXl
        radius: Tokens.radiusLg
        color: AppPalette.card
        border.width: 1
        border.color: AppPalette.border

        Column {
            id: offerCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Tokens.spaceXl
            spacing: Tokens.spaceLg

            Text {
                width: parent.width
                text: qsTr("Take a quick tour?")
                color: AppPalette.text
                font.pixelSize: Tokens.fontXl
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            Text {
                width: parent.width
                text: qsTr("A couple of minutes on the main screen: the echogram, the 3D map, connecting a device and opening a file.")
                color: AppPalette.textSecond
                font.pixelSize: Tokens.fontMd
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            Row {
                id: offerButtons
                width: parent.width
                spacing: Tokens.spaceMd

                readonly property real _buttonW: (width - spacing) / 2

                KButton {
                    width: offerButtons._buttonW
                    text: qsTr("Not now")
                    onClicked: root.dismiss()
                }

                KButton {
                    width: offerButtons._buttonW
                    text: qsTr("Start")
                    accent: true
                    enabled: !root._fileOpening
                    onClicked: root.startTour()
                }
            }

            Text {
                width: parent.width
                text: qsTr("You can start it any time from the quick actions or with the \"?\" button in the settings.")
                color: AppPalette.textMuted
                font.pixelSize: Tokens.fontSm
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }
        }
    }
}
