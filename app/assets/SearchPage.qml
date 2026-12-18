// SPDX-License-Identifier: MIT
import bb.cascades 1.4

Page {
    id: searchPage
    titleBar: TitleBar {
        title: qsTr("Search food")
    }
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
        }
    }
    function fillFoods() {
        foodModel.clear();
        var list = _sparky.foods;
        for (var i = 0; i < list.length; ++i)
            foodModel.append(list[i]);
    }
    onCreationCompleted: {
        _sparky.foodsChanged.connect(searchPage.fillFoods);
        searchField.requestFocus();
    }
}
