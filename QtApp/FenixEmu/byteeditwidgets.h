#ifndef BYTEEDITWIDGETS_H
#define BYTEEDITWIDGETS_H

#include <QSpinBox>
#include <QTimer>
#include <QWidget>

class QLineEdit;
class QToolButton;

// Base of the three editors: holds one byte and runs the 500 ms Auto timer.
class QByteEditWidget : public QWidget
{
    Q_OBJECT

public:
    quint8 value() const { return m_value; }
    void setValue(quint8 value);
    virtual void commitText() = 0; // takes over what was typed, if it was not confirmed yet

signals:
    void valueChanged(quint8 value);

protected:
    static constexpr int AUTO_INTERVAL_MS = 500;

    explicit QByteEditWidget(QWidget *parent);

    virtual void autoStep() = 0;
    virtual void showValue() = 0;
    void changeEvent(QEvent *event) override; // disabling the editor stops Auto

    QToolButton *newButton(const QString &text, const QString &toolTip);

    QToolButton *m_auto;
    QTimer m_timer;

private:
    quint8 m_value = 0;
};

// Spin box for one byte. Wraps around, and reports the steps made by the user.
class QByteSpinBox : public QSpinBox
{
    Q_OBJECT

public:
    QByteSpinBox(int base, QWidget *parent);

    void stepBy(int steps) override;

signals:
    void stepped(int steps); // from the arrows, the keyboard or the wheel
    void textEdited();

protected:
    QString textFromValue(int value) const override;
    void wheelEvent(QWheelEvent *event) override;
};

// [spin box] [Auto]
// With Auto checked, one step up or down makes it go on in that direction.
class QNumEditWidget : public QByteEditWidget
{
    Q_OBJECT

public:
    void commitText() override;

protected:
    QNumEditWidget(int base, QWidget *parent);
    void autoStep() override;
    void showValue() override;

private:
    QByteSpinBox *m_spin;
    int m_direction = 1;
};

class QHexEditWidget : public QNumEditWidget
{
    Q_OBJECT

public:
    explicit QHexEditWidget(QWidget *parent = nullptr);
};

class QDecEditWidget : public QNumEditWidget
{
    Q_OBJECT

public:
    explicit QDecEditWidget(QWidget *parent = nullptr);
};

// Binary text with one toggle button under each bit.
// Auto counts in Gray code, so only one bit changes at a time.
class QBinEditWidget : public QByteEditWidget
{
    Q_OBJECT

public:
    explicit QBinEditWidget(QWidget *parent = nullptr);
    void commitText() override;

protected:
    void autoStep() override;
    void showValue() override;
    void changeEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void alignDigits();

    QLineEdit *m_edit;
    QToolButton *m_bits[8]; // index = bit number
    QToolButton *m_setClear; // "Clear" when all bits are 1, otherwise "Set"
};

#endif // BYTEEDITWIDGETS_H
