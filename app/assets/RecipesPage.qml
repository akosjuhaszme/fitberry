// SPDX-License-Identifier: MIT
import bb.cascades 1.4
import bb.system 1.2

// The user's own recipes: tap one to log it into the day shown in the diary.
Page {
    id: recipesPage
    // main.qml closes the page after the recipe was logged.
    property bool closeWhenLogged: true
    property variant selected: 0
    titleBar: TitleBar {
        title: qsTr("Recipes")
    }
    actions: [
        ActionItem {
            title: qsTr("New recipe")
            imageSource: "asset:///images/ic_new.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                _sparky.startRecipe();
                var page = newRecipePageDefinition.createObject();
                nav.push(page);
            }
        }
    ]
    attachedObjects: [
        ComponentDefinition {
            id: recipeOptionDefinition
            Option { }
        },
        SystemDialog {
            id: deleteDialog
            property string recipeId: ""
            title: qsTr("Delete recipe?")
            body: qsTr("It is deleted from your SparkyFitness server, also from its meal plans. Days already logged keep their foods.")
            confirmButton.label: qsTr("Delete")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection) {
                    logBox.visible = false;
                    recipesPage.selected = 0;
                    _sparky.deleteRecipe(deleteDialog.recipeId);
                }
            }
        }
    ]
    Container {
        leftPadding: ui.du(2)
        rightPadding: ui.du(2)
        topPadding: ui.du(2)
        Container {
            id: logBox
            visible: false
            Label {
                id: selectedLabel
                textStyle.base: SystemDefaults.TextStyles.TitleText
                multiline: true
            }
            Label {
                id: contentLabel
                textStyle.base: SystemDefaults.TextStyles.SubtitleText
                multiline: true
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                TextField {
                    id: quantityField
                    inputMode: TextFieldInputMode.NumbersAndPunctuation
                    layoutProperties: StackLayoutProperties { spaceQuota: 2 }
                }
                Label {
                    id: unitLabel
                    verticalAlignment: VerticalAlignment.Center
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
            }
            DropDown {
                id: mealDrop
                title: qsTr("Meal")
            }
            Button {
                text: qsTr("Log")
                enabled: !_sparky.saving
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: {
                    var q = parseFloat(quantityField.text.replace(",", "."));
                    if (!recipesPage.selected || isNaN(q) || q <= 0 || mealDrop.selectedIndex < 0) return;
                    _sparky.logRecipe(recipesPage.selected, mealDrop.selectedValue, q);
                }
            }
            Divider { }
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
        ListView {
            dataModel: ArrayDataModel {
                id: recipeModel
            }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        id: recipeItem
                        title: ListItemData.title
                        description: ListItemData.description
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                ActionItem {
                                    title: qsTr("Edit")
                                    imageSource: "asset:///images/ic_edit.png"
                                    onTriggered: recipeItem.ListItem.view.edit(ListItemData.id)
                                }
                                DeleteActionItem {
                                    title: qsTr("Delete")
                                    onTriggered: recipeItem.ListItem.view.askDelete(ListItemData.id)
                                }
                            }
                        ]
                    }
                }
            ]
            function edit(recipeId) {
                recipesPage.editRecipe(recipeId);
            }
            function askDelete(recipeId) {
                deleteDialog.recipeId = recipeId;
                deleteDialog.show();
            }
            onTriggered: {
                var item = recipeModel.data(indexPath);
                recipesPage.selected = item;
                selectedLabel.text = item.title;
                contentLabel.text = item.description;
                quantityField.text = "" + item.amount;
                unitLabel.text = item.unit;
                logBox.visible = true;
            }
        }
    }
    function editRecipe(recipeId) {
        // The list is read again after saving: the selected item would be outdated.
        logBox.visible = false;
        recipesPage.selected = 0;
        var page = newRecipePageDefinition.createObject();
        page.editing = true;
        nav.push(page);
        _sparky.editRecipe(recipeId);
    }
    function fillRecipes() {
        recipeModel.clear();
        var list = _sparky.recipes;
        for (var i = 0; i < list.length; ++i)
            recipeModel.append(list[i]);
    }
    onCreationCompleted: {
        _sparky.recipesChanged.connect(recipesPage.fillRecipes);
        var list = _sparky.mealTypes;
        for (var i = 0; i < list.length; ++i) {
            var opt = recipeOptionDefinition.createObject();
            opt.text = list[i].name;
            opt.value = list[i].id;
            mealDrop.add(opt);
        }
        if (list.length > 0)
            mealDrop.selectedIndex = _sparky.suggestedMealIndex();
        _sparky.loadRecipes();
    }
}
