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
        e.kcal = scaledValue(m.value("calories").toDouble(), e.quantity,
                             m.value("serving_size").toDouble());
        out.append(e);
    }
    return out;
}

QString kcalText(double kcal)
{
    return QString::number(qRound(kcal)) + " kcal";
}
