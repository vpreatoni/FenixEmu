// FTDI access through libftdi 1.x (Linux)
#include "ftdibackend.h"

#include <ftdi.h>
#include <libusb.h>

namespace {

constexpr int MODEM_CTS = 0x10; // 1 = CTS# asserted, pin low
constexpr int PIN_RXD = 0x02;   // D1 of the data bus

class LibFtdiBackend : public FtdiBackend
{
public:
    ~LibFtdiBackend() override { close(); }

    bool open(const QString &id) override
    {
        close();

        const QStringList parts = id.split(u':');
        if (parts.size() != 2) {
            m_error = QStringLiteral("Invalid port");
            return false;
        }

        m_ftdi = ftdi_new();
        if (!m_ftdi) {
            m_error = QStringLiteral("libftdi could not be initialised");
            return false;
        }
        // Take the chip from ftdi_sio while we use it, give it back on close.
        m_ftdi->module_detach_mode = AUTO_DETACH_REATACH_SIO_MODULE;

        const int ret = ftdi_usb_open_bus_addr(m_ftdi, parts[0].toUInt(), parts[1].toUInt());
        if (ret < 0) {
            setError("Open", ret);
            if (ret == -4)
                m_error += QStringLiteral(". Check the udev rule in the linux folder");
            ftdi_free(m_ftdi);
            m_ftdi = nullptr;
            return false;
        }
        m_open = true;

        if (!check("Reset", ftdi_usb_reset(m_ftdi))
            || !check("Set bit mode", ftdi_set_bitmode(m_ftdi, 0, BITMODE_RESET))
            || !check("Set line", ftdi_set_line_property2(m_ftdi, BITS_8, STOP_BIT_1, NONE, BREAK_OFF))
            || !check("Set flow control", ftdi_setflowctrl(m_ftdi, SIO_DISABLE_FLOW_CTRL))
            || !check("Set latency", ftdi_set_latency_timer(m_ftdi, Ftdi::LATENCY_MS))
            || !check("Flush", ftdi_tcioflush(m_ftdi))) {
            close();
            return false;
        }
        return true;
    }

    void close() override
    {
        if (!m_ftdi)
            return;
        if (m_open) {
            if (m_break)
                setBreak(false); // do not leave the line held low
            ftdi_usb_close(m_ftdi);
        }
        m_break = false;
        ftdi_free(m_ftdi);
        m_ftdi = nullptr;
        m_open = false;
    }

    bool setBaudRate(int baud) override
    {
        return check("Set baud rate", ftdi_set_baudrate(m_ftdi, baud));
    }

    bool setBreak(bool on) override
    {
        m_break = on;
        return check("Set break", ftdi_set_line_property2(m_ftdi, BITS_8, STOP_BIT_1, NONE,
                                                          on ? BREAK_ON : BREAK_OFF));
    }

    int read(char *data, int maxSize) override
    {
        // The chip answers every latency period even without data, so this
        // does not block for longer than that.
        const int ret = ftdi_read_data(m_ftdi, reinterpret_cast<unsigned char *>(data), maxSize);
        return check("Read", ret) ? ret : -1;
    }

    int write(const char *data, int size) override
    {
        const int ret = ftdi_write_data(m_ftdi, reinterpret_cast<const unsigned char *>(data), size);
        return check("Write", ret) ? ret : -1;
    }

    bool readPins(bool &cts, bool &rxd) override
    {
        unsigned short modem = 0;
        unsigned char pins = 0;
        if (!check("Read modem status", ftdi_poll_modem_status(m_ftdi, &modem))
            || !check("Read pins", ftdi_read_pins(m_ftdi, &pins)))
            return false;
        cts = !(modem & MODEM_CTS);
        rxd = pins & PIN_RXD;
        return true;
    }

private:
    void setError(const char *what, int code)
    {
        m_error = QStringLiteral("%1 failed: %2 (%3)")
                      .arg(QLatin1StringView(what),
                           QString::fromLocal8Bit(ftdi_get_error_string(m_ftdi)))
                      .arg(code);
    }

    bool check(const char *what, int ret)
    {
        if (ret < 0)
            setError(what, ret);
        return ret >= 0;
    }

    ftdi_context *m_ftdi = nullptr;
    bool m_open = false;
    bool m_break = false;
};

} // namespace

std::unique_ptr<FtdiBackend> FtdiBackend::create()
{
    return std::make_unique<LibFtdiBackend>();
}

QList<FT232Info> FT232Info::availablePorts(QString *error)
{
    QList<FT232Info> list;

    ftdi_context *ftdi = ftdi_new();
    if (!ftdi) {
        if (error)
            *error = QStringLiteral("libftdi could not be initialised");
        return list;
    }

    ftdi_device_list *devices = nullptr;
    // VID = PID = 0 finds all the default FTDI IDs
    const int count = ftdi_usb_find_all(ftdi, &devices, 0, 0);
    if (count < 0 && error)
        *error = QString::fromLocal8Bit(ftdi_get_error_string(ftdi));

    for (ftdi_device_list *d = devices; d; d = d->next) {
        libusb_device_descriptor desc;
        if (libusb_get_device_descriptor(d->dev, &desc) < 0
            || !Ftdi::isSupported(desc.idVendor, desc.idProduct))
            continue;

        FT232Info info;
        info.vendorId = desc.idVendor;
        info.productId = desc.idProduct;
        info.id = QStringLiteral("%1:%2")
                      .arg(libusb_get_bus_number(d->dev))
                      .arg(libusb_get_device_address(d->dev));

        // Strings are read directly, because ftdi_usb_get_strings() fails on
        // adapters that have no serial number.
        libusb_device_handle *handle = nullptr;
        const int ret = libusb_open(d->dev, &handle);
        if (ret == 0) {
            const auto text = [handle](uint8_t index) {
                unsigned char buf[128];
                const int len = index ? libusb_get_string_descriptor_ascii(handle, index, buf, sizeof(buf)) : 0;
                return len > 0 ? QString::fromLatin1(reinterpret_cast<char *>(buf), len) : QString();
            };
            info.description = text(desc.iProduct);
            info.serialNumber = text(desc.iSerialNumber);
            libusb_close(handle);
        } else {
            info.problem = ret == LIBUSB_ERROR_ACCESS
                               ? QStringLiteral("no permission")
                               : QString::fromLatin1(libusb_error_name(ret));
        }
        list.append(info);
    }

    if (devices)
        ftdi_list_free(&devices);
    ftdi_free(ftdi);
    return list;
}
