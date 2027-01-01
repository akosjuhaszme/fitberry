// SPDX-License-Identifier: MIT
import bb.cascades 1.4

// What the app is, how to use it, and what changed (Changelog.qml).
Page {
    id: aboutPage
    property variant navPane // set by main.qml
    titleBar: TitleBar {
        title: qsTr("About")
    }
    attachedObjects: [
        ComponentDefinition {
            id: feedbackPageDefinition
            source: "asset:///FeedbackPage.qml"
        },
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
                uri: "https://github.com/akosjuhaszme/fitberry"
                invokeTargetId: "sys.browser"
            }
        }
    ]
    Container {
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            leftPadding: ui.du(2)
            rightPadding: ui.du(2)
            topPadding: ui.du(1)
            bottomPadding: ui.du(1)
            SegmentedControl {
                id: tabs
                horizontalAlignment: HorizontalAlignment.Fill
                Option {
                    text: qsTr("About")
                    selected: true
                }
                Option {
                    text: qsTr("Help")
                }
                Option {
                    text: qsTr("Changelog")
                }
                onSelectedIndexChanged: scroller.scrollToPoint(0, 0, ScrollAnimation.None)
            }
        }
        ScrollView {
            id: scroller
            horizontalAlignment: HorizontalAlignment.Fill
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                bottomPadding: ui.du(3)

                // About
                Container {
                    visible: tabs.selectedIndex == 0
                    horizontalAlignment: HorizontalAlignment.Fill
                    Container {
                        horizontalAlignment: HorizontalAlignment.Fill
                        leftPadding: ui.du(2)
                        rightPadding: ui.du(2)
                        topPadding: ui.du(2)
                        bottomPadding: ui.du(2)
                        ImageView {
                            imageSource: "asset:///icon.png"
                            horizontalAlignment: HorizontalAlignment.Center
                            scalingMethod: ScalingMethod.AspectFit
                            preferredWidth: ui.du(11)
                            preferredHeight: ui.du(11)
                        }
                        Label {
                            text: "FitBerry"
                            textStyle.base: SystemDefaults.TextStyles.BigText
                            horizontalAlignment: HorizontalAlignment.Center
                        }
                        Label {
                            text: qsTr("Version %1").arg(_feedback.version)
                            horizontalAlignment: HorizontalAlignment.Center
                        }
                        Label {
                            text: qsTr("Food diary for your own SparkyFitness server")
                            multiline: true
                            horizontalAlignment: HorizontalAlignment.Center
                            textStyle.base: SystemDefaults.TextStyles.SubtitleText
                            textStyle.textAlign: TextAlign.Center
                        }
                    }
                    InfoSection {
                        title: qsTr("About")
                        text: qsTr("Calories, macros and water of the day, with food search, barcode scan and recipes. It needs a SparkyFitness server of your own.")
                    }
                    InfoSection {
                        title: qsTr("Your data")
                        text: qsTr("FitBerry talks only to your server. The API key stays on the phone and is never written to the log.")
                    }
                    InfoSection {
                        title: qsTr("Licence")
                        text: qsTr("Free software under the MIT licence. Uses Mbed TLS (Apache-2.0). It contains no SparkyFitness code.")
                    }
                    Container {
                        horizontalAlignment: HorizontalAlignment.Fill
                        leftPadding: ui.du(2)
                        rightPadding: ui.du(2)
                        bottomPadding: ui.du(2)
                        Button {
                            text: qsTr("Bug report / feedback")
                            horizontalAlignment: HorizontalAlignment.Fill
                            onClicked: aboutPage.navPane.push(feedbackPageDefinition.createObject())
                        }
                        Button {
                            text: qsTr("Source code on GitHub")
                            horizontalAlignment: HorizontalAlignment.Fill
                            onClicked: repoInvoke.trigger("bb.action.OPEN")
                        }
                    }
                    InfoSection {
                        title: qsTr("Support the project")
                        text: qsTr("If FitBerry is useful to you, you can support its development on Ko-fi. Scan the code with another phone or open the link.")
                    }
                    Container {
                        horizontalAlignment: HorizontalAlignment.Fill
                        leftPadding: ui.du(2)
                        rightPadding: ui.du(2)
                        // White edge, so that other phones can read the code in the dark theme too.
                        Container {
                            horizontalAlignment: HorizontalAlignment.Center
                            background: Color.White
                            leftPadding: ui.du(1)
                            rightPadding: ui.du(1)
                            topPadding: ui.du(1)
                            bottomPadding: ui.du(1)
                            ImageView {
                                imageSource: "asset:///images/kofi_qr.png"
                                scalingMethod: ScalingMethod.AspectFit
                                preferredWidth: 370
                                preferredHeight: 370
                            }
                        }
                        Label {
                            text: "ko-fi.com/akosjuhaszme"
                            horizontalAlignment: HorizontalAlignment.Center
                        }
                        Button {
                            text: qsTr("Open Ko-fi")
                            horizontalAlignment: HorizontalAlignment.Fill
                            onClicked: kofiInvoke.trigger("bb.action.OPEN")
                        }
                    }
                }

                // Help
                Container {
                    visible: tabs.selectedIndex == 1
                    horizontalAlignment: HorizontalAlignment.Fill
                    InfoSection {
                        title: qsTr("Setting up")
                        text: qsTr("In the SparkyFitness web app, make an API key (Settings > API keys).") + "\n" +
                          qsTr("Here: swipe down from the top > Settings, enter the server's address and the key, and tap Save.")
                    }
                    InfoSection {
                        title: qsTr("Logging food")
                        text: qsTr("Search food: your own library and Open Food Facts. The page also has the barcode scanner and New food.") + "\n" +
                          qsTr("Menu of the first page: copy a meal, recipes, share the day.") + "\n" +
                          qsTr("Tap an entry to change it, hold it to delete it.")
                    }
                    InfoSection {
                        title: qsTr("Keys")
                        text: qsTr("S: search food") + "\n" +
                          qsTr("N / P: next / previous day") + "\n" +
                          qsTr("G: today") + "\n" +
                          qsTr("W: one drink of water") + "\n" +
                          qsTr("C: copy a meal") + "\n" +
                          qsTr("M: recipes") + "\n" +
                          qsTr("R: refresh") + "\n" +
                          qsTr("T / B: top / bottom of the list") + "\n" +
                          qsTr("The keys do not work while you are typing in a field.")
                    }
                }

                // Changelog
                Changelog {
                    visible: tabs.selectedIndex == 2
                }
            }
        }
    }
}
