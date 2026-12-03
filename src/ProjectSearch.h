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

namespace kode
{

class OpenDocuments;

// Find in Files, as Xcode's Find navigator: a folder's files searched line by
// line on a worker (the folders FileSearch leaves out aside, binary files and
// files over 8 MB too; an open document's text as it is, unsaved edits
// included), results arriving as they are found, by file. Replace All makes
// each file's replacements in one undo step where it is open, else on disk,
// only in files still as they were searched. Also a list of places
// (showLocations(): a language server's references), each with its line.
class ProjectSearch : public QAbstractItemModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl folder READ folder WRITE setFolder NOTIFY folderChanged)
    // Where open documents' texts come from: OpenDocuments.
    Q_PROPERTY(kode::OpenDocuments *documents MEMBER m_documents NOTIFY documentsChanged)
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
        // Found by name (C++ used from QML), not by the language server.
        ByNameRole,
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
    // Replaces every match left by `replacement` ($0…$9: a regular
    // expression's captures); returns the files that could not be (changed
    // since the search, or not writable), by path.
    Q_INVOKABLE QStringList replaceAll(const QString &replacement);
    // Shows `locations` ({file, line, column, length}: the language server's)
    // under `title`, each with its line read from its document or file.
    Q_INVOKABLE void showLocations(const QString &title, const QVariantList &locations);
    // Places under `title` are coming (searching meanwhile): showLocations() ends it.
    Q_INVOKABLE void awaitLocations(const QString &title);
    // A language server's references to `word` in `file`, as showLocations(),
    // then its uses across C++ and QML found by name (docs/SEARCH.md, S3):
    // from C++ a member or type exposed to QML in the QML files, from QML its
    // declarations in the C++ headers.
    Q_INVOKABLE void
    showReferences(const QString &title, const QString &word, const QUrl &file, const QVariantList &locations);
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

private:
    static constexpr quint64 CaseSensitive{1U << 0U};
    static constexpr quint64 WholeWords{1U << 1U};
    static constexpr quint64 RegularExpression{1U << 2U};
    static constexpr quint64 Searching{1U << 3U};
    static constexpr quint64 Capped{1U << 4U};

    void setFlag(quint64 flag, bool on);
    // Results [first, end) arrived.
    void received(qint32 first, qint32 end);
    void finished();
    void setSearching(bool on);
    void reset(const QString &title);
    // Searches the folder's files named by `includes` for `expression`, adding to the results (found by name).
    void searchMore(const QRegularExpression &expression, const QStringList &includes);
    void start(const QRegularExpression &expression, const QStringList &includes, const QStringList &excludes);
    void append(QList<FileResult> results);
    [[nodiscard]] QString relativeFolder(const QString &path) const;
    // In the folder's build (or other left out) folders: moc's files, copies.
    [[nodiscard]] bool generated(const QString &path) const;
    [[nodiscard]] QString marked(const Match &match) const;
    [[nodiscard]] bool
    replaceIn(const FileResult &result, const QRegularExpression &expression, const QString &replacement);

    QList<FileResult> m_results;
    // The files only found by name.
    QSet<QString> m_byName;
    QFutureWatcher<QList<FileResult>> m_watcher;
    QPointer<OpenDocuments> m_documents;
    QUrl m_folder;
    QString m_pattern;
    QString m_includes;
    QString m_excludes;
    QString m_title;
    QColor m_markColor;
    qsizetype m_matchCount{0};
    quint64 m_flags{0U};
};

} // namespace kode
