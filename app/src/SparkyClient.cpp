// SPDX-License-Identifier: MIT
#include "SparkyClient.h"
#include "DiaryParse.h"

#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTime>
#include <QUrl>
#include <QVariantMap>
#include "HttpReply.h"
#include "TlsHttp.h"

#include <bb/data/JsonDataAccess>
#include <bb/system/Clipboard>

SparkyClient::SparkyClient(QObject *parent)
    : QObject(parent)
    , m_tlsReady(tlsHttpGlobalInit())
    , m_date(QDate::currentDate())
    , m_today(m_date)
    , m_busy(false)
    , m_saving(false)
    , m_diaryStatus(false)
    , m_copyDone(0)
    , m_copySkipped(0)
    , m_copyGone(0)
    , m_copyBlocked(false)
    , m_searchSeq(0)
    , m_localDone(true)
    , m_onlineDone(true)
    , m_providersLoaded(false)
    , m_pendingQuantity(0.0)
    , m_containerId(0)
    , m_containersAsked(false)
    , m_waterMl(0.0)
    , m_waterKnown(false)
    , m_recipeReady(false)
    , m_recipeFoodsEdited(false)
    , m_nextFoodKey(0)
    , m_recentMealsSeq(0)
{
    checkCertFiles();
}

QString SparkyClient::serverUrl() const
{
    return m_settings.value("server/url").toString();
}

bool SparkyClient::configured() const
{
    return !serverUrl().isEmpty() && !m_settings.value("server/apiKey").toString().isEmpty();
}

QString SparkyClient::clientCertText() const
{
    return m_certText;
}

// One status line per optional file: found / readable / parsed.
static QString fileStatus(const QString &name, bool isKey)
{
    const QString path = HttpReply::clientCertDir() + "/" + name;
    QFile f(path);
    if (!f.exists())
        return SparkyClient::tr("%1: not found").arg(name);
    if (!f.open(QIODevice::ReadOnly))
        return SparkyClient::tr("%1: found but not readable (%2)").arg(name, f.errorString());
    f.close();
    std::string info;
    const std::string err = tlsHttpCheckPem(path.toUtf8().constData(), isKey, &info);
    if (!err.empty())
        return SparkyClient::tr("%1: ERROR %2").arg(name, QString::fromUtf8(err.c_str()));
    return SparkyClient::tr("%1: OK (%2)").arg(name, QString::fromUtf8(info.c_str()));
}

void SparkyClient::checkCertFiles()
{
    const QString dir = HttpReply::clientCertDir();
    QStringList lines;
    lines << tr("Certificate files in %1:").arg(dir);
    if (!QDir(dir).exists()) {
        if (!QDir(dir.section('/', 0, -2)).exists())
            lines << tr("FitBerry cannot see the shared Documents folder. Allow \"Shared Files\" for "
                        "FitBerry (Settings > Security and Privacy > Application Permissions), then "
                        "restart FitBerry.");
        else
            lines << tr("The folder Documents/FitBerry does not exist (optional; only needed for a "
                        "private server CA or a client certificate).");
    } else {
        lines << fileStatus("ca.pem", false);
        lines << fileStatus("client.pem", false);
        lines << fileStatus("client.key", true);
    }
    lines << (HttpReply::hasServerCa() ? tr("Own server CA: in use.") : tr("Own server CA: not used."));
    lines << (HttpReply::hasClientCert() ? tr("Client certificate: in use.")
                                         : tr("Client certificate: not used (needs client.pem and client.key)."));
    m_certText = lines.join("\n");
    emit settingsChanged();
}

QString SparkyClient::dayText(const QDate &day)
{
    return day == QDate::currentDate() ? tr("Today") : day.toString("yyyy-MM-dd");
}

QString SparkyClient::dateText() const
{
    return dayText(m_date);
}

QString SparkyClient::serverName() const
{
    return m_settings.value("server/serverName").toString();
}

void SparkyClient::saveSettings(const QString &url, const QString &apiKey, const QString &serverName)
{
    m_settings.setValue("server/serverName", serverName.trimmed());
    QString u = url.trimmed();
    while (u.endsWith('/'))
        u.chop(1);
    if (!u.isEmpty() && !u.startsWith("http://") && !u.startsWith("https://"))
        u = "https://" + u;
    if (u != serverUrl() || !apiKey.trimmed().isEmpty()) {
        // Another server or user: nothing learned from the old one is valid.
        m_mealTypes.clear();
        m_containerId = 0;
        m_containersAsked = false;
        m_drinkText.clear();
        m_waterKnown = false;
        m_waterText.clear();
        m_providersLoaded = false;
        m_copyBlocked = false;
        m_recipeNames.clear();
        m_savedFoodId.clear();
        m_diary.clear();
        m_goals.clear();
        buildEntries();
        emit waterChanged();
        emit mealTypesChanged();
    }
    m_settings.setValue("server/url", u);
    if (!apiKey.trimmed().isEmpty())
        m_settings.setValue("server/apiKey", apiKey.trimmed());
    m_settings.sync();
    checkCertFiles();
    reload();
}

void SparkyClient::forgetKey()
{
    m_settings.remove("server/apiKey");
    m_settings.sync();
    emit settingsChanged();
}

void SparkyClient::loadToday()
{
    changeDay(QDate::currentDate());
}

// The day on screen changes: drop the old day's numbers first, so a slow or
// failed answer never leaves them under the new date.
void SparkyClient::changeDay(const QDate &day)
{
    m_today = QDate::currentDate();
    if (day != m_date) {
        m_date = day;
        m_diary.clear();
        m_goals.clear();
        m_waterKnown = false;
        m_waterText.clear();
        buildEntries();
        emit waterChanged();
    }
    reload();
}

// The app can stay open overnight. If it was showing "today", follow the calendar.
bool SparkyClient::followToday()
{
    const QDate now = QDate::currentDate();
    if (now == m_today)
        return false;
    const bool wasToday = m_date == m_today;
    m_today = now;
    if (wasToday)
        changeDay(now);
    else
        emit diaryChanged(); // the title may have to switch from or to "Today"
    return wasToday;
}

void SparkyClient::onAppShown()
{
    followToday();
}

void SparkyClient::loadPrevDay()
{
    changeDay(m_date.addDays(-1));
}

void SparkyClient::loadNextDay()
{
    changeDay(m_date.addDays(1));
}

// BB10's own TLS (Qt 4 + system OpenSSL) fails with many current servers,
// so every request goes through the bundled Mbed TLS (TlsHttp, TLS 1.2/1.3).
HttpReply *SparkyClient::send(const QByteArray &method, const QString &url, const QByteArray &body)
{
    QList<QByteArray> headers;
    headers << "x-api-key: " + m_settings.value("server/apiKey").toString().toLatin1();
    headers << "Accept: application/json";
    headers << "User-Agent: FitBerry/0.0 (BlackBerry 10)";
    // Recipe amounts count servings (without this the server uses its old serving maths).
    headers << "X-Meal-Model-Version: 2";
    if (!body.isEmpty())
        headers << "Content-Type: application/json";
    HttpReply *reply = new HttpReply(method, url, serverName(), headers, body, this);
    // Path only: the query can hold what the user searched for.
    reply->setProperty("logName", QString::fromLatin1(method) + " " + QUrl(url).path());
    connect(reply, SIGNAL(finished()), this, SLOT(onAnyReply()));
    return reply;
}

void SparkyClient::onAnyReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    QString line = reply->property("logName").toString() + " -> " + QString::number(reply->status()) + ", "
                   + QString::number(reply->body().size()) + " bytes";
    if (reply->retried())
        line += ", second try";
    if (!reply->ok()) {
        QString error = reply->errorString();
        const QString host = QUrl(serverUrl()).host();
        if (!host.isEmpty())
            error.replace(host, "(server)");
        line += ", " + error;
    }
    log(line);
}

void SparkyClient::log(const QString &line)
{
    m_log.prepend(QTime::currentTime().toString("HH:mm:ss") + " " + line);
    while (m_log.size() > 200)
        m_log.removeLast();
    emit logChanged();
}

bool SparkyClient::copyLog()
{
    bb::system::Clipboard clipboard;
    clipboard.clear();
    return clipboard.insert("text/plain", logText().toUtf8());
}

HttpReply *SparkyClient::get(const QString &path)
{
    return send("GET", serverUrl() + path);
}

void SparkyClient::reload()
{
    if (!configured()) {
        setStatus(tr("Set the server address and API key first."));
        return;
    }
    if (!m_tlsReady) {
        setStatus(tr("The TLS library did not start."));
        return;
    }
    const QString d = m_date.toString("yyyy-MM-dd");
    setBusy(true);
    setStatus(tr("Loading…"));
    HttpReply *reply = get("/api/food-entries/range/" + d + "/" + d);
    reply->setProperty("day", m_date);
    connect(reply, SIGNAL(finished()), this, SLOT(onDiaryReply()));
    // Daily goals and water for the same day; meal order and the water glass once.
    HttpReply *goals = get("/api/goals/for-date?date=" + d);
    goals->setProperty("day", m_date);
    connect(goals, SIGNAL(finished()), this, SLOT(onGoalsReply()));
    loadWater();
    if (m_mealTypes.isEmpty())
        loadMealTypes();
    if (m_containerId == 0 && !m_containersAsked) {
        m_containersAsked = true;
        HttpReply *c = get("/api/water-containers");
        connect(c, SIGNAL(finished()), this, SLOT(onContainersReply()));
    }
}

void SparkyClient::loadWater()
{
    HttpReply *w = get("/api/measurements/water-intake/" + m_date.toString("yyyy-MM-dd"));
    w->setProperty("day", m_date);
    connect(w, SIGNAL(finished()), this, SLOT(onWaterReply()));
}

void SparkyClient::onDiaryReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->property("day").toDate() != m_date)
        return; // answer for a day that is no longer shown
    setBusy(false);
    const int status = reply->status();
    if (!reply->ok() || status != 200) {
        if (status == 401 || status == 403)
            setStatus(tr("The server refused the API key (HTTP %1).").arg(status));
        else
            setStatus(tr("Could not load the diary: %1 (HTTP %2)").arg(reply->errorString()).arg(status));
        if (!m_copiedIds.isEmpty() && m_copyDay == m_date)
            setStatus(tr("The meal was copied, but the diary could not be read again, so the list is old. "
                         "Try Refresh in the menu.") + "\n" + m_status);
        m_diaryStatus = true;
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariant json = jda.loadFromBuffer(reply->body());
    if (jda.hasError()) {
        setStatus(tr("The server sent an answer FitBerry cannot read."));
        return;
    }
    m_diary = parseDiary(json);
    buildEntries();
    setStatus(!m_afterReload.isEmpty() ? m_afterReload
              : m_diary.isEmpty() ? tr("Nothing logged on this day.") : QString());
    m_afterReload.clear();
    m_diaryStatus = true;
    log("diary " + m_date.toString("yyyy-MM-dd") + ": " + QString::number(m_diary.size()) + " foods, "
        + QString::number(m_entries.size()) + " rows");
    checkCopied();
    loadRecipeNames();
}

// Entries grouped by meal (meal-type order from the server), each group led by a
// header item {header: true, title}. Totals and the goal/macro lines are set here.
void SparkyClient::buildEntries()
{
    QStringList order;
    for (int i = 0; i < m_mealTypes.size(); ++i)
        order << m_mealTypes.at(i).toMap().value("name").toString().toLower();
    QStringList meals;
    for (int i = 0; i < m_diary.size(); ++i) {
        const QString meal = m_diary.at(i).mealType;
        if (!meals.contains(meal))
            meals << meal;
    }
    // Known meals in server order, then any others in the order they appear.
    QStringList sortedMeals;
    for (int i = 0; i < order.size(); ++i)
        for (int j = 0; j < meals.size(); ++j)
            if (meals.at(j).toLower() == order.at(i) && !sortedMeals.contains(meals.at(j)))
                sortedMeals << meals.at(j);
    for (int j = 0; j < meals.size(); ++j)
        if (!sortedMeals.contains(meals.at(j)))
            sortedMeals << meals.at(j);

    m_entries.clear();
    double kcal = 0.0, protein = 0.0, carbs = 0.0, fat = 0.0;
    for (int g = 0; g < sortedMeals.size(); ++g) {
        double mealKcal = 0.0;
        QVariantList items;
        for (int i = 0; i < m_diary.size(); ++i) {
            const DiaryEntry &e = m_diary.at(i);
            if (e.mealType != sortedMeals.at(g))
                continue;
            mealKcal += e.kcal;
            kcal += e.kcal;
            protein += e.protein;
            carbs += e.carbs;
            fat += e.fat;
            QVariantMap item;
            item["title"] = e.name;
            item["description"] = QString::number(e.quantity) + " " + e.unit + " · " + kcalText(e.kcal);
            item["meal"] = e.mealType;
            item["mealTypeId"] = e.mealTypeId;
            item["quantity"] = e.quantity;
            item["unit"] = e.unit;
            item["id"] = e.id;
            item["recipeId"] = e.recipeId;
            if (!m_recipeNames.value(e.recipeId).isEmpty())
                item["description"] = item.value("description").toString() + " · " + m_recipeNames.value(e.recipeId);
            items.append(item);
        }
        QString name = sortedMeals.at(g);
        if (!name.isEmpty())
            name[0] = name.at(0).toUpper();
        QVariantMap header;
        header["header"] = true;
        header["title"] = name + " · " + kcalText(mealKcal);
        m_entries.append(header);
        m_entries << items;
    }
    const double kcalGoal = m_goals.value("calories").toDouble();
    m_totalText = kcalGoal > 0 ? kcalText(kcal) + " / " + kcalText(kcalGoal) : kcalText(kcal);
    m_macroText = tr("Protein %1 · Carbs %2 · Fat %3")
                      .arg(gramsText(protein, m_goals.value("protein").toDouble()),
                           gramsText(carbs, m_goals.value("carbs").toDouble()),
                           gramsText(fat, m_goals.value("fat").toDouble()));
    emit diaryChanged();
}

QString SparkyClient::gramsText(double value, double goal)
{
    QString t = QString::number(qRound(value));
    if (goal > 0)
        t += "/" + QString::number(qRound(goal));
    return t + " g";
}

void SparkyClient::onGoalsReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->property("day").toDate() != m_date)
        return; // answer for a day that is no longer shown
    if (!reply->ok() || reply->status() != 200)
        return; // goals are optional; totals still show
    bb::data::JsonDataAccess jda;
    const QVariant json = jda.loadFromBuffer(reply->body());
    if (jda.hasError())
        return;
    // Single day: an object; with end_date the server answers a list.
    m_goals = json.type() == QVariant::List ? json.toList().value(0).toMap() : json.toMap();
    buildEntries();
    updateWaterText();
}

void SparkyClient::onContainersReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (!reply->ok())
        m_containersAsked = false; // no connection: ask again with the next reload
    if (!reply->ok() || reply->status() != 200)
        return; // the server falls back to 250 ml per drink
    bb::data::JsonDataAccess jda;
    const QVariantList list = jda.loadFromBuffer(reply->body()).toList();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap c = list.at(i).toMap();
        if (i == 0 || c.value("is_primary").toBool()) {
            m_containerId = c.value("id").toInt();
            const double servings = qMax(1.0, c.value("servings_per_container").toDouble());
            m_drinkText = QString::number(qRound(c.value("volume").toDouble() / servings)) + " "
                          + c.value("unit").toString();
            if (c.value("is_primary").toBool())
                break;
        }
    }
    updateWaterText();
}

void SparkyClient::onWaterReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->property("day").toDate() != m_date)
        return; // answer for a day that is no longer shown
    if (!reply->ok() || reply->status() != 200) {
        m_waterText = tr("Water: not available (HTTP %1)").arg(reply->status());
        emit waterChanged();
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantMap w = jda.loadFromBuffer(reply->body()).toMap();
    m_waterMl = w.value("water_ml").toDouble();
    m_waterKnown = true;
    updateWaterText();
}

void SparkyClient::updateWaterText()
{
    if (!m_waterKnown)
        return;
    const double goal = m_goals.value("water_goal_ml").toDouble();
    m_waterText = tr("Water: %1 ml").arg(qRound(m_waterMl));
    if (goal > 0)
        m_waterText += tr(" of %1 ml").arg(qRound(goal));
    emit waterChanged();
}

void SparkyClient::addWater(int drinks)
{
    if (!configured() || drinks == 0)
        return;
    QVariantMap body;
    body["entry_date"] = m_date.toString("yyyy-MM-dd");
    body["change_drinks"] = drinks;
    body["container_id"] = m_containerId > 0 ? QVariant(m_containerId) : QVariant();
    QByteArray json;
    bb::data::JsonDataAccess jda;
    jda.saveToBuffer(QVariant(body), &json);
    HttpReply *reply = send("POST", serverUrl() + "/api/measurements/water-intake", json);
    reply->setProperty("drinks", drinks);
    connect(reply, SIGNAL(finished()), this, SLOT(onAddWaterReply()));
}

void SparkyClient::onAddWaterReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    const int status = reply->status();
    if (!reply->ok() || (status != 200 && status != 201)) {
        logFailed(tr("Could not log water"), reply);
        return;
    }
    // A removal can also delete a linked food entry: refresh the whole day.
    if (reply->property("drinks").toInt() < 0)
        reload();
    else
        loadWater();
}

void SparkyClient::setBusy(bool b)
{
    if (m_busy == b)
        return;
    m_busy = b;
    emit busyChanged();
}

void SparkyClient::setSaving(bool s)
{
    if (m_saving == s)
        return;
    m_saving = s;
    emit savingChanged();
}

void SparkyClient::setStatus(const QString &s)
{
    m_diaryStatus = false;
    if (m_status == s)
        return;
    m_status = s;
    emit statusChanged();
}

// Search = the user's own saved foods (foods-paginated, a DB query) plus, like the
// web app, online results from the user's first active food provider
// (OpenFoodFacts, USDA, ...). Online results are saved to the library on logging.
void SparkyClient::searchFoods(const QString &text)
{
    const QString term = text.trimmed();
    if (!configured() || term.isEmpty())
        return;
    ++m_searchSeq;
    m_searchTerm = term;
    m_scannedCode.clear();
    m_localFoods.clear();
    m_onlineFoods.clear();
    m_localError.clear();
    m_onlineError.clear();
    m_localDone = false;
    m_onlineDone = false;
    rebuildFoods();

    QUrl url(serverUrl() + "/api/foods/foods-paginated");
    url.addQueryItem("searchTerm", term);
    url.addQueryItem("currentPage", "1");
    url.addQueryItem("itemsPerPage", "20");
    url.addQueryItem("sortBy", "name:asc");
    setBusy(true);
    setStatus(tr("Searching…"));
    HttpReply *reply = send("GET", QString::fromLatin1(url.toEncoded()));
    reply->setProperty("seq", m_searchSeq);
    connect(reply, SIGNAL(finished()), this, SLOT(onFoodsReply()));

    if (m_providersLoaded) {
        searchOnline();
    } else {
        HttpReply *p = send("GET", serverUrl() + "/api/external-providers");
        p->setProperty("seq", m_searchSeq);
        connect(p, SIGNAL(finished()), this, SLOT(onProvidersReply()));
    }
}

void SparkyClient::onProvidersReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->property("seq").toInt() != m_searchSeq)
        return;
    if (!reply->ok() || reply->status() != 200) {
        // The provider list may be closed on a locked-down gateway (its reply can
        // carry provider app ids). Fall back to OpenFoodFacts, which needs no key;
        // the server picks the user's OFF settings when no providerId is sent.
        m_providerId.clear();
        m_providerType = "openfoodfacts";
        m_providerName = "OpenFoodFacts";
        m_providersLoaded = reply->ok(); // no connection: ask again with the next search
        searchOnline();
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantList list = jda.loadFromBuffer(reply->body()).toList();
    m_providerId.clear();
    m_providerType.clear();
    m_providerName.clear();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap p = list.at(i).toMap();
        if (p.contains("is_active") && !p.value("is_active").toBool())
            continue;
        const QVariantList cats = p.value("categories").toList();
        bool food = cats.isEmpty();
        for (int c = 0; c < cats.size(); ++c)
            if (cats.at(c).toString() == "food")
                food = true;
        if (!food)
            continue;
        m_providerId = p.value("id").toString();
        m_providerType = p.value("provider_type").toString();
        m_providerName = p.value("provider_name").toString();
        break;
    }
    m_providersLoaded = true;
    searchOnline();
}

void SparkyClient::searchOnline()
{
    if (m_providerType.isEmpty()) {
        m_onlineDone = true;
        rebuildFoods();
        return;
    }
    QUrl url(serverUrl() + "/api/v2/foods/search/"
             + QString::fromLatin1(QUrl::toPercentEncoding(m_providerType)));
    url.addQueryItem("query", m_searchTerm);
    if (!m_providerId.isEmpty())
        url.addQueryItem("providerId", m_providerId);
    url.addQueryItem("page", "1");
    url.addQueryItem("pageSize", "20");
    HttpReply *reply = send("GET", QString::fromLatin1(url.toEncoded()));
    reply->setProperty("seq", m_searchSeq);
    connect(reply, SIGNAL(finished()), this, SLOT(onOnlineReply()));
}

// One list item from a SparkyFitness food (local or online).
static QVariantMap foodItem(const QVariantMap &f, const QString &source)
{
    const QVariantMap v = f.value("default_variant").toMap();
    QString title = f.value("name").toString();
    const QString brand = f.value("brand").toString();
    if (!brand.isEmpty())
        title += " (" + brand + ")";
    QString desc = v.value("serving_size").toString() + " " + v.value("serving_unit").toString()
                   + " · " + kcalText(v.value("calories").toDouble());
    if (!source.isEmpty())
        desc += " · " + source;
    QVariantMap item;
    item["title"] = title;
    item["description"] = desc;
    item["foodId"] = f.value("id").toString();
    item["variantId"] = v.value("id").toString();
    item["servingSize"] = v.value("serving_size").toDouble();
    item["servingUnit"] = v.value("serving_unit").toString();
    item["kcal"] = v.value("calories").toDouble();
    return item;
}

void SparkyClient::onFoodsReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->property("seq").toInt() != m_searchSeq)
        return;
    m_localDone = true;
    const int status = reply->status();
    if (!reply->ok() || status != 200) {
        m_localError = tr("saved foods: %1 (HTTP %2)").arg(reply->errorString()).arg(status);
        rebuildFoods();
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantMap answer = jda.loadFromBuffer(reply->body()).toMap();
    if (jda.hasError()) {
        m_localError = tr("saved foods: unreadable answer");
        rebuildFoods();
        return;
    }
    const QVariantList list = answer.value("foods").toList();
    for (int i = 0; i < list.size(); ++i)
        m_localFoods.append(registerFood(foodItem(list.at(i).toMap(), QString())));
    rebuildFoods();
}

void SparkyClient::onOnlineReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->property("seq").toInt() != m_searchSeq)
        return;
    m_onlineDone = true;
    const int status = reply->status();
    if (!reply->ok() || status != 200) {
        m_onlineError = tr("%1: %2 (HTTP %3)").arg(m_providerName, reply->errorString()).arg(status);
        if (status != 0 && !reply->body().isEmpty())
            m_onlineError += " " + QString::fromUtf8(reply->body().left(200));
        rebuildFoods();
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantMap answer = jda.loadFromBuffer(reply->body()).toMap();
    if (jda.hasError()) {
        m_onlineError = tr("%1: unreadable answer").arg(m_providerName);
        rebuildFoods();
        return;
    }
    const QVariantList list = answer.value("foods").toList();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap f = list.at(i).toMap();
        QVariantMap item = foodItem(f, m_providerName.isEmpty() ? tr("online") : m_providerName);
        if (!f.value("id").toString().isEmpty() && !f.value("default_variant").toMap().value("id").toString().isEmpty()) {
            m_onlineFoods.append(registerFood(item)); // already a library food
        } else {
            item["foodId"] = QString();
            m_onlineFoods.append(registerFood(item, f));
        }
    }
    rebuildFoods();
}

// Barcode from the camera: GET /api/v2/foods/barcode/{digits} answers
// {source, food}; a food with an id is already in the library.
void SparkyClient::lookupBarcode(const QString &code)
{
    QString digits;
    for (int i = 0; i < code.size(); ++i)
        if (code.at(i).isDigit())
            digits += code.at(i);
    if (!configured() || digits.size() < 8 || digits.size() > 14) {
        setStatus(tr("Not a food barcode: %1").arg(code));
        return;
    }
    ++m_searchSeq;
    m_searchTerm = digits;
    m_scannedCode = digits;
    m_localFoods.clear();
    m_onlineFoods.clear();
    m_localError.clear();
    m_onlineError.clear();
    m_localDone = false;
    m_onlineDone = true;
    rebuildFoods();
    HttpReply *reply = get("/api/v2/foods/barcode/" + digits);
    reply->setProperty("seq", m_searchSeq);
    connect(reply, SIGNAL(finished()), this, SLOT(onBarcodeReply()));
}

// After a lookup that got no answer: the same code again, without the camera.
void SparkyClient::retryBarcode()
{
    if (!m_retryCode.isEmpty())
        lookupBarcode(QString(m_retryCode)); // a copy: the lookup clears m_retryCode
}

void SparkyClient::onBarcodeReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->property("seq").toInt() != m_searchSeq)
        return;
    m_localDone = true;
    if (!reply->ok() || reply->status() != 200) {
        if (reply->status() == 0)
            m_localError = tr("barcode %1: %2").arg(m_searchTerm, reply->errorString());
        else
            m_localError = tr("barcode %1: %2 (HTTP %3)").arg(m_searchTerm, reply->errorString()).arg(reply->status());
        rebuildFoods();
        m_retryCode = m_searchTerm;
        emit retryCodeChanged();
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantMap answer = jda.loadFromBuffer(reply->body()).toMap();
    const QVariantMap f = answer.value("food").toMap();
    if (f.isEmpty()) {
        rebuildFoods();
        setStatus(tr("No food found for barcode %1. You can add it with \"New food\".").arg(m_searchTerm));
        return;
    }
    m_scannedCode.clear(); // found: a new food typed in now is another one
    const bool inLibrary = !f.value("id").toString().isEmpty()
                           && !f.value("default_variant").toMap().value("id").toString().isEmpty();
    if (inLibrary) {
        m_localFoods.append(registerFood(foodItem(f, tr("barcode"))));
    } else {
        QVariantMap item = foodItem(f, answer.value("source").toString());
        item["foodId"] = QString();
        m_onlineFoods.append(registerFood(item, f));
    }
    rebuildFoods();
}

// Before typing: the user's recent and most used foods (GET /api/foods?limit=N).
void SparkyClient::loadRecentFoods()
{
    if (!configured())
        return;
    followToday();
    m_scannedCode.clear();
    m_shownFoods.clear();
    m_onlineRaw.clear();
    ++m_searchSeq;
    m_searchTerm.clear();
    m_localFoods.clear();
    m_onlineFoods.clear();
    m_localError.clear();
    m_onlineError.clear();
    m_localDone = false;
    m_onlineDone = true;
    rebuildFoods();
    HttpReply *reply = get("/api/foods?limit=15");
    reply->setProperty("seq", m_searchSeq);
    connect(reply, SIGNAL(finished()), this, SLOT(onRecentReply()));
}

void SparkyClient::onRecentReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->property("seq").toInt() != m_searchSeq)
        return;
    m_localDone = true;
    if (!reply->ok() || reply->status() != 200) {
        m_localError = tr("recent foods: %1 (HTTP %2)").arg(reply->errorString()).arg(reply->status());
        rebuildFoods();
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantMap answer = jda.loadFromBuffer(reply->body()).toMap();
    QStringList seen;
    const char *const lists[] = { "recentFoods", "topFoods" };
    for (int l = 0; l < 2; ++l) {
        const QVariantList list = answer.value(lists[l]).toList();
        for (int i = 0; i < list.size(); ++i) {
            const QVariantMap f = list.at(i).toMap();
            const QString id = f.value("id").toString();
            if (id.isEmpty() || seen.contains(id))
                continue;
            seen << id;
            m_localFoods.append(registerFood(foodItem(f, l == 0 ? tr("recent") : tr("frequent"))));
        }
    }
    if (m_localFoods.isEmpty())
        m_localError = QString();
    rebuildFoods();
    if (m_localFoods.isEmpty())
        setStatus(tr("Type a food name and press Enter."));
}

// Changes quantity and/or meal of a diary entry (PUT /api/food-entries/{id}).
// Only changed fields are sent: a meal-only change keeps the entry's stored
// nutrition; a new quantity makes the server recalculate from the food's
// current values (as the web app does). quantity <= 0 / empty meal = unchanged.
void SparkyClient::updateEntry(const QString &entryId, double quantity, const QString &unit,
                               const QString &mealTypeId)
{
    if (!configured() || entryId.isEmpty() || (quantity <= 0.0 && mealTypeId.isEmpty()))
        return;
    QVariantMap body;
    if (quantity > 0.0) {
        body["quantity"] = quantity;
        if (!unit.isEmpty())
            body["unit"] = unit;
    }
    if (!mealTypeId.isEmpty())
        body["meal_type_id"] = mealTypeId;
    QByteArray json;
    bb::data::JsonDataAccess jda;
    jda.saveToBuffer(QVariant(body), &json);
    setBusy(true);
    HttpReply *reply = send("PUT", serverUrl() + "/api/food-entries/"
                                       + QString::fromLatin1(QUrl::toPercentEncoding(entryId)), json);
    connect(reply, SIGNAL(finished()), this, SLOT(onUpdateEntryReply()));
}

void SparkyClient::onUpdateEntryReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    const int status = reply->status();
    if (!reply->ok() || (status != 200 && status != 201)) {
        QString e = tr("Could not change the entry: %1 (HTTP %2)").arg(reply->errorString()).arg(status);
        if (!reply->body().isEmpty())
            e += " " + QString::fromUtf8(reply->body().left(200));
        setStatus(e);
        return;
    }
    reload();
}

// Gives a search result the key that logFoodItem() takes. raw: the provider's food
// when it is not in the user's library yet.
QVariantMap SparkyClient::registerFood(const QVariantMap &item, const QVariantMap &raw)
{
    QVariantMap m = item;
    m["index"] = m_nextFoodKey;
    m_shownFoods.insert(m_nextFoodKey, m);
    if (!raw.isEmpty())
        m_onlineRaw.insert(m_nextFoodKey, raw);
    ++m_nextFoodKey;
    return m;
}

// Local results first, then online ones.
void SparkyClient::rebuildFoods()
{
    if (!m_retryCode.isEmpty()) {
        m_retryCode.clear();
        emit retryCodeChanged();
    }
    m_foods.clear();
    for (int i = 0; i < m_localFoods.size(); ++i)
        m_foods.append(m_localFoods.at(i));
    for (int i = 0; i < m_onlineFoods.size(); ++i)
        m_foods.append(m_onlineFoods.at(i));
    const bool done = m_localDone && m_onlineDone;
    QStringList notes;
    if (!m_localError.isEmpty())
        notes << tr("Search failed for %1").arg(m_localError);
    if (!m_onlineError.isEmpty())
        notes << tr("Search failed for %1").arg(m_onlineError);
    if (done && m_providerType.isEmpty() && m_providersLoaded && m_foods.isEmpty() && notes.isEmpty())
        notes << tr("No food found in your saved foods, and no online food provider is active "
                    "on your SparkyFitness server (web: Settings > Food providers).");
    else if (done && m_foods.isEmpty() && notes.isEmpty())
        notes << tr("No food found.");
    else if (!done)
        notes << tr("Searching…");
    setBusy(!done);
    setStatus(notes.join("\n"));
    emit foodsChanged();
}

void SparkyClient::logFoodItem(int key, const QString &mealTypeId, double quantity, const QString &unit)
{
    if (!mealTypeId.isEmpty())
        useFoodItem(key, mealTypeId, quantity, unit);
}

void SparkyClient::useFoodItem(int key, const QString &mealTypeId, double quantity, const QString &unit)
{
    if (m_saving || !m_shownFoods.contains(key))
        return; // saving: a second tap must not log the food twice
    const QVariantMap item = m_shownFoods.value(key);
    if (!item.value("foodId").toString().isEmpty()) {
        if (mealTypeId.isEmpty())
            addIngredient(item.value("foodId").toString(), item.value("variantId").toString(),
                          item.value("title").toString(), quantity, unit,
                          scaledValue(item.value("kcal").toDouble(), quantity, item.value("servingSize").toDouble()));
        else
            logFood(item.value("foodId").toString(), item.value("variantId").toString(), mealTypeId, quantity, unit);
        return;
    }
    if (!m_onlineRaw.contains(key))
        return;
    // Save the provider's food into the user's library first, as the web app does.
    const QVariantMap f = m_onlineRaw.value(key);
    const QVariantMap v = f.value("default_variant").toMap();
    QVariantMap body;
    body["name"] = f.value("name");
    body["brand"] = f.value("brand");
    static const char *const keys[] = {
        "serving_size", "serving_unit", "calories", "protein", "carbs", "fat", "saturated_fat",
        "polyunsaturated_fat", "monounsaturated_fat", "trans_fat", "cholesterol", "sodium",
        "potassium", "dietary_fiber", "sugars", "vitamin_a", "vitamin_c", "calcium", "iron",
        "caffeine_mg", "water_ml", "alcohol_g", 0 };
    for (int k = 0; keys[k]; ++k)
        if (v.contains(keys[k]) && !v.value(keys[k]).isNull())
            body[keys[k]] = v.value(keys[k]);
    body["is_custom"] = false;
    if (!f.value("barcode").toString().isEmpty())
        body["barcode"] = f.value("barcode");
    if (!f.value("provider_type").toString().isEmpty())
        body["provider_type"] = f.value("provider_type");
    if (!f.value("provider_external_id").toString().isEmpty())
        body["provider_external_id"] = f.value("provider_external_id");
    saveFood(body, mealTypeId, quantity, unit);
}

// A food the user types in (nothing found online): saved to the library, then logged.
// The barcode of a scan without a result is stored too, so the next scan finds the food.
void SparkyClient::createFood(const QVariantMap &food, const QString &mealTypeId, double quantity)
{
    if (!mealTypeId.isEmpty())
        newFood(food, mealTypeId, quantity);
}

void SparkyClient::newFood(const QVariantMap &food, const QString &mealTypeId, double quantity)
{
    const QString name = food.value("name").toString().trimmed();
    const double size = food.value("serving_size").toDouble();
    QString unit = food.value("serving_unit").toString().trimmed();
    if (unit.isEmpty())
        unit = "g";
    if (!configured() || m_saving || name.isEmpty() || size <= 0.0 || quantity <= 0.0)
        return;
    QVariantMap body;
    body["name"] = name;
    body["brand"] = food.value("brand").toString().trimmed();
    body["serving_size"] = size;
    body["serving_unit"] = unit;
    static const char *const keys[] = { "calories", "protein", "carbs", "fat", 0 };
    for (int k = 0; keys[k]; ++k)
        body[keys[k]] = qMax(0.0, food.value(keys[k]).toDouble());
    body["is_custom"] = true;
    if (!m_scannedCode.isEmpty())
        body["barcode"] = m_scannedCode;
    saveFood(body, mealTypeId, quantity, unit);
}

// Usual meal for the time of day, as an index into mealTypes (0 when nothing fits).
int SparkyClient::suggestedMealIndex() const
{
    const int h = QTime::currentTime().hour();
    const QString want = h >= 4 && h < 11 ? "breakfast" : h >= 11 && h < 15 ? "lunch"
                         : h >= 17 && h < 22 ? "dinner" : "snack";
    for (int i = 0; i < m_mealTypes.size(); ++i)
        if (m_mealTypes.at(i).toMap().value("name").toString().toLower().startsWith(want))
            return i;
    return 0;
}

void SparkyClient::saveFood(const QVariantMap &body, const QString &mealTypeId, double quantity, const QString &unit)
{
    m_pendingMeal = mealTypeId;
    m_pendingQuantity = quantity;
    m_pendingUnit = unit;
    m_pendingFood = body;
    if (!m_savedFoodId.isEmpty() && body == m_savedBody) {
        useSavedFood(m_savedFoodId, m_savedVariantId);
        return;
    }
    QByteArray json;
    bb::data::JsonDataAccess jda;
    jda.saveToBuffer(QVariant(body), &json);
    setBusy(true);
    setSaving(true);
    setStatus(tr("Saving the food to your library…"));
    HttpReply *reply = send("POST", serverUrl() + "/api/foods", json);
    connect(reply, SIGNAL(finished()), this, SLOT(onSaveFoodReply()));
}

void SparkyClient::onSaveFoodReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    setSaving(false);
    const int status = reply->status();
    if (!reply->ok() || (status != 200 && status != 201)) {
        QString e = tr("Could not save the food: %1 (HTTP %2)").arg(reply->errorString()).arg(status);
        if (!reply->body().isEmpty())
            e += " " + QString::fromUtf8(reply->body().left(200));
        setStatus(e);
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantMap food = jda.loadFromBuffer(reply->body()).toMap();
    const QString foodId = food.value("id").toString();
    if (jda.hasError() || foodId.isEmpty()) {
        setStatus(tr("The server saved the food but sent no id."));
        return;
    }
    QString variantId = food.value("default_variant").toMap().value("id").toString();
    if (variantId.isEmpty())
        variantId = food.value("default_variant_id").toString();
    m_savedBody = m_pendingFood;
    m_savedFoodId = foodId;
    m_savedVariantId = variantId;
    useSavedFood(foodId, variantId);
}

// The food of saveFood() is in the library: on to the diary or the recipe.
void SparkyClient::useSavedFood(const QString &foodId, const QString &variantId)
{
    if (m_pendingMeal.isEmpty()) {
        addIngredient(foodId, variantId, m_pendingFood.value("name").toString(), m_pendingQuantity, m_pendingUnit,
                      scaledValue(m_pendingFood.value("calories").toDouble(), m_pendingQuantity,
                                  m_pendingFood.value("serving_size").toDouble()));
        return;
    }
    logFood(foodId, variantId, m_pendingMeal, m_pendingQuantity, m_pendingUnit);
}

void SparkyClient::loadMealTypes()
{
    if (!configured())
        return;
    HttpReply *reply = get("/api/meal-types");
    connect(reply, SIGNAL(finished()), this, SLOT(onMealTypesReply()));
}

void SparkyClient::onMealTypesReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (!reply->ok())
        return;
    bb::data::JsonDataAccess jda;
    const QVariantList list = jda.loadFromBuffer(reply->body()).toList();
    if (jda.hasError())
        return;
    // simple insertion sort by sort_order (lists are tiny)
    QVariantList sorted;
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap m = list.at(i).toMap();
        if (m.contains("is_visible") && !m.value("is_visible").toBool())
            continue;
        QVariantMap item;
        item["id"] = m.value("id").toString();
        item["name"] = m.value("name").toString();
        item["order"] = m.value("sort_order").toInt();
        int pos = sorted.size();
        while (pos > 0 && sorted.at(pos - 1).toMap().value("order").toInt() > item.value("order").toInt())
            --pos;
        sorted.insert(pos, item);
    }
    m_mealTypes = sorted;
    emit mealTypesChanged();
    if (!m_diary.isEmpty())
        buildEntries();
}

void SparkyClient::logFood(const QString &foodId, const QString &variantId,
                           const QString &mealTypeId, double quantity, const QString &unit)
{
    if (!configured() || foodId.isEmpty() || mealTypeId.isEmpty() || quantity <= 0.0)
        return;
    QVariantMap body;
    body["food_id"] = foodId;
    if (!variantId.isEmpty())
        body["variant_id"] = variantId;
    body["meal_type_id"] = mealTypeId;
    body["quantity"] = quantity;
    body["unit"] = unit;
    body["entry_date"] = m_date.toString("yyyy-MM-dd");
    QByteArray json;
    bb::data::JsonDataAccess jda;
    jda.saveToBuffer(QVariant(body), &json);
    setBusy(true);
    setSaving(true);
    HttpReply *reply = send("POST", serverUrl() + "/api/food-entries/", json);
    connect(reply, SIGNAL(finished()), this, SLOT(onLogReply()));
}

void SparkyClient::onLogReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    setSaving(false);
    const int status = reply->status();
    if (!reply->ok() || (status != 200 && status != 201)) {
        if (reply->ok())
            m_savedFoodId.clear(); // refused: perhaps the food is gone, save it again next time
        logFailed(tr("Could not log the food"), reply);
        return;
    }
    setStatus(tr("Logged."));
    emit foodLogged();
    reload();
}

void SparkyClient::deleteEntry(const QString &entryId)
{
    if (!configured() || entryId.isEmpty())
        return;
    setBusy(true);
    HttpReply *reply = send("DELETE", serverUrl() + "/api/food-entries/"
                                          + QString::fromLatin1(QUrl::toPercentEncoding(entryId)));
    connect(reply, SIGNAL(finished()), this, SLOT(onDeleteReply()));
}

void SparkyClient::onDeleteReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    const int status = reply->status();
    if (!reply->ok() || (status != 200 && status != 204)) {
        setStatus(tr("Could not delete the entry: %1 (HTTP %2)").arg(reply->errorString()).arg(status));
        return;
    }
    reload();
}
