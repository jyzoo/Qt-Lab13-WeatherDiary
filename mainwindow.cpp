#include "mainwindow.h"

#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QUrl>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QWidget>
#include <algorithm>

namespace {
constexpr int kMaxDiaryEntries = 100;

QByteArray demoSearchResponse()
{
    return QByteArrayLiteral(R"({
        "results": [{
            "id": 524901,
            "name": "Москва",
            "latitude": 55.7522,
            "longitude": 37.6156,
            "country": "Россия",
            "admin1": "Москва"
        }]
    })");
}

QByteArray demoForecastResponse()
{
    return QByteArrayLiteral(R"({
        "timezone": "Europe/Moscow",
        "current": {
            "time": "2026-12-14T12:00",
            "temperature_2m": -3.4,
            "relative_humidity_2m": 82,
            "apparent_temperature": -7.1,
            "pressure_msl": 1016.2,
            "wind_speed_10m": 3.2,
            "weather_code": 71
        }
    })");
}
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setupUi();
    m_client.onWeatherReceived = [this](const WeatherData &data, bool fromCache) {
        displayWeather(data, fromCache ? QStringLiteral("свежий кэш") : QStringLiteral("сеть"),
                       QDateTime::currentDateTime());
        addDiaryEntry(data);
    };
    m_client.onRequestFailed = [this](const QString &message) {
        m_status->setText(QStringLiteral("Ошибка запроса: %1").arg(message));
        WeatherData cached;
        QDateTime stamp;
        QString cacheError;
        if (m_client.loadFromCache(m_cityEdit->text(), &cached, &stamp, &cacheError)) {
            displayWeather(cached, QStringLiteral("кэш после ошибки"), stamp);
            m_status->setText(QStringLiteral("%1. Показаны сохранённые данные.").arg(message));
        } else {
            QMessageBox::warning(this, QStringLiteral("Запрос погоды"),
                                 QStringLiteral("%1\n\n%2").arg(message, cacheError));
        }
    };
    m_client.onLogLine = [this](const QString &line) { log(line); };
    m_client.onStageChanged = [this](const QString &stage) {
        m_status->setText(QStringLiteral("Этап: %1").arg(stage));
    };

    QSettings settings;
    m_cityEdit->setText(settings.value(QStringLiteral("lastCity"), QStringLiteral("Москва")).toString());
    loadDiary();
    refreshDiaryTable();
    log(QStringLiteral("[INIT] каталог данных: %1")
            .arg(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)));
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("Погодный дневник — HTTP и JSON"));
    resize(1020, 760);
    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);

    auto *requestRow = new QHBoxLayout;
    m_cityEdit = new QLineEdit(central);
    m_cityEdit->setPlaceholderText(QStringLiteral("Название города"));
    m_fetchButton = new QPushButton(QStringLiteral("Получить (кэш/сеть)"), central);
    m_forceButton = new QPushButton(QStringLiteral("Запросить из сети"), central);
    m_cacheButton = new QPushButton(QStringLiteral("Показать кэш"), central);
    m_demoButton = new QPushButton(QStringLiteral("Демо без сети"), central);
    m_cancelButton = new QPushButton(QStringLiteral("Отменить"), central);
    requestRow->addWidget(new QLabel(QStringLiteral("Город:"), central));
    requestRow->addWidget(m_cityEdit, 1);
    requestRow->addWidget(m_fetchButton);
    requestRow->addWidget(m_forceButton);
    requestRow->addWidget(m_cacheButton);
    requestRow->addWidget(m_demoButton);
    requestRow->addWidget(m_cancelButton);
    root->addLayout(requestRow);

    m_headline = new QLabel(QStringLiteral("Погодные данные ещё не загружены"), central);
    m_headline->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: bold;"));
    root->addWidget(m_headline);
    m_details = new QLabel(central);
    m_details->setWordWrap(true);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(m_details);

    root->addWidget(new QLabel(QStringLiteral("Дневник наблюдений"), central));
    m_diary = new QTableWidget(central);
    m_diary->setColumnCount(5);
    m_diary->setHorizontalHeaderLabels({QStringLiteral("Записано"), QStringLiteral("Город"),
                                        QStringLiteral("Температура"), QStringLiteral("Влажность"),
                                        QStringLiteral("Описание")});
    m_diary->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_diary->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_diary->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_diary->horizontalHeader()->setStretchLastSection(true);
    root->addWidget(m_diary, 1);

    auto *diaryRow = new QHBoxLayout;
    auto *clearButton = new QPushButton(QStringLiteral("Очистить дневник"), central);
    diaryRow->addWidget(clearButton);
    diaryRow->addStretch();
    root->addLayout(diaryRow);

    m_status = new QLabel(QStringLiteral("Ожидание запроса"), central);
    m_status->setWordWrap(true);
    root->addWidget(m_status);
    auto *attribution = new QLabel(
        QStringLiteral("Источник данных: <a href=\"https://open-meteo.com/\">Open-Meteo.com</a>; данные — CC BY 4.0"), central);
    attribution->setOpenExternalLinks(true);
    root->addWidget(attribution);
    m_log = new QPlainTextEdit(central);
    m_log->setReadOnly(true);
    m_log->setMaximumHeight(160);
    m_log->setMaximumBlockCount(1000);
    m_log->setPlaceholderText(QStringLiteral("Журнал HTTP, JSON, кэша и ошибок"));
    root->addWidget(m_log);
    setCentralWidget(central);

    connect(m_fetchButton, &QPushButton::clicked, this, [this] { fetchFromNetwork(false); });
    connect(m_forceButton, &QPushButton::clicked, this, [this] { fetchFromNetwork(true); });
    connect(m_cacheButton, &QPushButton::clicked, this, [this] { showFromCache(); });
    connect(m_demoButton, &QPushButton::clicked, this, [this] { showDemo(); });
    connect(m_cancelButton, &QPushButton::clicked, this, [this] { m_client.cancel(); });
    connect(clearButton, &QPushButton::clicked, this, [this] { clearDiary(); });
    connect(m_cityEdit, &QLineEdit::returnPressed, this, [this] { fetchFromNetwork(false); });
}

void MainWindow::fetchFromNetwork(bool forceNetwork)
{
    const QString city = m_cityEdit->text().trimmed();
    if (city.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Город"), QStringLiteral("Укажите название города."));
        return;
    }
    saveSettings();
    m_client.requestWeather(city, forceNetwork);
}

void MainWindow::showFromCache()
{
    const QString city = m_cityEdit->text().trimmed();
    WeatherData data;
    QDateTime stamp;
    QString error;
    if (!m_client.loadFromCache(city, &data, &stamp, &error)) {
        log(QStringLiteral("[CACHE] %1").arg(error));
        QMessageBox::information(this, QStringLiteral("Кэш погоды"), error);
        return;
    }
    displayWeather(data, QStringLiteral("кэш"), stamp);
}

void MainWindow::showDemo()
{
    QString error;
    QJsonParseError searchError;
    const QJsonDocument search = QJsonDocument::fromJson(demoSearchResponse(), &searchError);
    if (searchError.error != QJsonParseError::NoError || !search.isObject()) {
        QMessageBox::warning(this, QStringLiteral("Демо"), QStringLiteral("Ответ справочника повреждён."));
        return;
    }
    const Place place = Place::fromSearchJson(search.object(), &error);
    if (!place.valid) {
        QMessageBox::warning(this, QStringLiteral("Демо"), error);
        return;
    }
    QJsonParseError forecastError;
    const QJsonDocument forecast = QJsonDocument::fromJson(demoForecastResponse(), &forecastError);
    if (forecastError.error != QJsonParseError::NoError || !forecast.isObject()) {
        QMessageBox::warning(this, QStringLiteral("Демо"), QStringLiteral("Ответ погоды повреждён."));
        return;
    }
    const WeatherData data = WeatherData::fromApiJson(forecast.object(), place, &error);
    if (!data.valid) {
        QMessageBox::warning(this, QStringLiteral("Демо"), error);
        return;
    }
    log(QStringLiteral("[DEMO] разобраны JSON справочника и погодного ответа без сети"));
    displayWeather(data, QStringLiteral("демонстрационный пример"), QDateTime::currentDateTime());
    addDiaryEntry(data);
}

void MainWindow::displayWeather(const WeatherData &data, const QString &source,
                                const QDateTime &receivedAt)
{
    if (!data.valid)
        return;
    m_headline->setText(QStringLiteral("%1 — %2 °C")
                            .arg(data.city, QLocale().toString(data.temperature, 'f', 1)));
    const qint64 age = receivedAt.isValid()
                           ? qMax<qint64>(0, receivedAt.secsTo(QDateTime::currentDateTime()))
                           : 0;
    m_details->setText(QStringLiteral(
        "Место: %1, %2\nКоординаты: %3, %4\nОписание: %5 (код %6)\n"
        "Ощущается как: %7 °C\nВлажность: %8 %\nДавление: %9 гПа\n"
        "Ветер: %10 м/с\nЧасовой пояс: %11\nВремя наблюдения: %12\n"
        "Источник: %13; получено: %14; возраст данных: %15 с")
        .arg(data.city, data.country)
        .arg(data.latitude, 0, 'f', 4)
        .arg(data.longitude, 0, 'f', 4)
        .arg(data.description)
        .arg(data.weatherCode)
        .arg(QLocale().toString(data.feelsLike, 'f', 1))
        .arg(data.humidity)
        .arg(QLocale().toString(data.pressure, 'f', 1))
        .arg(QLocale().toString(data.windSpeed, 'f', 1))
        .arg(data.timeZone)
        .arg(data.observedAt.toString(QStringLiteral("dd.MM.yyyy HH:mm")))
        .arg(source)
        .arg(receivedAt.toString(QStringLiteral("dd.MM.yyyy HH:mm")))
        .arg(age));
}

void MainWindow::addDiaryEntry(const WeatherData &data)
{
    m_entries.append({QDateTime::currentDateTime(), data});
    while (m_entries.size() > kMaxDiaryEntries)
        m_entries.removeFirst();
    refreshDiaryTable();
    saveDiary();
}

void MainWindow::refreshDiaryTable()
{
    m_diary->setRowCount(m_entries.size());
    for (int row = 0; row < m_entries.size(); ++row) {
        const DiaryEntry &entry = m_entries.at(row);
        m_diary->setItem(row, 0, new QTableWidgetItem(entry.recordedAt.toString(QStringLiteral("dd.MM.yyyy HH:mm"))));
        m_diary->setItem(row, 1, new QTableWidgetItem(entry.weather.city));
        m_diary->setItem(row, 2, new QTableWidgetItem(QLocale().toString(entry.weather.temperature, 'f', 1)));
        m_diary->setItem(row, 3, new QTableWidgetItem(QString::number(entry.weather.humidity)));
        m_diary->setItem(row, 4, new QTableWidgetItem(entry.weather.description));
    }
    m_diary->scrollToBottom();
}

void MainWindow::saveDiary()
{
    const QString path = diaryPath();
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        log(QStringLiteral("[DIARY] не удалось создать каталог дневника"));
        return;
    }
    QJsonArray entries;
    for (const DiaryEntry &entry : m_entries) {
        entries.append(QJsonObject{
            {QStringLiteral("recordedAt"), entry.recordedAt.toString(Qt::ISODate)},
            {QStringLiteral("weather"), entry.weather.toJson()}
        });
    }
    QJsonObject root{
        {QStringLiteral("formatVersion"), 1},
        {QStringLiteral("entries"), entries}
    };
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        log(QStringLiteral("[DIARY] не удалось открыть дневник: %1").arg(file.errorString()));
        return;
    }
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        log(QStringLiteral("[DIARY] запись не завершена: %1").arg(file.errorString()));
        return;
    }
    log(QStringLiteral("[DIARY] сохранено записей: %1").arg(m_entries.size()));
}

void MainWindow::loadDiary()
{
    QFile file(diaryPath());
    if (!file.exists())
        return;
    if (!file.open(QIODevice::ReadOnly)) {
        log(QStringLiteral("[DIARY] не удалось открыть дневник: %1").arg(file.errorString()));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        log(QStringLiteral("[DIARY] JSON повреждён: %1").arg(parseError.errorString()));
        return;
    }
    const QJsonObject root = document.object();
    const QJsonValue arrayValue = root.value(QStringLiteral("entries"));
    if (root.value(QStringLiteral("formatVersion")).toInt(-1) != 1 || !arrayValue.isArray()) {
        log(QStringLiteral("[DIARY] неизвестная версия или неверное поле entries"));
        return;
    }
    int skipped = 0;
    for (const QJsonValue &value : arrayValue.toArray()) {
        if (!value.isObject()) {
            ++skipped;
            continue;
        }
        const QJsonObject object = value.toObject();
        const QDateTime stamp = QDateTime::fromString(object.value(QStringLiteral("recordedAt")).toString(), Qt::ISODate);
        const WeatherData data = WeatherData::fromJson(object.value(QStringLiteral("weather")).toObject());
        if (!stamp.isValid() || !data.valid) {
            ++skipped;
            continue;
        }
        m_entries.append({stamp, data});
    }
    while (m_entries.size() > kMaxDiaryEntries)
        m_entries.removeFirst();
    log(QStringLiteral("[DIARY] загружено: %1; пропущено повреждённых: %2")
            .arg(m_entries.size()).arg(skipped));
}

void MainWindow::saveSettings()
{
    QSettings settings;
    settings.setValue(QStringLiteral("lastCity"), m_cityEdit->text().trimmed());
}

void MainWindow::clearDiary()
{
    if (QMessageBox::question(this, QStringLiteral("Дневник наблюдений"),
                              QStringLiteral("Удалить все записи дневника?"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    m_entries.clear();
    refreshDiaryTable();
    saveDiary();
    log(QStringLiteral("[DIARY] очищен пользователем"));
}

void MainWindow::log(const QString &line)
{
    const QString stamped = QStringLiteral("[%1] %2")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")), line);
    m_log->appendPlainText(stamped);
    qDebug().noquote() << stamped;
}

QString MainWindow::diaryPath() const
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
        .filePath(QStringLiteral("diary.json"));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    m_client.cancel();
    saveSettings();
    saveDiary();
    event->accept();
}

