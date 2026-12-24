// SPDX-License-Identifier: MIT
#ifndef SPARKYCLIENT_H
#define SPARKYCLIENT_H

#include <QDate>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include "DiaryParse.h"

class HttpReply;

// Talks to the user's own SparkyFitness server with an API key (header x-api-key).
class SparkyClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString serverUrl READ serverUrl NOTIFY settingsChanged)
    Q_PROPERTY(QString serverName READ serverName NOTIFY settingsChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY settingsChanged)
    // Optional client certificate (mTLS) status line for the settings box.
    Q_PROPERTY(QString clientCertText READ clientCertText NOTIFY settingsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // A food is being saved or logged (unlike busy, not set while only searching).
    Q_PROPERTY(bool saving READ saving NOTIFY savingChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString dateText READ dateText NOTIFY diaryChanged)
    Q_PROPERTY(QString totalText READ totalText NOTIFY diaryChanged)
    // Each item: { id, title, description, meal }
    Q_PROPERTY(QVariantList entries READ entries NOTIFY diaryChanged)
    // "Protein 50/120 g · Carbs ... · Fat ..." (goal part only when a goal is set)
    Q_PROPERTY(QString macroText READ macroText NOTIFY diaryChanged)
    // "Water: 750 ml of 2500 ml"; drinkText = one drink of the primary container, e.g. "250 ml"
    Q_PROPERTY(QString waterText READ waterText NOTIFY waterChanged)
    Q_PROPERTY(QString drinkText READ drinkText NOTIFY waterChanged)
    // Search results. Each item: { title, description, foodId, variantId }
    Q_PROPERTY(QVariantList foods READ foods NOTIFY foodsChanged)
    // Visible meal types, sorted. Each item: { id, name }
    Q_PROPERTY(QVariantList mealTypes READ mealTypes NOTIFY mealTypesChanged)

public:
    explicit SparkyClient(QObject *parent = 0);

    QString serverUrl() const;
    QString serverName() const;
    bool configured() const;
    bool busy() const { return m_busy; }
    bool saving() const { return m_saving; }
    QString status() const { return m_status; }
    QString dateText() const;
    QString totalText() const { return m_totalText; }
    QVariantList entries() const { return m_entries; }
    QString macroText() const { return m_macroText; }
    QString waterText() const { return m_waterText; }
    QString drinkText() const { return m_drinkText.isEmpty() ? QString::fromLatin1("250 ml") : m_drinkText; }
    // +1 / -1 drink of the primary water container on the shown day.
    Q_INVOKABLE void addWater(int drinks);
    QString clientCertText() const;
    // Re-reads Documents/FitBerry (ca.pem, client.pem, client.key) into clientCertText.
    Q_INVOKABLE void checkCertFiles();
    QVariantList foods() const { return m_foods; }
    Q_INVOKABLE void searchFoods(const QString &text);
    QVariantList mealTypes() const { return m_mealTypes; }
    Q_INVOKABLE void loadMealTypes();
    // Logs into the day shown on the diary page.
    // Logs search result foods[index]; an online result is saved to the library first.
    // Fills foods with recent and frequent foods (search page before typing).
    Q_INVOKABLE void loadRecentFoods();
    // Looks up a scanned EAN/UPC code; the result replaces the search list.
    Q_INVOKABLE void lookupBarcode(const QString &code);
    Q_INVOKABLE void updateEntry(const QString &entryId, double quantity, const QString &unit,
                                 const QString &mealTypeId);
    Q_INVOKABLE void logFoodItem(int index, const QString &mealTypeId, double quantity, const QString &unit);
    Q_INVOKABLE void logFood(const QString &foodId, const QString &variantId,
                             const QString &mealTypeId, double quantity, const QString &unit);
    // food: name, brand, serving_size, serving_unit, calories, protein, carbs, fat (per serving).
    Q_INVOKABLE void createFood(const QVariantMap &food, const QString &mealTypeId, double quantity);
    Q_INVOKABLE int suggestedMealIndex() const;
    // Text of the last search, to prefill a new food (empty after a barcode scan).
    Q_INVOKABLE QString lastSearchText() const { return m_scannedCode.isEmpty() ? m_searchTerm : QString(); }
    // Deletes one diary entry (id from entries[i].id), then reloads the day.
    Q_INVOKABLE void deleteEntry(const QString &entryId);

    // url like "https://sparky.example.com" (no trailing slash needed); key from
    // SparkyFitness web: Settings > API keys. An empty key keeps the saved one.
    // serverName: optional TLS name (SNI + certificate check) when url's host is an IP,
    // e.g. "fitberry.internal" for a private gateway; empty = use the url's host.
    Q_INVOKABLE void saveSettings(const QString &url, const QString &apiKey, const QString &serverName);
    Q_INVOKABLE void forgetKey();
    Q_INVOKABLE void loadToday();
    Q_INVOKABLE void loadPrevDay();
    Q_INVOKABLE void loadNextDay();
    Q_INVOKABLE void reload();

Q_SIGNALS:
    void settingsChanged();
    void busyChanged();
    void savingChanged();
    void statusChanged();
    void diaryChanged();
    void foodsChanged();
    void waterChanged();
    void mealTypesChanged();
    void foodLogged();

public Q_SLOTS:
    // The app came to the foreground.
    void onAppShown();

private Q_SLOTS:
    void onDiaryReply();
    void onFoodsReply();
    void onGoalsReply();
    void onRecentReply();
    void onBarcodeReply();
    void onUpdateEntryReply();
    void onContainersReply();
    void onWaterReply();
    void onAddWaterReply();
    void onProvidersReply();
    void onOnlineReply();
    void onSaveFoodReply();
    void onMealTypesReply();
    void onLogReply();
    void onDeleteReply();

private:
    HttpReply *get(const QString &path);
    HttpReply *send(const QByteArray &method, const QString &url, const QByteArray &body = QByteArray());
    void setBusy(bool b);
    void setSaving(bool s);
    void setStatus(const QString &s);

    bool m_tlsReady;
    QString m_certText;
    QSettings m_settings;
    void changeDay(const QDate &day);
    bool followToday();
    void saveFood(const QVariantMap &body, const QString &mealTypeId, double quantity, const QString &unit);
    QDate m_date;
    QDate m_today;          // the calendar day at the last check
    QString m_scannedCode;  // barcode of the current search, empty for a text search
    bool m_busy;
    bool m_saving;
    QString m_status;
    QString m_totalText;
    QVariantList m_entries;
    QVariantList m_foods;
    void buildEntries();
    void loadWater();
    void updateWaterText();
    static QString gramsText(double value, double goal);
    QList<DiaryEntry> m_diary;
    QVariantMap m_goals;
    QString m_macroText;
    QString m_waterText;
    QString m_drinkText;
    int m_containerId;
    bool m_containersAsked;
    double m_waterMl;
    bool m_waterKnown;
    void searchOnline();
    void rebuildFoods();
    int m_searchSeq;
    QString m_searchTerm;
    QVariantList m_localFoods;
    QVariantList m_onlineFoods;
    QVariantList m_onlineRaw;   // provider food per online item (invalid = already in library)
    QString m_localError;
    QString m_onlineError;
    bool m_localDone;
    bool m_onlineDone;
    bool m_providersLoaded;
    QString m_providerId;
    QString m_providerType;
    QString m_providerName;
    QString m_pendingMeal;
    double m_pendingQuantity;
    QString m_pendingUnit;
    QVariantList m_mealTypes;
};

#endif
