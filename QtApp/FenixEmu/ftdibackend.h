#ifndef FTDIBACKEND_H
#define FTDIBACKEND_H

#include <QByteArray>
#include <QList>
#include <QString>

#include <memory>

// One FTDI adapter found on the USB bus.
struct FT232Info
{
    QString id;           // backend specific, pass it back to FT232::setPort()
    QString description;
    QString serialNumber;
    quint16 vendorId = 0;
    quint16 productId = 0;
    QString problem;      // not empty if the adapter is visible but not usable

    static QList<FT232Info> availablePorts(QString *error = nullptr);
};

// USB IDs shown in the port list. All are single port chips.
namespace Ftdi {
constexpr quint16 VID = 0x0403;
constexpr quint16 PIDS[] = {
    0x6001, // FT232R / FT232B (the dongle)
    0x6014, // FT232H
    0x6015, // FT231X / FT230X
};
constexpr int LATENCY_MS = 1;

inline bool isSupported(quint16 vid, quint16 pid)
{
    if (vid != VID)
        return false;
    for (quint16 p : PIDS)
        if (p == pid)
            return true;
    return false;
}
} // namespace Ftdi

// Lowest layer: one implementation with libftdi and one with D2XX.
// Not thread safe. FT232 opens it, then only its worker thread touches it.
// Functions return false (or -1) on error; the reason is in errorString().
class FtdiBackend
{
public:
    virtual ~FtdiBackend() = default;

    static std::unique_ptr<FtdiBackend> create();

    virtual bool open(const QString &id) = 0; // 8N1, no flow control
    virtual void close() = 0;
    virtual bool setBaudRate(int baud) = 0;
    virtual bool setBreak(bool on) = 0;       // on = TXD held low

    // Returns after a few ms at most, with 0 if nothing was received.
    virtual int read(char *data, int maxSize) = 0;
    virtual int write(const char *data, int size) = 0;

    // Electrical level at the chip pins: true = high.
    virtual bool readPins(bool &cts, bool &rxd) = 0;

    QString errorString() const { return m_error; }

protected:
    QString m_error;
};

#endif // FTDIBACKEND_H
