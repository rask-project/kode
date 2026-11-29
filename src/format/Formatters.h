#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>
#include <vector>

namespace kode
{

class Document;

namespace lsp
{
class LanguageServers;
} // namespace lsp

namespace format
{

class Formatter;

// Each language's formatter (clang-format, ruff, prettier…), run on the
// document's text: a table of commands by syntax, found on the language
// servers' search path. Where a language has two, the one whose
// configuration file is nearest the document wins.
class Formatters : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by OpenDocuments")
    // Each formatter of the table: {name, languages, path (empty: not
    // found), install (a command; empty: `note` says how)}.
    Q_PROPERTY(QVariantList tools READ tools NOTIFY toolsChanged)
    // The syntaxes a formatter found formats.
    Q_PROPERTY(QStringList syntaxes READ syntaxes NOTIFY toolsChanged)
public:
    explicit Formatters(const lsp::LanguageServers &servers, QObject *parent = nullptr);
    ~Formatters() override;
    Q_DISABLE_COPY_MOVE(Formatters)

    [[nodiscard]] QVariantList tools() const { return m_tools; }
    [[nodiscard]] QStringList syntaxes() const { return m_syntaxes; }
    // Looks for the formatters again (one installed since).
    Q_INVOKABLE void detect();
    // Puts the `index`th formatter's install command on the clipboard.
    Q_INVOKABLE static void copyInstallCommand(qint32 index);
    // Formats `document`'s characters [start, end) (the lines they touch, if
    // its formatter takes a range; else all), or all of it when start ==
    // end; false when nothing can (no formatter, a document on a host, one
    // still loading). formatted() or formatFailed() follow.
    Q_INVOKABLE bool format(kode::Document *document, qint64 start, qint64 end);

signals:
    void toolsChanged();
    void formatted(kode::Document *document);
    // `message` says which formatter and why.
    void formatFailed(kode::Document *document, const QString &message);

private:
    void remove(const Formatter *formatter);

    std::vector<std::unique_ptr<Formatter>> m_running;
    // The path of each formatter found, by name.
    QHash<QString, QString> m_found;
    QVariantList m_tools;
    QStringList m_syntaxes;
    const lsp::LanguageServers *m_servers{nullptr};
};

} // namespace format
} // namespace kode
