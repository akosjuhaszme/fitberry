// SPDX-License-Identifier: MIT
// SparkyClient, part 2: copying a logged meal and the user's own recipes.
// SparkyFitness calls a recipe a "meal" (/api/meals) and a logged one a
// "food entry meal" (/api/food-entry-meals); its foods are normal diary entries.
#include "SparkyClient.h"
#include "HttpReply.h"

#include <QStringList>
#include <QUrl>

#include <bb/data/JsonDataAccess>

static const int RECENT_MEAL_DAYS = 14;

static QString idPath(const QString &id)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(id));
}

static QString capitalized(QString s)
{
    if (!s.isEmpty())
        s[0] = s.at(0).toUpper();
    return s;
}

HttpReply *SparkyClient::sendJson(const QByteArray &method, const QString &path, const QVariantMap &body)
{
    QByteArray json;
    bb::data::JsonDataAccess jda;
    jda.saveToBuffer(QVariant(body), &json);
    return send(method, serverUrl() + path, json);
}

QString SparkyClient::failText(const QString &what, HttpReply *reply)
{
    QString e = tr("%1: %2 (HTTP %3)").arg(what, reply->errorString()).arg(reply->status());
    if (!reply->body().isEmpty())
        e += " " + QString::fromUtf8(reply->body().left(200));
    return e;
}

QString SparkyClient::mealTypeName(const QString &mealTypeId) const
{
    for (int i = 0; i < m_mealTypes.size(); ++i)
        if (m_mealTypes.at(i).toMap().value("id").toString() == mealTypeId)
            return m_mealTypes.at(i).toMap().value("name").toString();
    return QString();
}

// How the copy endpoints are told which meal: older servers only know the name,
// newer ones also the id. The id is needed when two meal types share a name.
QString SparkyClient::mealSelector(const QString &mealTypeId, const QString &name) const
{
    int same = 0;
    for (int i = 0; i < m_mealTypes.size(); ++i)
        if (m_mealTypes.at(i).toMap().value("name").toString().toLower() == name.toLower())
            ++same;
    return name.isEmpty() || same > 1 ? mealTypeId : name;
}

// ---- Names of the logged recipes in the diary ----

void SparkyClient::loadRecipeNames()
{
    bool missing = false;
    for (int i = 0; i < m_diary.size(); ++i)
        if (!m_diary.at(i).recipeId.isEmpty() && !m_recipeNames.contains(m_diary.at(i).recipeId))
            missing = true;
    if (!missing)
        return;
    HttpReply *reply = get("/api/food-entry-meals/by-date/" + m_date.toString("yyyy-MM-dd"));
    connect(reply, SIGNAL(finished()), this, SLOT(onRecipeNamesReply()));
}

void SparkyClient::onRecipeNamesReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (!reply->ok() || reply->status() != 200)
        return; // only the names are missing; the foods are on screen
    bb::data::JsonDataAccess jda;
    const QVariantList list = jda.loadFromBuffer(reply->body()).toList();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap m = list.at(i).toMap();
        m_recipeNames.insert(m.value("id").toString(), m.value("name").toString());
    }
    buildEntries();
}

void SparkyClient::deleteLoggedRecipe(const QString &loggedId)
{
    if (!configured() || loggedId.isEmpty())
        return;
    setBusy(true);
    HttpReply *reply = send("DELETE", serverUrl() + "/api/food-entry-meals/" + idPath(loggedId));
    connect(reply, SIGNAL(finished()), this, SLOT(onDeleteReply()));
}

// ---- Copying a meal ----

// The shown day and the two weeks before it, one item per logged meal.
void SparkyClient::loadRecentMeals()
{
    if (!configured())
        return;
    followToday();
    m_recentMeals.clear();
    emit recentMealsChanged();
    setBusy(true);
    setStatus(tr("Loading…"));
    HttpReply *reply = get("/api/food-entries/range/" + m_date.addDays(-RECENT_MEAL_DAYS).toString("yyyy-MM-dd")
                           + "/" + m_date.toString("yyyy-MM-dd"));
    connect(reply, SIGNAL(finished()), this, SLOT(onRecentMealsReply()));
}

void SparkyClient::onRecentMealsReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    if (!reply->ok() || reply->status() != 200) {
        setStatus(failText(tr("Could not load the earlier meals"), reply));
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariant json = jda.loadFromBuffer(reply->body());
    if (jda.hasError()) {
        setStatus(tr("The server sent an answer FitBerry cannot read."));
        return;
    }
    // The server sorts by day, then by meal; group in that order.
    const QList<DiaryEntry> all = parseDiary(json);
    QStringList days;                       // yyyy-MM-dd, oldest first
    QMap<QString, QStringList> keysOfDay;   // day -> meal keys in meal order
    QMap<QString, QVariantMap> meals;
    QMap<QString, QStringList> foods;
    QMap<QString, double> kcal;
    for (int i = 0; i < all.size(); ++i) {
        const DiaryEntry &e = all.at(i);
        const QString key = e.date + "/" + (e.mealTypeId.isEmpty() ? e.mealType : e.mealTypeId);
        if (!days.contains(e.date))
            days << e.date;
        if (!meals.contains(key)) {
            QVariantMap m;
            m["date"] = e.date;
            m["mealTypeId"] = e.mealTypeId;
            m["mealType"] = e.mealType;
            meals.insert(key, m);
            keysOfDay[e.date] << key;
        }
        foods[key] << e.name;
        kcal[key] += e.kcal;
    }
    m_recentMeals.clear();
    const QDate today = QDate::currentDate();
    for (int d = days.size() - 1; d >= 0; --d) {
        const QDate day = QDate::fromString(days.at(d), "yyyy-MM-dd");
        QVariantMap header;
        header["header"] = true;
        header["title"] = day == today ? tr("Today")
                          : day == today.addDays(-1) ? tr("Yesterday") : day.toString("yyyy-MM-dd dddd");
        m_recentMeals.append(header);
        const QStringList keys = keysOfDay.value(days.at(d));
        for (int k = 0; k < keys.size(); ++k) {
            QVariantMap m = meals.value(keys.at(k));
            m["title"] = capitalized(m.value("mealType").toString()) + " · " + kcalText(kcal.value(keys.at(k)));
            m["description"] = foods.value(keys.at(k)).join(", ");
            m_recentMeals.append(m);
        }
    }
    setStatus(m_recentMeals.isEmpty() ? tr("Nothing was logged in the last two weeks.") : QString());
    emit recentMealsChanged();
}

// One server-side copy (POST /api/food-entries/copy). The server skips foods that
// the target meal already has, so a repeated tap or retry does not double them.
void SparkyClient::copyMeal(const QVariantMap &meal, const QString &targetMealTypeId)
{
    const QString source = mealSelector(meal.value("mealTypeId").toString(), meal.value("mealType").toString());
    const QString target = mealSelector(targetMealTypeId, mealTypeName(targetMealTypeId));
    if (!configured() || m_saving || source.isEmpty() || target.isEmpty())
        return;
    QVariantMap body;
    body["sourceDate"] = meal.value("date").toString();
    body["sourceMealType"] = source;
    body["targetDate"] = m_date.toString("yyyy-MM-dd");
    body["targetMealType"] = target;
    setBusy(true);
    setSaving(true);
    setStatus(tr("Copying…"));
    connect(sendJson("POST", "/api/food-entries/copy", body), SIGNAL(finished()), this, SLOT(onCopyMealReply()));
}

void SparkyClient::onCopyMealReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    setSaving(false);
    if (!reply->ok() || (reply->status() != 200 && reply->status() != 201)) {
        setStatus(failText(tr("Could not copy the meal"), reply));
        return;
    }
    bb::data::JsonDataAccess jda;
    const int count = jda.loadFromBuffer(reply->body()).toList().size();
    if (count == 0) {
        setStatus(tr("Nothing was copied: that meal already has these foods."));
        return;
    }
    emit notice(count == 1 ? tr("1 food copied") : tr("%1 foods copied").arg(count));
    emit foodLogged();
    reload();
}

void SparkyClient::saveMealAsRecipe(const QVariantMap &meal, const QString &recipeName)
{
    const QString source = mealSelector(meal.value("mealTypeId").toString(), meal.value("mealType").toString());
    if (!configured() || m_saving || source.isEmpty() || recipeName.trimmed().isEmpty())
        return;
    QVariantMap body;
    body["date"] = meal.value("date").toString();
    body["mealType"] = source;
    body["mealName"] = recipeName.trimmed();
    setBusy(true);
    setSaving(true);
    setStatus(tr("Saving the recipe…"));
    HttpReply *reply = sendJson("POST", "/api/meals/create-meal-from-diary", body);
    connect(reply, SIGNAL(finished()), this, SLOT(onSaveRecipeReply()));
}

// ---- Recipes ----

void SparkyClient::loadRecipes()
{
    if (!configured())
        return;
    setBusy(true);
    setStatus(tr("Loading…"));
    HttpReply *reply = get("/api/meals?filter=mine");
    connect(reply, SIGNAL(finished()), this, SLOT(onRecipesReply()));
}

void SparkyClient::onRecipesReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    if (!reply->ok() || reply->status() != 200) {
        setStatus(failText(tr("Could not load the recipes"), reply));
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantList list = jda.loadFromBuffer(reply->body()).toList();
    if (jda.hasError()) {
        setStatus(tr("The server sent an answer FitBerry cannot read."));
        return;
    }
    m_recipes.clear();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap r = list.at(i).toMap();
        QString unit = r.value("serving_unit").toString();
        if (unit.isEmpty())
            unit = "serving";
        double amount = r.value("serving_size").toDouble();
        if (amount <= 0.0)
            amount = 1.0;
        double servings = r.value("total_servings").toDouble();
        if (servings <= 0.0)
            servings = 1.0;
        double kcal = 0.0;
        bool known = true;
        QStringList names;
        const QVariantList foods = r.value("foods").toList();
        for (int f = 0; f < foods.size(); ++f) {
            const QVariantMap m = foods.at(f).toMap();
            QString name = m.value("food_name").toString();
            if (name.isEmpty())
                name = m.value("child_meal_name").toString();
            names << name;
            // Amount in another unit than the nutrition values: show no kcal rather than a wrong one.
            if (m.value("unit").toString() != m.value("serving_unit").toString())
                known = false;
            kcal += scaledValue(m.value("calories").toDouble(), m.value("quantity").toDouble(),
                                m.value("serving_size").toDouble());
        }
        QVariantMap item;
        item["id"] = r.value("id").toString();
        item["name"] = r.value("name").toString();
        item["title"] = r.value("name").toString();
        item["amount"] = amount;
        item["unit"] = unit;
        QString desc = QString::number(amount) + " " + unit;
        if (known)
            desc += " · " + kcalText(kcal / servings);
        item["description"] = desc + " · " + names.join(", ");
        m_recipes.append(item);
    }
    setStatus(m_recipes.isEmpty() ? tr("No recipes yet. Write one with \"New recipe\", or save an earlier meal "
                                       "as a recipe with \"Copy a meal\" in the diary.")
                                  : QString());
    emit recipesChanged();
}

void SparkyClient::logRecipe(const QVariantMap &recipe, const QString &mealTypeId, double quantity)
{
    if (!configured() || m_saving || recipe.value("id").toString().isEmpty() || mealTypeId.isEmpty()
        || quantity <= 0.0)
        return;
    QVariantMap body;
    body["meal_template_id"] = recipe.value("id").toString();
    body["name"] = recipe.value("name").toString();
    body["meal_type_id"] = mealTypeId;
    body["meal_type"] = mealTypeName(mealTypeId);
    body["entry_date"] = m_date.toString("yyyy-MM-dd");
    body["quantity"] = quantity;
    body["unit"] = recipe.value("unit").toString();
    setBusy(true);
    setSaving(true);
    setStatus(tr("Logging…"));
    connect(sendJson("POST", "/api/food-entry-meals", body), SIGNAL(finished()), this, SLOT(onLogRecipeReply()));
}

void SparkyClient::onLogRecipeReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    setSaving(false);
    if (!reply->ok() || (reply->status() != 200 && reply->status() != 201)) {
        setStatus(failText(tr("Could not log the recipe"), reply));
        return;
    }
    emit notice(tr("Recipe logged"));
    emit foodLogged();
    reload();
}

void SparkyClient::deleteRecipe(const QString &recipeId)
{
    if (!configured() || recipeId.isEmpty())
        return;
    setBusy(true);
    HttpReply *reply = send("DELETE", serverUrl() + "/api/meals/" + idPath(recipeId));
    connect(reply, SIGNAL(finished()), this, SLOT(onDeleteRecipeReply()));
}

void SparkyClient::onDeleteRecipeReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    if (!reply->ok() || (reply->status() != 200 && reply->status() != 204)) {
        setStatus(failText(tr("Could not delete the recipe"), reply));
        return;
    }
    loadRecipes();
}

// ---- Writing a recipe ----

void SparkyClient::startRecipe()
{
    m_recipeFoods.clear();
    emit recipeFoodsChanged();
}

QVariantList SparkyClient::recipeFoods() const
{
    QVariantList out;
    for (int i = 0; i < m_recipeFoods.size(); ++i) {
        const QVariantMap f = m_recipeFoods.at(i).toMap();
        QVariantMap item;
        item["index"] = i;
        item["title"] = f.value("name");
        item["description"] = QString::number(f.value("quantity").toDouble()) + " " + f.value("unit").toString()
                              + " · " + kcalText(f.value("kcal").toDouble());
        out.append(item);
    }
    return out;
}

double SparkyClient::recipeKcal() const
{
    double sum = 0.0;
    for (int i = 0; i < m_recipeFoods.size(); ++i)
        sum += m_recipeFoods.at(i).toMap().value("kcal").toDouble();
    return sum;
}

void SparkyClient::addFoodItemToRecipe(int index, double quantity, const QString &unit)
{
    if (quantity > 0.0)
        useFoodItem(index, QString(), quantity, unit);
}

void SparkyClient::createFoodForRecipe(const QVariantMap &food, double quantity)
{
    newFood(food, QString(), quantity);
}

void SparkyClient::addIngredient(const QString &foodId, const QString &variantId, const QString &name,
                                 double quantity, const QString &unit, double kcal)
{
    QVariantMap f;
    f["foodId"] = foodId;
    f["variantId"] = variantId;
    f["name"] = name;
    f["quantity"] = quantity;
    f["unit"] = unit;
    f["kcal"] = kcal;
    m_recipeFoods.append(f);
    setStatus(QString());
    emit notice(tr("Added to the recipe"));
    emit recipeFoodsChanged();
    emit ingredientAdded();
}

void SparkyClient::removeRecipeFood(int index)
{
    if (index < 0 || index >= m_recipeFoods.size())
        return;
    m_recipeFoods.removeAt(index);
    emit recipeFoodsChanged();
}

void SparkyClient::saveRecipe(const QString &name, double servings)
{
    if (!configured() || m_saving || name.trimmed().isEmpty() || servings <= 0.0 || m_recipeFoods.isEmpty())
        return;
    QVariantList foods;
    for (int i = 0; i < m_recipeFoods.size(); ++i) {
        const QVariantMap f = m_recipeFoods.at(i).toMap();
        QVariantMap m;
        m["item_type"] = "food";
        m["food_id"] = f.value("foodId");
        if (!f.value("variantId").toString().isEmpty())
            m["variant_id"] = f.value("variantId");
        m["quantity"] = f.value("quantity");
        m["unit"] = f.value("unit");
        foods.append(m);
    }
    QVariantMap body;
    body["name"] = name.trimmed();
    body["is_public"] = false;
    body["serving_size"] = 1;
    body["serving_unit"] = "serving";
    body["total_servings"] = servings;
    body["foods"] = foods;
    setBusy(true);
    setSaving(true);
    setStatus(tr("Saving the recipe…"));
    connect(sendJson("POST", "/api/meals", body), SIGNAL(finished()), this, SLOT(onSaveRecipeReply()));
}

void SparkyClient::onSaveRecipeReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    setSaving(false);
    if (!reply->ok() || (reply->status() != 200 && reply->status() != 201)) {
        setStatus(failText(tr("Could not save the recipe"), reply));
        return;
    }
    setStatus(QString());
    emit notice(tr("Recipe saved"));
    emit recipeSaved();
    loadRecipes();
}
