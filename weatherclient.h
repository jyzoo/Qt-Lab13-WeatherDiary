#pragma once

#include "weatherdata.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QUrl>
#include <functional>

class WeatherClient final : public QObject
{
public:
    explicit WeatherClient(QObject *parent = nullptr,
                           const QUrl &geocodingEndpoint = QUrl(),
                           const QUrl &forecastEndpoint = QUrl(),
                           const QString &cacheDirectory = QString(),
                           int timeoutMs = 15000);

    std::function<void(const WeatherData &, bool)> onWeatherReceived;
    std::function<void(const QString &)> onRequestFailed;
    std::function<void(const QString &)> onLogLine;
    std::function<void(const QString &)> onStageChanged;

    void requestWeather(const QString &city, bool forceNetwork = false);
    void cancel();
    bool loadFromCache(const QString &city, WeatherData *data,
                       QDateTime *receivedAt, QString *error) const;
    QString cachePathForCity(const QString &city) const;

private:
    void requestGeocoding(const QString &city, quint64 requestId);
    void requestForecast(const QString &cityQuery, const Place &place, quint64 requestId);
    void startGet(const QUrl &url, const QString &stage, quint64 requestId,
                  std::function<void(const QByteArray &, int, QNetworkReply::NetworkError,
                                     const QString &)> handler);
    bool saveToCache(const QString &city, const WeatherData &data,
                     QString *error) const;
    void cancelActiveReply();
    void log(const QString &line) const;
    void fail(const QString &message) const;
    void setStage(const QString &stage) const;

    QNetworkAccessManager m_manager;
    QPointer<QNetworkReply> m_activeReply;
    QUrl m_geocodingEndpoint;
    QUrl m_forecastEndpoint;
    QString m_cacheDirectory;
    QString m_currentCity;
    quint64 m_requestId = 0;
    int m_timeoutMs = 15000;
};

