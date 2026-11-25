#pragma once

#include <QObject>
#include <QString>

#include <atomic>
#include <functional>

// ejecuta un trabajo largo en otro hilo (se mueve a un QThread)
class Worker : public QObject
{
    Q_OBJECT

public:
    using Job = std::function<void(Worker&)>;

    explicit Worker(Job job);

    // se llaman desde el trabajo
    void report(int percent, const QString& msg);
    bool isCancelled() const { return m_cancel.load(); }

    // se llama desde la ventana (no por señal, el hilo esta ocupado)
    void cancel() { m_cancel.store(true); }

public slots:
    void run();

signals:
    void progress(int percent, const QString& msg);
    void finished();
    void cancelled();
    void failed(const QString& error);

private:
    Job m_job;
    std::atomic<bool> m_cancel{false};
};
