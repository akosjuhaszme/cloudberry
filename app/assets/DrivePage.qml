// SPDX-License-Identifier: MIT
import bb.cascades 1.4

Page {
    id: drivePage
    titleBar: TitleBar {
        title: qsTr("File Manager and camera")
    }
    actions: [
        ActionItem {
            title: qsTr("Sync now")
            imageSource: "asset:///images/ic_refresh.png"
            ActionBar.placement: ActionBarPlacement.Signature
            enabled: !_mega.driveSyncing && (_mega.offlineCount > 0 || _mega.cameraUpload)
            onTriggered: _mega.syncDrive()
        }
    ]
    property bool wholeOn: _files.on
    onWholeOnChanged: wholeToggle.checked = wholeOn
    ScrollView {
    Container {
        leftPadding: ui.du(2)
        rightPadding: ui.du(2)
        topPadding: ui.du(2)
        Label {
            text: qsTr("Mark folders or files as “Always available” (hold an item, or select several). They are copied to the phone and appear in the File Manager under MEGA offline, also without a network. New files you put into a marked folder on the phone are uploaded, and files you edit on the phone go up as a new MEGA version. If a file changed on both sides, both copies are kept. Nothing is deleted on either side.")
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
        Container {
            topPadding: ui.du(1)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            Label {
                text: qsTr("Show MEGA offline in the File Manager (needs root)")
                multiline: true
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
            }
            ToggleButton {
                id: showToggle
                checked: _mega.driveRegistered
                onCheckedChanged: {
                    if (checked != _mega.driveRegistered)
                        _mega.showDrive(checked);
                }
            }
        }
        Container {
            topPadding: ui.du(1)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            Label {
                text: qsTr("Upload new camera pictures to “Camera Uploads” on MEGA")
                multiline: true
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
            }
            ToggleButton {
                checked: _mega.cameraUpload
                onCheckedChanged: _mega.cameraUpload = checked
            }
        }
        Container {
            topPadding: ui.du(1)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            Button {
                text: _mega.backgroundMinutes > 0 ? qsTr("Background: every %1 min").arg(_mega.backgroundMinutes) : qsTr("Background: off")
                onClicked: _mega.nextBackgroundInterval()
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
            }
            Button {
                text: qsTr("Test")
                preferredWidth: ui.du(16)
                onClicked: _mega.tryBackgroundNow()
            }
        }
        Label {
            text: _mega.backgroundLast != "" ? qsTr("Last background sync: %1").arg(_mega.backgroundLast) : qsTr("No background sync yet. Open this app once after installing it so the timer is set.")
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
        Label {
            text: _mega.driveStatus
            visible: _mega.driveStatus != ""
            multiline: true
        }
        Header {
            title: qsTr("Everything, without copies")
        }
        Label {
            text: qsTr("Dropbox, iCloud and MEGA each get their own entry in the File Manager, as far as you are signed in. Folders are listed when you open them and a file is downloaded only when you tap it, so the phone must be online. Read-only for now. A small background service stays running while this is on. Switching it restarts the File Manager's own cloud service (BlackBerry Link uses it too).")
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
        Container {
            topPadding: ui.du(1)
            bottomPadding: ui.du(1)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            Label {
                text: qsTr("Show the clouds in the File Manager (needs root)")
                multiline: true
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
            }
            ToggleButton {
                id: wholeToggle
                checked: _files.on
                enabled: !_files.busy
                onCheckedChanged: {
                    if (checked != _files.on)
                        _files.setOn(checked);
                }
            }
        }
        Label {
            text: _files.status
            visible: _files.status != ""
            multiline: true
        }
        Header {
            title: qsTr("Always available: tap to remove the mark")
        }
        ListView {
            preferredHeight: ui.du(60)
            dataModel: ArrayDataModel {
                id: offlineModel
            }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        title: ListItemData.title
                        description: ListItemData.description
                    }
                }
            ]
            onTriggered: _mega.setOffline([offlineModel.data(indexPath).handle], false)
        }
    }
    }
    function fill() {
        offlineModel.clear();
        var list = _mega.offlineItems();
        for (var i = 0; i < list.length; ++i)
            offlineModel.append(list[i]);
    }
    onCreationCompleted: {
        _mega.driveChanged.connect(drivePage.fill);
        drivePage.fill();
    }
}
