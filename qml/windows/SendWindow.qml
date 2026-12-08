pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import "../components"

Kirigami.ApplicationWindow {
    id: root

    required property var airDrop
    required property string selectedDestination
    required property bool simulationMode
    required property var pendingFilePaths
    required property var sizeFormatter
    required property var timestampFormatter

    signal sendCompletedOrClosed()
    signal sendTriggered(string peerId, var files)
    signal clearPendingFiles()

    objectName: "kdrop-send-window"
    title: qsTr("Send with KDrop")
    width: 420
    height: 480
    minimumWidth: 380
    minimumHeight: 420
    visible: false

    property string chosenPeerId: ""
    property bool startedRadioForSend: false
    property string activeSendTransferId: ""
    property bool autoDiscoverPending: false

    readonly property var devices: airDrop ? (airDrop.devices || []) : []
    readonly property var transfers: airDrop ? (airDrop.transfers || []) : []
    readonly property var activeTransfers: transfers.filter(t => ["waiting", "accepted", "sending", "transferring"].includes(t.state))
    readonly property var latestOutgoing: {
        for (let i = transfers.length - 1; i >= 0; --i) {
            if (transfers[i].direction === "outgoing")
                return transfers[i]
        }
        return null
    }
    readonly property bool isSending: Boolean(latestOutgoing && ["sending", "transferring", "accepted"].includes(latestOutgoing.state))
    readonly property bool isCompleted: Boolean(latestOutgoing && latestOutgoing.state === "completed")
    readonly property bool isFailedOrCancelled: Boolean(latestOutgoing && (latestOutgoing.state === "failed" || latestOutgoing.state === "cancelled"))

    function openForFiles() {
        chosenPeerId = ""
        autoDiscoverPending = Boolean(airDrop && airDrop.radioActive)
        show()
        raise()
        requestActivate()
        if (autoDiscoverPending && airDrop && !airDrop.discovering) {
            autoDiscoverPending = false
            airDrop.discover(30)
        }
    }

    Connections {
        target: root.airDrop
        function onRadioActiveChanged() {
            if (root.visible && root.airDrop.radioActive && root.autoDiscoverPending) {
                root.autoDiscoverPending = false
                if (!root.airDrop.discovering)
                    root.airDrop.discover(30)
            }
        }
        function onDevicesChanged() {
            if (root.chosenPeerId.length > 0) {
                const stillPresent = root.devices.some(d => String(d.peer_id) === root.chosenPeerId)
                if (!stillPresent)
                    root.chosenPeerId = ""
            }
        }
    }

    onClosing: close => {
        if (startedRadioForSend && activeTransfers.length === 0 && airDrop && (airDrop.radioActive || airDrop.radioLeaseOwned)) {
            airDrop.stopRadio()
        }
        startedRadioForSend = false
        autoDiscoverPending = false
        sendCompletedOrClosed()
    }

    Shortcut {
        sequence: "Escape"
        onActivated: root.close()
    }

    pageStack.initialPage: Kirigami.ScrollablePage {
        id: sendPage
        title: qsTr("Send with KDrop")
        padding: Kirigami.Units.mediumSpacing

        ColumnLayout {
            width: sendPage.availableWidth
            spacing: Kirigami.Units.mediumSpacing

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: root.simulationMode
                type: Kirigami.MessageType.Information
                text: qsTr("Mock mode: simulated devices and transfers.")
            }

            StagedFiles {
                Layout.fillWidth: true
                compact: true
                filePaths: root.pendingFilePaths
                onClearRequested: root.clearPendingFiles()
            }

            // State 1: AirDrop disabled / starting / exclusive-mode confirmation
            QQC2.Frame {
                Layout.fillWidth: true
                visible: !root.airDrop.radioActive
                padding: Kirigami.Units.mediumSpacing

                ColumnLayout {
                    anchors.fill: parent
                    spacing: Kirigami.Units.smallSpacing

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.mediumSpacing

                        Kirigami.Icon {
                            source: "network-wireless-disconnected"
                            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            QQC2.Label {
                                Layout.fillWidth: true
                                font.bold: true
                                text: root.airDrop.radioStarting
                                      ? qsTr("Starting AirDrop…")
                                      : qsTr("AirDrop is off")
                            }

                            QQC2.Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                color: Kirigami.Theme.disabledTextColor
                                font.pointSize: Kirigami.Theme.smallFont.pointSize
                                text: qsTr("Start AirDrop to discover nearby Apple devices.")
                            }
                        }

                        QQC2.Button {
                            highlighted: true
                            text: root.airDrop.radioStarting ? qsTr("Starting…") : qsTr("Start AirDrop")
                            icon.name: "network-wireless"
                            enabled: root.airDrop.backendReady && !root.airDrop.radioStarting && !root.airDrop.confirmationRequired
                            onClicked: {
                                root.startedRadioForSend = true
                                root.autoDiscoverPending = true
                                root.airDrop.startRadio(root.selectedDestination)
                            }
                        }
                    }

                    Kirigami.InlineMessage {
                        Layout.fillWidth: true
                        visible: root.airDrop.confirmationRequired
                        type: Kirigami.MessageType.Warning
                        text: qsTr("Exclusive mode (%1) will temporarily disconnect normal Wi-Fi while sharing.").arg(root.airDrop.radioMode || qsTr("exclusive"))
                        actions: [
                            Kirigami.Action {
                                text: qsTr("Continue")
                                icon.name: "dialog-ok-apply"
                                onTriggered: root.airDrop.confirmRadioStart()
                            },
                            Kirigami.Action {
                                text: qsTr("Cancel")
                                icon.name: "dialog-cancel"
                                onTriggered: {
                                    root.startedRadioForSend = false
                                    root.autoDiscoverPending = false
                                    root.airDrop.stopRadio()
                                }
                            }
                        ]
                    }

                    Kirigami.InlineMessage {
                        Layout.fillWidth: true
                        visible: root.airDrop.error.length > 0
                        type: Kirigami.MessageType.Error
                        text: root.airDrop.error
                    }
                }
            }

            // State 2: Searching / Device picker
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.airDrop.radioActive && !root.isSending && !root.isCompleted
                spacing: Kirigami.Units.smallSpacing

                RowLayout {
                    Layout.fillWidth: true
                    Kirigami.Heading {
                        Layout.fillWidth: true
                        level: 4
                        text: qsTr("Choose a recipient")
                    }
                    QQC2.Button {
                        text: root.airDrop.discovering ? qsTr("Searching…") : qsTr("Refresh")
                        icon.name: "view-refresh"
                        enabled: !root.airDrop.discovering
                        onClicked: root.airDrop.discover(30)
                    }
                }

                Repeater {
                    model: root.devices
                    delegate: QQC2.ItemDelegate {
                        id: recipientRow
                        required property var modelData
                        readonly property string peerId: String(modelData.peer_id || "")
                        Layout.fillWidth: true
                        highlighted: root.chosenPeerId === peerId
                        onClicked: root.chosenPeerId = peerId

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
                                    text: String(recipientRow.modelData.name || qsTr("Apple device"))
                                    font.bold: true
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: root.chosenPeerId === recipientRow.peerId
                                          ? qsTr("Selected")
                                          : qsTr("Click to select")
                                    color: root.chosenPeerId === recipientRow.peerId
                                           ? Kirigami.Theme.highlightColor
                                           : Kirigami.Theme.disabledTextColor
                                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                                }
                            }
                        }
                    }
                }

                Kirigami.PlaceholderMessage {
                    Layout.fillWidth: true
                    visible: root.devices.length === 0
                    icon.name: root.airDrop.discovering ? "network-wireless" : "edit-find"
                    text: root.airDrop.discovering ? qsTr("Searching for devices…") : qsTr("No devices found")
                    explanation: qsTr("Set AirDrop to Everyone for 10 Minutes on the receiving Apple device.")
                    helpfulAction: Kirigami.Action {
                        enabled: !root.airDrop.discovering
                        text: qsTr("Try again")
                        icon.name: "view-refresh"
                        onTriggered: root.airDrop.discover(30)
                    }
                }
            }

            // State 3: Active / Completed / Failed outgoing transfer
            TransferCard {
                Layout.fillWidth: true
                visible: Boolean(root.latestOutgoing) && (root.isSending || root.isCompleted || root.isFailedOrCancelled)
                item: root.latestOutgoing || ({})
                airDrop: root.airDrop
                isHistory: false
                simulationMode: root.simulationMode
                sizeFormatter: root.sizeFormatter
                timestampFormatter: root.timestampFormatter
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                QQC2.Button {
                    text: qsTr("Close")
                    icon.name: "window-close"
                    onClicked: root.close()
                }

                Item { Layout.fillWidth: true }

                QQC2.Button {
                    visible: !root.isSending && !root.isCompleted
                    highlighted: true
                    text: qsTr("Send")
                    icon.name: "document-send"
                    enabled: root.airDrop.radioActive
                             && root.chosenPeerId.length > 0
                             && root.pendingFilePaths.length > 0
                    onClicked: {
                        const files = root.pendingFilePaths
                        root.sendTriggered(root.chosenPeerId, files)
                    }
                }

                QQC2.Button {
                    visible: root.isCompleted
                    highlighted: true
                    text: qsTr("Done")
                    icon.name: "dialog-ok-apply"
                    onClicked: root.close()
                }
            }
        }
    }
}
