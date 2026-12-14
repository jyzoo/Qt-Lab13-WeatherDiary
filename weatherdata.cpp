#include "weatherdata.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QLocale>

Place Place::fromSearchJson(const QJsonObject &root, QString *error)
{
    const QJsonValue resultsValue = root.value(QStringLiteral("results"));
    if (!resultsValue.isArray()) {
        if (error)
            *error = QStringLiteral("В ответе справочника нет массива results.");
        return {};
    }
    const QJsonArray results = resultsValue.toArray();
    if (results.isEmpty()) {
        if (error)
            *error = QStringLiteral("Город не найден. Проверьте название и попробуйте ещё раз.");
        return {};
    }
    if (!results.first().isObject()) {
        if (error)
            *error = QStringLiteral("Первый элемент results имеет неверный тип.");
        return {};
    }
    const QJsonObject object = results.first().toObject();
    const QJsonValue name = object.value(QStringLiteral("name"));
    const QJsonValue latitude = object.value(QStringLiteral("latitude"));
    const QJsonValue longitude = object.value(QStringLiteral("longitude"));
    if (!name.isString() || name.toString().trimmed().isEmpty()
        || !latitude.isDouble() || !longitude.isDouble()) {
        if (error)
            *error = QStringLiteral("В найденном месте отсутствуют имя или координаты.");
        return {};
    }

    Place place;
    place.name = name.toString().trimmed();
    place.country = object.value(QStringLiteral("country")).toString();
    place.region = object.value(QStringLiteral("admin1")).toString();
    place.latitude = latitude.toDouble();
    place.longitude = longitude.toDouble();
    if (place.latitude < -90.0 || place.latitude > 90.0
        || place.longitude < -180.0 || place.longitude > 180.0) {
        if (error)
            *error = QStringLiteral("Справочник вернул координаты за пределами допустимого диапазона.");
        return {};
    }
    place.valid = true;
    return place;
}

QString Place::displayName() const
{
    QStringList parts{ name };
    if (!region.isEmpty() && region != name)
        parts.append(region);
    if (!country.isEmpty())
        parts.append(country);
    return parts.join(QStringLiteral(", "));
}

WeatherData WeatherData::fromApiJson(const QJsonObject &root, const Place &place, QString *error)
{
    if (!place.valid) {
        if (error)
            *error = QStringLiteral("Нельзя разобрать погоду без найденного места.");
        return {};
    }
    const QJsonValue currentValue = root.value(QStringLiteral("current"));
    if (!currentValue.isObject()) {
        if (error)
            *error = QStringLiteral("В ответе нет объекта current с текущими условиями.");
        return {};
    }
    const QJsonObject current = currentValue.toObject();
    const auto numeric = [&current](const QString &key, double *value) {
        const QJsonValue item = current.value(key);
        if (!item.isDouble())
            return false;
        *value = item.toDouble();
        return true;
    };

    double temperature = 0.0;
    double feelsLike = 0.0;
    double humidity = 0.0;
    double pressure = 0.0;
    double wind = 0.0;
    double weatherCode = 0.0;
    if (!numeric(QStringLiteral("temperature_2m"), &temperature)
        || !numeric(QStringLiteral("apparent_temperature"), &feelsLike)
        || !numeric(QStringLiteral("relative_humidity_2m"), &humidity)
        || !numeric(QStringLiteral("pressure_msl"), &pressure)
        || !numeric(QStringLiteral("wind_speed_10m"), &wind)
        || !numeric(QStringLiteral("weather_code"), &weatherCode)) {
        if (error)
            *error = QStringLiteral("В объекте current отсутствует одно или несколько обязательных числовых полей.");
        return {};
    }
    if (humidity < 0 || humidity > 100 || weatherCode < 0 || weatherCode > 999) {
        if (error)
            *error = QStringLiteral("Ответ содержит значение влажности или кода погоды вне допустимого диапазона.");
        return {};
    }
    const QString timeText = current.value(QStringLiteral("time")).toString();
    const QDateTime time = QDateTime::fromString(timeText, Qt::ISODate);
    if (timeText.isEmpty() || !time.isValid()) {
        if (error)
            *error = QStringLiteral("В ответе отсутствует корректное время наблюдения.");
        return {};
    }

    WeatherData data;
    data.city = place.name;
    data.country = place.country;
    data.latitude = place.latitude;
    data.longitude = place.longitude;
    data.temperature = temperature;
    data.feelsLike = feelsLike;
    data.humidity = static_cast<int>(humidity);
    data.pressure = pressure;
    data.windSpeed = wind;
    data.weatherCode = static_cast<int>(weatherCode);
    data.description = describeCode(data.weatherCode);
    data.timeZone = root.value(QStringLiteral("timezone")).toString(QStringLiteral("UTC"));
    data.observedAt = time;
    data.valid = true;
    return data;
}

WeatherData WeatherData::fromJson(const QJsonObject &object)
{
    const auto number = [&object](const QString &key, double *value) {
        const QJsonValue item = object.value(key);
        if (!item.isDouble())
            return false;
        *value = item.toDouble();
        return true;
    };
    const QJsonValue cityValue = object.value(QStringLiteral("city"));
    const QJsonValue countryValue = object.value(QStringLiteral("country"));
    const QJsonValue descriptionValue = object.value(QStringLiteral("description"));
    const QJsonValue timeValue = object.value(QStringLiteral("observedAt"));
    double latitude = 0.0;
    double longitude = 0.0;
    double temperature = 0.0;
    double feelsLike = 0.0;
    double humidity = 0.0;
    double pressure = 0.0;
    double wind = 0.0;
    double code = 0.0;
    if (!cityValue.isString() || !countryValue.isString() || !descriptionValue.isString()
        || !timeValue.isString()
        || !number(QStringLiteral("latitude"), &latitude)
        || !number(QStringLiteral("longitude"), &longitude)
        || !number(QStringLiteral("temperature"), &temperature)
        || !number(QStringLiteral("feelsLike"), &feelsLike)
        || !number(QStringLiteral("humidity"), &humidity)
        || !number(QStringLiteral("pressure"), &pressure)
        || !number(QStringLiteral("windSpeed"), &wind)
        || !number(QStringLiteral("weatherCode"), &code)) {
        return {};
    }
    const QDateTime observedAt = QDateTime::fromString(timeValue.toString(), Qt::ISODate);
    if (cityValue.toString().trimmed().isEmpty() || !observedAt.isValid()
        || humidity < 0 || humidity > 100)
        return {};

    WeatherData data;
    data.city = cityValue.toString();
    data.country = countryValue.toString();
    data.latitude = latitude;
    data.longitude = longitude;
    data.temperature = temperature;
    data.feelsLike = feelsLike;
    data.humidity = static_cast<int>(humidity);
    data.pressure = pressure;
    data.windSpeed = wind;
    data.weatherCode = static_cast<int>(code);
    data.description = descriptionValue.toString();
    data.timeZone = object.value(QStringLiteral("timeZone")).toString(QStringLiteral("UTC"));
    data.observedAt = observedAt;
    data.valid = true;
    return data;
}

QString WeatherData::describeCode(int code)
{
    switch (code) {
    case 0: return QStringLiteral("Ясно");
    case 1: return QStringLiteral("Преимущественно ясно");
    case 2: return QStringLiteral("Переменная облачность");
    case 3: return QStringLiteral("Пасмурно");
    case 45: return QStringLiteral("Туман");
    case 48: return QStringLiteral("Изморозевый туман");
    case 51: return QStringLiteral("Слабая морось");
    case 53: return QStringLiteral("Умеренная морось");
    case 55: return QStringLiteral("Сильная морось");
    case 56: return QStringLiteral("Слабая ледяная морось");
    case 57: return QStringLiteral("Сильная ледяная морось");
    case 61: return QStringLiteral("Слабый дождь");
    case 63: return QStringLiteral("Умеренный дождь");
    case 65: return QStringLiteral("Сильный дождь");
    case 66: return QStringLiteral("Слабый ледяной дождь");
    case 67: return QStringLiteral("Сильный ледяной дождь");
    case 71: return QStringLiteral("Слабый снег");
    case 73: return QStringLiteral("Умеренный снег");
    case 75: return QStringLiteral("Сильный снег");
    case 77: return QStringLiteral("Снежные зёрна");
    case 80: return QStringLiteral("Слабые ливни");
    case 81: return QStringLiteral("Умеренные ливни");
    case 82: return QStringLiteral("Сильные ливни");
    case 85: return QStringLiteral("Слабый снегопад");
    case 86: return QStringLiteral("Сильный снегопад");
    case 95: return QStringLiteral("Гроза");
    case 96: return QStringLiteral("Гроза с небольшим градом");
    case 99: return QStringLiteral("Гроза с сильным градом");
    default: return QStringLiteral("Неизвестный код погоды (%1)").arg(code);
    }
}

QJsonObject WeatherData::toJson() const
{
    return {{QStringLiteral("city"), city},
            {QStringLiteral("country"), country},
            {QStringLiteral("latitude"), latitude},
            {QStringLiteral("longitude"), longitude},
            {QStringLiteral("weatherCode"), weatherCode},
            {QStringLiteral("description"), description},
            {QStringLiteral("temperature"), temperature},
            {QStringLiteral("feelsLike"), feelsLike},
            {QStringLiteral("humidity"), humidity},
            {QStringLiteral("pressure"), pressure},
            {QStringLiteral("windSpeed"), windSpeed},
            {QStringLiteral("timeZone"), timeZone},
            {QStringLiteral("observedAt"), observedAt.toString(Qt::ISODate)}};
}

QString WeatherData::summary() const
{
    if (!valid)
        return QStringLiteral("Погодные данные отсутствуют.");
    return QStringLiteral("%1: %2 °C, %3, влажность %4 %, ветер %5 м/с")
        .arg(city, QLocale().toString(temperature, 'f', 1), description)
        .arg(humidity).arg(QLocale().toString(windSpeed, 'f', 1));
}

