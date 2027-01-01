// SPDX-License-Identifier: MIT
import bb.cascades 1.4

// A heading with a block of text under it (About, Help, Changelog).
Container {
    id: section
    property string title: ""
    property string text: ""
    property bool strong: false
    horizontalAlignment: HorizontalAlignment.Fill
    bottomPadding: ui.du(2)
    Header {
        title: section.title
    }
    Container {
        horizontalAlignment: HorizontalAlignment.Fill
        leftPadding: ui.du(2)
        rightPadding: ui.du(2)
        topPadding: ui.du(1.5)
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            background: Color.create("#22808080") // works in the light and the dark theme
            leftPadding: ui.du(2)
            rightPadding: ui.du(2)
            topPadding: ui.du(1.5)
            bottomPadding: ui.du(1.5)
            Label {
                text: section.text
                multiline: true
                textStyle.fontWeight: section.strong ? FontWeight.Bold : FontWeight.Normal
            }
        }
    }
}
