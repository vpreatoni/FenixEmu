#include "xr25capture.h"
#include "xr25protocol.h"

#include <QHash>

namespace {

// Most frequent length in the allowed range, or 0
int commonLength(const QHash<qsizetype, int> &counts, int minLength, int maxLength)
{
    int best = 0;
    for (int length = minLength; length <= maxLength; ++length)
        if (counts.value(length) > counts.value(best))
            best = length;
    return best;
}

// Line capture. Read from left to right, FF FF is always one FF value and
// FF 00 is always a frame start, so there is no ambiguity.
Xr25Capture parseDoubled(const QByteArray &data, int minLength, int maxLength)
{
    struct Piece { QByteArray frame; qsizetype rawSize; };
    QList<Piece> pieces;
    QHash<qsizetype, int> counts;
    QByteArray frame;
    qsizetype start = -1; // -1 until the first frame start

    const auto finish = [&](qsizetype end) {
        if (start >= 0) {
            ++counts[frame.size()];
            pieces.append({frame, end - start});
        }
        frame.clear();
    };
    for (qsizetype i = 0; i < data.size(); ++i) {
        const quint8 byte = quint8(data[i]);
        const int next = i + 1 < data.size() ? quint8(data[i + 1]) : -1;
        if (byte == 0xFF && next == 0x00) {
            finish(i);
            start = i;
            frame = Xr25::HEADER.toByteArray();
            ++i;
        } else if (start >= 0) {
            frame.append(data[i]);
            if (byte == 0xFF && next == 0xFF)
                ++i;
        }
    }
    finish(data.size());

    Xr25Capture result;
    result.doubledFF = true;
    result.frameLength = commonLength(counts, minLength, maxLength);
    result.skippedBytes = data.size();
    for (const Piece &piece : std::as_const(pieces)) {
        if (piece.frame.size() == result.frameLength) {
            result.frames.append(piece.frame);
            result.skippedBytes -= piece.rawSize;
        }
    }
    return result;
}

// Decoded file. FF 00 can also be data here, so a frame only counts when the
// next one starts right where it should.
Xr25Capture parseDecoded(const QByteArray &data, int minLength, int maxLength)
{
    const QByteArray header = Xr25::HEADER.toByteArray();
    QHash<qsizetype, int> counts;
    qsizetype previous = data.indexOf(header);
    while (previous >= 0) {
        const qsizetype next = data.indexOf(header, previous + header.size());
        if (next >= 0)
            ++counts[next - previous];
        previous = next;
    }

    Xr25Capture result;
    result.frameLength = commonLength(counts, minLength, maxLength);
    result.skippedBytes = data.size();
    if (result.frameLength == 0)
        return result;

    qsizetype pos = data.indexOf(header);
    while (pos >= 0 && pos + result.frameLength <= data.size()) {
        const qsizetype end = pos + result.frameLength;
        if (end == data.size() || header.startsWith(QByteArrayView(data).sliced(end).first(qMin(header.size(), data.size() - end)))) {
            result.frames.append(data.mid(pos, result.frameLength));
            result.skippedBytes -= result.frameLength;
            pos = end;
        } else {
            pos = data.indexOf(header, pos + header.size());
        }
    }
    return result;
}

} // namespace

Xr25Capture Xr25Capture::parse(const QByteArray &data, int minLength, int maxLength)
{
    // The wrong reading loses the frames that contain an FF, so the reading
    // that finds more frames is the right one.
    const Xr25Capture doubled = parseDoubled(data, minLength, maxLength);
    const Xr25Capture decoded = parseDecoded(data, minLength, maxLength);
    return doubled.frames.size() >= decoded.frames.size() ? doubled : decoded;
}
