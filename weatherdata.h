#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>

struct Place
{
    QString name;
    QString country;
    QString region;
    double latitude = 0.0;
    double longitude = 0.0;
    bool valid = false;

    static Place fromSearchJson(const QJsonObject &root, QString *error);
    QString displayName() const;
};

struct WeatherData
{
    QString city;
    QString country;
    double latitude = 0.0;
    double longitude = 0.0;
    int weatherCode = -1;
    QString description;
    double temperature = 0.0;
    double feelsLike = 0.0;
    int humidity = 0;
    double pressure = 0.0;
    double windSpeed = 0.0;
    QString timeZone;
    QDateTime observedAt;
    bool valid = false;

    static WeatherData fromApiJson(const QJsonObject &root, const Place &place, QString *error);
    static WeatherData fromJson(const QJsonObject &object);
    static QString describeCode(int code);
    QJsonObject toJson() const;
    QString summary() const;
};

