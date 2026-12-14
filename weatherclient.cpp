#include "weatherclient.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrlQuery>

namespace {
constexpr qint64 kFreshCacheSeconds = 30 * 60;

QString cacheKey(const QString &city)
{
    const QByteArray normalized = city.trimmed().toCaseFolded().toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(normalized, QCryptographicHash::Sha256).toHex());
}
}

WeatherClient::WeatherClient(QObject *parent, const QUrl &geocodingEndpoint,
                             const QUrl &forecastEndpoint, const QString &cacheDirectory,
                             int timeoutMs)
    : QObject(parent),
      m_geocodingEndpoint(geocodingEndpoint.isEmpty()
                              ? QUrl(QStringLiteral("https://geocoding-api.open-meteo.com/v1/search"))
                              : geocodingEndpoint),
      m_forecastEndpoint(forecastEndpoint.isEmpty()
                             ? QUrl(QStringLiteral("https://api.open-meteo.com/v1/forecast"))
                             : forecastEndpoint),
      m_cacheDirectory(cacheDirectory),
      m_timeoutMs(qMax(1, timeoutMs))
{
}

void WeatherClient::requestWeather(const QString &city, bool forceNetwork)
{
    ++m_requestId;
    const quint64 requestId = m_requestId;
    cancelActiveReply();
    m_currentCity = city.trimmed();
    if (m_currentCity.isEmpty()) {
        fail(QStringLiteral("Укажите название города."));
        return;
    }

    if (!forceNetwork) {
        WeatherData cached;
        QDateTime stamp;
        QString cacheError;
        if (loadFromCache(m_currentCity, &cached, &stamp, &cacheError)
            && stamp.secsTo(QDateTime::currentDateTime()) >= 0
            && stamp.secsTo(QDateTime::currentDateTime()) <= kFreshCacheSeconds) {
            log(QStringLiteral("[CACHE] свежие данные использованы без запроса к сети"));
            setStage(QStringLiteral("готово (кэш)"));
            if (onWeatherReceived)
                onWeatherReceived(cached, true);
            return;
        }
    }
    requestGeocoding(m_currentCity, requestId);
}

void WeatherClient::cancel()
{
    ++m_requestId;
    if (!m_activeReply)
        return;
    log(QStringLiteral("[CANCEL] текущий HTTP-запрос отменён"));
    cancelActiveReply();
    setStage(QStringLiteral("запрос отменён"));
}

bool WeatherClient::loadFromCache(const QString &city, WeatherData *data,
                                  QDateTime *receivedAt, QString *error) const
{
    if (city.trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("Для чтения кэша укажите город.");
        return false;
    }
    QFile file(cachePathForCity(city));
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Кэш для города «%1» не найден или недоступен: %2")
                         .arg(city.trimmed(), file.errorString());
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error)
            *error = QStringLiteral("Файл кэша повреждён: %1").arg(parseError.errorString());
        return false;
    }
    const QJsonObject root = document.object();
    const QDateTime stamp = QDateTime::fromString(root.value(QStringLiteral("receivedAt")).toString(), Qt::ISODate);
    const WeatherData cached = WeatherData::fromJson(root.value(QStringLiteral("weather")).toObject());
    if (root.value(QStringLiteral("formatVersion")).toInt(-1) != 1
        || root.value(QStringLiteral("cityKey")).toString() != cacheKey(city)
        || !stamp.isValid() || !cached.valid) {
        if (error)
            *error = QStringLiteral("Кэш имеет неизвестную версию или неверные поля.");
        return false;
    }
    if (data)
        *data = cached;
    if (receivedAt)
        *receivedAt = stamp;
    return true;
}

QString WeatherClient::cachePathForCity(const QString &city) const
{
    QString directory = m_cacheDirectory;
    if (directory.isEmpty())
        directory = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                        .filePath(QStringLiteral("cache"));
    return QDir(directory).filePath(cacheKey(city) + QStringLiteral(".json"));
}

void WeatherClient::requestGeocoding(const QString &city, quint64 requestId)
{
    QUrl url = m_geocodingEndpoint;
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("name"), city);
    query.addQueryItem(QStringLiteral("count"), QStringLiteral("5"));
    query.addQueryItem(QStringLiteral("language"), QStringLiteral("ru"));
    query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    url.setQuery(query);
    log(QStringLiteral("[HTTP] GET %1").arg(url.toString(QUrl::FullyEncoded)));
    startGet(url, QStringLiteral("поиск города"), requestId,
             [this, city, requestId](const QByteArray &body, int status,
                                     QNetworkReply::NetworkError networkError,
                                     const QString &networkErrorText) {
        if (status != 200 || networkError != QNetworkReply::NoError) {
            fail(QStringLiteral("Ошибка справочника мест (HTTP %1): %2")
                     .arg(status).arg(networkErrorText));
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            fail(QStringLiteral("Ответ справочника не является корректным JSON: %1")
                     .arg(parseError.errorString()));
            return;
        }
        QString error;
        const Place place = Place::fromSearchJson(document.object(), &error);
        if (!place.valid) {
            fail(error);
            return;
        }
        log(QStringLiteral("[GEOCODING] %1: %.4f, %.4f")
                .arg(place.displayName()).arg(place.latitude).arg(place.longitude));
        requestForecast(city, place, requestId);
    });
}

void WeatherClient::requestForecast(const QString &cityQuery, const Place &place, quint64 requestId)
{
    QUrl url = m_forecastEndpoint;
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("latitude"), QString::number(place.latitude, 'f', 4));
    query.addQueryItem(QStringLiteral("longitude"), QString::number(place.longitude, 'f', 4));
    query.addQueryItem(QStringLiteral("current"), QStringLiteral("temperature_2m,relative_humidity_2m,apparent_temperature,pressure_msl,wind_speed_10m,weather_code"));
    query.addQueryItem(QStringLiteral("timezone"), QStringLiteral("auto"));
    query.addQueryItem(QStringLiteral("wind_speed_unit"), QStringLiteral("ms"));
    url.setQuery(query);
    log(QStringLiteral("[HTTP] GET %1").arg(url.toString(QUrl::FullyEncoded)));
    startGet(url, QStringLiteral("получение текущей погоды"), requestId,
             [this, cityQuery, place, requestId](const QByteArray &body, int status,
                                                 QNetworkReply::NetworkError networkError,
                                                 const QString &networkErrorText) {
        if (status != 200 || networkError != QNetworkReply::NoError) {
            fail(QStringLiteral("Ошибка погодного сервиса (HTTP %1): %2")
                     .arg(status).arg(networkErrorText));
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            fail(QStringLiteral("Ответ погодного сервиса не является корректным JSON: %1")
                     .arg(parseError.errorString()));
            return;
        }
        QString error;
        const WeatherData data = WeatherData::fromApiJson(document.object(), place, &error);
        if (!data.valid) {
            fail(error);
            return;
        }
        if (!saveToCache(cityQuery, data, &error))
            log(QStringLiteral("[CACHE] не удалось сохранить ответ: %1").arg(error));
        else
            log(QStringLiteral("[CACHE] ответ сохранён для «%1»").arg(cityQuery));
        log(QStringLiteral("[WEATHER] %1").arg(data.summary()));
        setStage(QStringLiteral("готово (сеть)"));
        if (onWeatherReceived)
            onWeatherReceived(data, false);
    });
}

void WeatherClient::startGet(
    const QUrl &url, const QString &stage, quint64 requestId,
    std::function<void(const QByteArray &, int, QNetworkReply::NetworkError, const QString &)> handler)
{
    setStage(stage);
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("WeatherDiary/1.0 (educational Qt project)"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_manager.get(request);
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, requestId, handler = std::move(handler)] {
        if (reply->property("weatherCancelled").toBool() || requestId != m_requestId) {
            log(QStringLiteral("[CANCEL] устаревший ответ не отображён"));
            reply->deleteLater();
            return;
        }
        if (m_activeReply == reply)
            m_activeReply.clear();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError networkError = reply->error();
        const bool timedOut = reply->property("weatherTimedOut").toBool();
        QString errorText = reply->errorString();
        if (timedOut)
            errorText = QStringLiteral("превышено время ожидания %1 мс").arg(m_timeoutMs);
        log(QStringLiteral("[HTTP] код=%1, байт=%2, ошибка=%3")
                .arg(status).arg(body.size())
                .arg(networkError == QNetworkReply::NoError ? QStringLiteral("нет") : errorText));
        reply->deleteLater();
        if (timedOut) {
            fail(QStringLiteral("Тайм-аут: %1").arg(errorText));
            return;
        }
        handler(body, status, networkError, errorText);
    });

    QTimer::singleShot(m_timeoutMs, reply, [this, reply, requestId] {
        if (requestId != m_requestId || reply->isFinished())
            return;
        reply->setProperty("weatherTimedOut", true);
        log(QStringLiteral("[TIMEOUT] запрос прерван по тайм-ауту"));
        reply->abort();
    });
}

bool WeatherClient::saveToCache(const QString &city, const WeatherData &data, QString *error) const
{
    const QString path = cachePathForCity(city);
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        if (error)
            *error = QStringLiteral("Не удалось создать каталог кэша.");
        return false;
    }
    QJsonObject root;
    root.insert(QStringLiteral("formatVersion"), 1);
    root.insert(QStringLiteral("cityKey"), cacheKey(city));
    root.insert(QStringLiteral("receivedAt"), QDateTime::currentDateTime().toString(Qt::ISODate));
    root.insert(QStringLiteral("weather"), data.toJson());
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

void WeatherClient::cancelActiveReply()
{
    if (!m_activeReply)
        return;
    m_activeReply->setProperty("weatherCancelled", true);
    m_activeReply->abort();
    m_activeReply.clear();
}

void WeatherClient::log(const QString &line) const
{
    if (onLogLine)
        onLogLine(line);
}

void WeatherClient::fail(const QString &message) const
{
    log(QStringLiteral("[ERROR] %1").arg(message));
    setStage(QStringLiteral("ошибка"));
    if (onRequestFailed)
        onRequestFailed(message);
}

void WeatherClient::setStage(const QString &stage) const
{
    if (onStageChanged)
        onStageChanged(stage);
}

