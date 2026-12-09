pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: root

    required property var item
    required property var airDrop
    property bool isHistory: false
    property bool simulationMode: false
    property var sizeFormatter: null
    property var timestampFormatter: null
    property bool showSeparator: false

    readonly property string direction: String(item.direction || "outgoing")
    readonly property string stateValue: String(isHistory ? (item.status || "") : (item.state || ""))
    readonly property string stageValue: String(item.stage || "")
    readonly property string peerName: String(isHistory ? (item.device || qsTr("Device")) : (direction === "incoming" ? (item.sender || qsTr("Sender")) : (item.peer_name || qsTr("Device"))))
    readonly property var files: item.files || []
    readonly property var paths: item.paths || []
    readonly property string errorText: String(item.error || "")
    readonly property bool isIncoming: direction === "incoming"
    readonly property bool progressAvailable: Boolean(item.progressAvailable)
    readonly property real sentBytes: Number(item.sent || 0)
    readonly property real totalBytes: Number(item.total || 0)
    readonly property bool showProgressBar: !isHistory && (stateValue === "accepted" || stateValue === "transferring")
    readonly property bool canOpenFiles: isHistory && isIncoming && stateValue === "completed" && !Boolean(item.simulated) && paths.length > 0

    function formatSize(val) {
        return root.sizeFormatter ? root.sizeFormatter(val) : String(val)
    }

    function stateLabel() {
        switch (stateValue) {
        case "waiting": return qsTr("Waiting for confirmation")
        case "accepted": return qsTr("Accepted")
        case "sending":
            switch (stageValue) {
            case "preparing_snapshots": return qsTr("Preparing files…")
            case "waking_recipient": return qsTr("Waking nearby device…")
            case "reconfirming_receiver": return qsTr("Confirming recipient…")
            case "connecting": return qsTr("Connecting…")
            case "asking":
            case "waiting_for_approval": return qsTr("Waiting for approval…")
            case "cancelling": return qsTr("Cancelling…")
            case "cleaning_up": return qsTr("Cleaning up…")
            default: return qsTr("Sending")
            }
        case "transferring":
            if (stageValue === "cancelling") return qsTr("Cancelling…")
            return isIncoming ? qsTr("Receiving") : qsTr("Transferring")
        case "completed": return qsTr("Completed")
        case "declined": return qsTr("Declined")
        case "declinedOrTimedOut": return qsTr("Declined or timed out")
        case "withdrawn": return qsTr("Withdrawn")
        case "cancelled": return qsTr("Cancelled")
        case "interrupted": return qsTr("Interrupted")
        case "failed": return qsTr("Failed")
        default: return stateValue
        }
    }

    function stateIcon() {
        if (stateValue === "completed") return "dialog-ok-apply"
        if (stateValue === "failed" || stateValue === "interrupted") return "dialog-error"
        if (stateValue === "declined" || stateValue === "cancelled") return "dialog-cancel"
        return isIncoming ? "download" : "upload-media"
    }

    function fileSummaryText() {
        if (files.length === 0)
            return ""
        if (files.length === 1)
            return String(files[0])
        return qsTr("%1 (+ %n more)", "", files.length - 1).arg(String(files[0]))
    }

    spacing: Kirigami.Units.smallSpacing

    RowLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.mediumSpacing

        Kirigami.Icon {
            source: root.stateIcon()
            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            QQC2.Label {
                Layout.fillWidth: true
                text: root.isIncoming
                      ? qsTr("From %1").arg(root.peerName)
                      : qsTr("To %1").arg(root.peerName)
                font.bold: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
            }

            QQC2.Label {
                id: statusLabel
                Layout.fillWidth: true
                color: (root.stateValue === "failed" || root.stateValue === "interrupted")
                       ? Kirigami.Theme.negativeTextColor
                       : Kirigami.Theme.disabledTextColor
                font.pointSize: Kirigami.Theme.smallFont.pointSize
                text: root.isHistory && root.item.timestamp && root.timestampFormatter
                      ? qsTr("%1 · %2").arg(root.stateLabel()).arg(root.timestampFormatter(root.item.timestamp))
                      : root.stateLabel()
                elide: Text.ElideRight
            }
        }

        QQC2.Button {
            visible: !root.isHistory && (root.stateValue === "sending" || root.stateValue === "transferring")
            enabled: root.stageValue !== "cancelling" && root.stageValue !== "cleaning_up"
            text: qsTr("Cancel")
            icon.name: "process-stop"
            onClicked: root.airDrop.cancelTransfer(String(root.item.transfer_id || ""))
        }

        QQC2.ToolButton {
            visible: root.isHistory
            icon.name: "edit-delete"
            Accessible.name: qsTr("Remove history entry")
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: qsTr("Remove history entry")
            onClicked: root.airDrop.removeHistoryEntry(String(root.item.history_id || ""))
        }
    }

    QQC2.ProgressBar {
        Layout.fillWidth: true
        visible: root.showProgressBar
        indeterminate: root.isIncoming || !root.progressAvailable
        from: 0
        to: Math.max(1, root.totalBytes)
        value: root.sentBytes
    }

    QQC2.Label {
        Layout.fillWidth: true
        visible: root.showProgressBar && !root.isIncoming && root.progressAvailable && root.totalBytes > 0
        color: Kirigami.Theme.disabledTextColor
        font.pointSize: Kirigami.Theme.smallFont.pointSize
        text: qsTr("%1 of %2 sent").arg(root.formatSize(root.sentBytes)).arg(root.formatSize(root.totalBytes))
    }

    QQC2.Label {
        Layout.fillWidth: true
        visible: root.files.length > 0
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        font.pointSize: Kirigami.Theme.smallFont.pointSize
        text: root.fileSummaryText()
    }

    QQC2.Label {
        Layout.fillWidth: true
        visible: root.errorText.length > 0
        wrapMode: Text.Wrap
        color: Kirigami.Theme.negativeTextColor
        font.pointSize: Kirigami.Theme.smallFont.pointSize
        text: root.errorText
    }

    RowLayout {
        Layout.fillWidth: true
        visible: root.canOpenFiles
        spacing: Kirigami.Units.smallSpacing

        QQC2.Button {
            text: root.paths.length > 1 ? qsTr("Open first file") : qsTr("Open file")
            icon.name: "document-open"
            onClicked: root.airDrop.requestOpenReceivedFile(String(root.item.history_id || ""), 0)
        }

        QQC2.Button {
            visible: typeof root.airDrop.requestRevealReceivedFile === "function"
            text: qsTr("Show in Dolphin")
            icon.name: "system-file-manager"
            onClicked: root.airDrop.requestRevealReceivedFile(String(root.item.history_id || ""), 0)
        }

        QQC2.Button {
            text: qsTr("Open folder")
            icon.name: "folder-open"
            onClicked: root.airDrop.requestOpenReceiveFolder()
        }
    }

    Kirigami.Separator {
        Layout.fillWidth: true
        Layout.topMargin: Kirigami.Units.smallSpacing
        visible: root.showSeparator
    }
}
