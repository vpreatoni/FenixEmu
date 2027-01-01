#include "ft232.h"

#include <QElapsedTimer>
#include <QMutex>
#include <QThread>

#include <atomic>
#include <optional>

#ifdef Q_OS_WIN
#include <windows.h>
#include <timeapi.h>
#endif

// Owns the backend while the port is open. The GUI side only leaves requests
// here, under the mutex, and the thread picks them up on its next pass.
class FT232Worker : public QThread
{
    Q_OBJECT

public:
    explicit FT232Worker(std::unique_ptr<FtdiBackend> backend)
        : m_backend(std::move(backend))
    {}

    void stop() { m_stop = true; }

    void send(const QByteArray &data)
    {
        QMutexLocker lock(&m_mutex);
        m_tx += data;
    }

    void setBaudRate(int baud)
    {
        QMutexLocker lock(&m_mutex);
        m_newBaud = baud;
    }

    void setBreak(bool on)
    {
        QMutexLocker lock(&m_mutex);
        m_newBreak = on;
    }

    void setPeriodicBlocks(const QList<QByteArray> &blocks, int first, bool loop)
    {
        QMutexLocker lock(&m_mutex);
        m_blocks = blocks;
        m_blockIndex = first;
        m_loop = loop;
        m_periodicChanged = true;
    }

    void setPeriodicRate(int blocksPerSecond)
    {
        QMutexLocker lock(&m_mutex);
        m_intervalNs = 1000000000LL / blocksPerSecond;
        m_periodicChanged = true;
    }

    void setPeriodicLoop(bool loop)
    {
        QMutexLocker lock(&m_mutex);
        m_loop = loop;
    }

    void seekPeriodic(int index)
    {
        QMutexLocker lock(&m_mutex);
        m_blockIndex = index;
        m_periodicChanged = true;
    }

signals:
    void received(const QByteArray &data);
    void sent(qint64 count);
    void periodicSent(int index);
    void periodicFinished();
    void pins(bool cts, bool rxd);
    void failed(const QString &message);

protected:
    void run() override
    {
#ifdef Q_OS_WIN
        timeBeginPeriod(1); // sleeps of 1 ms instead of up to 16 ms
#endif
        m_clock.start();
        while (!m_stop) {
            if (!step()) {
                emit failed(m_backend->errorString());
                break;
            }
        }
        m_backend->close();
#ifdef Q_OS_WIN
        timeEndPeriod(1);
#endif
    }

private:
    // Small enough that a blocking write never lets the chip's receive buffer
    // fill up, even at 10400 baud with TX looped to RX.
    static constexpr int TX_CHUNK = 64;
    static constexpr int PIN_POLL_MS = 20;
    static constexpr qint64 NS_PER_MS = 1000000;
    // Changed data does not wait for a slow period to end, only for this long
    // after the previous block started. It matters at 1 Hz.
    static constexpr qint64 MAX_CHANGE_DELAY_NS = 100 * NS_PER_MS;
    // No pin polling this close to a periodic block, to keep it on time
    static constexpr qint64 QUIET_NS = 5 * NS_PER_MS;

    // Sends the periodic block if it is due
    bool stepPeriodic()
    {
        QByteArray block;
        int index = 0;
        bool last = false;
        {
            QMutexLocker lock(&m_mutex);
            const qint64 now = m_clock.nsecsElapsed();
            if (std::exchange(m_periodicChanged, false)) {
                const qint64 earliest = m_lastBlock + qMin(m_intervalNs, MAX_CHANGE_DELAY_NS);
                m_nextBlock = qMin(m_nextBlock, qMax(now, earliest));
            }
            if (m_blocks.isEmpty()) {
                m_nextBlock = now; // when it starts again, send at once
                return true;
            }
            if (now < m_nextBlock)
                return true;
            // Counting from the planned time keeps the average rate exact.
            // After a long gap, start again from now.
            const qint64 start = now - m_nextBlock < m_intervalNs ? m_nextBlock : now;
            m_nextBlock = start + m_intervalNs;
            m_lastBlock = now;
            index = qBound(0, m_blockIndex, int(m_blocks.size()) - 1);
            block = m_blocks.at(index);
            m_blockIndex = index + 1;
            if (m_blockIndex == m_blocks.size()) {
                m_blockIndex = 0;
                last = !m_loop;
                if (last)
                    m_blocks.clear();
            }
        }
        for (qsizetype done = 0; done < block.size() && !m_stop;) {
            const int written = m_backend->write(block.constData() + done, int(block.size() - done));
            if (written < 0)
                return false;
            done += written;
        }
        emit sent(block.size());
        emit periodicSent(index);
        if (last)
            emit periodicFinished();
        return true;
    }

    bool nearPeriodicBlock()
    {
        QMutexLocker lock(&m_mutex);
        return !m_blocks.isEmpty() && m_nextBlock - m_clock.nsecsElapsed() < QUIET_NS;
    }

    bool step()
    {
        QByteArray tx;
        std::optional<int> baud;
        std::optional<bool> brk;
        {
            QMutexLocker lock(&m_mutex);
            tx = m_tx.left(TX_CHUNK);
            baud = std::exchange(m_newBaud, std::nullopt);
            brk = std::exchange(m_newBreak, std::nullopt);
        }

        if (baud && !m_backend->setBaudRate(*baud))
            return false;
        if (brk && !m_backend->setBreak(*brk))
            return false;

        if (!stepPeriodic())
            return false;

        if (!tx.isEmpty()) {
            const int written = m_backend->write(tx.constData(), int(tx.size()));
            if (written < 0)
                return false;
            {
                QMutexLocker lock(&m_mutex);
                m_tx.remove(0, written);
            }
            if (written > 0)
                emit sent(written);
        }

        char buffer[4096];
        const int got = m_backend->read(buffer, sizeof(buffer));
        if (got < 0)
            return false;
        if (got > 0)
            emit received(QByteArray(buffer, got));

        if ((!m_pinTimer.isValid() || m_pinTimer.elapsed() >= PIN_POLL_MS) && !nearPeriodicBlock()) {
            m_pinTimer.start();
            bool cts = false;
            bool rxd = false;
            if (!m_backend->readPins(cts, rxd))
                return false;
            const int state = (cts ? 1 : 0) | (rxd ? 2 : 0);
            if (state != m_lastPins) {
                m_lastPins = state;
                emit pins(cts, rxd);
            }
        }
        return true;
    }

    std::unique_ptr<FtdiBackend> m_backend;
    std::atomic_bool m_stop = false;
    QElapsedTimer m_pinTimer;
    int m_lastPins = -1;

    QElapsedTimer m_clock;
    qint64 m_nextBlock = 0;
    qint64 m_lastBlock = -MAX_CHANGE_DELAY_NS;

    QMutex m_mutex; // protects the members below
    QByteArray m_tx;
    std::optional<int> m_newBaud;
    std::optional<bool> m_newBreak;
    QList<QByteArray> m_blocks;
    int m_blockIndex = 0;
    bool m_loop = true;
    qint64 m_intervalNs = 1000000000;
    bool m_periodicChanged = false;
};

FT232::FT232(QObject *parent)
    : QIODevice(parent)
{}

FT232::~FT232()
{
    stopWorker();
}

bool FT232::open(OpenMode mode)
{
    if (isOpen())
        close();

    auto backend = FtdiBackend::create();
    if (!backend->open(m_portId) || !backend->setBaudRate(m_baud)) {
        setErrorString(backend->errorString());
        return false;
    }

    m_rx.clear();
    m_worker = new FT232Worker(std::move(backend));
    m_worker->setPeriodicRate(m_periodicRate);

    // Signals still queued from a port that was closed are ignored
    const int session = ++m_session;
    connect(m_worker, &FT232Worker::received, this, [this, session](const QByteArray &data) {
        if (session != m_session)
            return;
        m_rx += data;
        emit readyRead();
    });
    connect(m_worker, &FT232Worker::sent, this, [this, session](qint64 count) {
        if (session == m_session)
            emit bytesWritten(count);
    });
    connect(m_worker, &FT232Worker::periodicSent, this, [this, session](int index) {
        if (session == m_session)
            emit periodicSent(index);
    });
    connect(m_worker, &FT232Worker::periodicFinished, this, [this, session] {
        if (session == m_session)
            emit periodicFinished();
    });
    connect(m_worker, &FT232Worker::pins, this, [this, session](bool cts, bool rxd) {
        if (session == m_session)
            emit pinsChanged(cts, rxd);
    });
    connect(m_worker, &FT232Worker::failed, this, [this, session](const QString &message) {
        if (session != m_session)
            return;
        close();
        setErrorString(message);
        emit errorOccurred(message);
    });

    QIODevice::open(mode | Unbuffered);
    m_worker->start(QThread::TimeCriticalPriority);
    return true;
}

void FT232::close()
{
    if (!isOpen())
        return;
    stopWorker();
    QIODevice::close();
}

void FT232::stopWorker()
{
    ++m_session;
    if (!m_worker)
        return;
    m_worker->stop();
    m_worker->wait();
    delete m_worker;
    m_worker = nullptr;
}

void FT232::setBaudRate(int baud)
{
    m_baud = baud;
    if (m_worker)
        m_worker->setBaudRate(baud);
}

void FT232::setBreak(bool on)
{
    if (m_worker)
        m_worker->setBreak(on);
}

void FT232::setPeriodicBlocks(const QList<QByteArray> &blocks, int first, bool loop)
{
    if (m_worker)
        m_worker->setPeriodicBlocks(blocks, first, loop);
}

void FT232::setPeriodicRate(int blocksPerSecond)
{
    m_periodicRate = blocksPerSecond;
    if (m_worker)
        m_worker->setPeriodicRate(blocksPerSecond);
}

void FT232::setPeriodicLoop(bool loop)
{
    if (m_worker)
        m_worker->setPeriodicLoop(loop);
}

void FT232::seekPeriodic(int index)
{
    if (m_worker)
        m_worker->seekPeriodic(index);
}

qint64 FT232::bytesAvailable() const
{
    return m_rx.size() + QIODevice::bytesAvailable();
}

qint64 FT232::readData(char *data, qint64 maxSize)
{
    const qint64 count = qMin(maxSize, qint64(m_rx.size()));
    memcpy(data, m_rx.constData(), size_t(count));
    m_rx.remove(0, count);
    return count;
}

qint64 FT232::writeData(const char *data, qint64 size)
{
    if (!m_worker)
        return -1;
    m_worker->send(QByteArray(data, size));
    return size;
}

#include "ft232.moc"
