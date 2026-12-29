// SPDX-License-Identifier: MIT
import bb.cascades 1.4

// Contacts and text messages into files, and those files to MEGA.
Page {
    id: backupPage
    property bool uploadAsked: false
    titleBar: TitleBar {
        title: qsTr("Phone backup")
    }
    ScrollView {
        Container {
            leftPadding: ui.du(2)
            rightPadding: ui.du(2)
            topPadding: ui.du(2)
            bottomPadding: ui.du(2)
            Label {
                text: qsTr("Saves the phone's contacts and text messages as files in Documents. Nothing on the phone is changed.")
                multiline: true
            }
            CheckBox {
                id: contactsBox
                text: qsTr("Contacts (.vcf)")
                checked: true
                enabled: !_backup.running
            }
            CheckBox {
                id: messagesBox
                text: qsTr("Text messages (.xml)")
                checked: true
                enabled: !_backup.running
            }
            Button {
                topMargin: ui.du(2)
                text: _backup.running ? qsTr("Stop") : qsTr("Save to the phone")
                horizontalAlignment: HorizontalAlignment.Fill
                enabled: _backup.running || contactsBox.checked || messagesBox.checked
                onClicked: {
                    if (_backup.running) {
                        _backup.cancel();
                    } else {
                        backupPage.uploadAsked = false;
                        _backup.start(contactsBox.checked, messagesBox.checked);
                    }
                }
            }
            Label {
                text: _backup.status
                visible: _backup.status != ""
                multiline: true
            }
            Button {
                text: qsTr("Upload to MEGA")
                visible: !_backup.running && _backup.files.length > 0 && !backupPage.uploadAsked
                horizontalAlignment: HorizontalAlignment.Fill
                enabled: _mega.loggedIn && !_mega.busy
                onClicked: {
                    uploadLabel.text = _mega.uploadBackup(_backup.files);
                    backupPage.uploadAsked = uploadLabel.text == "";
                }
            }
            Label {
                id: uploadLabel
                visible: text != ""
                multiline: true
            }
            Label {
                text: _mega.downloadText
                visible: backupPage.uploadAsked && _mega.downloadText != ""
                multiline: true
            }
            Divider {
            }
            Label {
                text: qsTr("The files are not encrypted on the phone: other apps with access to your files can read them. MEGA encrypts them when they are uploaded, into the folder “Phone backup”.\n\nTo bring contacts back, open the .vcf file on the phone. Text messages cannot be put back on a BlackBerry 10 phone; the .xml file has the format of the Android app SMS Backup & Restore. Pictures in messages are not saved.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
    }
}
