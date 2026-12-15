#pragma once

#include <QFutureWatcher>
#include <QPromise>
#include <QThreadPool>
#include <memory>
#include <type_traits>
#include <utility>

// Work receives only value snapshots. Destroying the receiver disconnects
// completion and releases the pending result, even if the worker is still busy.
template <typename Work, typename Finished>
void runBackgroundTask(QObject *receiver, Work work, Finished finished) {
    using Result = std::invoke_result_t<Work>;
    auto *watcher = new QFutureWatcher<Result>(receiver);
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, receiver,
                     [watcher, finished = std::move(finished)] {
                         watcher->deleteLater();
                         finished(watcher->future().takeResult());
                     });
    auto promise = std::make_shared<QPromise<Result>>();
    promise->start();
    watcher->setFuture(promise->future());
    QThreadPool::globalInstance()->start([promise, work = std::move(work)] {
        promise->addResult(work());
        promise->finish();
    });
}
