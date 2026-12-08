import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.ApplicationWindow {
    id: root
    title: qsTr("KDrop")
    width: 720
    height: 560
    visible: true

    pageStack.initialPage: Kirigami.Page {
        title: qsTr("AirDrop")

        Column {
            anchors.centerIn: parent
            width: Math.min(parent.width - Kirigami.Units.largeSpacing * 4, Kirigami.Units.gridUnit * 36)
            spacing: Kirigami.Units.largeSpacing

            Kirigami.Heading {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("KDrop is being set up")
            }
            QQC2.Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: backend.mock
                      ? qsTr("Mock mode is active. No wireless hardware will be accessed.")
                      : qsTr("Radio diagnostics are read-only. Transfer controls are under development.")
            }
            QQC2.Button {
                anchors.horizontalCenter: parent.horizontalCenter
                text: backend.busy ? qsTr("Checking…") : qsTr("Check radio diagnostics")
                enabled: !backend.busy
                onClicked: backend.requestDiagnostics()
            }
            QQC2.BusyIndicator {
                anchors.horizontalCenter: parent.horizontalCenter
                running: backend.busy
                visible: running
            }
            Kirigami.InlineMessage {
                width: parent.width
                visible: backend.error.length > 0
                type: Kirigami.MessageType.Error
                text: backend.error
            }
            Kirigami.FormLayout {
                width: parent.width
                visible: Object.keys(backend.diagnostics).length > 0
                QQC2.Label { Kirigami.FormData.label: qsTr("Adapter:"); text: backend.diagnostics.driver || qsTr("Unknown") }
                QQC2.Label { Kirigami.FormData.label: qsTr("Mode:"); text: backend.diagnostics.mode || qsTr("Unknown") }
                QQC2.Label { Kirigami.FormData.label: qsTr("Status:"); text: backend.diagnostics.status || qsTr("Unknown") }
                Repeater {
                    model: backend.diagnostics.issues || []
                    delegate: QQC2.Label {
                        Kirigami.FormData.label: qsTr("Notice:")
                        text: modelData
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }
            }
        }
    }
}
