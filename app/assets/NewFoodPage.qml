// SPDX-License-Identifier: MIT
import bb.cascades 1.4

// A food that search and barcode scan do not find: typed in from the label,
// saved to the user's library and logged into the day shown in the diary.
Page {
    id: newFoodPage
    // main.qml closes the page after the food was logged.
    property bool closeWhenLogged: true
    titleBar: TitleBar {
        title: qsTr("New food")
    }
    attachedObjects: [
        ComponentDefinition {
            id: mealOptionDefinition
            Option { }
        }
    ]
    ScrollView {
        Container {
            leftPadding: ui.du(2)
            rightPadding: ui.du(2)
            topPadding: ui.du(2)
            bottomPadding: ui.du(2)
            TextField {
                id: nameField
                hintText: qsTr("Name")
            }
            TextField {
                id: brandField
                hintText: qsTr("Brand (optional)")
            }
            Label {
                text: qsTr("The values below are for this amount:")
                multiline: true
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                TextField {
                    id: sizeField
                    text: "100"
                    hintText: qsTr("Amount")
                    inputMode: TextFieldInputMode.NumbersAndPunctuation
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
                TextField {
                    id: unitField
                    text: "g"
                    hintText: qsTr("Unit (g, ml, piece)")
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                TextField {
                    id: kcalField
                    hintText: qsTr("Calories (kcal)")
                    inputMode: TextFieldInputMode.NumbersAndPunctuation
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
                TextField {
                    id: proteinField
                    hintText: qsTr("Protein (g)")
                    inputMode: TextFieldInputMode.NumbersAndPunctuation
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                TextField {
                    id: carbsField
                    hintText: qsTr("Carbs (g)")
                    inputMode: TextFieldInputMode.NumbersAndPunctuation
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
                TextField {
                    id: fatField
                    hintText: qsTr("Fat (g)")
                    inputMode: TextFieldInputMode.NumbersAndPunctuation
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
            }
            Divider { }
            TextField {
                id: eatenField
                hintText: qsTr("How much did you eat? (same unit)")
                inputMode: TextFieldInputMode.NumbersAndPunctuation
            }
            DropDown {
                id: mealDrop
                title: qsTr("Meal")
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
            Button {
                text: qsTr("Save and log")
                enabled: !_sparky.saving
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: newFoodPage.save()
            }
        }
    }
    // Empty = 0; NaN for anything that is not a plain number of zero or more.
    function number(field) {
        var t = field.text.replace(",", ".").replace(/^\s+|\s+$/g, "");
        if (t == "") return 0;
        return /^[0-9]*\.?[0-9]+$/.test(t) ? parseFloat(t) : NaN;
    }
    function save() {
        var size = number(sizeField), eaten = number(eatenField), kcal = number(kcalField);
        var protein = number(proteinField), carbs = number(carbsField), fat = number(fatField);
        problem.text = "";
        if (nameField.text.replace(/\s/g, "") == "")
            problem.text = qsTr("Enter a name.");
        else if (isNaN(size) || isNaN(eaten) || isNaN(kcal) || isNaN(protein) || isNaN(carbs) || isNaN(fat))
            problem.text = qsTr("One of the values is not a number.");
        else if (size <= 0)
            problem.text = qsTr("The amount must be more than 0.");
        else if (kcalField.text == "")
            problem.text = qsTr("Enter the calories.");
        else if (eaten <= 0)
            problem.text = qsTr("Enter how much you ate.");
        else if (mealDrop.selectedIndex < 0)
            problem.text = qsTr("Choose a meal.");
        if (problem.text != "") return;
        _sparky.createFood({ "name": nameField.text, "brand": brandField.text, "serving_size": size,
                             "serving_unit": unitField.text, "calories": kcal, "protein": protein,
                             "carbs": carbs, "fat": fat }, mealDrop.selectedValue, eaten);
    }
    onCreationCompleted: {
        var list = _sparky.mealTypes;
        for (var i = 0; i < list.length; ++i) {
            var opt = mealOptionDefinition.createObject();
            opt.text = list[i].name;
            opt.value = list[i].id;
            mealDrop.add(opt);
        }
        if (list.length > 0)
            mealDrop.selectedIndex = _sparky.suggestedMealIndex();
        nameField.text = _sparky.lastSearchText();
        nameField.requestFocus();
    }
}
