#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "xr25capture.h"
#include "xr25protocol.h"

#include <QCloseEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QSettings>
#include <QSignalBlocker>

namespace {

constexpr int ISO9141_BAUD_RATE = 10400;
constexpr int DEFAULT_FRAME_LENGTH = 39;
constexpr int FRAME_RATES[] = {1, 10, 15, 30}; // Hz
constexpr int DEFAULT_FRAME_RATE = 15;

// Grey = port closed, green = high (idle), red = low (active)
void setIndicator(QLabel *led, QLabel *text, const char *color, const QString &state)
{
    led->setStyleSheet(QStringLiteral("background-color: %1; border: 1px solid #555; border-radius: 7px;")
                           .arg(QLatin1StringView(color)));
    text->setText(state);
}

void setLevel(QLabel *led, QLabel *text, bool high)
{
    setIndicator(led, text, high ? "#2e9e4f" : "#d93636", high ? QStringLiteral("HIGH") : QStringLiteral("LOW"));
}

// Accepts "01 A5 FF" or "01A5FF". Returns false on anything else.
bool parseHex(QString text, QByteArray &out)
{
    text = text.simplified().remove(u' ');
    out = QByteArray::fromHex(text.toLatin1());
    return !text.isEmpty() && text.size() % 2 == 0 && out.size() * 2 == text.size();
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_counters(new QLabel(this))
{
    ui->setupUi(this);
    ui->statusbar->addPermanentWidget(m_counters);

    for (int length = FrameWidget::MIN_LENGTH; length <= FrameWidget::MAX_LENGTH; ++length)
        ui->lengthCombo->addItem(QString::number(length), length);
    ui->lengthCombo->setCurrentIndex(ui->lengthCombo->findData(DEFAULT_FRAME_LENGTH));
    ui->frameWidget->setLength(DEFAULT_FRAME_LENGTH);
    for (int rate : FRAME_RATES)
        ui->rateCombo->addItem(tr("%1 Hz").arg(rate), rate);
    ui->rateCombo->setCurrentIndex(ui->rateCombo->findData(DEFAULT_FRAME_RATE));

    connect(ui->modeTabs, &QTabWidget::currentChanged, this, &MainWindow::selectMode);
    connect(ui->startButton, &QPushButton::clicked, this, [this] { setSending(!m_sending); });
    connect(ui->lengthCombo, &QComboBox::currentIndexChanged, this,
            [this] { ui->frameWidget->setLength(ui->lengthCombo->currentData().toInt()); });
    connect(ui->rateCombo, &QComboBox::currentIndexChanged, this,
            [this] { m_port.setPeriodicRate(ui->rateCombo->currentData().toInt()); });
    m_port.setPeriodicRate(DEFAULT_FRAME_RATE);
    connect(ui->frameWidget, &FrameWidget::frameChanged, this, &MainWindow::updateFrame);


    connect(ui->openButton, &QPushButton::clicked, this, &MainWindow::openFile);
    connect(ui->copyButton, &QPushButton::clicked, this, &MainWindow::copyToEditor);
    connect(ui->fileRadio, &QRadioButton::toggled, this, [this] { setSending(false); });
    connect(ui->loopCheck, &QCheckBox::toggled, &m_port, &FT232::setPeriodicLoop);
    connect(ui->fileSlider, &QSlider::valueChanged, this, [this](int index) {
        m_port.seekPeriodic(index);
        showFilePosition();
    });
    connect(&m_port, &FT232::periodicSent, this, [this](int index) {
        if (!m_sending || !ui->fileRadio->isChecked() || ui->fileSlider->isSliderDown())
            return;
        const QSignalBlocker blocker(ui->fileSlider); // this is not a seek
        ui->fileSlider->setValue(index);
        showFilePosition();
    });
    connect(&m_port, &FT232::periodicFinished, this, [this] {
        if (!m_sending)
            return;
        setSending(false);
        ui->fileSlider->setValue(0);
        ui->statusbar->showMessage(tr("End of file"));
    });

    connect(ui->refreshButton, &QPushButton::clicked, this, &MainWindow::refreshPorts);
    connect(ui->connectButton, &QPushButton::clicked, this, &MainWindow::toggleConnection);
    connect(ui->sendButton, &QPushButton::clicked, this, &MainWindow::send);
    connect(ui->breakCheck, &QCheckBox::toggled, &m_port, &FT232::setBreak);
    connect(ui->clearButton, &QPushButton::clicked, this, [this] {
        ui->rxEdit->clear();
        m_txCount = m_rxCount = 0;
        updateCounters();
    });

    connect(&m_port, &FT232::readyRead, this, &MainWindow::receive);
    connect(&m_port, &FT232::pinsChanged, this, &MainWindow::showPins);
    connect(&m_port, &FT232::bytesWritten, this, [this](qint64 count) {
        m_txCount += count;
        updateCounters();
    });
    connect(&m_port, &FT232::errorOccurred, this, [this](const QString &message) {
        refreshPorts();
        updateUi();
        ui->statusbar->showMessage(message);
    });

    loadSettings();
    updateCounters();
    selectMode();
    refreshPorts();
}

MainWindow::~MainWindow()
{
    m_port.disconnect(this);
    m_port.close();
    delete ui;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    ui->frameWidget->commitText();
    saveSettings();
    QMainWindow::closeEvent(event);
}

void MainWindow::saveSettings()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("xr25"));
    settings.setValue(QStringLiteral("length"), ui->frameWidget->length());
    settings.setValue(QStringLiteral("rate"), ui->rateCombo->currentData());
    settings.setValue(QStringLiteral("bytes"), QString::fromLatin1(ui->frameWidget->frame().toHex()));
    settings.setValue(QStringLiteral("modes"), ui->frameWidget->modes());
    settings.setValue(QStringLiteral("folder"), m_folder);
}

// Missing or invalid values leave the defaults
void MainWindow::loadSettings()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("xr25"));
    m_folder = settings.value(QStringLiteral("folder")).toString();

    const int rate = ui->rateCombo->findData(settings.value(QStringLiteral("rate")).toInt());
    if (rate >= 0)
        ui->rateCombo->setCurrentIndex(rate);

    const int length = ui->lengthCombo->findData(settings.value(QStringLiteral("length")).toInt());
    if (length < 0)
        return;
    ui->lengthCombo->setCurrentIndex(length);
    const QByteArray bytes = QByteArray::fromHex(settings.value(QStringLiteral("bytes")).toString().toLatin1());
    if (bytes.size() == ui->frameWidget->length())
        ui->frameWidget->setFrame(bytes);
    ui->frameWidget->setModes(settings.value(QStringLiteral("modes")).toString());
}

void MainWindow::openFile()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Open XR25 capture"), m_folder,
                                                      tr("XR25 captures (*.x25 *.bin);;All files (*)"));
    if (path.isEmpty())
        return;
    m_folder = QFileInfo(path).absolutePath();

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        ui->statusbar->showMessage(file.errorString());
        return;
    }
    const Xr25Capture capture = Xr25Capture::parse(file.readAll(), FrameWidget::MIN_LENGTH, FrameWidget::MAX_LENGTH);
    if (capture.frames.isEmpty()) {
        ui->statusbar->showMessage(tr("No XR25 frames found in %1").arg(QFileInfo(path).fileName()));
        return;
    }

    setSending(false);
    m_fileFrames = capture.frames;
    m_fileBlocks.clear();
    m_fileBlocks.reserve(m_fileFrames.size());
    for (const QByteArray &frame : std::as_const(m_fileFrames))
        m_fileBlocks.append(Xr25::encode(frame));

    ui->fileLabel->setText(tr("%1: %2 bytes per frame").arg(QFileInfo(path).fileName()).arg(capture.frameLength));
    ui->fileSlider->setRange(0, int(m_fileFrames.size()) - 1);
    ui->fileSlider->setValue(0);
    ui->fileRadio->setChecked(true);
    showFilePosition();
    updateUi();
    ui->statusbar->showMessage(tr("%1 frames found, %2 bytes skipped, FF bytes in the file are %3")
                                   .arg(m_fileFrames.size())
                                   .arg(capture.skippedBytes)
                                   .arg(capture.doubledFF ? tr("doubled") : tr("not doubled")));
}

void MainWindow::showFilePosition()
{
    ui->positionLabel->setText(tr("Frame %1 / %2").arg(ui->fileSlider->value() + 1).arg(m_fileFrames.size()));
}

// Loads the current file frame into the editor and goes on from there. If the
// file was being sent, the copied frame takes its place without a pause.
void MainWindow::copyToEditor()
{
    const int index = ui->fileSlider->value();
    if (index >= m_fileFrames.size())
        return;
    const QByteArray frame = m_fileFrames.at(index);
    ui->lengthCombo->setCurrentIndex(ui->lengthCombo->findData(int(frame.size())));
    ui->frameWidget->setFrame(frame);

    const bool wasSending = m_sending;
    {
        const QSignalBlocker blocker(ui->fileRadio); // its signal stops the sending
        ui->editorRadio->setChecked(true);
    }
    setSending(wasSending);
    ui->statusbar->showMessage(tr("Frame %1 copied to the editor").arg(index + 1));
}

void MainWindow::refreshPorts()
{
    const QString previous = ui->portCombo->currentData().toString();
    QString error;
    m_ports = FT232Info::availablePorts(&error);

    ui->portCombo->clear();
    for (const FT232Info &info : std::as_const(m_ports)) {
        QString text = info.description.isEmpty() ? QStringLiteral("FTDI adapter") : info.description;
        if (!info.serialNumber.isEmpty())
            text += QStringLiteral(" [%1]").arg(info.serialNumber);
        if (info.vendorId)
            text += QStringLiteral(" %1:%2").arg(info.vendorId, 4, 16, QLatin1Char('0')).arg(info.productId, 4, 16, QLatin1Char('0'));
        if (!info.problem.isEmpty())
            text += QStringLiteral(" (%1)").arg(info.problem);
        ui->portCombo->addItem(text, info.id);
    }
    const int index = ui->portCombo->findData(previous);
    if (index >= 0)
        ui->portCombo->setCurrentIndex(index);

    ui->statusbar->showMessage(!error.isEmpty() ? error
                               : m_ports.isEmpty() ? tr("No FTDI adapter found")
                                                   : tr("%n adapter(s) found", nullptr, int(m_ports.size())));
    updateUi();
}

void MainWindow::toggleConnection()
{
    if (m_port.isOpen()) {
        m_port.close();
        ui->statusbar->showMessage(tr("Closed"));
    } else {
        const int index = ui->portCombo->currentIndex();
        if (index < 0)
            return;
        m_port.setPort(m_ports.at(index));
        if (m_port.open())
            ui->statusbar->showMessage(tr("Open"));
        else
            ui->statusbar->showMessage(m_port.errorString());
    }
    updateUi();
}

// Each tab has its own line speed. Leaving a tab stops what it was sending.
void MainWindow::selectMode()
{
    const bool xr25 = ui->modeTabs->currentWidget() == ui->xr25Tab;
    setSending(false);
    ui->breakCheck->setChecked(false);
    m_port.setBaudRate(xr25 ? Xr25::BAUD_RATE : ISO9141_BAUD_RATE);
}

void MainWindow::setSending(bool on)
{
    m_sending = on && m_port.isOpen();
    if (!m_sending)
        m_port.setPeriodicBlocks({});
    else if (ui->fileRadio->isChecked())
        m_port.setPeriodicBlocks(m_fileBlocks, ui->fileSlider->value(), ui->loopCheck->isChecked());
    else
        updateFrame();
    updateUi();
}

void MainWindow::updateFrame()
{
    if (m_sending && !ui->fileRadio->isChecked())
        m_port.setPeriodicBlocks({Xr25::encode(ui->frameWidget->frame())});
}

void MainWindow::send()
{
    const QString text = ui->txEdit->toPlainText();
    QByteArray data;
    if (!ui->hexCheck->isChecked()) {
        data = text.toUtf8();
    } else if (!parseHex(text, data)) {
        ui->statusbar->showMessage(tr("Not valid hex. Use pairs of digits, such as 01 A5 FF"));
        return;
    }
    ui->statusbar->clearMessage();
    m_port.write(data);
}

void MainWindow::receive()
{
    const QByteArray data = m_port.readAll();
    m_rxCount += data.size();
    updateCounters();
    if (ui->modeTabs->currentWidget() != ui->isoTab)
        return; // the text box belongs to the ISO 9141 tab

    const QString text = ui->hexCheck->isChecked() ? QString::fromLatin1(data.toHex(' ').toUpper()) + u' '
                                                   : QString::fromLatin1(data);
    ui->rxEdit->moveCursor(QTextCursor::End);
    ui->rxEdit->insertPlainText(text);
    ui->rxEdit->moveCursor(QTextCursor::End);
}

void MainWindow::updateUi()
{
    const bool open = m_port.isOpen();
    ui->portCombo->setEnabled(!open);
    ui->refreshButton->setEnabled(!open);
    ui->connectButton->setEnabled(open || ui->portCombo->count() > 0);
    ui->connectButton->setText(open ? tr("Disconnect") : tr("Connect"));
    ui->sendButton->setEnabled(open);
    ui->breakCheck->setEnabled(open);
    const bool fromFile = ui->fileRadio->isChecked();
    ui->fileRadio->setEnabled(!m_fileFrames.isEmpty());
    ui->fileSlider->setEnabled(fromFile);
    ui->copyButton->setEnabled(fromFile);
    ui->loopCheck->setEnabled(fromFile);
    ui->frameWidget->setEnabled(!fromFile);
    ui->lengthCombo->setEnabled(!fromFile);
    ui->startButton->setEnabled(open);
    if (!open)
        m_sending = false;
    ui->startButton->setText(m_sending ? tr("Stop") : tr("Start"));
    if (!open) {
        ui->breakCheck->setChecked(false);
        setIndicator(ui->ctsLed, ui->ctsState, "#9a9a9a", QStringLiteral("-"));
        setIndicator(ui->rxdLed, ui->rxdState, "#9a9a9a", QStringLiteral("-"));
    }
}

void MainWindow::updateCounters()
{
    m_counters->setText(tr("TX %1  RX %2 bytes").arg(m_txCount).arg(m_rxCount));
}

void MainWindow::showPins(bool cts, bool rxd)
{
    setLevel(ui->ctsLed, ui->ctsState, cts);
    setLevel(ui->rxdLed, ui->rxdState, rxd);
}
