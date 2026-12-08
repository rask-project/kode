#pragma once

#include <QAbstractItemModel>
#include <QColor>
#include <QFutureWatcher>
#include <QList>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include "OpenDocuments.h"

#include <memory>

namespace kode
{

// Find in Files, as Xcode's Find navigator: a folder's files searched line by
// line on a worker (the folders FileSearch leaves out aside, binary files and
// files over 8 MB too; an open document's text as it is, unsaved edits
// included), results arriving as they are found, by file. Replace All makes
// each file's replacements in one undo step where it is open, else on disk,
// only in files still as they were searched. A host's folder (ssh://) is
// listed there (search/files), its files read through its agent and searched
// here, the same way (ProjectSearchHost.cpp). Also a list of places
// (showLocations(): a language server's references), each with its line.
class ProjectSearch : public QAbstractItemModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl folder READ folder WRITE setFolder NOTIFY folderChanged)
    // Where open documents' texts come from: OpenDocuments.
    Q_PROPERTY(kode::OpenDocuments *documents READ documents WRITE setDocuments NOTIFY documentsChanged)
    Q_PROPERTY(QString pattern READ pattern WRITE setPattern NOTIFY queryChanged)
    Q_PROPERTY(bool caseSensitive READ caseSensitive WRITE setCaseSensitive NOTIFY queryChanged)
    Q_PROPERTY(bool wholeWords READ wholeWords WRITE setWholeWords NOTIFY queryChanged)
    Q_PROPERTY(bool regularExpression READ regularExpression WRITE setRegularExpression NOTIFY queryChanged)
    // File name patterns, comma separated ("*.cpp, *.h"); empty: every file.
    Q_PROPERTY(QString includes READ includes WRITE setIncludes NOTIFY queryChanged)
    Q_PROPERTY(QString excludes READ excludes WRITE setExcludes NOTIFY queryChanged)
    // An invalid expression's message.
    Q_PROPERTY(QString error READ error NOTIFY queryChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)
    Q_PROPERTY(qint32 matchCount READ matchCount NOTIFY resultsChanged)
    Q_PROPERTY(qint32 fileCount READ fileCount NOTIFY resultsChanged)
    // Stopped at the most matches kept.
    Q_PROPERTY(bool capped READ capped NOTIFY resultsChanged)
    // What the results are: empty for a search, "References to name" for places.
    Q_PROPERTY(QString title READ title NOTIFY resultsChanged)
    // Places (references) can't be replaced.
    Q_PROPERTY(bool replaceable READ replaceable NOTIFY resultsChanged)
    // Behind a match in its line (`markedText`).
    Q_PROPERTY(QColor markColor READ markColor WRITE setMarkColor NOTIFY markColorChanged)
public:
    enum Role : quint16 {
        IsFileRole = Qt::UserRole + 1,
        // A file's name; a match's line as rich text, the match marked.
        FileNameRole,
        MarkedTextRole,
        // A file's folder relative to the searched one ("~" for home).
        PathRole,
        FileUrlRole,
        // 0-based.
        LineRole,
        ColumnRole,
        // A file's matches.
        CountRole,
        IconSourceRole,
    };

    // A match: its line's text, cut around it when long.
    struct Match {
        QString preview;
        qsizetype line{0};
        qsizetype column{0};
        qsizetype length{0};
        // Where the match starts in `preview`.
        qsizetype previewColumn{0};
    };
    struct FileResult {
        // A file here; on a host, its path there.
        QString path;
        QList<Match> matches;
        // The text searched (qHash of its UTF-8): replaced only while it is the same.
        size_t hash{0};
    };

    static constexpr qsizetype mostMatches{20000};

    explicit ProjectSearch(QObject *parent = nullptr);
    ~ProjectSearch() override;

    [[nodiscard]] QModelIndex index(qint32 row, qint32 column, const QModelIndex &parent = {}) const override;
    [[nodiscard]] QModelIndex parent(const QModelIndex &child) const override;
    [[nodiscard]] qint32 rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] qint32 columnCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, qint32 role) const override;
    [[nodiscard]] QHash<qint32, QByteArray> roleNames() const override;

    [[nodiscard]] OpenDocuments *documents() const { return m_documents; }
    void setDocuments(OpenDocuments *documents);
    [[nodiscard]] QUrl folder() const { return m_folder; }
    void setFolder(const QUrl &folder);
    [[nodiscard]] QString pattern() const { return m_pattern; }
    void setPattern(const QString &pattern);
    [[nodiscard]] bool caseSensitive() const noexcept { return (m_flags & CaseSensitive) != 0U; }
    void setCaseSensitive(bool on);
    [[nodiscard]] bool wholeWords() const noexcept { return (m_flags & WholeWords) != 0U; }
    void setWholeWords(bool on);
    [[nodiscard]] bool regularExpression() const noexcept { return (m_flags & RegularExpression) != 0U; }
    void setRegularExpression(bool on);
    [[nodiscard]] QString includes() const { return m_includes; }
    void setIncludes(const QString &includes);
    [[nodiscard]] QString excludes() const { return m_excludes; }
    void setExcludes(const QString &excludes);
    [[nodiscard]] QString error() const;
    [[nodiscard]] bool searching() const noexcept { return (m_flags & Searching) != 0U; }
    [[nodiscard]] qint32 matchCount() const noexcept { return static_cast<qint32>(m_matchCount); }
    [[nodiscard]] qint32 fileCount() const noexcept { return static_cast<qint32>(m_results.size()); }
    [[nodiscard]] bool capped() const noexcept { return (m_flags & Capped) != 0U; }
    [[nodiscard]] QString title() const { return m_title; }
    [[nodiscard]] bool replaceable() const { return m_title.isEmpty(); }
    [[nodiscard]] QColor markColor() const { return m_markColor; }
    void setMarkColor(const QColor &color);
    [[nodiscard]] const QList<FileResult> &results() const noexcept { return m_results; }

    // Searches the folder for the pattern, dropping the results before.
    Q_INVOKABLE void search();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clear();
    // Drops a file's row or a match's from the results (Replace All skips it).
    Q_INVOKABLE void dismiss(const QModelIndex &index);
    // Replaces every match listed (those dismissed aside; not searched again) by `replacement` ($0…$9: a regular
    // expression's captures); returns the files that could not be (changed
    // since the search, or not writable), by path.
    Q_INVOKABLE QStringList replaceAll(const QString &replacement);
    // Shows `locations` ({file, line, column, length}: the language server's)
    // under `title`, each with its line read from its document or file.
    Q_INVOKABLE void showLocations(const QString &title, const QVariantList &locations);
    // Places under `title` are coming (searching meanwhile): showLocations() ends it.
    Q_INVOKABLE void awaitLocations(const QString &title);
    // A language server's references to `word` at `line`:`column` of `file`,
    // as showLocations(), then across C++ and QML (docs/SEARCH.md, S3): from
    // C++ a member exposed to QML, its uses in the QML files, each one qmlls
    // says is that member; from QML a C++ member's (qmlls finding it), its
    // references in C++ (clangd's) and its other uses in QML.
    Q_INVOKABLE void showReferences(
        const QString &title,
        const QString &word,
        const QUrl &file,
        qint32 line,
        qint32 column,
        const QVariantList &locations
    );
    // The expression the query makes; invalid with an empty pattern.
    [[nodiscard]] QRegularExpression expression() const;

signals:
    void folderChanged();
    void documentsChanged();
    void queryChanged();
    void searchingChanged();
    void resultsChanged();
    void markColorChanged();
    // Replace All changed `count` matches in `files` files.
    void replaced(qint32 count, qint32 files);
    // A host's files Replace All could not write after all (changed since the search, or not writable).
    void notReplaced(const QStringList &files);

private:
    static constexpr quint64 CaseSensitive{1U << 0U};
    static constexpr quint64 WholeWords{1U << 1U};
    static constexpr quint64 RegularExpression{1U << 2U};
    static constexpr quint64 Searching{1U << 3U};
    static constexpr quint64 Capped{1U << 4U};
    // Steps of showReferences(): qmlls's definition at the place, clangd's
    // references from it, QML uses gathered, then confirmed by qmlls.
    static constexpr quint64 AskingDefinition{1U << 5U};
    static constexpr quint64 AskingCppReferences{1U << 6U};
    static constexpr quint64 Gathering{1U << 7U};
    static constexpr quint64 Confirming{1U << 8U};
    static constexpr quint64 Steps{AskingDefinition | AskingCppReferences | Gathering | Confirming};

    void setFlag(quint64 flag, bool on);
    // Results [first, end) arrived.
    void received(qint32 first, qint32 end);
    void finished();
    void setSearching(bool on);
    void reset(const QString &title);
    void start(const QRegularExpression &expression, const QStringList &includes, const QStringList &excludes);
    void append(QList<FileResult> results);
    void addLocations(const QVariantList &locations);
    // The QML files' uses of what `locations` (a C++ member's, in headers) declare, gathered to be confirmed.
    void gatherQmlUses(const QString &word, const QVariantList &locations);
    void confirmQmlUses();
    void answered(qint32 ticket, const QList<QVariantList> &answers);
    void definitionFound(const QVariantList &found);
    void confirmed(const QList<QVariantList> &answers);
    void stopSteps();
    [[nodiscard]] QString relativeFolder(const QString &path) const;
    // In the folder's build (or other left out) folders: moc's files, copies.
    [[nodiscard]] bool generated(const QString &path) const;
    [[nodiscard]] QString marked(const Match &match) const;
    [[nodiscard]] bool
    replaceIn(const FileResult &result, const QRegularExpression &expression, const QString &replacement);
    // The folder's path: here, or on its host.
    [[nodiscard]] QString folderPath() const;
    [[nodiscard]] bool onHost() const;
    [[nodiscard]] QUrl urlOf(const QString &path) const;

    // A search on a host: its files listed, stat-ed (the large ones aside) and read a few at a time.
    struct HostSearch;
    void startOnHost(const QRegularExpression &expression, const QStringList &includes, const QStringList &excludes);
    void
    hostListed(quint64 run, const QStringList &relatives, const QStringList &includes, const QStringList &excludes);
    void statOnHost(quint64 run);
    void readOnHost(quint64 run);
    void searchHostText(const QString &path, const QString &text);
    void hostStepDone(quint64 run);
    [[nodiscard]] bool
    replaceOnHost(const FileResult &result, const QRegularExpression &expression, const QString &replacement);

    QList<FileResult> m_results;
    // QML uses by name, until qmlls confirms them; the lines (by file) that count as the member's declaration.
    QList<FileResult> m_candidates;
    QHash<QString, QSet<qsizetype>> m_targets;
    QFutureWatcher<QList<FileResult>> m_watcher;
    std::unique_ptr<HostSearch> m_host;
    // The expression the results were searched with (Replace All's captures).
    QRegularExpression m_searched;
    QPointer<OpenDocuments> m_documents;
    QUrl m_folder;
    QString m_pattern;
    QString m_includes;
    QString m_excludes;
    QString m_title;
    // The C++ member whose QML uses are looked for.
    QString m_word;
    QColor m_markColor;
    qsizetype m_matchCount{0};
    quint64 m_flags{0U};
    // The language servers' request under way (LanguageServers::requestAt()).
    qint64 m_askTicket{0};
    // The host search under way: its callbacks after a new one or a cancel are dropped.
    quint64 m_hostRun{0};
};

} // namespace kode
