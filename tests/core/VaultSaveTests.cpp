#include "core/Perf.h"
#include "core/StandaloneFile.h"
#include "core/Vault.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>

#ifdef Q_OS_LINUX
#include <csignal>
#include <sys/resource.h>
#endif

Q_LOGGING_CATEGORY(emeraldPerf, "emerald.perf.tests")

namespace {
int failures = 0;

void check(bool condition, const char *description) {
    if (!condition) {
        QTextStream(stderr) << "FAIL: " << description << '\n';
        ++failures;
    }
}

#ifdef Q_OS_LINUX
void testInterruptedWrites(Vault &vault, const QString &path) {
    // Limit only this test process, without filling a filesystem. Exercise
    // both a buffered write that fails on flush and a larger short write.
    struct rlimit original;
    if (getrlimit(RLIMIT_FSIZE, &original) != 0 || original.rlim_cur < 4) {
        check(false, "file size limit available");
        return;
    }
    const auto previous = std::signal(SIGXFSZ, SIG_IGN);
    struct rlimit small = original;
    small.rlim_cur = 4;
    if (setrlimit(RLIMIT_FSIZE, &small) != 0) {
        std::signal(SIGXFSZ, previous);
        check(false, "file size limit applied");
        return;
    }
    QString error;
    const bool buffered = vault.write(path, QString(12, 'x'), &error);
    const bool large = vault.write(path, QString(65536, 'y'));
    StandaloneFile::Document document;
    document.path = path;
    QString standaloneError;
    const bool standalone =
        StandaloneFile::save(document, QString(12, 'z'), &standaloneError);
    const Note draft = vault.createNoteIn(vault.root(), "Draft", "Full draft");
    const int restored = setrlimit(RLIMIT_FSIZE, &original);
    std::signal(SIGXFSZ, previous);

    check(restored == 0, "file size limit restored");
    check(!buffered && !error.isEmpty(), "buffered vault write reports failure");
    check(!large, "large short write reports failure");
    check(!standalone && !standaloneError.isEmpty(),
          "buffered standalone write reports failure");
    check(vault.read(path) == "Original body", "failed saves preserve all old bytes");
    check(draft.path.isEmpty() && !QFile::exists(vault.root() + "/Draft.md"),
          "failed creation publishes no empty or partial note");
    check(QDir(vault.root()).entryList(QDir::Files | QDir::Hidden).size() == 1,
          "failed writes leave no temporary files");
}
#endif
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir root;
    if (!root.isValid())
        return 2;
    Vault vault(root.path());
    const QString path = root.filePath("Home.md");
    QString error;
    check(vault.read(path, &error).isEmpty() && !error.isEmpty(),
          "a missing file is a read error");
    check(vault.createNoteIn(root.path(), "Home", "Original body").path == path,
          "create a populated note in one operation");
    check(vault.createNoteIn(root.path(), "Home", "Replacement", &error)
                  .path.isEmpty() && !error.isEmpty() &&
              vault.read(path) == "Original body",
          "a stale vault listing cannot overwrite an existing note");
    check(vault.createNote("Home").path.isEmpty() && vault.read(path) == "Original body",
          "link creation with a stale listing preserves existing files");
#ifdef Q_OS_LINUX
    testInterruptedWrites(vault, path);
#endif
    check(vault.write(path, QString()) && vault.read(path, &error).isEmpty() &&
              error.isEmpty(),
          "a successful empty read is distinct from a failed read");
    const QString updated = QStringLiteral("Caffè\n第二行\n");
    QFile file(path);
    check(vault.write(path, updated) && file.open(QIODevice::ReadOnly) &&
              file.readAll() == updated.toUtf8(),
          "retry commits the full UTF-8 note with LF endings");
    file.close();
    for (const auto *tail : {"c3", "e282", "f09f98", "ff"}) {
        const auto bytes = "Text" + QByteArray::fromHex(tail);
        check(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(),
              "write incomplete UTF-8 fixture");
        file.close();
        StandaloneFile::Document previous;
        previous.content = "unchanged";
        check(!StandaloneFile::load(path, &previous, &error) &&
                  !error.isEmpty() && previous.content == "unchanged",
              "invalid UTF-8 leaves standalone contents intact");
        check(vault.read(path, &error).isEmpty() && !error.isEmpty(),
              "invalid UTF-8 is a vault read error");
    }
    const QByteArray complete = QByteArray::fromHex("efbbbfc3a90d0af09f9880");
    check(file.open(QIODevice::WriteOnly) && file.write(complete) == complete.size(),
          "write complete UTF-8 fixture");
    file.close();
    StandaloneFile::Document decoded;
    check(StandaloneFile::load(path, &decoded, &error) && error.isEmpty() &&
              StandaloneFile::serialize(decoded, decoded.content) == complete &&
              vault.read(path, &error) == decoded.content && error.isEmpty(),
          "complete UTF-8, BOM and CRLF round-trip");
    return failures == 0 ? 0 : 1;
}
