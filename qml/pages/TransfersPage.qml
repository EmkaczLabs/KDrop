pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import "../components"

Kirigami.ScrollablePage {
    id: root

    required property var airDrop
    required property bool simulationMode
    required property var activeTransfers
    required property var sizeFormatter
    required property var timestampFormatter

    signal clearHistoryRequested()

    objectName: "kdrop-history-page"
    title: qsTr("Transfers")
    padding: Kirigami.Units.largeSpacing

    readonly property var historyItems: root.airDrop ? root.airDrop.history : []

    actions: [
        Kirigami.Action {
            text: qsTr("Open folder")
            tooltip: qsTr("Open the receive folder")
            icon.name: "folder-open"
            onTriggered: root.airDrop.requestOpenReceiveFolder()
        },
        Kirigami.Action {
            text: qsTr("Clear history")
            tooltip: qsTr("Clear transfer history without deleting files")
            icon.name: "edit-clear-history"
            enabled: root.historyItems.length > 0
            onTriggered: root.clearHistoryRequested()
        }
    ]

    ColumnLayout {
        width: root.availableWidth
        spacing: Kirigami.Units.largeSpacing

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.activeTransfers.length > 0
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Heading {
                Layout.fillWidth: true
                level: 3
                text: qsTr("Active transfers")
            }

            Repeater {
                model: root.activeTransfers
                delegate: TransferCard {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    item: modelData
                    airDrop: root.airDrop
                    isHistory: false
                    simulationMode: root.simulationMode
                    sizeFormatter: root.sizeFormatter
                    timestampFormatter: root.timestampFormatter
                    showSeparator: index + 1 < root.activeTransfers.length
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Heading {
                Layout.fillWidth: true
                level: 3
                visible: root.historyItems.length > 0
                text: qsTr("Recent transfers (%1)").arg(root.historyItems.length)
            }

            Kirigami.PlaceholderMessage {
                Layout.fillWidth: true
                Layout.topMargin: Kirigami.Units.largeSpacing * 2
                visible: root.activeTransfers.length === 0 && root.historyItems.length === 0
                icon.name: "folder-download"
                text: qsTr("No transfers yet")
                explanation: qsTr("Sent and received AirDrop files will appear here. Clearing history never deletes files from disk.")
            }

            Repeater {
                model: root.historyItems
                delegate: TransferCard {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    item: modelData
                    airDrop: root.airDrop
                    isHistory: true
                    simulationMode: root.simulationMode
                    sizeFormatter: root.sizeFormatter
                    timestampFormatter: root.timestampFormatter
                    showSeparator: index + 1 < root.historyItems.length
                }
            }
        }
    }
}
