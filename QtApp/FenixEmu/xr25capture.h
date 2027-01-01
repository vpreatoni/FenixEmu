#ifndef XR25CAPTURE_H
#define XR25CAPTURE_H

#include <QByteArray>
#include <QList>

// The frames found in a binary XR25 capture. The frame length is detected.
//
// Two kinds of file exist, and parse() tells them apart:
// - line captures, where every FF inside a frame is doubled
// - files saved after decoding, where it is not
struct Xr25Capture
{
    QList<QByteArray> frames; // decoded: start with FF 00, no doubled FF
    int frameLength = 0;
    bool doubledFF = false;   // the file was a line capture
    qsizetype skippedBytes = 0; // cut or damaged frames, left out

    static Xr25Capture parse(const QByteArray &data, int minLength, int maxLength);
};

#endif // XR25CAPTURE_H
