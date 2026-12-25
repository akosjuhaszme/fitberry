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
                text: "FitBerry · " + _sparky.dateText
                textStyle.color: Color.create("#c6d0de")
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            Label {
                text: _sparky.totalText != "" ? _sparky.totalText : qsTr("No diary yet")
                multiline: true
                textStyle.color: Color.White
                textStyle.base: SystemDefaults.TextStyles.TitleText
            }
            Label {
                visible: _sparky.macroText != ""
                text: _sparky.macroText
                multiline: true
                textStyle.color: Color.create("#c6d0de")
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            Label {
                visible: _sparky.waterText != ""
                text: _sparky.waterText
                multiline: true
                textStyle.color: Color.White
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
                text: _sparky.totalText != "" ? _sparky.totalText : "FitBerry"
                textStyle.color: Color.White
                textStyle.base: SystemDefaults.TextStyles.BodyText
            }
            Label {
                visible: _sparky.waterText != ""
                text: _sparky.waterText
                textStyle.color: Color.create("#c6d0de")
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
    }
}
