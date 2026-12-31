// SPDX-License-Identifier: MIT
import bb.cascades 1.4

// Diagnostic log, newest line first. It never contains the password, keys,
// session id or e-mail address, so it can be shared when reporting a problem.
Page {
    id: logPage
    property string serviceLog: _files.logText()
    titleBar: TitleBar {
        title: qsTr("Log")
    }
    actions: [
        ActionItem {
            title: qsTr("Copy log")
            imageSource: "asset:///images/ic_copy.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                if (_mega.copyLog())
                    copiedLabel.visible = true;
            }
        }
    ]
    Container {
        leftPadding: ui.du(1)
        rightPadding: ui.du(1)
        topPadding: ui.du(1)
        Label {
            id: copiedLabel
            text: qsTr("Copied to the clipboard.")
            visible: false
        }
        TextArea {
            text: _mega.logText + (logPage.serviceLog != "" ? "\n\n" + qsTr("File Manager service:") + "\n" + logPage.serviceLog : "")
            editable: false
            textStyle.fontFamily: "Courier"
            textStyle.base: SystemDefaults.TextStyles.SmallText
            verticalAlignment: VerticalAlignment.Fill
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
        }
    }
}
