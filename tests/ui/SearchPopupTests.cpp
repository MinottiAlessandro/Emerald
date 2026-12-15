#include "core/SearchIndex.h"
#include "core/Perf.h"
#include <QElapsedTimer>
#include <QThread>
#include "ui/SearchPopup.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QTextStream>

Q_LOGGING_CATEGORY(emeraldPerf, "emerald.perf.tests")

namespace {
int failures = 0;

template <typename Predicate>
bool waitUntil(Predicate ready) {
    QElapsedTimer timer;
    timer.start();
    while (!ready() && timer.elapsed() < 3000) {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    return ready();
}

void check(bool condition, const QString &message) {
    if (condition)
        return;
    QTextStream(stderr) << "FAIL: " << message << '\n';
    ++failures;
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QWidget parent;
    parent.resize(900, 700);
    parent.show();

    SearchIndex index;
    index.updateNote("/vault/One.md", "One", QString(10, ' ') + "needle" +
                     QString(24, ' ') + "needle");
    index.updateNote("/vault/Three.md", "Three", "needlepoint");
    SearchPopup popup(&index, &parent);
    const QList<SearchPopup::BrokenLinkItem> items{
        {QStringLiteral("[[Missing]] — Missing note\nFrom Source.md · Line 2"),
         QStringLiteral("/vault/Source.md"), 10, 11},
        {QStringLiteral("[[Blank]] — Empty note\nFrom Other.md · Line 8"),
         QStringLiteral("/vault/Other.md"), 42, 9}};
    popup.showBrokenLinks(items);
    QApplication::processEvents();

    auto *input = popup.findChild<QLineEdit *>(QStringLiteral("searchInput"));
    auto *title =
        popup.findChild<QLabel *>(QStringLiteral("searchPopupTitle"));
    auto *counter =
        popup.findChild<QLabel *>(QStringLiteral("searchMatchCounter"));
    auto *results =
        popup.findChild<QListView *>(QStringLiteral("searchResults"));
    check(popup.isVisible(), QStringLiteral("broken-link popup is visible"));
    check(input && results && title && counter,
          QStringLiteral("popup exposes its compact command-palette controls"));
    check(title && title->text() == QStringLiteral("Broken links"),
          QStringLiteral("popup identifies the active command mode"));
    if (input && results) {
        check(results->model()->rowCount() == 2,
              QStringLiteral("all broken links are initially listed"));
        input->setText(QStringLiteral("empty"));
        QApplication::processEvents();
        check(results->model()->rowCount() == 1 &&
                  results->model()->index(0, 0).data().toString().contains(QStringLiteral("Blank")),
              QStringLiteral("broken links filter by their displayed details"));

        QString openedPath;
        int openedPosition = -1;
        int openedLength = -1;
        QObject::connect(
            &popup, &SearchPopup::brokenLinkRequested,
            [&](const QString &path, int position, int length) {
                openedPath = path;
                openedPosition = position;
                openedLength = length;
            });
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(input, &enter);
        check(openedPath == QStringLiteral("/vault/Other.md") &&
                  openedPosition == 42 && openedLength == 9,
              QStringLiteral("Enter emits the exact source occurrence"));
        check(!popup.isVisible(),
              QStringLiteral("accepting a broken link dismisses the popup"));

        popup.showCentered(false);
        int previews = 0;
        int accepted = 0;
        int cancelled = 0;
        int previewPosition = -1;
        QObject::connect(&popup, &SearchPopup::previewRequested,
                         [&](const QString &, int position, int) {
                             ++previews;
                             previewPosition = position;
                         });
        QObject::connect(&popup, &SearchPopup::matchAccepted,
                         [&](const QString &, int, int) { ++accepted; });
        QObject::connect(&popup, &SearchPopup::searchCancelled,
                         [&] { ++cancelled; });
        input->setText(QStringLiteral("needle"));
        check(waitUntil([&] { return results->model()->rowCount() == 3; }) && counter && counter->isVisible() &&
                  counter->text() == QStringLiteral("0 / 3") &&
                  results->currentIndex().row() == -1 && previews == 0,
              QStringLiteral(
                  "vault search starts with no selected result or preview"));
        QApplication::sendEvent(input, &enter);
        check(popup.isVisible() && accepted == 0,
              QStringLiteral("Enter without a selection does not open a note"));
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QApplication::sendEvent(input, &down);
        check(counter->text() == QStringLiteral("1 / 3") && previews == 1 &&
                  previewPosition == 10 && input->hasFocus(),
              QStringLiteral(
                  "the first arrow selects and previews the first occurrence"));
        QApplication::sendEvent(input, &down);
        check(counter && counter->text() == QStringLiteral("2 / 3"),
              QStringLiteral("vault search counter follows result navigation"));
        check(previewPosition == 40 && previews == 2,
              QStringLiteral(
                  "a second occurrence in the same note has its own preview"));
        input->setText(QStringLiteral("changed"));
        check(results->currentIndex().row() == -1 && previews == 2,
              QStringLiteral(
                  "query changes clear selection without previewing a result"));
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(input, &escape);
        check(cancelled == 1 && accepted == 0,
              QStringLiteral("Escape cancels the preview session"));
        popup.showCentered(false);
        input->setText(QStringLiteral("needle"));
        QApplication::sendEvent(input, &down);
        QApplication::sendEvent(input, &enter);
        check(waitUntil([&] { return accepted == 1; }) && cancelled == 1 && !popup.isVisible(),
              QStringLiteral("Enter commits without also cancelling"));

        // Launch a worker, change the query before it can publish, then
        // choose from the replacement. Neither focus nor a stale arrow
        // should follow the old query.
        popup.showCentered(false);
        input->setText("needle");
        QApplication::sendEvent(input, &down);
        input->setText("needlepoint");
        check(waitUntil([&] { return results->model()->rowCount() == 1; }) &&
                  results->model()->index(0, 0).data().toString().contains("Three") &&
                  results->currentIndex().row() == -1,
              QStringLiteral("stale worker and keyboard selection are discarded"));
        input->setText("needle");
        QApplication::sendEvent(input, &down);
        QApplication::sendEvent(input, &escape);
        popup.showCentered(true);
        input->setText("Three");
        QApplication::processEvents();
        check(title && title->text() == QStringLiteral("Go to note") &&
                  results->model()->rowCount() == 1 &&
                  results->model()->index(0, 0).data().toString() == "Three",
              QStringLiteral("quick-open updates the command-palette title"));

        int selectedHeading = -1;
        QObject::connect(&popup, &SearchPopup::headingRequested,
                         [&](int position) { selectedHeading = position; });
        popup.showHeadings({{QStringLiteral("Introduction"), 1, 4},
                            {QStringLiteral("Details"), 3, 42},
                            {QStringLiteral("Details"), 2, 84}});
        QApplication::processEvents();
        check(title && title->text() == QStringLiteral("Note index") &&
                  results->model()->rowCount() == 3 && counter && counter->isVisible() &&
                  counter->text() == QStringLiteral("1 / 3") &&
                  results->model()->index(1, 0).data().toString().startsWith(QChar(0x2003)),
              QStringLiteral("note index lists and indents every heading"));
        input->setText(QStringLiteral("details"));
        QApplication::processEvents();
        check(results->model()->rowCount() == 2 &&
                  counter->text() == QStringLiteral("1 / 2"),
              QStringLiteral("note index filters duplicate heading rows"));
        QApplication::sendEvent(input, &down);
        QApplication::sendEvent(input, &enter);
        check(selectedHeading == 84 && !popup.isVisible(),
              QStringLiteral("note index emits the selected exact heading"));

        popup.showBrokenLinks({});
        QApplication::processEvents();
        check(results->model()->rowCount() == 1 &&
                  results->model()->index(0, 0).data().toString() ==
                      QStringLiteral("No broken links found") &&
                  results->model()->index(0, 0).flags() == Qt::NoItemFlags,
              QStringLiteral("an issue-free vault shows a non-actionable state"));
    }

    if (failures == 0)
        QTextStream(stdout) << "All search popup tests passed.\n";
    return failures == 0 ? 0 : 1;
}
