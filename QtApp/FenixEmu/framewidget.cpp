#include "framewidget.h"
#include "byteeditwidgets.h"
#include "xr25protocol.h"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

// ---------------------------------------------------------------- ByteRow

ByteRow::ByteRow(int index, quint8 value, bool fixed, QWidget *parent)
    : QWidget(parent)
    , m_layout(new QHBoxLayout(this))
    , m_value(value)
{
    m_layout->setContentsMargins(0, 1, 0, 1);
    m_layout->setSpacing(4);
    const int lineHeight = QSpinBox().sizeHint().height();

    const QFont fixedFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    auto *number = new QLabel(QStringLiteral("%1").arg(index, 2, 10, QLatin1Char('0')), this);
    number->setFont(fixedFont);
    number->setFixedHeight(lineHeight);
    m_layout->addWidget(number, 0, Qt::AlignTop);

    if (fixed) {
        auto *text = new QLabel(QStringLiteral("%1").arg(value, 2, 16, QLatin1Char('0')).toUpper() + tr("  (fixed)"), this);
        text->setFont(fixedFont);
        text->setFixedHeight(lineHeight);
        text->setEnabled(false);
        m_layout->addWidget(text, 0, Qt::AlignTop);
        m_layout->addStretch();
        return;
    }

    const auto addMode = [this, lineHeight](const QString &text, Mode mode) {
        auto *radio = new QRadioButton(text, this);
        radio->setFixedHeight(lineHeight);
        radio->setChecked(mode == Hex);
        connect(radio, &QRadioButton::toggled, this, [this, mode](bool on) {
            if (on)
                createEditor(mode);
        });
        m_radios[mode] = radio;
        m_layout->addWidget(radio, 0, Qt::AlignTop);
    };
    addMode(tr("Hex"), Hex);
    addMode(tr("Dec"), Dec);
    addMode(tr("Bin"), Bin);
    createEditor(Hex);
}

void ByteRow::setValue(quint8 value)
{
    if (m_editor)
        m_editor->setValue(value);
}

void ByteRow::commitText()
{
    if (m_editor)
        m_editor->commitText();
}

void ByteRow::setMode(Mode mode)
{
    if (m_radios[mode])
        m_radios[mode]->setChecked(true); // this creates the editor
}

void ByteRow::createEditor(Mode mode)
{
    m_mode = mode;
    delete m_editor;
    switch (mode) {
    case Hex: m_editor = new QHexEditWidget(this); break;
    case Dec: m_editor = new QDecEditWidget(this); break;
    case Bin: m_editor = new QBinEditWidget(this); break;
    }
    m_editor->setValue(m_value);
    connect(m_editor, &QByteEditWidget::valueChanged, this, [this](quint8 value) {
        m_value = value;
        emit valueChanged();
    });
    m_layout->addWidget(m_editor, 1);
}

// ---------------------------------------------------------------- FrameWidget

FrameWidget::FrameWidget(QWidget *parent)
    : QWidget(parent)
{}

void FrameWidget::setLength(int length)
{
    length = qBound(10, length, 90);
    if (length == m_rows.size())
        return;

    while (m_rows.size() > length)
        delete m_rows.takeLast();
    while (m_rows.size() < length) {
        const int index = int(m_rows.size());
        const bool fixed = index < Xr25::HEADER.size();
        const quint8 value = fixed ? quint8(Xr25::HEADER[index]) : Xr25::DEFAULT_VALUE;
        auto *row = new ByteRow(index, value, fixed, this);
        connect(row, &ByteRow::valueChanged, this, &FrameWidget::frameChanged);
        m_rows.append(row);
    }

    // Lay the rows out again. Each column has its own layout, so a tall Bin
    // row does not stretch its neighbours.
    delete layout();
    auto *columns = new QHBoxLayout(this);
    columns->setSpacing(14);
    const int columnCount = length <= 2 * ROWS_FOR_TWO_COLUMNS ? 2 : MAX_COLUMNS;
    const int rowsPerColumn = (length + columnCount - 1) / columnCount;
    for (int first = 0; first < length; first += rowsPerColumn) {
        auto *column = new QVBoxLayout;
        column->setSpacing(0);
        for (int i = first; i < qMin(first + rowsPerColumn, length); ++i) {
            column->addWidget(m_rows[i]);
            m_rows[i]->show();
        }
        column->addStretch();
        columns->addLayout(column);
    }
    columns->addStretch();

    emit frameChanged();
}

QByteArray FrameWidget::frame() const
{
    QByteArray bytes;
    for (const ByteRow *row : m_rows)
        bytes.append(char(row->value()));
    return bytes;
}

void FrameWidget::setFrame(const QByteArray &frame)
{
    setLength(int(frame.size()));
    for (qsizetype i = 0; i < qMin(frame.size(), m_rows.size()); ++i)
        m_rows[i]->setValue(quint8(frame[i])); // no effect on the fixed rows
}

void FrameWidget::commitText()
{
    for (ByteRow *row : std::as_const(m_rows))
        row->commitText();
}

QString FrameWidget::modes() const
{
    QString letters;
    for (const ByteRow *row : m_rows)
        letters += QLatin1Char("HDB"[row->mode()]);
    return letters;
}

void FrameWidget::setModes(const QString &modes)
{
    for (qsizetype i = 0; i < qMin(modes.size(), m_rows.size()); ++i) {
        const qsizetype mode = QStringLiteral("HDB").indexOf(modes[i]);
        if (mode >= 0)
            m_rows[i]->setMode(ByteRow::Mode(mode));
    }
}
