#pragma once
#include <QMutex>
#include <QMutexLocker>
#include <QStringList>

// Thread-safe, shared list of launch targets used by the "app/<index>" image provider.
// The launcher index can be rebuilt in the background while icons are still being requested.
struct AppPaths {
    QMutex mutex;
    QStringList list;
    QString at(int index) {
        QMutexLocker lock(&mutex);
        return list.value(index);
    }
    void set(QStringList next) {
        QMutexLocker lock(&mutex);
        list = std::move(next);
    }
};
