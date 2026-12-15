#pragma once

#include <QByteArrayView>
#include <QStringConverter>
#include <utility>

namespace MarkdownText {

// Each read is a complete file. A streaming decoder would hold a truncated
// final character for a next chunk that will never arrive.
inline bool decode(QByteArrayView bytes, QString &text, QString *error) {
    QStringDecoder decoder(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
    QString decoded = decoder.decode(bytes);
    if (decoder.hasError()) {
        if (error)
            *error = QStringLiteral("The file is not valid UTF-8 and was left unchanged");
        return false;
    }
    decoded.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    decoded.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    text = std::move(decoded);
    return true;
}

} // namespace MarkdownText
