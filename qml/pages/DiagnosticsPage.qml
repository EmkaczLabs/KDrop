pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.ScrollablePage {
    id: root

    required property var service
    required property var airDrop

    objectName: "kdrop-session-diagnostics-page"
    title: qsTr("Diagnostics")
    padding: Kirigami.Units.largeSpacing

    readonly property var report: root.service ? (root.service.diagnostics || ({})) : ({})
    readonly property var radioCard: report.card || ({})
    readonly property bool hasDiagnostics: Object.keys(report).length > 0
    readonly property string diagnosticsDisplayText: root.airDrop ? String(root.airDrop.sessionDiagnostics || "") : ""

    actions: [
        Kirigami.Action {
            text: root.service && root.service.busy ? qsTr("Checking…") : qsTr("Re-check hardware")
            icon.name: "view-refresh"
            enabled: root.service && !root.service.busy
            onTriggered: root.service.requestDiagnostics()
        }
    ]

    ColumnLayout {
        width: root.availableWidth
        spacing: Kirigami.Units.largeSpacing

        QQC2.Frame {
            Layout.fillWidth: true
            padding: Kirigami.Units.mediumSpacing

            Kirigami.FormLayout {
                anchors.fill: parent

                Kirigami.Heading {
                    Kirigami.FormData.isSection: true
                    text: qsTr("Wireless adapter & Owly")
                }

                QQC2.Label {
                    Kirigami.FormData.label: qsTr("Owly status:")
                    text: root.hasDiagnostics
                          ? (root.report.ready ? qsTr("Ready") : qsTr("Attention needed"))
                          : qsTr("Not probed yet")
                }

                QQC2.Label {
                    Kirigami.FormData.label: qsTr("Owly version:")
                    text: root.report.owlyVersion ? String(root.report.owlyVersion) : qsTr("Unavailable")
                }

                QQC2.Label {
                    Kirigami.FormData.label: qsTr("Station & driver:")
                    text: root.report.station
                          ? qsTr("%1 (%2)").arg(String(root.report.station)).arg(String(root.radioCard.driver || qsTr("unknown")))
                          : qsTr("Unavailable")
                }

                QQC2.Label {
                    Kirigami.FormData.label: qsTr("Radio mode:")
                    text: root.report.mode
                          ? qsTr("%1 · channel %2").arg(String(root.report.mode)).arg(String(root.report.channel || "-"))
                          : qsTr("Unavailable")
                }

                QQC2.Label {
                    Kirigami.FormData.label: qsTr("Receiver & discovery:")
                    text: root.airDrop && root.airDrop.radioActive
                          ? (root.airDrop.discovering ? qsTr("Active · searching") : qsTr("Active · listening"))
                          : qsTr("Off")
                }
            }
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            type: Kirigami.MessageType.Information
            text: qsTr("Exclusive mode temporarily disconnects normal Wi-Fi on single-radio adapters while AirDrop is active. UFW must allow TCP port 8771 from fe80::/10 on awdl0 for incoming offers.")
        }

        QQC2.Frame {
            Layout.fillWidth: true
            padding: Kirigami.Units.mediumSpacing

            ColumnLayout {
                anchors.fill: parent
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Heading {
                    level: 3
                    text: qsTr("Sanitized session diagnostics")
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Kirigami.Theme.disabledTextColor
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    text: qsTr("Device names, IPv6 addresses, filenames, and paths are excluded.")
                }

                QQC2.TextArea {
                    id: diagnosticsArea
                    Layout.fillWidth: true
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 12
                    readOnly: true
                    wrapMode: TextEdit.Wrap
                    font.family: "monospace"
                    text: root.diagnosticsDisplayText.length > 0
                          ? root.diagnosticsDisplayText
                          : qsTr("No backend session diagnostics recorded yet.")
                }

                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    QQC2.Button {
                        text: qsTr("Copy diagnostics")
                        icon.name: "edit-copy"
                        enabled: diagnosticsArea.text.length > 0
                        onClicked: {
                            diagnosticsArea.selectAll()
                            diagnosticsArea.copy()
                            diagnosticsArea.deselect()
                        }
                    }
                }
            }
        }
    }
}
