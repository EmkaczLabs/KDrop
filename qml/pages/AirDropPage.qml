pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import "../components"

Kirigami.ScrollablePage {
    id: root

    required property var airDrop
    required property var service
    required property string selectedDestination
    required property bool simulationMode
    required property var pendingFilePaths
    required property string selectedPeerId
    required property var activeTransfers
    required property var sizeFormatter
    required property var timestampFormatter
    required property var urlDecoder

    signal openTransfersRequested()
    signal openSettingsRequested()
    signal openDiagnosticsRequested()
    signal chooseFilesForPeer(string peerId)
    signal chooseFilesRequested()
    signal filesDropped(var paths)
    signal removeStagedFile(int index)
    signal clearStagedFiles()
    signal sendStagedToPeer(string peerId)

    objectName: "kdrop-airdrop-page"
    title: qsTr("AirDrop")
    padding: Kirigami.Units.largeSpacing

    readonly property var waitingOffers: (airDrop ? airDrop.transfers : []).filter(t => t.state === "waiting")
    readonly property var inFlightTransfers: (activeTransfers || []).filter(t => t.state !== "waiting")

    actions: [
        Kirigami.Action {
            text: root.inFlightTransfers.length > 0
                  ? qsTr("Transfers (%1)").arg(root.inFlightTransfers.length)
                  : qsTr("Transfers")
            icon.name: "folder-download"
            onTriggered: root.openTransfersRequested()
        },
        Kirigami.Action {
            text: qsTr("Settings")
            icon.name: "settings-configure"
            onTriggered: root.openSettingsRequested()
        },
        Kirigami.Action {
            text: qsTr("Diagnostics")
            icon.name: "network-wired"
            onTriggered: root.openDiagnosticsRequested()
        }
    ]

    ColumnLayout {
        width: root.availableWidth
        spacing: Kirigami.Units.largeSpacing

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: root.simulationMode || Boolean(root.service && root.service.mock)
            type: Kirigami.MessageType.Information
            text: qsTr("Mock mode active: devices, offers, and transfers are simulated locally.")
        }

        VisibilityControl {
            Layout.fillWidth: true
            airDrop: root.airDrop
            selectedDestination: root.selectedDestination
        }

        Repeater {
            model: root.waitingOffers
            delegate: IncomingOfferCard {
                required property var modelData
                Layout.fillWidth: true
                transfer: modelData
                airDrop: root.airDrop
                simulationMode: root.simulationMode
                sizeFormatter: root.sizeFormatter
            }
        }

        DiscoveryRadar {
            Layout.fillWidth: true
            visible: Boolean(root.airDrop && (root.airDrop.radioActive || root.airDrop.radioStarting))
            devices: root.airDrop ? root.airDrop.devices : []
            active: Boolean(root.airDrop && root.airDrop.radioActive)
            searching: Boolean(root.airDrop && root.airDrop.discovering)
            selectedPeerId: root.selectedPeerId
            onDeviceActivated: peerId => {
                if (root.pendingFilePaths.length > 0)
                    root.sendStagedToPeer(peerId)
                else
                    root.chooseFilesForPeer(peerId)
            }
        }

        DeviceList {
            Layout.fillWidth: true
            visible: Boolean(root.airDrop && root.airDrop.radioActive)
            devices: root.airDrop ? root.airDrop.devices : []
            active: Boolean(root.airDrop && root.airDrop.radioActive)
            searching: Boolean(root.airDrop && root.airDrop.discovering)
            hasPendingFiles: root.pendingFilePaths.length > 0
            selectedPeerId: root.selectedPeerId
            onRefreshRequested: root.airDrop.discover(30)
            onDeviceActionTriggered: peerId => {
                if (root.pendingFilePaths.length > 0)
                    root.sendStagedToPeer(peerId)
                else
                    root.chooseFilesForPeer(peerId)
            }
        }

        FileDropArea {
            Layout.fillWidth: true
            urlDecoder: root.urlDecoder
            onFilesDropped: paths => root.filesDropped(paths)
            onBrowseRequested: root.chooseFilesRequested()
        }

        StagedFiles {
            Layout.fillWidth: true
            filePaths: root.pendingFilePaths
            onAddRequested: root.chooseFilesRequested()
            onRemoveRequested: index => root.removeStagedFile(index)
            onClearRequested: root.clearStagedFiles()
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.inFlightTransfers.length > 0
            spacing: Kirigami.Units.smallSpacing

            RowLayout {
                Layout.fillWidth: true
                Kirigami.Heading {
                    Layout.fillWidth: true
                    level: 3
                    text: qsTr("Active transfers")
                }
                QQC2.ToolButton {
                    text: qsTr("View all")
                    icon.name: "go-next"
                    onClicked: root.openTransfersRequested()
                }
            }

            Repeater {
                model: root.inFlightTransfers
                delegate: TransferCard {
                    required property var modelData
                    Layout.fillWidth: true
                    item: modelData
                    airDrop: root.airDrop
                    isHistory: false
                    simulationMode: root.simulationMode
                    sizeFormatter: root.sizeFormatter
                    timestampFormatter: root.timestampFormatter
                }
            }
        }
    }
}
