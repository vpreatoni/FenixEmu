// FTDI access through D2XX (Windows)
//
// ftd2xx.dll is installed by FTDI's own driver. It is loaded at run time, so
// building needs neither ftd2xx.h nor ftd2xx.lib, and MSVC and MinGW both work.
#include "ftdibackend.h"

#include <QLibrary>
#include <QThread>

#ifdef Q_OS_WIN
#define FT_CALL __stdcall
#else
#define FT_CALL
#endif

namespace {

// The parts of ftd2xx.h that are used here
using FT_HANDLE = void *;
using FT_STATUS = quint32;
using DWORD_ = quint32;

constexpr FT_STATUS FT_OK = 0;
constexpr DWORD_ FT_OPEN_BY_SERIAL_NUMBER = 1;
constexpr DWORD_ FT_FLAGS_OPENED = 1;
constexpr DWORD_ FT_PURGE_RX_TX = 3;
constexpr DWORD_ MODEM_CTS = 0x10;  // 1 = CTS# asserted, pin low
constexpr unsigned char PIN_RXD = 0x02; // D1 of the data bus

struct DeviceNode // FT_DEVICE_LIST_INFO_NODE
{
    DWORD_ flags;
    DWORD_ type;
    DWORD_ id; // VID << 16 | PID
    DWORD_ locId;
    char serialNumber[16];
    char description[64];
    FT_HANDLE handle;
};

struct D2xx
{
    FT_STATUS(FT_CALL *createDeviceInfoList)(DWORD_ *) = nullptr;
    FT_STATUS(FT_CALL *getDeviceInfoList)(DeviceNode *, DWORD_ *) = nullptr;
    FT_STATUS(FT_CALL *open)(int, FT_HANDLE *) = nullptr;
    FT_STATUS(FT_CALL *openEx)(void *, DWORD_, FT_HANDLE *) = nullptr;
    FT_STATUS(FT_CALL *close)(FT_HANDLE) = nullptr;
    FT_STATUS(FT_CALL *resetDevice)(FT_HANDLE) = nullptr;
    FT_STATUS(FT_CALL *purge)(FT_HANDLE, DWORD_) = nullptr;
    FT_STATUS(FT_CALL *setBaudRate)(FT_HANDLE, DWORD_) = nullptr;
    FT_STATUS(FT_CALL *setDataCharacteristics)(FT_HANDLE, unsigned char, unsigned char, unsigned char) = nullptr;
    FT_STATUS(FT_CALL *setFlowControl)(FT_HANDLE, quint16, unsigned char, unsigned char) = nullptr;
    FT_STATUS(FT_CALL *setLatencyTimer)(FT_HANDLE, unsigned char) = nullptr;
    FT_STATUS(FT_CALL *setTimeouts)(FT_HANDLE, DWORD_, DWORD_) = nullptr;
    FT_STATUS(FT_CALL *setBitMode)(FT_HANDLE, unsigned char, unsigned char) = nullptr;
    FT_STATUS(FT_CALL *getBitMode)(FT_HANDLE, unsigned char *) = nullptr;
    FT_STATUS(FT_CALL *setBreakOn)(FT_HANDLE) = nullptr;
    FT_STATUS(FT_CALL *setBreakOff)(FT_HANDLE) = nullptr;
    FT_STATUS(FT_CALL *getModemStatus)(FT_HANDLE, DWORD_ *) = nullptr;
    FT_STATUS(FT_CALL *getQueueStatus)(FT_HANDLE, DWORD_ *) = nullptr;
    FT_STATUS(FT_CALL *read)(FT_HANDLE, void *, DWORD_, DWORD_ *) = nullptr;
    FT_STATUS(FT_CALL *write)(FT_HANDLE, void *, DWORD_, DWORD_ *) = nullptr;

    QString error;

    D2xx()
    {
        QLibrary lib(QStringLiteral("ftd2xx"));
        if (!lib.load()) {
            error = QStringLiteral("ftd2xx.dll not found. Plug in the adapter and let Windows Update "
                                   "install the FTDI driver, or install it from ftdichip.com");
            return;
        }
        const auto get = [&](auto &function, const char *name) {
            function = reinterpret_cast<std::decay_t<decltype(function)>>(lib.resolve(name));
            if (!function && error.isEmpty())
                error = QStringLiteral("%1 is missing in ftd2xx.dll").arg(QLatin1StringView(name));
        };
        get(createDeviceInfoList, "FT_CreateDeviceInfoList");
        get(getDeviceInfoList, "FT_GetDeviceInfoList");
        get(open, "FT_Open");
        get(openEx, "FT_OpenEx");
        get(close, "FT_Close");
        get(resetDevice, "FT_ResetDevice");
        get(purge, "FT_Purge");
        get(setBaudRate, "FT_SetBaudRate");
        get(setDataCharacteristics, "FT_SetDataCharacteristics");
        get(setFlowControl, "FT_SetFlowControl");
        get(setLatencyTimer, "FT_SetLatencyTimer");
        get(setTimeouts, "FT_SetTimeouts");
        get(setBitMode, "FT_SetBitMode");
        get(getBitMode, "FT_GetBitMode");
        get(setBreakOn, "FT_SetBreakOn");
        get(setBreakOff, "FT_SetBreakOff");
        get(getModemStatus, "FT_GetModemStatus");
        get(getQueueStatus, "FT_GetQueueStatus");
        get(read, "FT_Read");
        get(write, "FT_Write");
    }

    bool isOk() const { return error.isEmpty(); }
};

// Loaded on first use. If the driver was missing, tries again next time.
const D2xx &d2xx()
{
    static D2xx api;
    if (!api.isOk())
        api = D2xx();
    return api;
}

QString statusText(FT_STATUS status)
{
    static const char *const names[] = {
        "OK", "invalid handle", "device not found", "device not opened",
        "I/O error", "insufficient resources", "invalid parameter", "invalid baud rate",
    };
    if (status == 3)
        return QStringLiteral("device not opened, another program may be using it");
    if (status < std::size(names))
        return QLatin1StringView(names[status]);
    return QStringLiteral("D2XX error");
}

class D2xxBackend : public FtdiBackend
{
public:
    ~D2xxBackend() override { close(); }

    // id is "S:<serial number>", or "I:<index>" for adapters without one
    bool open(const QString &id) override
    {
        close();
        if (!d2xx().isOk()) {
            m_error = d2xx().error;
            return false;
        }

        FT_STATUS status;
        if (id.startsWith(QLatin1StringView("S:"))) {
            QByteArray serial = id.mid(2).toLatin1();
            status = d2xx().openEx(serial.data(), FT_OPEN_BY_SERIAL_NUMBER, &m_handle);
        } else {
            status = d2xx().open(id.mid(2).toInt(), &m_handle);
        }
        if (!check("Open", status)) {
            m_handle = nullptr;
            return false;
        }

        if (!check("Reset", d2xx().resetDevice(m_handle))
            || !check("Set bit mode", d2xx().setBitMode(m_handle, 0, 0))
            || !check("Set line", d2xx().setDataCharacteristics(m_handle, 8, 0, 0))
            || !check("Set flow control", d2xx().setFlowControl(m_handle, 0, 0, 0))
            || !check("Set break", d2xx().setBreakOff(m_handle))
            || !check("Set latency", d2xx().setLatencyTimer(m_handle, Ftdi::LATENCY_MS))
            || !check("Set timeouts", d2xx().setTimeouts(m_handle, READ_TIMEOUT_MS, WRITE_TIMEOUT_MS))
            || !check("Flush", d2xx().purge(m_handle, FT_PURGE_RX_TX))) {
            close();
            return false;
        }
        return true;
    }

    void close() override
    {
        if (m_handle) {
            if (m_break)
                setBreak(false); // do not leave the line held low
            d2xx().close(m_handle);
        }
        m_break = false;
        m_handle = nullptr;
    }

    bool setBaudRate(int baud) override
    {
        return check("Set baud rate", d2xx().setBaudRate(m_handle, DWORD_(baud)));
    }

    bool setBreak(bool on) override
    {
        m_break = on;
        return check("Set break", on ? d2xx().setBreakOn(m_handle) : d2xx().setBreakOff(m_handle));
    }

    int read(char *data, int maxSize) override
    {
        DWORD_ waiting = 0;
        if (!check("Read", d2xx().getQueueStatus(m_handle, &waiting)))
            return -1;
        if (waiting == 0) {
            QThread::msleep(1); // FT232Worker sets the Windows timer to 1 ms
            return 0;
        }
        const DWORD_ wanted = qMin(waiting, DWORD_(maxSize));
        DWORD_ got = 0;
        if (!check("Read", d2xx().read(m_handle, data, wanted, &got)))
            return -1;
        return int(got);
    }

    int write(const char *data, int size) override
    {
        DWORD_ written = 0;
        if (!check("Write", d2xx().write(m_handle, const_cast<char *>(data), DWORD_(size), &written)))
            return -1;
        return int(written);
    }

    bool readPins(bool &cts, bool &rxd) override
    {
        DWORD_ modem = 0;
        unsigned char pins = 0;
        if (!check("Read modem status", d2xx().getModemStatus(m_handle, &modem))
            || !check("Read pins", d2xx().getBitMode(m_handle, &pins)))
            return false;
        cts = !(modem & MODEM_CTS);
        rxd = pins & PIN_RXD;
        return true;
    }

private:
    static constexpr DWORD_ READ_TIMEOUT_MS = 100;
    static constexpr DWORD_ WRITE_TIMEOUT_MS = 1000;

    bool check(const char *what, FT_STATUS status)
    {
        if (status != FT_OK)
            m_error = QStringLiteral("%1 failed: %2 (%3)")
                          .arg(QLatin1StringView(what), statusText(status))
                          .arg(status);
        return status == FT_OK;
    }

    FT_HANDLE m_handle = nullptr;
    bool m_break = false;
};

} // namespace

std::unique_ptr<FtdiBackend> FtdiBackend::create()
{
    return std::make_unique<D2xxBackend>();
}

QList<FT232Info> FT232Info::availablePorts(QString *error)
{
    QList<FT232Info> list;
    if (!d2xx().isOk()) {
        if (error)
            *error = d2xx().error;
        return list;
    }

    DWORD_ count = 0;
    FT_STATUS status = d2xx().createDeviceInfoList(&count);
    QList<DeviceNode> nodes(count);
    if (status == FT_OK && count > 0)
        status = d2xx().getDeviceInfoList(nodes.data(), &count);
    if (status != FT_OK) {
        if (error)
            *error = statusText(status);
        return list;
    }

    for (DWORD_ i = 0; i < count; ++i) {
        const DeviceNode &node = nodes[i];
        const bool inUse = node.flags & FT_FLAGS_OPENED;
        const quint16 vid = quint16(node.id >> 16);
        const quint16 pid = quint16(node.id & 0xFFFF);
        // D2XX hides the IDs and strings of adapters that are already open
        if (!inUse && !Ftdi::isSupported(vid, pid))
            continue;

        FT232Info info;
        info.vendorId = vid;
        info.productId = pid;
        info.serialNumber = QString::fromLatin1(node.serialNumber, qstrnlen(node.serialNumber, sizeof(node.serialNumber)));
        info.description = QString::fromLatin1(node.description, qstrnlen(node.description, sizeof(node.description)));
        info.id = info.serialNumber.isEmpty() ? QStringLiteral("I:%1").arg(i)
                                              : QStringLiteral("S:") + info.serialNumber;
        if (inUse)
            info.problem = QStringLiteral("in use");
        list.append(info);
    }
    return list;
}
