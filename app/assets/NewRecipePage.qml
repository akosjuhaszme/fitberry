// SPDX-License-Identifier: MIT
import bb.cascades 1.4

// A recipe is written from foods (search, barcode or a new food), for a number of servings.
Page {
    id: newRecipePage
    // main.qml closes the page after the recipe was saved.
    property bool closeWhenRecipeSaved: true
    property int ingredientCount: 0
    titleBar: TitleBar {
        title: qsTr("New recipe")
    }
    actions: [
        ActionItem {
            title: qsTr("Add ingredient")
            imageSource: "asset:///images/ic_new.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                var page = searchPageDefinition.createObject();
                page.forRecipe = true;
                nav.push(page);
            }
        }
    ]
    Container {
        leftPadding: ui.du(2)
        rightPadding: ui.du(2)
        topPadding: ui.du(2)
        TextField {
            id: nameField
            hintText: qsTr("Recipe name")
        }
        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            Label {
                text: qsTr("Servings it makes:")
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties { spaceQuota: 2 }
            }
            TextField {
                id: servingsField
                text: "1"
                inputMode: TextFieldInputMode.NumbersAndPunctuation
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            }
        }
        Label {
            id: sumLabel
            multiline: true
            text: {
                var n = newRecipePage.servings(servingsField.text);
                var kcal = Math.round(_sparky.recipeKcal);
                if (newRecipePage.ingredientCount == 0)
                    return qsTr("No ingredients yet. Add them with the button below.");
                return n > 0 ? qsTr("Whole recipe %1 kcal · one serving %2 kcal").arg(kcal).arg(Math.round(_sparky.recipeKcal / n))
                             : qsTr("Whole recipe %1 kcal").arg(kcal);
            }
        }
        Button {
            text: qsTr("Save recipe")
            enabled: !_sparky.saving
            horizontalAlignment: HorizontalAlignment.Fill
            onClicked: newRecipePage.save()
        }
        Label {
            id: problem
            visible: text != ""
            multiline: true
        }
        Label {
            text: _sparky.status
            visible: _sparky.status != ""
            multiline: true
        }
        ListView {
            dataModel: ArrayDataModel {
                id: ingredientModel
            }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        id: ingredientItem
                        title: ListItemData.title
                        description: ListItemData.description
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                DeleteActionItem {
                                    title: qsTr("Remove")
                                    onTriggered: ingredientItem.ListItem.view.removeFood(ListItemData.index)
                                }
                            }
                        ]
                    }
                }
            ]
            function removeFood(index) {
                _sparky.removeRecipeFood(index);
            }
        }
    }
    // 0 for anything that is not a plain number above zero.
    function servings(text) {
        var t = text.replace(",", ".").replace(/^\s+|\s+$/g, "");
        return /^[0-9]*\.?[0-9]+$/.test(t) ? parseFloat(t) : 0;
    }
    function save() {
        problem.text = "";
        if (nameField.text.replace(/\s/g, "") == "")
            problem.text = qsTr("Enter a name.");
        else if (servings(servingsField.text) <= 0)
            problem.text = qsTr("Enter how many servings it makes.");
        else if (newRecipePage.ingredientCount == 0)
            problem.text = qsTr("Add at least one ingredient.");
        else
            _sparky.saveRecipe(nameField.text, servings(servingsField.text));
    }
    function fillIngredients() {
        ingredientModel.clear();
        var list = _sparky.recipeFoods;
        for (var i = 0; i < list.length; ++i)
            ingredientModel.append(list[i]);
        newRecipePage.ingredientCount = list.length;
    }
    onCreationCompleted: {
        _sparky.recipeFoodsChanged.connect(newRecipePage.fillIngredients);
        newRecipePage.fillIngredients();
        nameField.requestFocus();
    }
}
