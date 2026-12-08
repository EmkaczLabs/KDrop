import QtQuick
import org.kde.kirigami as Kirigami

Kirigami.ApplicationWindow {
    id: root
    title: qsTr("KDrop")
    width: 720
    height: 520
    visible: true

    pageStack.initialPage: Kirigami.Page {
        title: qsTr("AirDrop")
        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - Kirigami.Units.largeSpacing * 4
            icon.name: "document-send"
            text: qsTr("KDrop is being set up")
            explanation: qsTr("Backend integration and transfer controls are under development.")
        }
    }
}
