#include "ui/Worker.h"

#include "core/Tile.h"

#include <exception>

Worker::Worker(Job job) : m_job(std::move(job)) {}

void Worker::report(int percent, const QString& msg)
{
    emit progress(percent, msg);
}

void Worker::run()
{
    try {
        m_job(*this);
        if (m_cancel.load())
            emit cancelled();
        else
            emit finished();
    } catch (const Cancelled&) {
        emit cancelled();
    } catch (const std::exception& e) {
        emit failed(QString::fromUtf8(e.what()));
    } catch (...) {
        emit failed(tr("Error desconocido"));
    }
}
