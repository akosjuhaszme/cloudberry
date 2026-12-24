// SPDX-License-Identifier: MIT
import bb.cascades 1.4

Page {
    id: drivePage
    titleBar: TitleBar {
        title: qsTr("MEGA drive")
    }
    actions: [
        ActionItem {
            title: qsTr("Sync now")
            imageSource: "asset:///images/ic_refresh.png"
            ActionBar.placement: ActionBarPlacement.Signature
            enabled: !_mega.driveSyncing && _mega.offlineCount > 0
            onTriggered: _mega.syncDrive()
        }
    ]
    Container {
        leftPadding: ui.du(2)
        rightPadding: ui.du(2)
        topPadding: ui.du(2)
        Label {
            text: qsTr("Mark folders or files as “Always available” (hold an item, or select several). They are copied to the phone and appear in the File Manager under MEGA, also offline. New files you put into a marked folder on the phone are uploaded. Nothing is deleted on either side.")
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
        Container {
            topPadding: ui.du(1)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            Label {
                text: qsTr("Show in the File Manager (needs root)")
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
        Label {
            text: _mega.driveStatus
            visible: _mega.driveStatus != ""
            multiline: true
        }
        Header {
            title: qsTr("Always available: tap to remove the mark")
        }
        ListView {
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
