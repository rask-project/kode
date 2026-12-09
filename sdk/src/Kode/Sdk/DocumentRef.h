#pragma once

#include <Kode/Sdk/Types.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QList>
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>

namespace kode::sdk
{

class Host;
class DocumentRefPrivate;

// A document open in Kode, as a plugin sees it. Made and owned by the
// Workspace; gone (QML's references nulled, a QPointer's too) once the
// document closes, after closed().
class KODE_SDK_EXPORT DocumentRef : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Documents come from Workspace.")
    Q_PROPERTY(QUrl url READ url NOTIFY stateChanged)
    Q_PROPERTY(QString name READ name NOTIFY stateChanged)
    // KSyntaxHighlighting's name ("Markdown", "C++").
    Q_PROPERTY(QString syntax READ syntax NOTIFY stateChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY stateChanged)
    // Its text is being read: empty until then.
    Q_PROPERTY(bool loading READ loading NOTIFY stateChanged)
    // On a host (ssh://).
    Q_PROPERTY(bool remote READ remote NOTIFY stateChanged)
    // Counts the changes to its text: applyEdits() takes the one its positions are for.
    Q_PROPERTY(qint64 version READ version NOTIFY changed)
    Q_PROPERTY(qint64 length READ length NOTIFY changed)
    Q_PROPERTY(qint64 lineCount READ lineCount NOTIFY changed)
    // Its labels in a column of the gutter, besides after the caret's line (SDK 1.6).
    Q_PROPERTY(bool labelColumn READ labelColumn WRITE setLabelColumn NOTIFY labelColumnChanged)
public:
    DocumentRef(Host &host, quint64 id, QObject *parent);
    ~DocumentRef() override;
    DocumentRef(const DocumentRef &) = delete;
    DocumentRef &operator=(const DocumentRef &) = delete;
    DocumentRef(DocumentRef &&) = delete;
    DocumentRef &operator=(DocumentRef &&) = delete;

    [[nodiscard]] quint64 id() const noexcept;
    [[nodiscard]] QUrl url() const;
    [[nodiscard]] QString name() const;
    [[nodiscard]] QString syntax() const;
    [[nodiscard]] bool modified() const;
    [[nodiscard]] bool loading() const;
    [[nodiscard]] bool remote() const;
    [[nodiscard]] qint64 version() const noexcept;
    [[nodiscard]] qint64 length() const;
    [[nodiscard]] qint64 lineCount() const;

    // All of it: a copy, so not on every keystroke of a large file.
    Q_INVOKABLE [[nodiscard]] QString text() const;
    Q_INVOKABLE [[nodiscard]] QString textRange(qint64 position, qint64 count) const;
    // A line without its newline (lines end with '\n' only).
    Q_INVOKABLE [[nodiscard]] QString line(qint64 line) const;
    // The line `position` is on, and where `line` starts (SDK 1.2).
    Q_INVOKABLE [[nodiscard]] qint64 lineAt(qint64 position) const;
    Q_INVOKABLE [[nodiscard]] qint64 lineStart(qint64 line) const;
    // Its problems as Kode shows them, by place (SDK 1.11); problemsChanged() when they change.
    [[nodiscard]] QList<Problem> problems() const;
    // `edits` by position, apart, for the text of `version`: one undo step.
    // False, nothing made, when the text changed since or they do not fit.
    bool applyEdits(const QList<Edit> &edits, qint64 version);
    // Each {position, count, text}.
    Q_INVOKABLE bool applyEdits(const QVariantList &edits, qint64 version);
    Q_INVOKABLE bool save();

    // SDK 1.6: its lines' marks, labels and bands, each replacing the last
    // (empty: none) and moved by edits until then. An edited line gets
    // `labels[editedLabel]` (-1: none); `tip` (a Component, made with
    // `line` and `key`) shows over a label.
    // A mark's `tip` (a Component, made with `line`) shows when it is clicked.
    void setMarks(const QList<LineMark> &marks, QObject *tip = nullptr);
    void setLabels(const QList<LineLabel> &labels, const QList<LabelRun> &runs, qint64 editedLabel, QObject *tip);
    void setBands(const QList<LineBand> &bands);
    // Buttons above lines (git's Accept Current Change…), replacing the
    // last; a click: actionTriggered(). Those on an edited line go.
    void setActions(const QList<LineAction> &actions);
    [[nodiscard]] bool labelColumn() const;
    void setLabelColumn(bool shown);

    // The Workspace's, from the host.
    void noteEdited();
    void noteStateChanged();

signals:
    void problemsChanged();
    void changed();
    void stateChanged();
    void saved();
    void closed();
    void labelColumnChanged();
    void actionTriggered(qint64 line, const QString &key);

private:
    std::unique_ptr<DocumentRefPrivate> d;
};

} // namespace kode::sdk
