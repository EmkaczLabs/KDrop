pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.Frame {
    id: root

    required property var airDrop
    required property string selectedDestination
    property bool compact: false

    readonly property bool active: Boolean(airDrop && airDrop.radioActive)
    readonly property bool starting: Boolean(airDrop && airDrop.radioStarting)
    readonly property bool leaseOwned: Boolean(airDrop && airDrop.radioLeaseOwned)
    readonly property bool backendReady: Boolean(airDrop && airDrop.backendReady)
    readonly property bool confirmationRequired: Boolean(airDrop && airDrop.confirmationRequired)
    readonly property bool discovering: Boolean(airDrop && airDrop.discovering)
    readonly property int visibilityDurationSeconds: airDrop ? Number(airDrop.visibilityDurationSeconds) : 600
    readonly property int visibilityRemainingSeconds: airDrop ? Number(airDrop.visibilityRemainingSeconds) : 0
    readonly property string errorMessage: airDrop ? String(airDrop.error || "") : ""
    readonly property string radioMode: airDrop ? String(airDrop.radioMode || "") : ""

    function formatRemaining(seconds) {
        const s = Math.max(0, Math.floor(seconds))
        const minutes = Math.floor(s / 60)
        const rem = s % 60
        if (minutes > 0)
            return qsTr("%1m %2s").arg(minutes).arg(rem < 10 ? "0" + rem : String(rem))
        return qsTr("%1s").arg(rem)
    }

    function statusText() {
        if (errorMessage.length > 0 && !active)
            return qsTr("Attention needed")
        if (starting)
            return qsTr("Starting AirDrop…")
        if (leaseOwned && !active)
            return qsTr("Stopping AirDrop…")
        if (active) {
            if (discovering)
                return qsTr("Discoverable · Searching")
            return qsTr("Discoverable (Everyone)")
        }
        if (!backendReady)
            return qsTr("Connecting…")
        return qsTr("AirDrop is off")
    }

    function statusColor() {
        if (errorMessage.length > 0 && !active)
            return Kirigami.Theme.negativeTextColor
        if (active)
            return Kirigami.Theme.positiveTextColor
        if (starting || leaseOwned)
            return Kirigami.Theme.neutralTextColor
        return Kirigami.Theme.disabledTextColor
    }

    padding: Kirigami.Units.mediumSpacing

    ColumnLayout {
        anchors.fill: parent
        spacing: Kirigami.Units.smallSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.mediumSpacing

            Kirigami.Icon {
                source: root.active ? "network-wireless" : "network-wireless-disconnected"
                Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                Layout.preferredHeight: Kirigami.Units.iconSizes.medium
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.Label {
                        text: root.statusText()
                        font.bold: true
                        color: root.statusColor()
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    QQC2.Label {
                        visible: root.active && root.visibilityDurationSeconds > 0
                        text: root.visibilityRemainingSeconds > 0
                              ? qsTr("%1 left").arg(root.formatRemaining(root.visibilityRemainingSeconds))
                              : qsTr("Expiring…")
                        color: Kirigami.Theme.disabledTextColor
                        font.pointSize: Kirigami.Theme.smallFont.pointSize
                    }
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    visible: !root.compact
                    wrapMode: Text.Wrap
                    color: Kirigami.Theme.disabledTextColor
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    text: root.active
                          ? qsTr("Everyone visibility active. Contacts Only is not supported by Owly.")
                          : qsTr("Turn on AirDrop to share with nearby Apple devices set to Everyone for 10 Minutes.")
                }
            }

            QQC2.Button {
                id: toggleButton
                highlighted: !root.active && !root.leaseOwned && root.backendReady
                icon.name: (root.active || root.leaseOwned) ? "media-playback-stop"
                            : root.starting ? "view-refresh"
                            : "network-wireless"
                text: root.active ? qsTr("Turn Off")
                      : root.leaseOwned ? qsTr("Retry Stop")
                      : root.starting ? qsTr("Starting…")
                      : qsTr("Turn On")
                enabled: root.active || root.leaseOwned
                         || (root.backendReady && !root.starting && !root.confirmationRequired)
                Accessible.name: root.active ? qsTr("Turn off AirDrop") : qsTr("Turn on AirDrop")
                onClicked: {
                    if (root.active || root.leaseOwned)
                        root.airDrop.stopRadio()
                    else
                        root.airDrop.startRadio(root.selectedDestination)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !root.compact
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label {
                text: qsTr("Visibility:")
                color: Kirigami.Theme.disabledTextColor
                font.pointSize: Kirigami.Theme.smallFont.pointSize
            }

            QQC2.ComboBox {
                id: durationBox
                Layout.preferredWidth: Kirigami.Units.gridUnit * 9
                textRole: "label"
                valueRole: "seconds"
                model: [
                    { label: qsTr("10 minutes"), seconds: 600 },
                    { label: qsTr("30 minutes"), seconds: 1800 },
                    { label: qsTr("Until disabled"), seconds: 0 }
                ]
                currentIndex: {
                    if (root.visibilityDurationSeconds === 1800) return 1
                    if (root.visibilityDurationSeconds === 0) return 2
                    return 0
                }
                onActivated: root.airDrop.setVisibilityDurationSeconds(Number(currentValue))
                Accessible.name: qsTr("AirDrop visibility duration")
            }

            Item { Layout.fillWidth: true }
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: root.confirmationRequired
            type: Kirigami.MessageType.Warning
            text: qsTr("Exclusive radio mode (%1) will temporarily disconnect normal Wi-Fi while AirDrop is active.").arg(root.radioMode || qsTr("exclusive"))
            actions: [
                Kirigami.Action {
                    text: qsTr("Continue")
                    icon.name: "dialog-ok-apply"
                    onTriggered: root.airDrop.confirmRadioStart()
                },
                Kirigami.Action {
                    text: qsTr("Cancel")
                    icon.name: "dialog-cancel"
                    onTriggered: root.airDrop.stopRadio()
                }
            ]
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: root.errorMessage.length > 0
            type: Kirigami.MessageType.Error
            text: root.errorMessage
            actions: [
                Kirigami.Action {
                    visible: !root.backendReady
                    text: qsTr("Retry")
                    icon.name: "view-refresh"
                    onTriggered: root.airDrop.probe()
                }
            ]
        }
    }
}
