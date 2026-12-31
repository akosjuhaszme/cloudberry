// SPDX-License-Identifier: MIT
import bb.cascades 1.4
import bb.system 1.2

// Dropbox or iCloud Drive, whichever _cloud.show() chose. Browse and download only.
Page {
    id: cloudPage
    property variant shownItems: _cloud.items
    onShownItemsChanged: cloudPage.fillList()

    titleBar: TitleBar {
        title: _cloud.serviceName + (_cloud.signedIn && _cloud.folderTitle != _cloud.serviceName ? " · " + _cloud.folderTitle : "")
    }
    shortcuts: [
        Shortcut { key: "t"; onTriggered: cloudList.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.Smooth) },
        Shortcut { key: "b"; onTriggered: cloudList.scrollToPosition(ScrollPosition.End, ScrollAnimation.Smooth) },
        Shortcut { key: "u"; onTriggered: _cloud.goUp() },
        Shortcut { key: "r"; onTriggered: _cloud.refresh() }
    ]
    actions: [
        ActionItem {
            title: qsTr("Up")
            imageSource: "asset:///images/ic_prev.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            enabled: _cloud.signedIn && _cloud.canGoUp
            onTriggered: _cloud.goUp()
        },
        ActionItem {
            title: qsTr("Refresh")
            imageSource: "asset:///images/ic_refresh.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            enabled: _cloud.signedIn && !_cloud.busy
            onTriggered: _cloud.refresh()
        },
        MultiSelectActionItem {
            multiSelectHandler: cloudList.multiSelectHandler
        },
        ActionItem {
            title: qsTr("Sign out")
            imageSource: "asset:///images/ic_sign_out.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: _cloud.signedIn && !_cloud.busy
            onTriggered: signOutDialog.show()
        }
    ]
    attachedObjects: [
        SystemDialog {
            id: signOutDialog
            title: qsTr("Sign out of %1?").arg(_cloud.serviceName)
            body: qsTr("Files already downloaded stay on the phone.")
            confirmButton.label: qsTr("Sign out")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection)
                    _cloud.signOut();
            }
        }
    ]

    Container {
        leftPadding: ui.du(2)
        rightPadding: ui.du(2)
        topPadding: ui.du(2)

        Label {
            text: _cloud.downloadText
            visible: _cloud.downloadText != ""
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SubtitleText
        }
        Button {
            text: qsTr("Cancel download")
            visible: _cloud.downloading
            onClicked: _cloud.cancelDownload()
        }
        Button {
            text: qsTr("Open the downloaded file")
            visible: _cloud.canOpenLast
            onClicked: _cloud.openLast()
        }
        Label {
            text: _cloud.status
            visible: _cloud.status != ""
            multiline: true
        }
        // At the top folder: the way into the File Manager.
        Button {
            text: qsTr("Show in the File Manager (needs root)")
            horizontalAlignment: HorizontalAlignment.Fill
            visible: _cloud.signedIn && !_cloud.canGoUp && !_files.on
            enabled: !_files.busy
            onClicked: _files.setOn(true)
        }
        Label {
            text: _files.status
            visible: _cloud.signedIn && !_cloud.canGoUp && _files.status != ""
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SubtitleText
        }
        ActivityIndicator {
            running: _cloud.busy || _cloud.downloading
            visible: _cloud.busy || _cloud.downloading
        }

        ScrollView {
            visible: !_cloud.signedIn
            Container {
                // Dropbox, first step
                Container {
                    visible: _cloud.service == "dropbox" && _cloud.authUrl == ""
                    Label {
                        text: qsTr("CloudBerry can show and download your Dropbox files. It asks Dropbox for read access only and never sees your password.")
                        multiline: true
                    }
                    Container {
                        visible: !_cloud.hasAppKey
                        Label {
                            text: qsTr("This build has no Dropbox app key. Make a free app at dropbox.com/developers and enter its App key:")
                            multiline: true
                        }
                        TextField {
                            id: keyField
                            hintText: qsTr("App key")
                        }
                        Button {
                            text: qsTr("Save the key")
                            onClicked: _cloud.setAppKey(keyField.text)
                        }
                    }
                    Button {
                        text: qsTr("Sign in to Dropbox")
                        horizontalAlignment: HorizontalAlignment.Fill
                        visible: _cloud.hasAppKey
                        enabled: !_cloud.busy
                        onClicked: _cloud.startDropbox()
                    }
                }
                // Dropbox, second step
                Container {
                    visible: _cloud.service == "dropbox" && _cloud.authUrl != ""
                    Label {
                        text: _cloud.authLocal ? qsTr("Scan this with another phone on the same Wi-Fi. The page that opens leads to Dropbox; paste the code from Dropbox there, and this phone does the rest. Nothing to type here.")
                            : qsTr("Scan this with another phone, allow CloudBerry at Dropbox, then enter the code it shows here. With Wi-Fi switched on you do not need to type it.")
                        multiline: true
                    }
                    ImageView {
                        imageSource: _cloud.authImage
                        visible: _cloud.authImage != ""
                        horizontalAlignment: HorizontalAlignment.Center
                        scalingMethod: ScalingMethod.AspectFit
                        preferredWidth: 700
                        preferredHeight: 700
                    }
                    Button {
                        text: qsTr("The other phone is not on this Wi-Fi")
                        horizontalAlignment: HorizontalAlignment.Fill
                        visible: _cloud.authLocal
                        onClicked: _cloud.showDirectCode()
                    }
                    Label {
                        text: qsTr("Or without another phone: open Dropbox in this phone's browser, copy the code and come back. CloudBerry takes it from the clipboard. The browser may be too old for Dropbox.")
                        multiline: true
                    }
                    Container {
                        layout: StackLayout {
                            orientation: LayoutOrientation.LeftToRight
                        }
                        Button {
                            text: qsTr("Send the link")
                            onClicked: _cloud.shareAuthUrl()
                        }
                        Button {
                            text: qsTr("Open it here")
                            onClicked: _cloud.openAuthUrl()
                        }
                    }
                    Button {
                        text: qsTr("Paste the code")
                        horizontalAlignment: HorizontalAlignment.Fill
                        enabled: !_cloud.busy
                        onClicked: _cloud.pasteDropboxCode()
                    }
                    TextField {
                        id: dropboxCodeField
                        hintText: qsTr("Or type the code from Dropbox")
                        // No capital letters or corrections by the phone.
                        inputMode: TextFieldInputMode.Url
                        input.submitKey: SubmitKey.Submit
                        input.onSubmitted: _cloud.finishDropbox(dropboxCodeField.text)
                    }
                    Button {
                        text: qsTr("Finish sign-in")
                        horizontalAlignment: HorizontalAlignment.Fill
                        enabled: !_cloud.busy
                        onClicked: _cloud.finishDropbox(dropboxCodeField.text)
                    }
                    Button {
                        text: qsTr("Cancel")
                        horizontalAlignment: HorizontalAlignment.Fill
                        enabled: !_cloud.busy
                        onClicked: {
                            dropboxCodeField.text = "";
                            _cloud.cancelSignIn();
                        }
                    }
                }
                // iCloud, first step
                Container {
                    visible: _cloud.service == "icloud" && !_cloud.needCode
                    Label {
                        text: qsTr("Uses the same sign-in as icloud.com, not an official Apple interface. The password is not stored, so Apple asks for it again from time to time. CloudBerry only reads your iCloud Drive.")
                        multiline: true
                    }
                    TextField {
                        id: appleField
                        hintText: qsTr("Apple Account (e-mail address)")
                        inputMode: TextFieldInputMode.EmailAddress
                        text: _cloud.account
                    }
                    TextField {
                        id: applePasswordField
                        hintText: qsTr("Password (not an app-specific one)")
                        inputMode: TextFieldInputMode.Password
                        input.submitKey: SubmitKey.Submit
                        input.onSubmitted: cloudPage.signInApple()
                    }
                    Button {
                        text: qsTr("Sign in to iCloud")
                        horizontalAlignment: HorizontalAlignment.Fill
                        enabled: !_cloud.busy
                        onClicked: cloudPage.signInApple()
                    }
                }
                // iCloud, second step
                Container {
                    visible: _cloud.needCode
                    Label {
                        text: qsTr("Allow the sign-in on your iPhone, iPad or Mac and type the six-digit code it shows. Do not close CloudBerry until then.")
                        multiline: true
                    }
                    TextField {
                        id: appleCodeField
                        hintText: qsTr("Six-digit code")
                        inputMode: TextFieldInputMode.NumbersAndPunctuation
                        input.submitKey: SubmitKey.Submit
                        input.onSubmitted: cloudPage.sendAppleCode()
                    }
                    Button {
                        text: qsTr("Finish sign-in")
                        horizontalAlignment: HorizontalAlignment.Fill
                        enabled: !_cloud.busy
                        onClicked: cloudPage.sendAppleCode()
                    }
                    Button {
                        text: qsTr("Show a new code on my devices")
                        horizontalAlignment: HorizontalAlignment.Fill
                        enabled: !_cloud.busy
                        onClicked: _cloud.appleNewCode()
                    }
                    Button {
                        text: qsTr("No code? Get a text message")
                        horizontalAlignment: HorizontalAlignment.Fill
                        enabled: !_cloud.busy
                        onClicked: _cloud.appleSms()
                    }
                    Button {
                        text: qsTr("Cancel")
                        horizontalAlignment: HorizontalAlignment.Fill
                        enabled: !_cloud.busy
                        onClicked: _cloud.cancelSignIn()
                    }
                }
            }
        }

        ListView {
            id: cloudList
            visible: _cloud.signedIn
            dataModel: ArrayDataModel {
                id: cloudModel
            }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        title: ListItemData.title
                        description: ListItemData.description
                        status: ListItemData.folder ? "›" : ""
                    }
                }
            ]
            multiSelectAction: MultiSelectActionItem {
            }
            multiSelectHandler {
                status: qsTr("Select files")
                actions: [
                    ActionItem {
                        title: qsTr("Download")
                        imageSource: "asset:///images/ic_download.png"
                        onTriggered: _cloud.downloadMany(cloudPage.selectedIndexes())
                    }
                ]
            }
            onSelectionChanged: {
                var n = cloudList.selectionList().length;
                cloudList.multiSelectHandler.status = n > 0 ? qsTr("%1 selected").arg(n) : qsTr("Select files");
            }
            onTriggered: {
                if (cloudList.multiSelectHandler.active)
                    return;
                var item = cloudModel.data(indexPath);
                if (item.folder)
                    _cloud.openFolder(item.index);
                else
                    _cloud.downloadMany([item.index]);
            }
        }
    }

    function signInApple() {
        _cloud.signInApple(appleField.text, applePasswordField.text);
        applePasswordField.text = "";
    }

    function sendAppleCode() {
        _cloud.appleCode(appleCodeField.text);
        appleCodeField.text = "";
    }

    function selectedIndexes() {
        var sel = cloudList.selectionList();
        var out = [];
        for (var i = 0; i < sel.length; ++i)
            out.push(cloudModel.data(sel[i]).index);
        return out;
    }

    function fillList() {
        cloudModel.clear();
        var list = _cloud.items;
        for (var i = 0; i < list.length; ++i)
            cloudModel.append(list[i]);
    }

    onCreationCompleted: cloudPage.fillList()
}
