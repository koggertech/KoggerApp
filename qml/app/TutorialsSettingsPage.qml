import QtQuick
import kqml_types 1.0

Column {
    id: page

    required property var store

    readonly property var controller: (typeof tutorial !== "undefined" && tutorial) ? tutorial : null
    readonly property bool developerMode: !!(page.store && page.store.developerMode)
    readonly property var visibleScenarios: page.controller
                                            ? page.controller.scenarios.filter(function (s) { return !s.devOnly || page.developerMode })
                                            : []
    readonly property bool canStart: !!page.controller && !page.controller.active
                                     && !(page.store && page.store.inputLocked)

    width: parent ? parent.width : implicitWidth
    spacing: Tokens.spaceLg

    function launch(s) {
        if (page.canStart)
            page.controller.start(s.id)
    }

    KIsland {
        title: qsTr("Tutorials")
        footer: page.visibleScenarios.length === 0 ? qsTr("No tutorials available yet") : ""

        Repeater {
            model: page.visibleScenarios

            KIslandRow {
                id: scenarioRow

                required property var modelData

                label: modelData.title
                caption: qsTr("%n step(s)", "", modelData.stepCount)
                interactive: page.canStart
                onClicked: page.launch(modelData)

                KButton {
                    text: qsTr("Start")
                    enabled: page.canStart
                    normalBg: AppPalette.accentBg
                    hoverBg: AppPalette.accentBgHover
                    normalBorder: AppPalette.accentBorder
                    hoverBorder: AppPalette.accentBorder
                    textColor: AppPalette.accentText
                    height: Tokens.controlHMd
                    onClicked: page.launch(scenarioRow.modelData)
                }
            }
        }
    }
}
