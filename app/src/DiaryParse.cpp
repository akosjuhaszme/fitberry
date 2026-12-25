// SPDX-License-Identifier: MIT
#include "DiaryParse.h"

#include <QVariantList>
#include <QVariantMap>

double scaledValue(double perServing, double quantity, double servingSize)
{
    if (servingSize <= 0.0)
        return 0.0;
    return perServing * quantity / servingSize;
}

QList<DiaryEntry> parseDiary(const QVariant &json)
{
    QList<DiaryEntry> out;
    const QVariantList list = json.toList();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap m = list.at(i).toMap();
        DiaryEntry e;
        e.id = m.value("id").toString();
        e.mealType = m.value("meal_type").toString();
        e.name = m.value("food_name").toString();
        const QString brand = m.value("brand_name").toString();
        if (!brand.isEmpty())
            e.name += " (" + brand + ")";
        e.quantity = m.value("quantity").toDouble();
        e.unit = m.value("unit").toString();
        const double serving = m.value("serving_size").toDouble();
        e.kcal = scaledValue(m.value("calories").toDouble(), e.quantity, serving);
        e.protein = scaledValue(m.value("protein").toDouble(), e.quantity, serving);
        e.carbs = scaledValue(m.value("carbs").toDouble(), e.quantity, serving);
        e.fat = scaledValue(m.value("fat").toDouble(), e.quantity, serving);
        e.mealTypeId = m.value("meal_type_id").toString();
        e.foodId = m.value("food_id").toString();
        e.variantId = m.value("variant_id").toString();
        e.date = m.value("entry_date").toString().left(10);
        e.recipeId = m.value("food_entry_meal_id").toString();
        out.append(e);
    }
    return out;
}

QString kcalText(double kcal)
{
    return QString::number(qRound(kcal)) + " kcal";
}
