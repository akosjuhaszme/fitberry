// SPDX-License-Identifier: MIT
import bb.cascades 1.4
import bb.system 1.2

NavigationPane {
    id: nav

    attachedObjects: [
        ComponentDefinition {
            id: searchPageDefinition
            source: "asset:///SearchPage.qml"
        },
        ComponentDefinition {
            id: scanPageDefinition
            source: "asset:///ScanPage.qml"
        },
        ComponentDefinition {
            id: newFoodPageDefinition
            source: "asset:///NewFoodPage.qml"
        },
        ComponentDefinition {
            id: copyMealPageDefinition
            source: "asset:///CopyMealPage.qml"
        },
        ComponentDefinition {
            id: recipesPageDefinition
            source: "asset:///RecipesPage.qml"
        },
        ComponentDefinition {
            id: newRecipePageDefinition
            source: "asset:///NewRecipePage.qml"
        },
        SystemToast {
            id: toast
        },
        ComponentDefinition {
            id: editOptionDefinition
            Option { }
        },
        ComponentDefinition {
            id: aboutPageDefinition
            source: "asset:///AboutPage.qml"
        },
        ComponentDefinition {
            id: logPageDefinition
            source: "asset:///LogPage.qml"
        }
    ]

    // BB10 application menu (swipe down from the top).
    Menu.definition: MenuDefinition {
        settingsAction: SettingsActionItem {
            title: qsTr("Settings")
            onTriggered: {
                _sparky.checkCertFiles();
                settingsBox.visible = true;
                if (nav.top != diaryPage)
                    nav.navigateTo(diaryPage);
            }
        }
        helpAction: HelpActionItem {
            title: qsTr("About")
            onTriggered: {
                var about = aboutPageDefinition.createObject();
                about.navPane = nav;
                nav.push(about);
            }
        }
    }

    Page {
        id: diaryPage
        titleBar: TitleBar {
            title: "FitBerry · " + _sparky.dateText
        }
        // The letters of the phone's own apps. They do not fire while a text field has focus.
        shortcuts: [
            Shortcut { key: "s"; onTriggered: if (_sparky.configured) nav.push(searchPageDefinition.createObject()) },
            Shortcut { key: "n"; onTriggered: _sparky.loadNextDay() },
            Shortcut { key: "p"; onTriggered: _sparky.loadPrevDay() },
            Shortcut { key: "g"; onTriggered: _sparky.loadToday() },
            // W: one drink of water, C: copy a meal, M: recipes, R: refresh.
            Shortcut { key: "w"; onTriggered: if (_sparky.configured) _sparky.addWater(1) },
            Shortcut { key: "c"; onTriggered: if (_sparky.configured) nav.push(copyMealPageDefinition.createObject()) },
            Shortcut { key: "m"; onTriggered: if (_sparky.configured) nav.push(recipesPageDefinition.createObject()) },
            Shortcut { key: "r"; onTriggered: _sparky.reload() },
            Shortcut { key: "t"; onTriggered: entryList.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.Smooth) },
            Shortcut { key: "b"; onTriggered: entryList.scrollToPosition(ScrollPosition.End, ScrollAnimation.Smooth) }
        ]
        actions: [
            ActionItem {
                title: qsTr("Search food")
                imageSource: "asset:///images/ic_search_white.png"
                ActionBar.placement: ActionBarPlacement.Signature
                onTriggered: {
                    var page = searchPageDefinition.createObject();
                    nav.push(page);
                }
            },
            ActionItem {
                title: qsTr("Previous day")
                imageSource: "asset:///images/ic_prev.png"
                ActionBar.placement: ActionBarPlacement.OnBar
                onTriggered: _sparky.loadPrevDay()
            },
            ActionItem {
                title: qsTr("Today")
                imageSource: "asset:///images/ic_today.png"
                ActionBar.placement: ActionBarPlacement.OnBar
                onTriggered: _sparky.loadToday()
            },
            ActionItem {
                title: qsTr("Next day")
                imageSource: "asset:///images/ic_next.png"
                ActionBar.placement: ActionBarPlacement.OnBar
                onTriggered: _sparky.loadNextDay()
            },
            ActionItem {
                title: qsTr("Copy a meal")
                imageSource: "asset:///images/ic_copy.png"
                ActionBar.placement: ActionBarPlacement.InOverflow
                onTriggered: {
                    var page = copyMealPageDefinition.createObject();
                    nav.push(page);
                }
            },
            ActionItem {
                title: qsTr("Recipes")
                imageSource: "asset:///images/ic_recipes.png"
                ActionBar.placement: ActionBarPlacement.InOverflow
                onTriggered: {
                    var page = recipesPageDefinition.createObject();
                    nav.push(page);
                }
            },
            InvokeActionItem {
                title: qsTr("Share the day")
                ActionBar.placement: ActionBarPlacement.InOverflow
                enabled: _sparky.totalText != ""
                query {
                    mimeType: "text/plain"
                    invokeActionId: "bb.action.SHARE"
                }
                onTriggered: {
                    data = nav.dayText();
                }
            },
            ActionItem {
                title: qsTr("Refresh")
                imageSource: "asset:///images/ic_refresh.png"
                ActionBar.placement: ActionBarPlacement.InOverflow
                onTriggered: _sparky.reload()
            }
        ]

        Container {
            leftPadding: ui.du(2)
            rightPadding: ui.du(2)
            topPadding: ui.du(2)

            Container {
                id: settingsBox
                visible: !_sparky.configured
                Label {
                    text: qsTr("Your SparkyFitness server address and API key (web: Settings > API keys).")
                    multiline: true
                }
                TextField {
                    id: urlField
                    hintText: "https://sparky.example.com"
                    text: _sparky.serverUrl
                    inputMode: TextFieldInputMode.Url
                }
                TextField {
                    id: nameField
                    hintText: qsTr("Server name (optional, e.g. fitberry.internal)")
                    text: _sparky.serverName
                    inputMode: TextFieldInputMode.Url
                }
                TextField {
                    id: keyField
                    hintText: qsTr("API key (leave empty to keep the saved one)")
                    inputMode: TextFieldInputMode.Password
                }
                Label {
                    text: _sparky.clientCertText
                    multiline: true
                    textStyle.base: SystemDefaults.TextStyles.SubtitleText
                }
                Button {
                    text: qsTr("Save")
                    onClicked: {
                        _sparky.saveSettings(urlField.text, keyField.text, nameField.text);
                        keyField.text = "";
                        settingsBox.visible = !_sparky.configured;
                    }
                }
                Container {
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Button {
                        text: qsTr("Open the log")
                        onClicked: nav.push(logPageDefinition.createObject())
                    }
                    Button {
                        text: qsTr("Close settings")
                        visible: _sparky.configured
                        onClicked: {
                            keyField.text = "";
                            settingsBox.visible = false;
                        }
                    }
                }
                Divider { }
            }

            Container {
                id: editBox
                property string entryId: ""
                property string unit: ""
                property double quantity: 0
                property string mealTypeId: ""
                visible: false
                Label {
                    id: editTitle
                    textStyle.base: SystemDefaults.TextStyles.TitleText
                    multiline: true
                }
                Container {
                    layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                    TextField {
                        id: editQuantity
                        inputMode: TextFieldInputMode.NumbersAndPunctuation
                        layoutProperties: StackLayoutProperties { spaceQuota: 2 }
                    }
                    Label {
                        text: editBox.unit
                        verticalAlignment: VerticalAlignment.Center
                        layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                    }
                }
                DropDown {
                    id: editMeal
                    title: qsTr("Meal")
                }
                Label {
                    text: qsTr("A new amount is recalculated with the food's current nutrition values.")
                    multiline: true
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                }
                Container {
                    layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                    Button {
                        text: qsTr("Save")
                        layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                        onClicked: {
                            var q = parseFloat(editQuantity.text.replace(",", "."));
                            if (isNaN(q) || q <= 0) return;
                            var meal = editMeal.selectedIndex >= 0 ? editMeal.selectedValue : "";
                            // Send only what changed (a meal-only change keeps the logged values).
                            _sparky.updateEntry(editBox.entryId, q == editBox.quantity ? -1 : q,
                                                editBox.unit, meal == editBox.mealTypeId ? "" : meal);
                            editBox.visible = false;
                        }
                    }
                    Button {
                        text: qsTr("Cancel")
                        layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                        onClicked: editBox.visible = false
                    }
                }
                Divider { }
            }

            Label {
                text: qsTr("Total: %1").arg(_sparky.totalText)
                visible: _sparky.totalText != ""
                textStyle.base: SystemDefaults.TextStyles.TitleText
            }
            Label {
                text: _sparky.macroText
                visible: _sparky.macroText != ""
                textStyle.base: SystemDefaults.TextStyles.SubtitleText
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                visible: _sparky.configured
                Label {
                    text: _sparky.waterText != "" ? _sparky.waterText : qsTr("Water")
                    verticalAlignment: VerticalAlignment.Center
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
                Button {
                    text: "−"
                    preferredWidth: ui.du(9)
                    onClicked: waterUndoBox.visible = true
                }
                Button {
                    text: "+ " + _sparky.drinkText
                    preferredWidth: ui.du(22)
                    onClicked: _sparky.addWater(1)
                }
            }
            Label {
                text: _sparky.status
                visible: _sparky.status != ""
                multiline: true
            }
            ActivityIndicator {
                running: _sparky.busy
                visible: _sparky.busy
            }
            Container {
                id: waterUndoBox
                visible: false
                Label {
                    text: qsTr("Remove the last drink? If its container is linked to a food, that diary entry is removed too.")
                    multiline: true
                }
                Container {
                    layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                    Button {
                        text: qsTr("Remove")
                        layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                        onClicked: {
                            waterUndoBox.visible = false;
                            _sparky.addWater(-1);
                        }
                    }
                    Button {
                        text: qsTr("Keep")
                        layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                        onClicked: waterUndoBox.visible = false
                    }
                }
            }
            ListView {
                id: entryList
                dataModel: ArrayDataModel {
                    id: entryModel
                }
                listItemComponents: [
                    ListItemComponent {
                        type: "header"
                        Header {
                            title: ListItemData.title
                        }
                    },
                    ListItemComponent {
                        type: ""
                        StandardListItem {
                            id: entryItem
                            title: ListItemData.title
                            description: ListItemData.description
                            contextActions: [
                                ActionSet {
                                    title: ListItemData.title
                                    DeleteActionItem {
                                        title: qsTr("Delete")
                                        onTriggered: entryItem.ListItem.view.deleteEntry(ListItemData.id)
                                    }
                                }
                            ]
                        }
                    },
                    // A food that was logged as part of a recipe.
                    ListItemComponent {
                        type: "recipe"
                        StandardListItem {
                            id: recipeEntryItem
                            title: ListItemData.title
                            description: ListItemData.description
                            contextActions: [
                                ActionSet {
                                    title: ListItemData.title
                                    DeleteActionItem {
                                        title: qsTr("Delete")
                                        onTriggered: recipeEntryItem.ListItem.view.deleteEntry(ListItemData.id)
                                    }
                                    ActionItem {
                                        title: qsTr("Delete whole recipe")
                                        imageSource: "asset:///images/ic_recipes.png"
                                        onTriggered: recipeEntryItem.ListItem.view.deleteLoggedRecipe(ListItemData.recipeId)
                                    }
                                }
                            ]
                        }
                    }
                ]
                onTriggered: {
                    var item = entryModel.data(indexPath);
                    if (item.header) return;
                    nav.openEdit(item);
                }
                function itemType(data, indexPath) {
                    return data.header ? "header" : data.recipeId ? "recipe" : "";
                }
                function deleteLoggedRecipe(loggedId) {
                    _sparky.deleteLoggedRecipe(loggedId);
                }
                function deleteEntry(entryId) {
                    _sparky.deleteEntry(entryId);
                }
            }
        }
    }

    // The day on screen as plain text, for Remember, BBM, e-mail...
    function dayText() {
        var lines = [_sparky.dateText, qsTr("Total: %1").arg(_sparky.totalText)];
        if (_sparky.macroText != "")
            lines.push(_sparky.macroText);
        if (_sparky.waterText != "")
            lines.push(_sparky.waterText);
        var list = _sparky.entries;
        for (var i = 0; i < list.length; ++i)
            lines.push(list[i].header ? "\n" + list[i].title : "- " + list[i].title + " (" + list[i].description + ")");
        return lines.join("\n");
    }

    function openEdit(item) {
        editBox.entryId = item.id;
        editBox.unit = item.unit;
        editBox.quantity = item.quantity;
        editBox.mealTypeId = item.mealTypeId;
        editTitle.text = item.title;
        editQuantity.text = "" + item.quantity;
        editMeal.removeAll();
        var list = _sparky.mealTypes;
        for (var i = 0; i < list.length; ++i) {
            var opt = editOptionDefinition.createObject();
            opt.text = list[i].name;
            opt.value = list[i].id;
            editMeal.add(opt);
            if (list[i].id == item.mealTypeId)
                editMeal.selectedIndex = i;
        }
        editBox.visible = true;
    }

    function fillList() {
        entryModel.clear();
        var list = _sparky.entries;
        for (var i = 0; i < list.length; ++i)
            entryModel.append(list[i]);
    }

    // Connected once here: pages come and go, so they do not connect themselves.
    function onFoodLogged() {
        if (nav.top.closeWhenLogged)
            nav.pop();
    }

    function onRecipeSaved() {
        if (nav.top.closeWhenRecipeSaved)
            nav.pop();
    }

    function showNotice(text) {
        toast.body = text;
        toast.show();
    }

    // The page on top lets go of the camera while the app is minimised or the screen is off:
    // an open viewfinder keeps the phone busy.
    property bool covered: false
    property bool asleep: false
    function updateCamera() {
        var page = nav.top;
        if (!page || !page.pauseCamera)
            return;
        if (covered || asleep)
            page.pauseCamera();
        else
            page.resumeCamera();
    }
    function appCovered() {
        covered = true;
        updateCamera();
    }
    function appShown() {
        covered = false;
        asleep = false;
        updateCamera();
    }
    function appAsleep() {
        asleep = true;
        updateCamera();
    }
    function appAwake() {
        asleep = false;
        updateCamera();
    }

    onPopTransitionEnded: {
        if (page.pauseCamera)
            page.pauseCamera();
        page.destroy();
        if (nav.top == diaryPage)
            _sparky.clearStatus();
    }

    onCreationCompleted: {
        Application.thumbnail.connect(nav.appCovered);
        Application.invisible.connect(nav.appCovered);
        Application.fullscreen.connect(nav.appShown);
        Application.asleep.connect(nav.appAsleep);
        Application.awake.connect(nav.appAwake);
        _sparky.diaryChanged.connect(nav.fillList);
        _sparky.foodLogged.connect(nav.onFoodLogged);
        _sparky.ingredientAdded.connect(nav.onFoodLogged);
        _sparky.recipeSaved.connect(nav.onRecipeSaved);
        _sparky.notice.connect(nav.showNotice);
        _sparky.reload();
    }
}
