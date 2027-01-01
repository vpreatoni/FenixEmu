#ifndef XR25PROTOCOL_H
#define XR25PROTOCOL_H

#include <QByteArray>
#include <QByteArrayView>

namespace Xr25 {

constexpr int BAUD_RATE = 62500;
constexpr QByteArrayView HEADER("\xFF\x00", 2);
constexpr quint8 DEFAULT_VALUE = 0x80;

// Frame as edited -> bytes on the line. The header goes out as it is; every
// other FF is doubled, so it cannot be taken for the start of a frame.
inline QByteArray encode(const QByteArray &frame)
{
    QByteArray line = frame.left(HEADER.size());
    for (char byte : QByteArrayView(frame).sliced(line.size())) {
        line.append(byte);
        if (quint8(byte) == 0xFF)
            line.append(byte);
    }
    return line;
}

} // namespace Xr25

#endif // XR25PROTOCOL_H
