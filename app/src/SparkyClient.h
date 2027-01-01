// SPDX-License-Identifier: MIT
#ifndef SPARKYCLIENT_H
#define SPARKYCLIENT_H

#include <QDate>
#include <QMap>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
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
    // Barcode whose lookup failed and can be tried again, else empty.
    Q_PROPERTY(QString retryCode READ retryCode NOTIFY retryCodeChanged)
    Q_PROPERTY(QString logText READ logText NOTIFY logChanged)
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
    // Meals logged on the last days, newest day first. Each item: { header, title } or
    // { title, description, date, mealTypeId, mealType }
    Q_PROPERTY(QVariantList recentMeals READ recentMeals NOTIFY recentMealsChanged)
    // The user's recipes ("meals" on the server). Each item: { id, name, title, description, amount, unit }
    Q_PROPERTY(QVariantList recipes READ recipes NOTIFY recipesChanged)
    // Ingredients of the recipe being written. Each item: { index, title, description }
    Q_PROPERTY(QVariantList recipeFoods READ recipeFoods NOTIFY recipeFoodsChanged)
    // Sum of the ingredients; -1 when one of them is counted in another unit than its nutrition values.
    Q_PROPERTY(double recipeKcal READ recipeKcal NOTIFY recipeFoodsChanged)
    // false while the recipe to edit is not loaded (saving now would drop its ingredients).
    Q_PROPERTY(bool recipeReady READ recipeReady NOTIFY recipeFoodsChanged)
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
    QString logText() const { return m_log.join("\n"); }
    Q_INVOKABLE bool copyLog();
    QString dateText() const;
    void log(const QString &line);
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
    // Logs the search result whose "index" is key (it stays valid while newer results
    // replace the list, so the food on screen is the one that is logged); an online result is saved to the library first.
    // Fills foods with recent and frequent foods (search page before typing).
    Q_INVOKABLE void loadRecentFoods();
    // Looks up a scanned EAN/UPC code; the result replaces the search list.
    Q_INVOKABLE void lookupBarcode(const QString &code);
    Q_INVOKABLE void retryBarcode();
    QString retryCode() const { return m_retryCode; }
    Q_INVOKABLE void updateEntry(const QString &entryId, double quantity, const QString &unit,
                                 const QString &mealTypeId);
    Q_INVOKABLE void logFoodItem(int key, const QString &mealTypeId, double quantity, const QString &unit);
    Q_INVOKABLE void logFood(const QString &foodId, const QString &variantId,
                             const QString &mealTypeId, double quantity, const QString &unit);
    // food: name, brand, serving_size, serving_unit, calories, protein, carbs, fat (per serving).
    Q_INVOKABLE void createFood(const QVariantMap &food, const QString &mealTypeId, double quantity);
    Q_INVOKABLE int suggestedMealIndex() const;
    // Text of the last search, to prefill a new food (empty after a barcode scan).
    Q_INVOKABLE QString lastSearchText() const { return m_scannedCode.isEmpty() ? m_searchTerm : QString(); }

    // Copying a logged meal and recipes (SparkyRecipes.cpp).
    QVariantList recentMeals() const { return m_recentMeals; }
    QVariantList recipes() const { return m_recipes; }
    QVariantList recipeFoods() const;
    double recipeKcal() const;
    bool recipeReady() const { return m_recipeReady; }
    Q_INVOKABLE void loadRecentMeals();
    // Copies every food of recentMeals item `meal` into the shown day.
    Q_INVOKABLE void copyMeal(const QVariantMap &meal, const QString &targetMealTypeId);
    Q_INVOKABLE void saveMealAsRecipe(const QVariantMap &meal, const QString &recipeName);
    Q_INVOKABLE void loadRecipes();
    Q_INVOKABLE void logRecipe(const QVariantMap &recipe, const QString &mealTypeId, double quantity);
    Q_INVOKABLE void deleteRecipe(const QString &recipeId);
    // Removes a logged recipe with all its foods from the diary (entries[i].recipeId).
    Q_INVOKABLE void deleteLoggedRecipe(const QString &loggedId);
    // The recipe being written: start or load, add from foods / a new food, change, remove, save.
    Q_INVOKABLE void startRecipe();
    Q_INVOKABLE void editRecipe(const QString &recipeId);
    Q_INVOKABLE void setRecipeFoodQuantity(int index, double quantity);
    Q_INVOKABLE void addFoodItemToRecipe(int key, double quantity, const QString &unit);
    Q_INVOKABLE void createFoodForRecipe(const QVariantMap &food, double quantity);
    Q_INVOKABLE void removeRecipeFood(int index);
    Q_INVOKABLE void saveRecipe(const QString &name, double servings);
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
    // Back on the diary: drops a message that belonged to the closed page,
    // but never one about the diary itself (its reload can fail before the page is gone).
    Q_INVOKABLE void clearStatus() { if (!m_busy && !m_diaryStatus) setStatus(QString()); }

Q_SIGNALS:
    void settingsChanged();
    void busyChanged();
    void savingChanged();
    void statusChanged();
    void diaryChanged();
    void foodsChanged();
    void retryCodeChanged();
    void waterChanged();
    void mealTypesChanged();
    void foodLogged();
    void logChanged();
    void recentMealsChanged();
    void recipesChanged();
    void recipeFoodsChanged();
    void ingredientAdded();
    void recipeSaved();
    // editRecipe() has the recipe; its ingredients are in recipeFoods.
    void recipeLoaded(const QString &name, double servings);
    // Short result text for a toast.
    void notice(const QString &text);

public Q_SLOTS:
    // The app came to the foreground.
    void onAppShown();

private Q_SLOTS:
    void onAnyReply();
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
    void onRecipeNamesReply();
    void onRecentMealsReply();
    void onCopyMealReply();
    void onCopyFoodReply();
    void onRecipesReply();
    void onLogRecipeReply();
    void onDeleteRecipeReply();
    void onSaveRecipeReply();
    void onEditRecipeReply();

private:
    HttpReply *get(const QString &path);
    HttpReply *send(const QByteArray &method, const QString &url, const QByteArray &body = QByteArray());
    void setBusy(bool b);
    void setSaving(bool s);
    void setStatus(const QString &s);

    bool m_tlsReady;
    QString m_certText;
    QSettings m_settings;
    // Newest line first. Never log the API key, the server address or food names.
    void checkCopied();
    void copyFoodByFood();
    void copyNextFood();
    void finishFoodCopy(const QString &problem);
    void fail(const QString &text);
    static QString dayText(const QDate &day);
    QStringList m_log;
    // The last copy, until the diary was read again: ids the server created, their day and meal.
    QStringList m_copiedIds;
    QDate m_copyDay;
    QString m_copyPlace;
    // Copying food by food, for servers whose gateway blocks the copy request.
    QMap<QString, QList<DiaryEntry> > m_recentFoods; // recentMeals[i].key -> its foods
    QString m_copyKey;
    QString m_copyMealTypeId;
    QVariantList m_copyQueue;   // request bodies still to send
    QString m_afterReload;      // message to show again once the diary was read
    int m_copyDone;
    int m_copySkipped;
    int m_copyGone;             // foods deleted from the library: cannot be logged again
    bool m_copyBlocked;         // the copy request got a 404 before in this session
    void changeDay(const QDate &day);
    bool followToday();
    // An empty mealTypeId means: into the recipe being written, not the diary.
    void useFoodItem(int key, const QString &mealTypeId, double quantity, const QString &unit);
    void newFood(const QVariantMap &food, const QString &mealTypeId, double quantity);
    void addIngredient(const QString &foodId, const QString &variantId, const QString &name,
                       double quantity, const QString &unit, double kcal);
    void loadRecipeNames();
    QString mealSelector(const QString &mealTypeId, const QString &name) const;
    QString mealTypeName(const QString &mealTypeId) const;
    HttpReply *sendJson(const QByteArray &method, const QString &path, const QVariantMap &body);
    // Something could not be logged; what: "Could not ..." text.
    void logFailed(const QString &what, HttpReply *reply);
    void useSavedFood(const QString &foodId, const QString &variantId);
    static QString failText(const QString &what, HttpReply *reply);
    void saveFood(const QVariantMap &body, const QString &mealTypeId, double quantity, const QString &unit);
    QDate m_date;
    QDate m_today;          // the calendar day at the last check
    QString m_retryCode;    // barcode whose lookup failed, empty otherwise
    QString m_scannedCode;  // barcode of the current search, empty for a text search
    bool m_busy;
    bool m_saving;
    QString m_status;
    bool m_diaryStatus; // m_status is about loading the diary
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
    QVariantMap registerFood(const QVariantMap &item, const QVariantMap &raw = QVariantMap());
    QMap<int, QVariantMap> m_shownFoods; // every result since the search page opened, by "index"
    QMap<int, QVariantMap> m_onlineRaw;  // provider food of results that are not in the library yet
    int m_nextFoodKey;
    int m_recentMealsSeq;
    // The last food saved to the library: a second try to log it must not save it again.
    QVariantMap m_savedBody;
    QString m_savedFoodId;
    QString m_savedVariantId;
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
    QVariantMap m_pendingFood;
    QMap<QString, QString> m_recipeNames; // logged recipe id -> name
    QVariantList m_recentMeals;
    QVariantList m_recipes;
    QVariantList m_recipeFoods;           // server rows + local "_name", "_kcal" (-1 = unknown)
    QString m_editRecipeId;               // empty = a new recipe
    bool m_recipeReady;
    bool m_recipeFoodsEdited;
    QVariantList m_mealTypes;
};

#endif
