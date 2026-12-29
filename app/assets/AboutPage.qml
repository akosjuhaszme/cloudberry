// SPDX-License-Identifier: MIT
import bb.cascades 1.4

Page {
    id: aboutPage
    titleBar: TitleBar {
        title: qsTr("About")
    }
    attachedObjects: [
        Invocation {
            id: kofiInvoke
            query: InvokeQuery {
                uri: "https://ko-fi.com/akosjuhaszme"
                invokeTargetId: "sys.browser"
            }
        },
        Invocation {
            id: repoInvoke
            query: InvokeQuery {
                uri: "https://github.com/akosjuhaszme"
                invokeTargetId: "sys.browser"
            }
        }
    ]
    ScrollView {
        Container {
            leftPadding: ui.du(3)
            rightPadding: ui.du(3)
            topPadding: ui.du(3)
            bottomPadding: ui.du(3)
            Label {
                text: "CloudBerry"
                textStyle.base: SystemDefaults.TextStyles.BigText
                horizontalAlignment: HorizontalAlignment.Center
            }
            Label {
                text: qsTr("Native BlackBerry 10 client for MEGA, Dropbox and iCloud Drive. Not affiliated with MEGA, Dropbox or Apple. Free software under the MIT licence.")
                multiline: true
                horizontalAlignment: HorizontalAlignment.Center
                textStyle.textAlign: TextAlign.Center
            }
            Button {
                text: qsTr("Source code on GitHub")
                horizontalAlignment: HorizontalAlignment.Center
                onClicked: repoInvoke.trigger("bb.action.OPEN")
            }
            Divider {
            }
            Label {
                text: qsTr("Support the project")
                textStyle.base: SystemDefaults.TextStyles.TitleText
                horizontalAlignment: HorizontalAlignment.Center
            }
            Label {
                text: qsTr("If CloudBerry is useful to you, you can support its development on Ko-fi. Scan the code with another phone or open the link.")
                multiline: true
                horizontalAlignment: HorizontalAlignment.Center
                textStyle.textAlign: TextAlign.Center
            }
            ImageView {
                imageSource: "asset:///images/kofi_qr.png"
                horizontalAlignment: HorizontalAlignment.Center
                scalingMethod: ScalingMethod.AspectFit
                preferredWidth: 370
                preferredHeight: 370
            }
            Label {
                text: "ko-fi.com/akosjuhaszme"
                horizontalAlignment: HorizontalAlignment.Center
            }
            Button {
                text: qsTr("Open Ko-fi")
                horizontalAlignment: HorizontalAlignment.Center
                onClicked: kofiInvoke.trigger("bb.action.OPEN")
            }
        }
    }
}
