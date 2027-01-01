#ifndef FRAMEWIDGET_H
#define FRAMEWIDGET_H

#include <QByteArray>
#include <QList>
#include <QWidget>

class QByteEditWidget;
class QHBoxLayout;
class QRadioButton;

// One line of the frame: byte number, Hex/Dec/Bin selector and the editor.
class ByteRow : public QWidget
{
    Q_OBJECT

public:
    enum Mode { Hex, Dec, Bin };

    // A fixed row only shows its value
    ByteRow(int index, quint8 value, bool fixed, QWidget *parent = nullptr);

    quint8 value() const { return m_value; }
    void setValue(quint8 value);
    void commitText();
    Mode mode() const { return m_mode; }
    void setMode(Mode mode);

signals:
    void valueChanged();

private:
    void createEditor(Mode mode);

    QHBoxLayout *m_layout;
    QRadioButton *m_radios[3] = {}; // index = Mode, null in a fixed row
    QByteEditWidget *m_editor = nullptr;
    quint8 m_value;
    Mode m_mode = Hex;
};

// All the bytes of an XR25 frame, laid out in 2 or 3 columns.
// Bytes 0 and 1 are always FF 00.
class FrameWidget : public QWidget
{
    Q_OBJECT

public:
    explicit FrameWidget(QWidget *parent = nullptr);

    int length() const { return int(m_rows.size()); }
    void setLength(int length); // new bytes start at 0x80, the others are kept
    QByteArray frame() const;   // as edited, FF bytes are not doubled
    void setFrame(const QByteArray &frame); // sets the length too, the header is ignored
    void commitText(); // takes over a value typed without Enter

    // One letter per byte: H, D or B
    QString modes() const;
    void setModes(const QString &modes);

signals:
    void frameChanged();

private:
    static constexpr int MAX_COLUMNS = 3;
    static constexpr int ROWS_FOR_TWO_COLUMNS = 18;

    QList<ByteRow *> m_rows;
};

#endif // FRAMEWIDGET_H
