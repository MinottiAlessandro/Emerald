#pragma once

#include <QFrame>
#include <QList>
#include <QPointer>
#include <QStringList>

class QLineEdit;
class QLabel;
class QListView;
class QTimer;
class SearchResultsModel;
class QHideEvent;
class SearchIndex;

// A Telescope-style centred search overlay: a text field over a live result
// list, floating in the upper-middle of the window. Type to filter, Up/Down to
// move, Enter to open, Esc to dismiss. It reads the shared SearchIndex and asks
// the window to open the chosen note via openRequested().
class SearchPopup : public QFrame {
    Q_OBJECT
public:
    struct BrokenLinkItem {
        QString label;
        QString path;
        int position = 0;
        int length = 0;
    };

    struct HeadingItem {
        QString text;
        int level = 0;
        int position = -1;
    };

    SearchPopup(const SearchIndex *index, QWidget *parent);

    // titlesOnly = a quick "go to note" picker that matches note titles only.
    void showCentered(bool titlesOnly = false);
    // Leave visible note text above the floating full-text search popup.
    void setPreviewViewport(QWidget *viewport);
    void indexChanged();

    // A quick vault switcher: show the given vault folders (full paths) in the
    // caller's order, filter by name, and emit openVaultRequested() for a pick.
    void showVaults(const QStringList &dirs);

    // A template picker: show the given template files (full paths), filter by
    // name as you type, and emit templateRequested() for the chosen one.
    void showTemplates(const QStringList &files);

    // A filterable broken-link report. Activating a row opens and selects the
    // exact [[link]] occurrence in its source note.
    void showBrokenLinks(const QList<BrokenLinkItem> &items);

    // A filterable outline of the current note. Selecting a row asks the
    // editor to reveal that exact heading without adding navigation history.
    void showHeadings(const QList<HeadingItem> &items);

signals:
    void openRequested(const QString &path, const QString &query);
    void searchStarted();
    void previewRequested(const QString &path, int position, int length);
    void previewGeometryChanged();
    void matchAccepted(const QString &path, int position, int length);
    void searchCancelled();
    void openVaultRequested(const QString &path);
    void templateRequested(const QString &path);
    void brokenLinkRequested(const QString &path, int position, int length);
    void headingRequested(int position);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void setModeTitle(const QString &title);
    void updateMatchCounter();
    void refresh(const QString &text);
    void startSearch();
    void selectRow(int row);
    void accept();      // open the highlighted result
    void reposition();  // keep centred over the parent

    const SearchIndex *m_index = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_matchCounter = nullptr;
    QLineEdit *m_input = nullptr;
    QListView *m_results = nullptr;
    SearchResultsModel *m_model = nullptr;
    QTimer *m_searchTimer = nullptr;
    quint64 m_queryGeneration = 0;
    bool m_searchRunning = false;
    int m_pendingRow = -1;
    bool m_pendingAccept = false;
    bool m_titlesOnly = false;
    bool m_searchSessionActive = false;
    bool m_vaultMode = false;     // listing vault folders instead of notes
    bool m_templateMode = false;  // listing template files instead of notes
    bool m_brokenLinkMode = false; // listing broken wiki-link occurrences
    bool m_headingMode = false; // listing headings in the current note
    QStringList m_vaultDirs;      // candidate vault folder paths (full)
    QStringList m_templateFiles;  // candidate template file paths (full)
    QList<BrokenLinkItem> m_brokenLinkItems;
    QList<HeadingItem> m_headingItems;
    QPointer<QWidget> m_previousFocus;
    QPointer<QWidget> m_previewViewport;
};
