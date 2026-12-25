// SPDX-License-Identifier: MIT
// Active Frame: what the minimised app shows on the home screen.
// The Passport has two sizes and wants a MultiCover with one cover for each.
import bb.cascades 1.4

MultiCover {
    SceneCover {
        MultiCover.level: CoverDetailLevel.High
        content: Container {
            background: Color.create("#24304a")
            leftPadding: 20
            rightPadding: 20
            topPadding: 16
            Label {
                text: "CloudBerry"
                textStyle.color: Color.White
                textStyle.base: SystemDefaults.TextStyles.TitleText
            }
            Label {
                text: _mega.loggedIn ? _mega.folderTitle : qsTr("Not signed in")
                textStyle.color: Color.create("#c6d0de")
                textStyle.base: SystemDefaults.TextStyles.BodyText
            }
            Label {
                visible: _mega.downloadText != ""
                text: _mega.downloadText
                multiline: true
                textStyle.color: Color.White
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            Label {
                visible: _mega.loggedIn && _mega.downloadText == "" && _mega.backgroundLast != ""
                text: qsTr("Last background sync: %1").arg(_mega.backgroundLast)
                multiline: true
                textStyle.color: Color.create("#c6d0de")
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
    }
    SceneCover {
        MultiCover.level: CoverDetailLevel.Medium
        content: Container {
            background: Color.create("#24304a")
            leftPadding: 16
            rightPadding: 16
            topPadding: 8
            Label {
                text: "CloudBerry"
                textStyle.color: Color.White
                textStyle.base: SystemDefaults.TextStyles.BodyText
            }
            Label {
                text: _mega.downloadText != "" ? _mega.downloadText : (_mega.loggedIn ? _mega.folderTitle : qsTr("Not signed in"))
                textStyle.color: Color.create("#c6d0de")
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
    }
}
