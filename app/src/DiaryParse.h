// SPDX-License-Identifier: MIT
#ifndef DIARYPARSE_H
#define DIARYPARSE_H

#include <QList>
#include <QString>
#include <QVariant>

// One logged food from GET /api/food-entries/range/{from}/{to}.
struct DiaryEntry {
    QString id;
    QString mealType;   // "breakfast", "lunch", "dinner", "snacks" or a custom meal name
    QString name;       // food_name (+ brand)
    double quantity;
    QString unit;
    double kcal;        // calories scaled by quantity / serving_size
    double protein;     // grams, scaled the same way
    double carbs;
    double fat;
    QString mealTypeId;
    QString foodId;     // empty when the food was deleted from the library
    QString variantId;
    QString date;       // yyyy-MM-dd
    QString recipeId;   // logged recipe this food belongs to (food_entry_meal_id), or empty
};

// The server stores nutrients per serving_size; the eaten amount is quantity.
double scaledValue(double perServing, double quantity, double servingSize);
// Parses the JSON array (already decoded to a QVariant) into entries.
QList<DiaryEntry> parseDiary(const QVariant &json);
// "1 234" style kcal text, rounded.
QString kcalText(double kcal);

#endif
