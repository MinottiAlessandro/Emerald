#include "SearchPopup.h"

#include "BackgroundTask.h"
#include "core/SearchIndex.h"

#include <QAbstractListModel>

#include <QApplication>
#include <QFileInfo>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QTimer>
#include <QVBoxLayout>
#include <utility>

namespace {
constexpr int kPathRole = Qt::UserRole;
constexpr int kPositionRole = Qt::UserRole + 1;
constexpr int kLengthRole = Qt::UserRole + 2;
constexpr int kWidth = 560;
struct SearchRows {
    QList<SearchIndex::Result> rows;
    SearchIndex::Snippets snippets;
};
} // namespace

// Full-text rows keep offsets and shared strings. The view requests labels
// only for the visible range, even when a short prefix has thousands of hits.
class SearchResultsModel final : public QAbstractListModel {
public:
    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex &parent = {}) const override {
        if (parent.isValid())
            return 0;
        return m_placeholder.isEmpty() ? m_data.rows.size() : 1;
    }

    Qt::ItemFlags flags(const QModelIndex &index) const override {
        return m_placeholder.isEmpty() ? QAbstractListModel::flags(index)
                                       : Qt::NoItemFlags;
    }

    QVariant data(const QModelIndex &index, int role) const override {
        if (!index.isValid() || index.row() >= rowCount())
            return {};
        if (!m_placeholder.isEmpty())
            return role == Qt::DisplayRole ? QVariant(m_placeholder) : QVariant();
        const auto &hit = m_data.rows.at(index.row());
        switch (role) {
        case kPathRole:
        case Qt::ToolTipRole:
            return hit.path;
        case kPositionRole:
            return hit.position;
        case kLengthRole:
            return hit.length;
        case Qt::DisplayRole:
            if (!m_fullText)
                return hit.title;
            return (hit.line > 0
                        ? SearchPopup::tr("%1 · Line %2").arg(hit.title).arg(hit.line)
                        : hit.title) +
                   QLatin1Char('\n') +
                   (hit.position < 0 ? SearchPopup::tr("Note title")
                                     : m_data.snippets.forMatch(hit));
        default:
            return {};
        }
    }

    void replace(SearchRows data = {}, bool fullText = false,
                 const QString &placeholder = {}) {
        beginResetModel();
        m_data = std::move(data);
        m_fullText = fullText;
        m_placeholder = placeholder;
        endResetModel();
    }

    int matches() const { return m_data.rows.size(); }

private:
    SearchRows m_data;
    QString m_placeholder;
    bool m_fullText = false;
};

SearchPopup::SearchPopup(const SearchIndex *index, QWidget *parent)
    : QFrame(parent), m_index(index) {
    setObjectName(QStringLiteral("searchPopup"));
    setFrameShape(QFrame::StyledPanel);

    auto *header = new QWidget(this);
    header->setObjectName(QStringLiteral("searchPopupHeader"));
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(1, 0, 1, 0);
    headerLayout->setSpacing(8);
    m_title = new QLabel(tr("Search vault"), header);
    m_title->setObjectName(QStringLiteral("searchPopupTitle"));
    m_matchCounter = new QLabel(tr("0 / 0"), header);
    m_matchCounter->setObjectName(QStringLiteral("searchMatchCounter"));
    m_matchCounter->hide();
    auto *dismissHint = new QLabel(tr("Esc"), header);
    dismissHint->setObjectName(QStringLiteral("searchPopupDismissHint"));
    headerLayout->addWidget(m_title);
    headerLayout->addStretch();
    headerLayout->addWidget(m_matchCounter);
    headerLayout->addWidget(dismissHint);

    m_input = new QLineEdit(this);
    m_input->setObjectName(QStringLiteral("searchInput"));
    m_input->setFrame(false);
    m_input->setPlaceholderText(tr("Search notes…"));
    m_input->setClearButtonEnabled(true);

    m_model = new SearchResultsModel(this);
    m_results = new QListView(this);
    m_results->setModel(m_model);
    m_results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_results->setObjectName(QStringLiteral("searchResults"));
    m_results->setUniformItemSizes(true);
    m_results->setLayoutMode(QListView::Batched);
    m_results->setBatchSize(200);
    m_results->setFocusPolicy(Qt::NoFocus);

    auto *col = new QVBoxLayout(this);
    col->setContentsMargins(12, 10, 12, 12);
    col->setSpacing(7);
    col->addWidget(header);
    col->addWidget(m_input);
    col->addWidget(m_results);

    m_searchTimer = new QTimer(this);
    m_searchTimer->setSingleShot(true);
    m_searchTimer->setInterval(40);
    connect(m_searchTimer, &QTimer::timeout, this, &SearchPopup::startSearch);
    connect(m_input, &QLineEdit::textChanged, this, &SearchPopup::refresh);
    connect(m_results->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this](const QModelIndex &current) {
        updateMatchCounter();
        if (m_searchSessionActive && current.isValid()) {
            emit previewRequested(current.data(kPathRole).toString(),
                                  current.data(kPositionRole).toInt(),
                                  current.data(kLengthRole).toInt());
            m_input->setFocus();
        }
    });
    connect(m_results, &QListView::clicked, this, &SearchPopup::accept);

    // The input keeps focus while typing, so route its navigation keys to us.
    m_input->installEventFilter(this);
    if (parent)
        parent->installEventFilter(this);
    hide(); // hideEvent needs the timer and model above
}

void SearchPopup::setModeTitle(const QString &title) {
    if (m_title)
        m_title->setText(title);
}

void SearchPopup::setPreviewViewport(QWidget *viewport) {
    m_previewViewport = viewport;
}

void SearchPopup::showCentered(bool titlesOnly) {
    if (isVisible())
        hide();
    if (!isVisible())
        m_previousFocus = QApplication::focusWidget();
    m_vaultMode = false;
    m_templateMode = false;
    m_brokenLinkMode = false;
    m_headingMode = false;
    m_titlesOnly = titlesOnly;
    m_searchSessionActive = !titlesOnly;
    if (m_searchSessionActive)
        emit searchStarted();
    setModeTitle(titlesOnly ? tr("Go to note") : tr("Search vault"));
    m_input->setPlaceholderText(titlesOnly ? tr("Go to note…")
                                           : tr("Search notes…"));
    m_input->clear();
    m_model->replace();
    updateMatchCounter();
    reposition();
    show();
    raise();
    m_input->setFocus();
}

void SearchPopup::showVaults(const QStringList &dirs) {
    if (isVisible())
        hide();
    if (!isVisible())
        m_previousFocus = QApplication::focusWidget();
    m_vaultMode = true;
    m_templateMode = false;
    m_brokenLinkMode = false;
    m_headingMode = false;
    setModeTitle(tr("Switch vault"));
    m_vaultDirs = dirs;
    m_input->setPlaceholderText(tr("Switch vault…"));
    m_input->clear();
    refresh(QString()); // empty filter shows every vault straight away
    reposition();
    show();
    raise();
    m_input->setFocus();
}

void SearchPopup::showTemplates(const QStringList &files) {
    if (isVisible())
        hide();
    if (!isVisible())
        m_previousFocus = QApplication::focusWidget();
    m_vaultMode = false;
    m_templateMode = true;
    m_brokenLinkMode = false;
    m_headingMode = false;
    setModeTitle(tr("Insert template"));
    m_templateFiles = files;
    m_input->setPlaceholderText(tr("Insert template…"));
    m_input->clear();
    refresh(QString()); // empty filter lists every template straight away
    reposition();
    show();
    raise();
    m_input->setFocus();
}

void SearchPopup::showBrokenLinks(const QList<BrokenLinkItem> &items) {
    if (isVisible())
        hide();
    if (!isVisible())
        m_previousFocus = QApplication::focusWidget();
    m_vaultMode = false;
    m_templateMode = false;
    m_brokenLinkMode = true;
    m_headingMode = false;
    setModeTitle(tr("Broken links"));
    m_brokenLinkItems = items;
    m_input->setPlaceholderText(tr("Filter broken links…"));
    m_input->clear();
    refresh(QString());
    reposition();
    show();
    raise();
    m_input->setFocus();
}

void SearchPopup::showHeadings(const QList<HeadingItem> &items) {
    if (isVisible())
        hide();
    if (!isVisible())
        m_previousFocus = QApplication::focusWidget();
    m_vaultMode = false;
    m_templateMode = false;
    m_brokenLinkMode = false;
    m_headingMode = true;
    m_titlesOnly = false;
    setModeTitle(tr("Note index"));
    m_headingItems = items;
    m_input->setPlaceholderText(tr("Filter headings…"));
    m_input->clear();
    refresh(QString());
    reposition();
    show();
    raise();
    m_input->setFocus();
}

void SearchPopup::reposition() {
    QWidget *p = parentWidget();
    if (!p)
        return;
    const int w = qMin(kWidth, p->width() - 40);
    setFixedWidth(w);
    adjustSize();
    int top = qMax(40, p->height() / 8);
    if (m_searchSessionActive && m_previewViewport) {
        // Keep room for a match (including a heading) and its surrounding line
        // above the popup, even in a short window or with a larger editor font.
        top = qMax(top, m_previewViewport->mapTo(p, QPoint()).y() +
                            3 * m_previewViewport->fontMetrics().height() + 12);
    }
    move((p->width() - width()) / 2, top);
    if (m_searchSessionActive && m_results->currentIndex().row() >= 0)
        emit previewGeometryChanged();
}

void SearchPopup::updateMatchCounter() {
    if (!m_matchCounter)
        return;
    const bool showCounter =
        m_headingMode || (!m_titlesOnly && !m_vaultMode &&
                          !m_templateMode && !m_brokenLinkMode);
    m_matchCounter->setVisible(showCounter);
    if (!showCounter)
        return;
    const int total = m_model->matches();
    const int current = total > 0 ? m_results->currentIndex().row() + 1 : 0;
    m_matchCounter->setText(tr("%1 / %2").arg(current).arg(total));
}

void SearchPopup::selectRow(int row) {
    if (m_model->matches() > 0)
        m_results->setCurrentIndex(m_model->index(
            qBound(0, row, m_model->matches() - 1), 0));
}

void SearchPopup::refresh(const QString &text) {
    ++m_queryGeneration;
    m_searchTimer->stop();
    m_pendingRow = -1;
    m_pendingAccept = false;
    const QString needle = text.trimmed();
    SearchRows data;
    QString placeholder;
    if (m_headingMode) {
        for (const HeadingItem &heading : std::as_const(m_headingItems)) {
            if (!heading.text.contains(needle, Qt::CaseInsensitive))
                continue;
            const QString indent(qMax(0, heading.level - 1), QChar(0x2003));
            data.rows.append({{}, indent + heading.text, {}, 0, heading.position});
        }
        if (data.rows.isEmpty())
            placeholder = m_headingItems.isEmpty() ? tr("No headings in this note")
                                                   : tr("No matching headings");
    } else if (m_brokenLinkMode) {
        for (const BrokenLinkItem &entry : std::as_const(m_brokenLinkItems)) {
            if (entry.label.contains(needle, Qt::CaseInsensitive))
                data.rows.append({entry.path, entry.label, {}, 0,
                                  entry.position, entry.length});
        }
        if (data.rows.isEmpty())
            placeholder = m_brokenLinkItems.isEmpty() ? tr("No broken links found")
                                                      : tr("No matching broken links");
    } else if (m_templateMode || m_vaultMode) {
        const auto &paths = m_templateMode ? m_templateFiles : m_vaultDirs;
        for (const QString &path : paths) {
            const QString name = m_templateMode ? QFileInfo(path).completeBaseName()
                                                : QFileInfo(path).fileName();
            if (name.contains(needle, Qt::CaseInsensitive))
                data.rows.append(SearchIndex::Result{path, name, {}});
        }
    } else if (m_index && !needle.isEmpty()) {
        if (m_titlesOnly)
            data.rows = m_index->searchTitles(needle, 30);
        else if (m_searchSessionActive)
            m_searchTimer->start();
    }
    m_model->replace(std::move(data), false, placeholder);
    if (!m_searchSessionActive)
        selectRow(0);
    reposition();
    updateMatchCounter();
}

void SearchPopup::indexChanged() {
    if (m_searchSessionActive && !m_input->text().trimmed().isEmpty())
        refresh(m_input->text());
}

void SearchPopup::startSearch() {
    const QString query = m_input->text().trimmed();
    if (!m_index || m_searchRunning || !m_searchSessionActive || query.isEmpty())
        return;

    // One worker per popup at most. Qt containers share storage until the
    // main thread changes the live index. The worker never touches a widget.
    m_searchRunning = true;
    const quint64 generation = m_queryGeneration;
    runBackgroundTask(this, [index = *m_index, query] {
        SearchRows data;
        data.rows = index.search(query, 0, &data.snippets);
        return data;
    }, [this, generation](SearchRows data) {
        m_searchRunning = false;
        if (generation != m_queryGeneration || !m_searchSessionActive) {
            if (!m_searchTimer->isActive())
                startSearch();
            return;
        }
        m_model->replace(std::move(data), true);
        reposition();
        updateMatchCounter();
        if (m_pendingRow >= 0)
            selectRow(m_pendingRow);
        if (m_pendingAccept)
            accept();
    });
}

void SearchPopup::accept() {
    const QModelIndex item = m_results->currentIndex();
    if (!item.isValid() || !(item.flags() & Qt::ItemIsEnabled))
        return;
    if (m_headingMode) {
        const int position = item.data(kPositionRole).toInt();
        if (position >= 0) {
            emit headingRequested(position);
            hide();
        }
        return;
    }
    const QString path = item.data(kPathRole).toString();
    if (path.isEmpty())
        return;
    if (m_searchSessionActive) {
        m_searchSessionActive = false;
        emit matchAccepted(path, item.data(kPositionRole).toInt(),
                           item.data(kLengthRole).toInt());
    } else if (m_brokenLinkMode)
        emit brokenLinkRequested(path, item.data(kPositionRole).toInt(),
                                 item.data(kLengthRole).toInt());
    else if (m_vaultMode)
        emit openVaultRequested(path);
    else if (m_templateMode)
        emit templateRequested(path);
    else
        // Titles-only quick-open (Ctrl+P) carries no body query, so pass none:
        // the caller would otherwise try to jump to the typed title inside the
        // body, fail, and land at the top — defeating the restored caret. Only
        // a full-text search (Ctrl+Shift+F) jumps to its match.
        emit openRequested(path, m_titlesOnly ? QString() : m_input->text());
    hide();
}

bool SearchPopup::eventFilter(QObject *watched, QEvent *event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        if (isVisible()) {
            reposition();
            QTimer::singleShot(0, this, [this] {
                if (isVisible())
                    reposition();
            });
        }
        return false;
    }
    if (watched == m_input && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        switch (ke->key()) {
        case Qt::Key_Down:
        case Qt::Key_Up: {
            const int step = ke->key() == Qt::Key_Down ? 1 : -1;
            if (m_searchSessionActive && (m_searchTimer->isActive() || m_searchRunning)) {
                // A quick arrow press applies to the new query, never old rows.
                m_pendingRow = qMax(0, m_pendingRow + step);
                m_searchTimer->stop();
                startSearch();
            } else {
                selectRow(m_results->currentIndex().row() + step);
            }
            return true;
        }
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (m_searchSessionActive && m_searchRunning && m_pendingRow >= 0)
                m_pendingAccept = true;
            else
                accept();
            return true;
        case Qt::Key_Escape:
            hide();
            return true;
        default:
            break;
        }
    }
    return QFrame::eventFilter(watched, event);
}

void SearchPopup::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        hide();
        return;
    }
    QFrame::keyPressEvent(event);
}

void SearchPopup::hideEvent(QHideEvent *event) {
    ++m_queryGeneration;
    m_searchTimer->stop();
    if (m_searchSessionActive) {
        m_searchSessionActive = false;
        emit searchCancelled();
    }
    m_model->replace();
    m_headingMode = false;
    m_headingItems.clear();
    m_brokenLinkMode = false;
    m_brokenLinkItems.clear();
    const QPointer<QWidget> previousFocus = m_previousFocus;
    m_previousFocus.clear();
    QTimer::singleShot(0, this, [this, previousFocus] {
        if (!isVisible() && previousFocus && previousFocus->isVisible() &&
            previousFocus->isEnabled())
            previousFocus->setFocus();
    });
    QFrame::hideEvent(event);
}
