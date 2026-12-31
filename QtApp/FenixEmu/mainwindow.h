#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "ft232.h"

#include <QMainWindow>

class QLabel;

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override; // saves the settings

private:
    void loadSettings();
    void saveSettings();
    void openFile();
    void showFilePosition();
    void copyToEditor();
    void refreshPorts();
    void toggleConnection();
    void send();
    void receive();
    void selectMode();
    void setSending(bool on);
    void updateFrame();
    void updateUi();
    void updateCounters();
    void showPins(bool cts, bool rxd);

    Ui::MainWindow *ui;
    QLabel *m_counters;
    FT232 m_port;
    QList<FT232Info> m_ports;
    QList<QByteArray> m_fileFrames; // decoded
    QList<QByteArray> m_fileBlocks; // the same frames as sent, with doubled FF
    QString m_folder;               // of the last opened file
    bool m_sending = false;
    qint64 m_txCount = 0;
    qint64 m_rxCount = 0;
};
#endif // MAINWINDOW_H
