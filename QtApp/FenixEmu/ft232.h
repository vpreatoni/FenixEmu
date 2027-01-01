#ifndef FT232_H
#define FT232_H

#include "ftdibackend.h"

#include <QIODevice>

class FT232Worker;

// FTDI serial port, 8N1. Use it like any QIODevice: write(), readAll() and
// readyRead(). A worker thread does all the USB traffic, so nothing here
// blocks the GUI while the port is open.
class FT232 : public QIODevice
{
    Q_OBJECT

public:
    explicit FT232(QObject *parent = nullptr);
    ~FT232() override;

    void setPort(const FT232Info &info) { m_portId = info.id; }

    bool open(OpenMode mode = ReadWrite) override; // see errorString()
    void close() override;

    // Can be called before or after open()
    void setBaudRate(int baud);
    int baudRate() const { return m_baud; }

    // Holds TXD low while on
    void setBreak(bool on);

    // Periodic sending, timed by the worker thread. The blocks go out one per
    // period, starting at index first. With loop they start over at the end;
    // otherwise sending stops and periodicFinished() is emitted.
    // Calling it again replaces the blocks. An empty list stops.
    void setPeriodicBlocks(const QList<QByteArray> &blocks, int first = 0, bool loop = true);
    // These can be changed while sending
    void setPeriodicRate(int blocksPerSecond);
    void setPeriodicLoop(bool loop);
    void seekPeriodic(int index);

    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override;

signals:
    void periodicSent(int index);
    void periodicFinished();
    // Pin levels, true = high. Sent once after open() and then on each change.
    void pinsChanged(bool cts, bool rxd);
    // The adapter failed or was unplugged. The port is already closed.
    void errorOccurred(const QString &message);

protected:
    qint64 readData(char *data, qint64 maxSize) override;
    qint64 writeData(const char *data, qint64 size) override;

private:
    void stopWorker();

    QString m_portId;
    int m_baud = 62500;
    int m_periodicRate = 1;
    QByteArray m_rx;
    FT232Worker *m_worker = nullptr;
    int m_session = 0;
};

#endif // FT232_H
