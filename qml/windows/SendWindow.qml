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
    property int queuedCount: 0

    signal sendCompletedOrClosed()
    signal sendTriggered(string peerId, var files)
    signal clearPendingFiles()
    signal nextQueuedRequested()

    objectName: "kdrop-send-window"
    title: qsTr("Send with KDrop")
    width: 420
    height: 480
    minimumWidth: 380
    minimumHeight: 420
    visible: false

    // Per-request state machine — completely isolated from unrelated transfers.
    property int requestSerial: 0
    property var requestFiles: []
    property string chosenPeerId: ""
    property string chosenPeerName: ""
    property string backendRequestId: ""
    property string boundTransferId: ""
    property string requestPhase: "idle" // idle | selecting | sending | completed | failed | cancelled
    property string requestError: ""
    property var boundTransfer: null
    property bool startedRadioForSend: false
    property bool autoDiscoverPending: false

    readonly property var devices: airDrop ? (airDrop.devices || []) : []
    readonly property var transfers: airDrop ? (airDrop.transfers || []) : []
    readonly property var activeTransfers: transfers.filter(t => ["waiting", "accepted", "sending", "transferring"].includes(t.state))

    readonly property bool isRequestSending: requestPhase === "sending"
    readonly property bool isRequestCompleted: requestPhase === "completed"
    readonly property bool isRequestFailedOrCancelled: requestPhase === "failed" || requestPhase === "cancelled"
    readonly property bool canSend: Boolean(airDrop && airDrop.radioActive && airDrop.backendReady)
                                    && chosenPeerId.length > 0
                                    && requestFiles.length > 0
                                    && requestPhase === "selecting"

    function openForFiles(files) {
        ++requestSerial
        const sourceFiles = (files !== undefined ? files : pendingFilePaths) || []
        requestFiles = sourceFiles.slice()
        chosenPeerId = ""
        chosenPeerName = ""
        backendRequestId = ""
        boundTransferId = ""
        requestError = ""
        boundTransfer = null
        requestPhase = "selecting"
        autoDiscoverPending = Boolean(airDrop && airDrop.radioActive)
        show()
        raise()
        requestActivate()
        if (autoDiscoverPending && airDrop && !airDrop.discovering) {
            autoDiscoverPending = false
            airDrop.discover(30)
        }
    }

    function appendFiles(files) {
        if (!files || files.length === 0)
            return
        const merged = requestFiles.slice()
        for (let i = 0; i < files.length; ++i) {
            const p = String(files[i] || "")
            if (p.length > 0 && !merged.includes(p))
                merged.push(p)
        }
        requestFiles = merged
    }

    function removeFileAt(index) {
        if (index < 0 || index >= requestFiles.length)
            return
        const copy = requestFiles.slice()
        copy.splice(index, 1)
        requestFiles = copy
        if (copy.length === 0)
            clearPendingFiles()
    }

    function syncBoundTransfer() {
        if (requestPhase !== "sending")
            return
        const list = transfers
        for (let i = 0; i < list.length; ++i) {
            const t = list[i]
            const matchesTransfer = boundTransferId.length > 0 && String(t.transfer_id || "") === boundTransferId
            const matchesRequest = backendRequestId.length > 0 && String(t.request_id || "") === backendRequestId
            if (matchesTransfer || matchesRequest) {
                if (boundTransferId.length === 0 && t.transfer_id)
                    boundTransferId = String(t.transfer_id)
                boundTransfer = t
                const st = String(t.state || "")
                if (st === "completed") {
                    requestPhase = "completed"
                } else if (st === "failed" || st === "interrupted") {
                    requestPhase = "failed"
                    requestError = String(t.error || qsTr("Transfer failed."))
                } else if (st === "cancelled" || st === "declined" || st === "declinedOrTimedOut" || st === "withdrawn") {
                    requestPhase = "cancelled"
                    if (st === "declinedOrTimedOut")
                        requestError = qsTr("The recipient declined or did not answer in time.")
                }
                return
            }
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
            if (root.chosenPeerId.length > 0 && root.requestPhase === "selecting") {
                const stillPresent = root.devices.some(d => String(d.peer_id) === root.chosenPeerId)
                if (!stillPresent) {
                    root.chosenPeerId = ""
                    root.chosenPeerName = ""
                }
            }
        }
        function onSendRequestStarted(requestId, transferId) {
            if (root.requestPhase === "sending" && root.backendRequestId.length > 0 && requestId === root.backendRequestId) {
                root.boundTransferId = transferId
                root.syncBoundTransfer()
            }
        }
        function onSendRequestFailed(requestId, message) {
            if (root.requestPhase === "sending" && root.backendRequestId.length > 0 && requestId === root.backendRequestId) {
                root.requestPhase = "failed"
                root.requestError = message
            }
        }
        function onTransfersChanged() {
            root.syncBoundTransfer()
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

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: root.queuedCount > 0
                type: Kirigami.MessageType.Information
                text: qsTr("%n additional send request(s) queued.", "", root.queuedCount)
                actions: [
                    Kirigami.Action {
                        visible: !root.isRequestSending
                        text: qsTr("Open next")
                        onTriggered: root.nextQueuedRequested()
                    }
                ]
            }

            StagedFiles {
                Layout.fillWidth: true
                compact: true
                editable: root.requestPhase === "selecting"
                filePaths: root.requestFiles
                airDrop: root.airDrop
                sizeFormatter: root.sizeFormatter
                onRemoveRequested: index => root.removeFileAt(index)
                onClearRequested: {
                    root.requestFiles = []
                    root.clearPendingFiles()
                }
            }

            // AirDrop disabled / starting / exclusive-mode confirmation
            QQC2.Frame {
                Layout.fillWidth: true
                visible: !root.airDrop.radioActive && !root.isRequestCompleted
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

            // Recipient picker (visible while selecting)
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.airDrop.radioActive && root.requestPhase === "selecting"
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
                        readonly property string peerName: String(modelData.name || qsTr("Apple device"))
                        Layout.fillWidth: true
                        highlighted: root.chosenPeerId === peerId
                        onClicked: {
                            root.chosenPeerId = peerId
                            root.chosenPeerName = peerName
                        }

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
                                    text: recipientRow.peerName
                                    font.bold: true
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: root.chosenPeerId === recipientRow.peerId
                                          ? qsTr("Selected")
                                          : qsTr("Available via AirDrop")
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

            // Current request transfer progress / failure / completion
            TransferCard {
                Layout.fillWidth: true
                visible: Boolean(root.boundTransfer) && (root.isRequestSending || root.isRequestFailedOrCancelled)
                item: root.boundTransfer || ({})
                airDrop: root.airDrop
                isHistory: false
                simulationMode: root.simulationMode
                sizeFormatter: root.sizeFormatter
                timestampFormatter: root.timestampFormatter
            }

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: root.isRequestFailedOrCancelled && !Boolean(root.boundTransfer) && root.requestError.length > 0
                type: Kirigami.MessageType.Error
                text: root.requestError
            }

            Kirigami.PlaceholderMessage {
                Layout.fillWidth: true
                visible: root.isRequestCompleted
                icon.name: "dialog-ok-apply"
                text: qsTr("Sent to %1").arg(root.chosenPeerName || qsTr("recipient"))
                explanation: qsTr("%n file(s) transferred.", "", root.requestFiles.length)
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                QQC2.Button {
                    visible: !root.isRequestCompleted && !root.isRequestSending
                    text: qsTr("Cancel")
                    icon.name: "dialog-cancel"
                    onClicked: root.close()
                }

                Item { Layout.fillWidth: true }

                QQC2.Button {
                    visible: root.isRequestFailedOrCancelled
                    text: qsTr("Try again")
                    icon.name: "view-refresh"
                    onClicked: {
                        root.backendRequestId = ""
                        root.boundTransferId = ""
                        root.boundTransfer = null
                        root.requestError = ""
                        root.requestPhase = "selecting"
                        if (root.airDrop && root.airDrop.radioActive && !root.airDrop.discovering)
                            root.airDrop.discover(30)
                    }
                }

                QQC2.Button {
                    visible: root.requestPhase === "selecting"
                    highlighted: true
                    text: qsTr("Send")
                    icon.name: "document-send"
                    enabled: root.canSend
                    onClicked: {
                        root.requestError = ""
                        root.boundTransferId = ""
                        root.boundTransfer = null
                        root.requestPhase = "sending"
                        const reqId = String(root.airDrop.sendFiles(root.chosenPeerId, root.requestFiles) || "")
                        root.backendRequestId = reqId
                        root.sendTriggered(root.chosenPeerId, root.requestFiles)
                        if (reqId.length === 0) {
                            root.requestPhase = "failed"
                            root.requestError = String(root.airDrop.error || qsTr("Could not start transfer."))
                        } else {
                            root.syncBoundTransfer()
                        }
                    }
                }

                QQC2.Button {
                    visible: root.isRequestCompleted
                    highlighted: true
                    text: root.queuedCount > 0 ? qsTr("Open next") : qsTr("Done")
                    icon.name: "dialog-ok-apply"
                    onClicked: {
                        if (root.queuedCount > 0)
                            root.nextQueuedRequested()
                        else
                            root.close()
                    }
                }
            }
        }
    }
}
