// SPDX-License-Identifier: MIT
import bb.cascades 1.4

// Meals of the last two weeks: copy one into the day shown in the diary,
// or keep it as a recipe.
Page {
    id: copyMealPage
    // main.qml closes the page after the copy.
    property bool closeWhenLogged: true
    property variant selected: 0
    titleBar: TitleBar {
        title: qsTr("Copy a meal")
    }
    attachedObjects: [
        ComponentDefinition {
            id: copyOptionDefinition
            Option { }
        }
    ]
    Container {
        leftPadding: ui.du(2)
        rightPadding: ui.du(2)
        topPadding: ui.du(2)
        Container {
            id: copyBox
            visible: false
            Label {
                id: selectedLabel
                textStyle.base: SystemDefaults.TextStyles.TitleText
                multiline: true
            }
            Label {
                id: foodsLabel
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SubtitleText
            }
            DropDown {
                id: targetDrop
                title: qsTr("Copy to")
            }
            Button {
                text: qsTr("Copy to %1").arg(_sparky.dateText)
                enabled: !_sparky.saving
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: {
                    if (copyMealPage.selected && targetDrop.selectedIndex >= 0)
                        _sparky.copyMeal(copyMealPage.selected, targetDrop.selectedValue);
                }
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                TextField {
                    id: recipeNameField
                    hintText: qsTr("Recipe name")
                    layoutProperties: StackLayoutProperties { spaceQuota: 3 }
                }
                Button {
                    text: qsTr("Save as recipe")
                    enabled: !_sparky.saving && recipeNameField.text != ""
                    layoutProperties: StackLayoutProperties { spaceQuota: 2 }
                    onClicked: {
                        if (copyMealPage.selected)
                            _sparky.saveMealAsRecipe(copyMealPage.selected, recipeNameField.text);
                    }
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
                id: mealModel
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
                        title: ListItemData.title
                        description: ListItemData.description
                    }
                }
            ]
            function itemType(data, indexPath) {
                return data.header ? "header" : "";
            }
            onTriggered: {
                var item = mealModel.data(indexPath);
                if (item.header) return;
                copyMealPage.select(item);
            }
        }
    }
    function select(item) {
        copyMealPage.selected = item;
        selectedLabel.text = item.date + " · " + item.title;
        foodsLabel.text = item.description;
        recipeNameField.text = "";
        // The same meal is the usual target; otherwise the one for the time of day.
        var list = _sparky.mealTypes;
        var index = list.length > 0 ? _sparky.suggestedMealIndex() : -1;
        for (var i = 0; i < list.length; ++i)
            if (list[i].id == item.mealTypeId)
                index = i;
        targetDrop.selectedIndex = index;
        copyBox.visible = true;
    }
    function fillMeals() {
        mealModel.clear();
        var list = _sparky.recentMeals;
        for (var i = 0; i < list.length; ++i)
            mealModel.append(list[i]);
    }
    onCreationCompleted: {
        _sparky.recentMealsChanged.connect(copyMealPage.fillMeals);
        var list = _sparky.mealTypes;
        for (var i = 0; i < list.length; ++i) {
            var opt = copyOptionDefinition.createObject();
            opt.text = list[i].name;
            opt.value = list[i].id;
            targetDrop.add(opt);
        }
        _sparky.loadRecentMeals();
    }
}
