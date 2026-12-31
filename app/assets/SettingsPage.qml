// SPDX-License-Identifier: MIT
import bb.cascades 1.4

Page {
    id: settingsPage
    property bool disposable: true // main.qml destroys it when it closes
    property variant navPane // set by main.qml
    titleBar: TitleBar {
        title: qsTr("Settings")
    }
    attachedObjects: [
        ComponentDefinition {
            id: drivePageDefinition
            source: "asset:///DrivePage.qml"
        },
        ComponentDefinition {
            id: logPageDefinition
            source: "asset:///LogPage.qml"
        }
    ]
    ScrollView {
        Container {
            leftPadding: ui.du(2)
            rightPadding: ui.du(2)
            topPadding: ui.du(2)
            bottomPadding: ui.du(2)
            Header {
                title: "MEGA"
            }
            Label {
                text: qsTr("Files that are always available, the MEGA entry in the File Manager, camera upload and background sync.")
                multiline: true
            }
            Button {
                text: qsTr("MEGA drive and camera upload")
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: settingsPage.navPane.push(drivePageDefinition.createObject())
            }
            Header {
                topMargin: ui.du(3)
                title: qsTr("Problem report")
            }
            Label {
                text: qsTr("What the app did last. No passwords, keys or e-mail addresses.")
                multiline: true
            }
            Button {
                text: qsTr("Open the log")
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: settingsPage.navPane.push(logPageDefinition.createObject())
            }
        }
    }
}
