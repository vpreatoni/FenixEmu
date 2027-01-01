#include "byteeditwidgets.h"

#include <QEvent>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QRegularExpressionValidator>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QToolButton>
#include <QWheelEvent>

namespace {
constexpr int BIT_WIDTH = 19; // px, width of a bit button and of a binary digit
constexpr int BIN_MARGIN = 6; // px, from the edit box border to the first digit cell
} // namespace

// ---------------------------------------------------------------- base

QByteEditWidget::QByteEditWidget(QWidget *parent)
    : QWidget(parent)
    , m_auto(newButton(tr("Auto"), QString()))
{
    m_auto->setCheckable(true);
    m_timer.setInterval(AUTO_INTERVAL_MS);
    connect(&m_timer, &QTimer::timeout, this, [this] { autoStep(); });
    connect(m_auto, &QToolButton::toggled, this, [this](bool on) {
        if (!on)
            m_timer.stop();
    });
}

void QByteEditWidget::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::EnabledChange && !isEnabled())
        m_auto->setChecked(false);
}

QToolButton *QByteEditWidget::newButton(const QString &text, const QString &toolTip)
{
    auto *button = new QToolButton(this);
    button->setText(text);
    button->setToolTip(toolTip);
    button->setFocusPolicy(Qt::TabFocus); // a click leaves the edit box focused
    return button;
}

void QByteEditWidget::setValue(quint8 value)
{
    const bool changed = value != m_value;
    m_value = value;
    showValue();
    if (changed)
        emit valueChanged(value);
}

// ---------------------------------------------------------------- hex and dec

QByteSpinBox::QByteSpinBox(int base, QWidget *parent)
    : QSpinBox(parent)
{
    setDisplayIntegerBase(base);
    if (base == 16)
        setPrefix(QStringLiteral("0x"));
    setRange(0x00, 0xFF);
    setWrapping(true);
    setAlignment(Qt::AlignRight);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    // A typed value counts on Enter, Tab or when the focus leaves, so typing
    // "85" never sends an 8 first
    setKeyboardTracking(false);
    setFocusPolicy(Qt::StrongFocus); // no focus from the wheel, see wheelEvent()
    connect(lineEdit(), &QLineEdit::textEdited, this, &QByteSpinBox::textEdited);
}

void QByteSpinBox::stepBy(int steps)
{
    // Page Up and Page Down come as 10 steps. In hex, change the high digit.
    if (displayIntegerBase() == 16 && qAbs(steps) == 10)
        steps = steps > 0 ? 16 : -16;
    interpretText();
    // QSpinBox stops at the limit before it wraps. Bytes just go around.
    setValue(quint8(value() + steps));
    selectAll();
    emit stepped(steps);
}

QString QByteSpinBox::textFromValue(int value) const
{
    return displayIntegerBase() == 16 ? QStringLiteral("%1").arg(value, 2, 16, QLatin1Char('0')).toUpper()
                                      : QString::number(value);
}

void QByteSpinBox::wheelEvent(QWheelEvent *event)
{
    // Scrolling the page must not change the bytes that pass under the mouse
    if (hasFocus())
        QSpinBox::wheelEvent(event);
    else
        event->ignore();
}

QNumEditWidget::QNumEditWidget(int base, QWidget *parent)
    : QByteEditWidget(parent)
    , m_spin(new QByteSpinBox(base, this))
{
    m_auto->setToolTip(tr("While checked, one step up or down goes on every 500 ms"));

    // Same width in Hex and Dec, so the Auto buttons line up
    m_spin->setFixedWidth(QByteSpinBox(16, this).sizeHint().width());

    connect(m_spin, &QSpinBox::valueChanged, this, [this](int value) { setValue(quint8(value)); });
    connect(m_spin, &QByteSpinBox::textEdited, this, [this] { m_auto->setChecked(false); });
    connect(m_spin, &QByteSpinBox::stepped, this, [this](int steps) {
        m_direction = steps > 0 ? 1 : -1;
        if (m_auto->isChecked())
            m_timer.start();
    });

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    layout->addWidget(m_spin);
    layout->addWidget(m_auto);
    layout->addStretch();
}

void QNumEditWidget::commitText()
{
    m_spin->interpretText();
}

void QNumEditWidget::showValue()
{
    m_spin->setValue(value());
}

void QNumEditWidget::autoStep()
{
    setValue(quint8(value() + m_direction)); // wraps between 0xFF and 0x00
}

QHexEditWidget::QHexEditWidget(QWidget *parent)
    : QNumEditWidget(16, parent)
{}

QDecEditWidget::QDecEditWidget(QWidget *parent)
    : QNumEditWidget(10, parent)
{}

// ---------------------------------------------------------------- bin

QBinEditWidget::QBinEditWidget(QWidget *parent)
    : QByteEditWidget(parent)
    , m_edit(new QLineEdit(this))
{
    m_edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_edit->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[01]{0,8}")), m_edit));
    connect(m_edit, &QLineEdit::editingFinished, this, &QBinEditWidget::commitText);
    connect(m_edit, &QLineEdit::textEdited, this, [this] { m_auto->setChecked(false); });
    m_auto->setToolTip(tr("Count in Gray code, one bit changes every 500 ms"));
    connect(m_auto, &QToolButton::toggled, this, [this](bool on) {
        if (on) {
            commitText();
            m_timer.start();
        }
    });

    auto *bits = new QHBoxLayout;
    bits->setContentsMargins(BIN_MARGIN, 0, BIN_MARGIN, 0);
    bits->setSpacing(0);
    for (int bit = 7; bit >= 0; --bit) {
        QToolButton *button = newButton(QString::number(bit), tr("Toggle bit %1").arg(bit));
        QFont font = button->font();
        font.setPointSizeF(font.pointSizeF() * 0.8);
        button->setFont(font);
        button->setCheckable(true); // pressed = 1
        button->setFixedSize(BIT_WIDTH, BIT_WIDTH);
        connect(button, &QToolButton::clicked, this, [this, bit] {
            commitText();
            setValue(quint8(value() ^ (1 << bit)));
        });
        bits->addWidget(button);
        m_bits[bit] = button;
    }

    m_setClear = newButton(tr("Set"), tr("Set all bits to 1, or clear them all to 0"));
    m_setClear->setFont(m_bits[0]->font());
    m_setClear->setFixedHeight(BIT_WIDTH);
    m_setClear->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed); // as wide as Auto
    connect(m_setClear, &QToolButton::clicked, this, [this] {
        commitText();
        setValue(value() == 0xFF ? 0x00 : 0xFF);
    });

    connect(m_edit, &QLineEdit::textChanged, this, [this] {
        m_setClear->setText(value() == 0xFF ? tr("Clear") : tr("Set"));
        for (int bit = 0; bit < 8; ++bit)
            m_bits[bit]->setChecked(value() & (1 << bit));
    });

    m_edit->setFixedWidth(8 * BIT_WIDTH + 2 * BIN_MARGIN);

    auto *layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setHorizontalSpacing(2);
    layout->setVerticalSpacing(1);
    layout->addWidget(m_edit, 0, 0);
    layout->addWidget(m_auto, 0, 1);
    layout->addLayout(bits, 1, 0);
    layout->addWidget(m_setClear, 1, 1);
    layout->setColumnStretch(2, 1);

    showValue();
}

void QBinEditWidget::showValue()
{
    m_edit->setText(QStringLiteral("%1").arg(value(), 8, 2, QLatin1Char('0')));
}

void QBinEditWidget::commitText()
{
    if (!m_edit->isModified())
        return;
    bool ok = false;
    const uint typed = m_edit->text().toUInt(&ok, 2);
    setValue(ok ? quint8(typed) : value()); // an empty box goes back to the old value
}

void QBinEditWidget::autoStep()
{
    // Gray -> position in the sequence -> next position -> Gray
    quint8 position = value();
    position ^= position >> 4;
    position ^= position >> 2;
    position ^= position >> 1;
    ++position;
    setValue(quint8(position ^ (position >> 1)));
}

void QBinEditWidget::changeEvent(QEvent *event)
{
    QByteEditWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange)
        alignDigits();
}

void QBinEditWidget::showEvent(QShowEvent *event)
{
    QByteEditWidget::showEvent(event);
    alignDigits();
}

// Spaces the digits so that each one is centred over its button, whatever the
// font and the style are.
void QBinEditWidget::alignDigits()
{
    QFont font = m_edit->font();
    font.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    const qreal digitWidth = QFontMetricsF(font).horizontalAdvance(u'0');
    font.setLetterSpacing(QFont::AbsoluteSpacing, BIT_WIDTH - digitWidth);
    m_edit->setFont(font);

    QStyleOptionFrame option;
    option.initFrom(m_edit);
    option.rect = m_edit->rect();
    option.lineWidth = m_edit->style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &option, m_edit);
    option.state |= QStyle::State_Sunken;
    const int contents = m_edit->style()->subElementRect(QStyle::SE_LineEditContents, &option, m_edit).left();
    constexpr int LINE_EDIT_PADDING = 2; // fixed inside QLineEdit
    const int left = BIN_MARGIN + qRound((BIT_WIDTH - digitWidth) / 2) - contents - LINE_EDIT_PADDING;
    m_edit->setTextMargins(left, 0, -BIN_MARGIN, 0);
}
