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
    else if (reply->status() == 404) // SparkyFitness explains its own 404s
        e += "\n" + tr("Probably a gateway in front of your server does not let this through: %1")
                        .arg(reply->property("logName").toString());
    return e;
}

// A failed action: on the page, and as a toast because the line on the page is easy to miss.
void SparkyClient::fail(const QString &text)
{
    setStatus(text);
    emit notice(text.section('\n', 0, 0));
}

// A lost answer does not mean that nothing was logged, and a second try would log it
// twice: say so, and read the diary again so that it can be checked.
void SparkyClient::logFailed(const QString &what, HttpReply *reply)
{
    if (!reply->maybeArrived()) {
        setStatus(failText(what, reply));
        return;
    }
    const QString text = tr("No answer from the server. It may have been logged all the same: "
                            "check the diary before you try again.") + "\n" + failText(what, reply);
    fail(text);
    reload();
    m_afterReload = text;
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
    m_recentFoods.clear();
    emit recentMealsChanged();
    setBusy(true);
    setStatus(tr("Loading…"));
    HttpReply *reply = get("/api/food-entries/range/" + m_date.addDays(-RECENT_MEAL_DAYS).toString("yyyy-MM-dd")
                           + "/" + m_date.toString("yyyy-MM-dd"));
    reply->setProperty("seq", ++m_recentMealsSeq);
    connect(reply, SIGNAL(finished()), this, SLOT(onRecentMealsReply()));
}

void SparkyClient::onRecentMealsReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->property("seq").toInt() != m_recentMealsSeq)
        return; // the page was opened again: its foods must not be collected twice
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
            m["key"] = key;
            meals.insert(key, m);
            keysOfDay[e.date] << key;
        }
        foods[key] << e.name;
        m_recentFoods[key] << e;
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
    m_copiedIds.clear();
    m_copyDay = m_date;
    m_copyKey = meal.value("key").toString();
    m_copyMealTypeId = targetMealTypeId;
    m_copyPlace = dayText(m_date) + ", " + mealTypeName(targetMealTypeId);
    log("copy " + body.value("sourceDate").toString() + " " + source + " to "
        + body.value("targetDate").toString() + " " + target);
    if (m_copyBlocked)
        copyFoodByFood();
    else
        connect(sendJson("POST", "/api/food-entries/copy", body), SIGNAL(finished()), this, SLOT(onCopyMealReply()));
}

// The copy request does not get through (404): log the foods one by one, with the
// same request as a food from the search. Like the server's copy it leaves out foods
// that the target meal already has. Foods of a logged recipe arrive as single foods.
void SparkyClient::copyFoodByFood()
{
    m_copyQueue.clear();
    m_copyDone = m_copySkipped = m_copyGone = 0;
    const QList<DiaryEntry> foods = m_recentFoods.value(m_copyKey);
    const QList<DiaryEntry> present = m_diary
        + m_recentFoods.value(m_copyDay.toString("yyyy-MM-dd") + "/" + m_copyMealTypeId);
    for (int i = 0; i < foods.size(); ++i) {
        const DiaryEntry &e = foods.at(i);
        if (e.foodId.isEmpty() || e.quantity <= 0.0) {
            ++m_copyGone;
            continue;
        }
        bool there = false;
        for (int d = 0; d < present.size() && !there; ++d) {
            const DiaryEntry &t = present.at(d);
            there = t.foodId == e.foodId && t.variantId == e.variantId && t.mealTypeId == m_copyMealTypeId
                    && t.recipeId.isEmpty();
        }
        if (there) {
            ++m_copySkipped;
            continue;
        }
        QVariantMap body;
        body["food_id"] = e.foodId;
        if (!e.variantId.isEmpty())
            body["variant_id"] = e.variantId;
        body["meal_type_id"] = m_copyMealTypeId;
        body["quantity"] = e.quantity;
        body["unit"] = e.unit;
        body["entry_date"] = m_copyDay.toString("yyyy-MM-dd");
        m_copyQueue.append(body);
    }
    log("copy food by food: " + QString::number(m_copyQueue.size()) + " to log, " + QString::number(m_copySkipped)
        + " already there, " + QString::number(m_copyGone) + " not in the library");
    copyNextFood();
}

void SparkyClient::copyNextFood()
{
    if (m_copyQueue.isEmpty()) {
        finishFoodCopy(QString());
        return;
    }
    const QVariantMap body = m_copyQueue.takeFirst().toMap();
    connect(sendJson("POST", "/api/food-entries/", body), SIGNAL(finished()), this, SLOT(onCopyFoodReply()));
}

void SparkyClient::onCopyFoodReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (!reply->ok() || (reply->status() != 200 && reply->status() != 201)) {
        finishFoodCopy(failText(tr("Copying stopped"), reply));
        return;
    }
    bb::data::JsonDataAccess jda;
    const QString id = jda.loadFromBuffer(reply->body()).toMap().value("id").toString();
    if (!id.isEmpty())
        m_copiedIds << id;
    ++m_copyDone;
    copyNextFood();
}

void SparkyClient::finishFoodCopy(const QString &problem)
{
    setBusy(false);
    setSaving(false);
    const int left = m_copyQueue.size() + (problem.isEmpty() ? 0 : 1);
    m_copyQueue.clear();
    const QString gone = m_copyGone > 0 ? "\n" + tr("%1 foods are no longer in your library and were left out.")
                                                     .arg(m_copyGone) : QString();
    if (!problem.isEmpty()) {
        const QString text = tr("%1 foods copied, %2 not.").arg(m_copyDone).arg(left) + "\n" + problem;
        fail(text);
        reload(); // the next try must know which foods arrived
        m_afterReload = text;
        return;
    }
    if (m_copyDone == 0) {
        fail((m_copySkipped > 0 ? tr("Nothing was copied: these foods are already in %1.").arg(m_copyPlace)
                                : tr("Nothing was copied.")) + gone);
        return;
    }
    emit notice((m_copyDone == 1 ? tr("1 food copied to %1").arg(m_copyPlace)
                                 : tr("%1 foods copied to %2").arg(m_copyDone).arg(m_copyPlace)) + gone);
    emit foodLogged();
    reload();
}

void SparkyClient::onCopyMealReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->ok() && reply->status() == 404) {
        m_copyBlocked = true;
        copyFoodByFood();
        return;
    }
    setBusy(false);
    setSaving(false);
    if (!reply->ok() || (reply->status() != 200 && reply->status() != 201)) {
        QString e = failText(tr("Could not copy the meal"), reply);
        if (!reply->ok())
            e += "\n" + tr("It may have arrived all the same. Trying again does not double it.");
        fail(e);
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantList made = jda.loadFromBuffer(reply->body()).toList();
    const int count = made.size();
    log("copy: the server created " + QString::number(count) + " foods");
    if (count == 0) {
        fail(tr("Nothing was copied: these foods are already in %1.").arg(m_copyPlace));
        return;
    }
    for (int i = 0; i < count; ++i) {
        const QString id = made.at(i).toMap().value("id").toString();
        if (!id.isEmpty())
            m_copiedIds << id;
    }
    emit notice(count == 1 ? tr("1 food copied to %1").arg(m_copyPlace)
                           : tr("%1 foods copied to %2").arg(count).arg(m_copyPlace));
    emit foodLogged();
    reload();
}

// After a copy: are the foods the server says it created really in the diary it sends?
void SparkyClient::checkCopied()
{
    if (m_copiedIds.isEmpty() || m_copyDay != m_date)
        return;
    int found = 0;
    for (int i = 0; i < m_diary.size(); ++i)
        if (m_copiedIds.contains(m_diary.at(i).id))
            ++found;
    const int missing = m_copiedIds.size() - found;
    log("copy check: " + QString::number(found) + " of " + QString::number(m_copiedIds.size()) + " in the diary");
    m_copiedIds.clear();
    if (missing > 0)
        setStatus(tr("The server copied the meal, but %1 of its foods are not in the diary it sent. "
                     "Please send the log (swipe down, Settings, Open the log).").arg(missing));
    m_diaryStatus = m_diaryStatus || missing > 0;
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
        fail(failText(tr("Could not load the recipes"), reply));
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
        logFailed(tr("Could not log the recipe"), reply);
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
        fail(failText(tr("Could not delete the recipe"), reply));
        return;
    }
    loadRecipes();
}

// ---- Writing a recipe ----

void SparkyClient::startRecipe()
{
    m_editRecipeId.clear();
    m_recipeFoods.clear();
    m_recipeFoodsEdited = false;
    m_recipeReady = true;
    emit recipeFoodsChanged();
}

// Loads the recipe afresh: it may have been changed in the web app since the list was read.
void SparkyClient::editRecipe(const QString &recipeId)
{
    if (!configured() || recipeId.isEmpty())
        return;
    startRecipe();
    m_editRecipeId = recipeId;
    m_recipeReady = false;
    emit recipeFoodsChanged();
    setBusy(true);
    setStatus(tr("Loading…"));
    HttpReply *reply = get("/api/meals/" + idPath(recipeId));
    reply->setProperty("recipeId", recipeId);
    connect(reply, SIGNAL(finished()), this, SLOT(onEditRecipeReply()));
}

void SparkyClient::onEditRecipeReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    if (reply->property("recipeId").toString() != m_editRecipeId || m_recipeReady)
        return; // another recipe is open by now
    if (!reply->ok() || reply->status() != 200) {
        fail(failText(tr("Could not load the recipe"), reply));
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantMap r = jda.loadFromBuffer(reply->body()).toMap();
    if (jda.hasError() || r.value("id").toString().isEmpty() || r.value("foods").type() != QVariant::List) {
        setStatus(tr("The server sent an answer FitBerry cannot read."));
        return;
    }
    const QVariantList foods = r.value("foods").toList();
    for (int i = 0; i < foods.size(); ++i) {
        QVariantMap f = foods.at(i).toMap();
        QString name = f.value("food_name").toString();
        if (name.isEmpty())
            name = f.value("child_meal_name").toString();
        const QString brand = f.value("brand").toString();
        if (!brand.isEmpty())
            name += " (" + brand + ")";
        f["_name"] = name;
        f["_kcal"] = f.value("unit").toString() == f.value("serving_unit").toString()
                         ? scaledValue(f.value("calories").toDouble(), f.value("quantity").toDouble(),
                                       f.value("serving_size").toDouble())
                         : -1.0;
        m_recipeFoods.append(f);
    }
    double servings = r.value("total_servings").toDouble();
    if (servings <= 0.0)
        servings = 1.0;
    m_recipeReady = true;
    setStatus(QString());
    emit recipeFoodsChanged();
    emit recipeLoaded(r.value("name").toString(), servings);
}

QVariantList SparkyClient::recipeFoods() const
{
    QVariantList out;
    for (int i = 0; i < m_recipeFoods.size(); ++i) {
        const QVariantMap f = m_recipeFoods.at(i).toMap();
        const double kcal = f.value("_kcal").toDouble();
        QVariantMap item;
        item["index"] = i;
        item["title"] = f.value("_name");
        item["quantity"] = f.value("quantity").toDouble();
        item["unit"] = f.value("unit").toString();
        QString desc = QString::number(f.value("quantity").toDouble()) + " " + f.value("unit").toString();
        if (kcal >= 0.0)
            desc += " · " + kcalText(kcal);
        item["description"] = desc;
        out.append(item);
    }
    return out;
}

double SparkyClient::recipeKcal() const
{
    double sum = 0.0;
    for (int i = 0; i < m_recipeFoods.size(); ++i) {
        const double kcal = m_recipeFoods.at(i).toMap().value("_kcal").toDouble();
        if (kcal < 0.0)
            return -1.0;
        sum += kcal;
    }
    return sum;
}

void SparkyClient::setRecipeFoodQuantity(int index, double quantity)
{
    if (index < 0 || index >= m_recipeFoods.size() || quantity <= 0.0)
        return;
    QVariantMap f = m_recipeFoods.at(index).toMap();
    const double old = f.value("quantity").toDouble();
    if (old == quantity)
        return;
    if (f.value("_kcal").toDouble() >= 0.0)
        f["_kcal"] = old > 0.0 ? f.value("_kcal").toDouble() * quantity / old : -1.0;
    f["quantity"] = quantity;
    m_recipeFoods[index] = f;
    m_recipeFoodsEdited = true;
    emit recipeFoodsChanged();
}

void SparkyClient::addFoodItemToRecipe(int key, double quantity, const QString &unit)
{
    if (quantity > 0.0)
        useFoodItem(key, QString(), quantity, unit);
}

void SparkyClient::createFoodForRecipe(const QVariantMap &food, double quantity)
{
    newFood(food, QString(), quantity);
}

void SparkyClient::addIngredient(const QString &foodId, const QString &variantId, const QString &name,
                                 double quantity, const QString &unit, double kcal)
{
    QVariantMap f;
    f["item_type"] = "food";
    f["food_id"] = foodId;
    if (!variantId.isEmpty())
        f["variant_id"] = variantId;
    f["_name"] = name;
    f["quantity"] = quantity;
    f["unit"] = unit;
    f["_kcal"] = kcal;
    m_recipeFoods.append(f);
    m_recipeFoodsEdited = true;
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
    m_recipeFoodsEdited = true;
    emit recipeFoodsChanged();
}

void SparkyClient::saveRecipe(const QString &name, double servings)
{
    if (!configured() || m_saving || !m_recipeReady || name.trimmed().isEmpty() || servings <= 0.0
        || m_recipeFoods.isEmpty())
        return;
    QVariantList foods;
    for (int i = 0; i < m_recipeFoods.size(); ++i) {
        // Rows of a loaded recipe go back whole, so their stored nutrition values stay.
        QVariantMap m = m_recipeFoods.at(i).toMap();
        m.remove("_name");
        m.remove("_kcal");
        m.remove("id");
        m.remove("meal_id");
        foods.append(m);
    }
    QVariantMap body;
    body["name"] = name.trimmed();
    body["total_servings"] = servings;
    if (m_editRecipeId.isEmpty()) {
        body["is_public"] = false;
        body["serving_size"] = 1;
        body["serving_unit"] = "serving";
    }
    // The server keeps every field that is left out, and replaces the whole ingredient list.
    if (m_editRecipeId.isEmpty() || m_recipeFoodsEdited)
        body["foods"] = foods;
    setBusy(true);
    setSaving(true);
    setStatus(tr("Saving the recipe…"));
    HttpReply *reply = m_editRecipeId.isEmpty() ? sendJson("POST", "/api/meals", body)
                                                : sendJson("PUT", "/api/meals/" + idPath(m_editRecipeId), body);
    connect(reply, SIGNAL(finished()), this, SLOT(onSaveRecipeReply()));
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
        fail(failText(tr("Could not save the recipe"), reply));
        return;
    }
    setStatus(QString());
    emit notice(tr("Recipe saved"));
    emit recipeSaved();
    loadRecipes();
}
