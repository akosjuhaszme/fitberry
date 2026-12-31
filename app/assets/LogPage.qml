// SPDX-License-Identifier: MIT
import bb.cascades 1.4

// Diagnostic log, newest line first. It never contains the API key, the server
// address or food names, so it can be shared when reporting a problem.
Page {
    id: logPage
    titleBar: TitleBar {
        title: qsTr("Log")
    }
    actions: [
        ActionItem {
            title: qsTr("Copy log")
            imageSource: "asset:///images/ic_copy.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                if (_sparky.copyLog())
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
            text: _sparky.logText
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
