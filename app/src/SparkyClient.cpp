// SPDX-License-Identifier: MIT
#include "SparkyClient.h"
#include "DiaryParse.h"

#include <QDir>
#include <QFile>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include "HttpReply.h"
#include "TlsHttp.h"

#include <bb/data/JsonDataAccess>

SparkyClient::SparkyClient(QObject *parent)
    : QObject(parent)
    , m_tlsReady(tlsHttpGlobalInit())
    , m_date(QDate::currentDate())
    , m_busy(false)
    , m_searchSeq(0)
    , m_localDone(true)
    , m_onlineDone(true)
    , m_providersLoaded(false)
    , m_pendingQuantity(0.0)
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

QString SparkyClient::dateText() const
{
    if (m_date == QDate::currentDate())
        return tr("Today");
    return m_date.toString("yyyy-MM-dd");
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
    m_date = QDate::currentDate();
    reload();
}

void SparkyClient::loadPrevDay()
{
    m_date = m_date.addDays(-1);
    reload();
}

void SparkyClient::loadNextDay()
{
    m_date = m_date.addDays(1);
    reload();
}

// BB10's own TLS (Qt 4 + system OpenSSL) fails with many current servers,
// so every request goes through the bundled Mbed TLS (TlsHttp, TLS 1.2/1.3).
HttpReply *SparkyClient::send(const QByteArray &method, const QString &url, const QByteArray &body)
{
    QList<QByteArray> headers;
    headers << "x-api-key: " + m_settings.value("server/apiKey").toString().toLatin1();
    headers << "Accept: application/json";
    headers << "User-Agent: FitBerry/0.0 (BlackBerry 10)";
    if (!body.isEmpty())
        headers << "Content-Type: application/json";
    return new HttpReply(method, url, serverName(), headers, body, this);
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
    connect(reply, SIGNAL(finished()), this, SLOT(onDiaryReply()));
}

void SparkyClient::onDiaryReply()
{
    HttpReply *reply = qobject_cast<HttpReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    const int status = reply->status();
    if (!reply->ok() || status != 200) {
        if (status == 401 || status == 403)
            setStatus(tr("The server refused the API key (HTTP %1).").arg(status));
        else
            setStatus(tr("Could not load the diary: %1 (HTTP %2)").arg(reply->errorString()).arg(status));
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariant json = jda.loadFromBuffer(reply->body());
    if (jda.hasError()) {
        setStatus(tr("The server sent an answer FitBerry cannot read."));
        return;
    }
    const QList<DiaryEntry> list = parseDiary(json);
    double total = 0.0;
    m_entries.clear();
    for (int i = 0; i < list.size(); ++i) {
        const DiaryEntry &e = list.at(i);
        total += e.kcal;
        QVariantMap item;
        item["title"] = e.name;
        item["description"] = QString::number(e.quantity) + " " + e.unit + " · " + kcalText(e.kcal);
        item["meal"] = e.mealType;
        item["id"] = e.id;
        m_entries.append(item);
    }
    m_totalText = kcalText(total);
    setStatus(list.isEmpty() ? tr("Nothing logged on this day.") : QString());
    emit diaryChanged();
}

void SparkyClient::setBusy(bool b)
{
    if (m_busy == b)
        return;
    m_busy = b;
    emit busyChanged();
}

void SparkyClient::setStatus(const QString &s)
{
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
    m_localFoods.clear();
    m_onlineFoods.clear();
    m_onlineRaw.clear();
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
        m_providersLoaded = true;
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
        m_localFoods.append(foodItem(list.at(i).toMap(), QString()));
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
            m_onlineFoods.append(item); // already a library food
            m_onlineRaw.append(QVariant());
        } else {
            item["foodId"] = QString();
            m_onlineFoods.append(item);
            m_onlineRaw.append(f);
        }
    }
    rebuildFoods();
}

// Local results first, then online ones; each item carries its index for logFoodItem().
void SparkyClient::rebuildFoods()
{
    m_foods.clear();
    for (int i = 0; i < m_localFoods.size(); ++i)
        m_foods.append(m_localFoods.at(i));
    for (int i = 0; i < m_onlineFoods.size(); ++i)
        m_foods.append(m_onlineFoods.at(i));
    for (int i = 0; i < m_foods.size(); ++i) {
        QVariantMap m = m_foods.at(i).toMap();
        m["index"] = i;
        m_foods[i] = m;
    }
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

void SparkyClient::logFoodItem(int index, const QString &mealTypeId, double quantity, const QString &unit)
{
    if (index < 0 || index >= m_foods.size())
        return;
    const QVariantMap item = m_foods.at(index).toMap();
    if (!item.value("foodId").toString().isEmpty()) {
        logFood(item.value("foodId").toString(), item.value("variantId").toString(), mealTypeId, quantity, unit);
        return;
    }
    const int online = index - m_localFoods.size();
    if (online < 0 || online >= m_onlineRaw.size() || !m_onlineRaw.at(online).isValid())
        return;
    // Save the provider's food into the user's library first, as the web app does.
    const QVariantMap f = m_onlineRaw.at(online).toMap();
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
    QByteArray json;
    bb::data::JsonDataAccess jda;
    jda.saveToBuffer(QVariant(body), &json);
    m_pendingMeal = mealTypeId;
    m_pendingQuantity = quantity;
    m_pendingUnit = unit;
    setBusy(true);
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
    const int status = reply->status();
    if (!reply->ok() || (status != 200 && status != 201)) {
        setStatus(tr("Could not log the food: %1 (HTTP %2)").arg(reply->errorString()).arg(status));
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
