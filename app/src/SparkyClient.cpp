// SPDX-License-Identifier: MIT
#include "SparkyClient.h"
#include "DiaryParse.h"

#include <QUrl>
#include <QVariantMap>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <bb/data/JsonDataAccess>

SparkyClient::SparkyClient(QObject *parent)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
    , m_date(QDate::currentDate())
    , m_busy(false)
{
}

QString SparkyClient::serverUrl() const
{
    return m_settings.value("server/url").toString();
}

bool SparkyClient::configured() const
{
    return !serverUrl().isEmpty() && !m_settings.value("server/apiKey").toString().isEmpty();
}

QString SparkyClient::dateText() const
{
    if (m_date == QDate::currentDate())
        return tr("Today");
    return m_date.toString("yyyy-MM-dd");
}

void SparkyClient::saveSettings(const QString &url, const QString &apiKey)
{
    QString u = url.trimmed();
    while (u.endsWith('/'))
        u.chop(1);
    if (!u.isEmpty() && !u.startsWith("http://") && !u.startsWith("https://"))
        u = "https://" + u;
    m_settings.setValue("server/url", u);
    if (!apiKey.trimmed().isEmpty())
        m_settings.setValue("server/apiKey", apiKey.trimmed());
    m_settings.sync();
    emit settingsChanged();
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

QNetworkReply *SparkyClient::get(const QString &path)
{
    QNetworkRequest req(QUrl(serverUrl() + path));
    req.setRawHeader("x-api-key", m_settings.value("server/apiKey").toString().toLatin1());
    req.setRawHeader("Accept", "application/json");
    req.setRawHeader("User-Agent", "FitBerry/0.0 (BlackBerry 10)");
    return m_net->get(req);
}

void SparkyClient::reload()
{
    if (!configured()) {
        setStatus(tr("Set the server address and API key first."));
        return;
    }
    const QString d = m_date.toString("yyyy-MM-dd");
    setBusy(true);
    setStatus(tr("Loading…"));
    QNetworkReply *reply = get("/api/food-entries/range/" + d + "/" + d);
    connect(reply, SIGNAL(finished()), this, SLOT(onDiaryReply()));
}

void SparkyClient::onDiaryReply()
{
    QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError || status != 200) {
        if (status == 401 || status == 403)
            setStatus(tr("The server refused the API key (HTTP %1).").arg(status));
        else
            setStatus(tr("Could not load the diary: %1 (HTTP %2)").arg(reply->errorString()).arg(status));
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariant json = jda.loadFromBuffer(reply->readAll());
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

void SparkyClient::searchFoods(const QString &text)
{
    const QString term = text.trimmed();
    if (!configured() || term.isEmpty())
        return;
    QUrl url(serverUrl() + "/api/foods/foods-paginated");
    url.addQueryItem("searchTerm", term);
    url.addQueryItem("currentPage", "1");
    url.addQueryItem("itemsPerPage", "20");
    url.addQueryItem("sortBy", "name:asc");
    QNetworkRequest req(url);
    req.setRawHeader("x-api-key", m_settings.value("server/apiKey").toString().toLatin1());
    req.setRawHeader("Accept", "application/json");
    req.setRawHeader("User-Agent", "FitBerry/0.0 (BlackBerry 10)");
    setBusy(true);
    setStatus(QString());
    QNetworkReply *reply = m_net->get(req);
    connect(reply, SIGNAL(finished()), this, SLOT(onFoodsReply()));
}

void SparkyClient::onFoodsReply()
{
    QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    setBusy(false);
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError || status != 200) {
        setStatus(tr("Search failed: %1 (HTTP %2)").arg(reply->errorString()).arg(status));
        return;
    }
    bb::data::JsonDataAccess jda;
    const QVariantMap answer = jda.loadFromBuffer(reply->readAll()).toMap();
    if (jda.hasError()) {
        setStatus(tr("The server sent an answer FitBerry cannot read."));
        return;
    }
    const QVariantList list = answer.value("foods").toList();
    m_foods.clear();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap f = list.at(i).toMap();
        const QVariantMap v = f.value("default_variant").toMap();
        QString title = f.value("name").toString();
        const QString brand = f.value("brand").toString();
        if (!brand.isEmpty())
            title += " (" + brand + ")";
        QVariantMap item;
        item["title"] = title;
        item["description"] = v.value("serving_size").toString() + " " + v.value("serving_unit").toString()
                              + " · " + kcalText(v.value("calories").toDouble());
        item["foodId"] = f.value("id").toString();
        item["variantId"] = v.value("id").toString();
        m_foods.append(item);
    }
    if (m_foods.isEmpty())
        setStatus(tr("No food found."));
    emit foodsChanged();
}
