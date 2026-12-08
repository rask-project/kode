#pragma once

#include <QByteArrayView>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include "Formatter.h"

#include <functional>
#include <memory>
#include <optional>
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
    // The syntaxes a formatter found (or the user's) formats.
    Q_PROPERTY(QStringList syntaxes READ syntaxes NOTIFY toolsChanged)
    // The user's own, replacing the table's for their syntax: each {syntax
    // (KSyntaxHighlighting's name), command}. `custom`: the same with each
    // one's `path` found (empty: none).
    Q_PROPERTY(QVariantList customFormatters READ customFormatters WRITE setCustomFormatters NOTIFY
                   customFormattersChanged)
    Q_PROPERTY(QVariantList custom READ custom NOTIFY toolsChanged)
    // The formatters the plugins contribute (their manifests, docs/PLUGINS.md
    // section 6), taken after the user's: each {syntax, command} with `path` found.
    Q_PROPERTY(QVariantList pluginFormatters READ pluginFormatters NOTIFY toolsChanged)
    // By host (as ssh names it), the syntaxes a formatter there formats, once asked.
    Q_PROPERTY(QVariantMap hostSyntaxes READ hostSyntaxes NOTIFY hostToolsChanged)
    // What detectOnHost() found last, on `hostToolsDestination`: `tools`' shape,
    // `install` for that host (its distribution's, by its /etc/os-release).
    Q_PROPERTY(QString hostToolsDestination READ hostToolsDestination NOTIFY hostToolsChanged)
    Q_PROPERTY(QVariantList hostTools READ hostTools NOTIFY hostToolsChanged)
public:
    explicit Formatters(lsp::LanguageServers &servers, QObject *parent = nullptr);
    ~Formatters() override;
    Q_DISABLE_COPY_MOVE(Formatters)

    [[nodiscard]] QVariantList tools() const { return m_tools; }
    [[nodiscard]] QStringList syntaxes() const { return m_syntaxes; }
    [[nodiscard]] QVariantList customFormatters() const { return m_customFormatters; }
    void setCustomFormatters(const QVariantList &formatters);
    [[nodiscard]] QVariantList custom() const { return m_customFound; }
    // The plugins' contributed formatters (PluginHost pushes them as the manifests change).
    void setPluginFormatters(const QVariantList &formatters);
    [[nodiscard]] QVariantList pluginFormatters() const { return m_pluginFound; }
    [[nodiscard]] QVariantMap hostSyntaxes() const { return m_hostSyntaxes; }
    [[nodiscard]] QString hostToolsDestination() const { return m_hostToolsDestination; }
    [[nodiscard]] QVariantList hostTools() const { return m_hostTools; }
    // The host of a document's URL (empty: this Mac).
    Q_INVOKABLE [[nodiscard]] static QString hostOf(const QUrl &url);
    // Looks for the table's formatters (and the user's programs) on `destination`.
    Q_INVOKABLE void detectOnHost(const QString &destination);
    // hostTools' `install` of row `index`, to paste in the host's terminal.
    Q_INVOKABLE void copyHostInstallCommand(qint32 index) const;
    // Looks for the formatters again (one installed since).
    Q_INVOKABLE void detect();
    // Puts the `index`th formatter's install command on the clipboard.
    Q_INVOKABLE static void copyInstallCommand(qint32 index);
    // Formats `document`'s characters [start, end) (the lines they touch, if
    // its formatter takes a range; else all), or all of it when start ==
    // end: by the user's command for its syntax, else the table's formatter,
    // else its language server; false when nothing can. formatted() or
    // formatFailed() follow.
    Q_INVOKABLE bool format(kode::Document *document, qint64 start, qint64 end);
    // The same for the lines edited since it was opened or saved (all of it
    // where the formatter takes no range); false when none were.
    Q_INVOKABLE bool formatEdited(kode::Document *document);
    // The lines a linter's fixes changed, as clang-tidy -fix formats them: by
    // the table's formatter only, with its configuration in the project (not
    // the user's command, which takes the whole text, nor the server's);
    // false when none runs.
    bool formatFixed(Document &document, const QList<TextDocument::Lines> &ranges);
    // Preferences.formatOnSave's values.
    enum FormatOnSave : qint8 {
        Off,
        EditedLines,
        WholeDocument
    };
    Q_ENUM(FormatOnSave)
    // Formats `document` as `mode` says before it is saved: savable() once
    // done, or after 2 s (the formatter stopped); false: nothing to format,
    // save it now.
    Q_INVOKABLE bool prepareSave(kode::Document *document, qint32 mode);

signals:
    void toolsChanged();
    void customFormattersChanged();
    void hostToolsChanged();
    void formatted(kode::Document *document);
    // `message` says which formatter and why.
    void formatFailed(kode::Document *document, const QString &message);
    // prepareSave()'s formatting is over.
    void savable(kode::Document *document);

private:
    // A command to run, and the name its errors are told with.
    struct Run {
        QString name;
        Command command;
    };

    // The search path, then Xcode's toolchain.
    [[nodiscard]] QStringList folders() const;
    [[nodiscard]] Run runIn(const Document &document, QString name, QString program, QStringList arguments) const;
    [[nodiscard]] std::optional<Run> custom(Document &document) const;
    // `ranges`: the lines to format, sorted (none: all of it).
    bool formatLines(Document &document, const QList<TextDocument::Lines> &ranges);
    [[nodiscard]] std::optional<Run> fromTable(Document &document, const QList<TextDocument::Lines> &ranges) const;
    void startRun(Document &document, Run run);
    bool byServer(Document &document, const QList<TextDocument::Lines> &ranges);
    void readyToSave(Document *document);
    // A host's document: by the formatters found there (asked for first), else its server.
    bool formatOnHost(Document &document, const QList<TextDocument::Lines> &ranges);
    bool continueOnHost(Document &document, const QList<TextDocument::Lines> &ranges);
    // Its configuration files there that exist (`existing`), then the text of those whose text tells.
    void readHostConfigs(
        Document &document,
        const QString &destination,
        const QList<TextDocument::Lines> &ranges,
        const QString &file,
        const QString &folder,
        const QSet<QString> &existing
    );
    void readNext(
        Document &document,
        const QString &destination,
        const QList<TextDocument::Lines> &ranges,
        const QString &file,
        const QString &folder,
        const QSet<QString> &existing,
        QStringList toRead,
        QHash<QString, QByteArray> texts
    );
    // A document's file on a host.
    struct HostFile {
        QString destination;
        QString file;
    };
    [[nodiscard]] static Run hostRun(const HostFile &where, QString name, QString program, QStringList arguments);
    // The user's command for `syntax`, split; none when not set.
    [[nodiscard]] std::optional<QStringList> customLine(const QString &syntax) const;
    // Asks `destination` (process/which, its /etc/os-release), then runs `then`.
    void detectHost(const QString &destination, std::function<void()> then);
    void readOsRelease(const QString &destination, const QJsonObject &found);
    void hostToolsFound(const QString &destination, const QJsonObject &found, QByteArrayView osRelease);
    void finish(Document *document, const QString &name, const QString &error);
    // Nothing formats `document` on its host: an error, unless it is being saved.
    void nothingOnHost(Document &document);
    void remove(const Formatter *formatter);

    std::vector<std::unique_ptr<Formatter>> m_running;
    // The path of each formatter found, by name.
    QHash<QString, QString> m_found;
    // By host: each formatter found there, by name; and what waits for it to be asked.
    QHash<QString, QHash<QString, QString>> m_hostFound;
    QHash<QString, QList<std::function<void()>>> m_hostWaiting;
    QVariantMap m_hostSyntaxes;
    QVariantList m_hostTools;
    QString m_hostToolsDestination;
    // The documents prepareSave() formats, each with its ticket.
    QHash<const Document *, quint64> m_saving;
    // The documents a server formats, each with its run's number (none: given up on).
    QHash<const Document *, quint64> m_serverRuns;
    QVariantList m_tools;
    QVariantList m_customFormatters;
    QVariantList m_customFound;
    QVariantList m_pluginFormatters;
    QVariantList m_pluginFound;
    QStringList m_syntaxes;
    lsp::LanguageServers *m_servers{nullptr};
    quint64 m_lastSave{0U};
    quint64 m_lastServerRun{0U};
};

} // namespace format
} // namespace kode
