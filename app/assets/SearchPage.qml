// SPDX-License-Identifier: MIT
import bb.cascades 1.4

Page {
    id: searchPage
    property variant selected: 0
    // true: the food goes into the recipe being written, not into the diary.
    property bool forRecipe: false
    titleBar: TitleBar {
        title: searchPage.forRecipe ? qsTr("Add ingredient") : qsTr("Search food")
    }
    actions: [
        ActionItem {
            title: qsTr("Scan barcode")
            imageSource: "asset:///images/ic_barcode.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                var page = scanPageDefinition.createObject();
                nav.push(page);
            }
        },
        ActionItem {
            title: qsTr("New food")
            imageSource: "asset:///images/ic_new.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                var page = newFoodPageDefinition.createObject();
                page.forRecipe = searchPage.forRecipe;
                nav.push(page);
            }
        }
    ]
    attachedObjects: [
        ComponentDefinition {
            id: optionDefinition
            Option { }
        }
    ]
    Container {
        leftPadding: ui.du(2)
        rightPadding: ui.du(2)
        topPadding: ui.du(2)
        TextField {
            id: searchField
            hintText: qsTr("Food name")
            input.submitKey: SubmitKey.Search
            input.onSubmitted: _sparky.searchFoods(searchField.text)
        }
        Container {
            id: logBox
            visible: false
            Label {
                id: selectedLabel
                textStyle.base: SystemDefaults.TextStyles.TitleText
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
                visible: !searchPage.forRecipe
            }
            Button {
                text: searchPage.forRecipe ? qsTr("Add to recipe") : qsTr("Log")
                enabled: !_sparky.saving
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: {
                    var q = parseFloat(quantityField.text.replace(",", "."));
                    if (!searchPage.selected || isNaN(q) || q <= 0) return;
                    if (searchPage.forRecipe) {
                        _sparky.addFoodItemToRecipe(searchPage.selected.index, q, searchPage.selected.servingUnit);
                        return;
                    }
                    if (mealDrop.selectedIndex < 0) return;
                    _sparky.logFoodItem(searchPage.selected.index, mealDrop.selectedValue, q,
                                        searchPage.selected.servingUnit);
                }
            }
            Divider { }
        }
        Label {
            text: _sparky.status
            visible: _sparky.status != ""
            multiline: true
        }
        Button {
            text: qsTr("Try again")
            visible: _sparky.retryCode != ""
            horizontalAlignment: HorizontalAlignment.Fill
            onClicked: _sparky.retryBarcode()
        }
        ActivityIndicator {
            running: _sparky.busy
            visible: _sparky.busy
        }
        ListView {
            id: foodList
            dataModel: ArrayDataModel {
                id: foodModel
            }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        title: ListItemData.title
                        description: ListItemData.description
                    }
                }
            ]
            onTriggered: {
                var item = foodModel.data(indexPath);
                searchPage.selected = item;
                selectedLabel.text = item.title;
                quantityField.text = "" + item.servingSize;
                unitLabel.text = item.servingUnit;
                logBox.visible = true;
            }
        }
    }
    function fillFoods() {
        foodModel.clear();
        var list = _sparky.foods;
        for (var i = 0; i < list.length; ++i)
            foodModel.append(list[i]);
    }
    function fillMeals() {
        var chosen = mealDrop.selectedIndex;
        mealDrop.removeAll();
        var list = _sparky.mealTypes;
        for (var i = 0; i < list.length; ++i) {
            var opt = optionDefinition.createObject();
            opt.text = list[i].name;
            opt.value = list[i].id;
            mealDrop.add(opt);
        }
        if (list.length > 0)
            mealDrop.selectedIndex = chosen >= 0 && chosen < list.length ? chosen : _sparky.suggestedMealIndex();
    }
    function onLogged() {
        logBox.visible = false;
        searchPage.selected = 0;
    }
    onCreationCompleted: {
        _sparky.foodsChanged.connect(searchPage.fillFoods);
        _sparky.mealTypesChanged.connect(searchPage.fillMeals);
        _sparky.foodLogged.connect(searchPage.onLogged);
        _sparky.ingredientAdded.connect(searchPage.onLogged);
        searchPage.fillMeals();
        _sparky.loadMealTypes();
        _sparky.loadRecentFoods();
        searchField.requestFocus();
    }
}
