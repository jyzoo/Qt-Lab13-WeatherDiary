#pragma once

#include "weatherclient.h"

#include <QMainWindow>

class QCloseEvent;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

struct DiaryEntry
{
    QDateTime recordedAt;
    WeatherData weather;
};

class MainWindow final : public QMainWindow
{
public:
    explicit MainWindow(QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void setupUi();
    void fetchFromNetwork(bool forceNetwork);
    void showFromCache();
    void showDemo();
    void displayWeather(const WeatherData &data, const QString &source,
                        const QDateTime &receivedAt);
    void addDiaryEntry(const WeatherData &data);
    void refreshDiaryTable();
    void saveDiary();
    void loadDiary();
    void saveSettings();
    void clearDiary();
    void log(const QString &line);
    QString diaryPath() const;

    WeatherClient m_client;
    QList<DiaryEntry> m_entries;
    QLineEdit *m_cityEdit = nullptr;
    QLabel *m_headline = nullptr;
    QLabel *m_details = nullptr;
    QLabel *m_status = nullptr;
    QTableWidget *m_diary = nullptr;
    QPlainTextEdit *m_log = nullptr;
    QPushButton *m_fetchButton = nullptr;
    QPushButton *m_forceButton = nullptr;
    QPushButton *m_cacheButton = nullptr;
    QPushButton *m_demoButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
};

