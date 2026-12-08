pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.Frame {
    id: root

    required property var transfer
    required property var airDrop
    property bool simulationMode: false
    property var sizeFormatter: null

    readonly property string transferId: String(transfer.transfer_id || "")
    readonly property string senderName: String(transfer.sender || qsTr("Unknown sender"))
    readonly property var files: transfer.files || []
    readonly property var sizes: transfer.sizes || []
    readonly property var urls: transfer.urls || []
    readonly property int timeoutSeconds: Number(transfer.authorizationTimeoutSeconds || 0)

    function formatSize(val) {
        return root.sizeFormatter ? root.sizeFormatter(val) : String(val)
    }

    function totalSizeText() {
        let sum = 0
        let hasAny = false
        for (let i = 0; i < sizes.length; ++i) {
            const n = Number(sizes[i])
            if (Number.isFinite(n) && n >= 0) {
                sum += n
                hasAny = true
            }
        }
        return hasAny ? formatSize(sum) : ""
    }

    padding: Kirigami.Units.mediumSpacing

    ColumnLayout {
        anchors.fill: parent
        spacing: Kirigami.Units.smallSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.mediumSpacing

            Kirigami.Icon {
                source: "mail-receive"
                Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                Layout.preferredHeight: Kirigami.Units.iconSizes.medium
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                QQC2.Label {
                    Layout.fillWidth: true
                    text: root.simulationMode
                          ? qsTr("Simulated offer from %1").arg(root.senderName)
                          : qsTr("Incoming AirDrop from %1").arg(root.senderName)
                    font.bold: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    color: Kirigami.Theme.disabledTextColor
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    text: {
                        const countText = root.files.length > 0
                                          ? qsTr("%n file(s)", "", root.files.length)
                                          : (root.urls.length > 0 ? qsTr("%n link(s)", "", root.urls.length) : qsTr("AirDrop offer"))
                        const total = root.totalSizeText()
                        return total.length > 0 ? qsTr("%1 · %2").arg(countText).arg(total) : countText
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.files.length > 0
            spacing: 2

            Repeater {
                model: root.files.slice(0, 5)
                delegate: QQC2.Label {
                    required property string modelData
                    required property int index
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    text: {
                        const sz = root.sizes[index]
                        return sz !== undefined && String(sz).length > 0
                               ? qsTr("%1 — %2").arg(modelData).arg(root.formatSize(sz))
                               : modelData
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.urls.length > 0
            spacing: 2

            Repeater {
                model: root.urls.slice(0, 3)
                delegate: QQC2.Label {
                    required property string modelData
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    text: modelData
                }
            }
        }

        QQC2.Label {
            Layout.fillWidth: true
            visible: root.timeoutSeconds > 0
            color: Kirigami.Theme.disabledTextColor
            font.pointSize: Kirigami.Theme.smallFont.pointSize
            text: qsTr("Authorization window: %1 s").arg(root.timeoutSeconds)
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Item { Layout.fillWidth: true }

            QQC2.Button {
                text: qsTr("Decline")
                icon.name: "dialog-cancel"
                Accessible.name: qsTr("Decline incoming transfer from %1").arg(root.senderName)
                onClicked: root.airDrop.declineTransfer(root.transferId)
            }

            QQC2.Button {
                highlighted: true
                text: qsTr("Accept")
                icon.name: "dialog-ok-apply"
                Accessible.name: qsTr("Accept incoming transfer from %1").arg(root.senderName)
                onClicked: root.airDrop.acceptTransfer(root.transferId)
            }
        }
    }
}
