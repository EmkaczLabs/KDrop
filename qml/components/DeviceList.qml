pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: root

    property var devices: []
    property bool active: false
    property bool searching: false
    property bool hasPendingFiles: false
    property string selectedPeerId: ""
    signal refreshRequested()
    signal deviceActionTriggered(string peerId)

    spacing: Kirigami.Units.smallSpacing

    RowLayout {
        Layout.fillWidth: true

        Kirigami.Heading {
            Layout.fillWidth: true
            level: 3
            text: qsTr("Nearby devices")
        }

        QQC2.Button {
            visible: root.active
            text: root.searching ? qsTr("Searching…") : qsTr("Refresh")
            icon.name: "view-refresh"
            enabled: !root.searching
            onClicked: root.refreshRequested()
        }
    }

    Repeater {
        model: root.devices
        delegate: QQC2.ItemDelegate {
            id: deviceRow
            required property var modelData
            readonly property string peerId: String(modelData.peer_id || "")
            readonly property bool selected: root.selectedPeerId === peerId

            Layout.fillWidth: true
            highlighted: selected
            onClicked: root.deviceActionTriggered(peerId)

            contentItem: RowLayout {
                spacing: Kirigami.Units.mediumSpacing

                Kirigami.Icon {
                    source: "smartphone"
                    Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                    Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    QQC2.Label {
                        Layout.fillWidth: true
                        text: String(deviceRow.modelData.name || qsTr("Apple device"))
                        font.bold: true
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                    }

                    QQC2.Label {
                        Layout.fillWidth: true
                        text: deviceRow.modelData.model
                              ? String(deviceRow.modelData.model)
                              : qsTr("Available via AirDrop")
                        color: Kirigami.Theme.disabledTextColor
                        font.pointSize: Kirigami.Theme.smallFont.pointSize
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                    }
                }

                QQC2.Button {
                    text: root.hasPendingFiles ? qsTr("Send") : qsTr("Choose files…")
                    icon.name: "document-send"
                    highlighted: deviceRow.selected
                    onClicked: root.deviceActionTriggered(deviceRow.peerId)
                }
            }
        }
    }

    Kirigami.PlaceholderMessage {
        Layout.fillWidth: true
        Layout.topMargin: Kirigami.Units.mediumSpacing
        Layout.bottomMargin: Kirigami.Units.mediumSpacing
        visible: root.active && root.devices.length === 0
        icon.name: root.searching ? "network-wireless" : "edit-find"
        text: root.searching ? qsTr("Searching for nearby devices…") : qsTr("No devices found")
        explanation: qsTr("On your iPhone or Mac, keep the device unlocked and set AirDrop to Everyone for 10 Minutes.")
        helpfulAction: Kirigami.Action {
            enabled: !root.searching
            text: qsTr("Search again")
            icon.name: "view-refresh"
            onTriggered: root.refreshRequested()
        }
    }
}
