#include "core/VaultSettings.h"
#include "ui/MainWindow.h"
#include "ui/MarkdownEditor.h"
#include "ui/SearchPopup.h"

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QTreeView>
#include <algorithm>

namespace {
template <typename Ready>
bool waitFor(Ready ready) {
    QElapsedTimer timer;
    timer.start();
    while (!ready() && timer.elapsed() < 60000) {
        QApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    return ready();
}

class FirstPaint : public QObject {
public:
    explicit FirstPaint(QListView *view) : view(view) {
        view->viewport()->installEventFilter(this);
        timer.start();
    }
    double ms = -1;

private:
    bool eventFilter(QObject *, QEvent *event) override {
        if (ms < 0 && event->type() == QEvent::Paint && view->model()->rowCount())
            ms = timer.nsecsElapsed() / 1e6;
        return false;
    }
    QListView *view;
    QElapsedTimer timer;
};

double typingMedian(MarkdownEditor &editor, QTextCursor::MoveOperation where) {
    editor.moveCursor(where);
    QApplication::processEvents();
    QList<double> samples;
    for (int i = 0; i < 15; ++i) {
        QElapsedTimer timer;
        timer.start();
        editor.insertPlainText("a");
        QApplication::processEvents();
        QApplication::processEvents();
        samples.append(timer.nsecsElapsed() / 1e6);
    }
    std::sort(samples.begin(), samples.end());
    return samples.at(samples.size() / 2);
}
} // namespace

// Run in a separate invocation of the UI test binary, with the same temporary
// settings and application data directories as the regression suite.
int benchmarkWindow(int notes) {
    QTemporaryDir root;
    if (!root.isValid() || notes < 1)
        return 2;
    const QByteArray body = QByteArrayLiteral(
        "All the notes include a few details about the week and our general "
        "schedule for today with another change to test.\n").repeated(10);
    for (int i = 0; i < notes; ++i) {
        QFile note(root.filePath(QString("Note%1.md").arg(i)));
        if (!note.open(QIODevice::WriteOnly) || note.write(body) != body.size() ||
            (i == notes - 1 && note.write("sentinel") != 8))
            return 3;
    }
    QSettings().setValue("lastVault", root.path());
    VaultSettings::setValue(root.path(), "lastNote", "Note0.md");
    QTextStream out(stdout);
    QElapsedTimer timer;
    timer.start();
    MainWindow window;
    window.resize(1100, 820);
    window.show();
    auto *popup = window.findChild<SearchPopup *>();
    auto *input = window.findChild<QLineEdit *>("searchInput");
    auto *results = window.findChild<QListView *>("searchResults");
    auto *tree = window.findChild<QTreeView *>("noteTree");
    auto *editor = window.findChild<MarkdownEditor *>("editor");
    auto *search = window.findChild<QAction *>("searchVaultAction");
    auto *save = window.findChild<QAction *>("saveAction");
    if (!popup || !input || !results || !tree || !editor || !search || !save)
        return 4;
    search->trigger();
    input->setText("sentinel");
    if (!waitFor([&] { return results->model()->rowCount() == 1; }))
        return 5;
    out << "notes=" << notes << " startup_to_result_ms=" << timer.elapsed() << '\n';
    for (const QString &query : {QStringLiteral("a"), QStringLiteral("about")}) {
        FirstPaint paint(results);
        input->setText(query);
        if (!waitFor([&] { return paint.ms >= 0; }))
            return 6;
        timer.restart();
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QApplication::sendEvent(input, &down);
        QApplication::processEvents();
        out << "query=" << query << " matches=" << results->model()->rowCount()
            << " first_paint_ms=" << paint.ms
            << " preview_ms=" << timer.nsecsElapsed() / 1e6 << '\n';
        if (results->currentIndex().row() != 0)
            return 7;
    }
    popup->hide();
    int resets = 0;
    QObject::connect(tree->model(), &QAbstractItemModel::modelReset, &window,
                     [&] { ++resets; });
    for (int i = 0; i < 4; ++i) {
        editor->insertPlainText("a");
        save->trigger();
        if (editor->sourceDocument()->isModified())
            return 8;
        timer.restart();
        waitFor([&] { return timer.elapsed() >= 750; });
    }
    out << "saves=4 sidebar_resets=" << resets << '\n';
    window.close();
    MarkdownEditor typing;
    typing.resize(920, 710);
    typing.show();
    typing.setPlainText(QStringLiteral("This is a simple line of ordinary text for "
                                       "the testing of editing in large notes.\n")
                            .repeated(10000));
    out << "typing_start_ms=" << typingMedian(typing, QTextCursor::Start)
        << " typing_end_ms=" << typingMedian(typing, QTextCursor::End) << '\n';
    return 0;
}
