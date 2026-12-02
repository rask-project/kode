#pragma once

#include <Kode/Sdk/kodesdk_export.h>

#include <QObject>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::sdk
{

// A message in the windows' status bars, as a language server's activity
// (docs/PLUGINS.md, `Notify`; SDK 1.5): shown while it exists and is
// `active`, the one shown last on top; `busy` adds a spinner, `progress` (0
// to 1; -1: none) a bar. `Notification { text: "Fetching"; busy: true }`.
class KODE_SDK_EXPORT Notification : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed)
    Q_PROPERTY(bool busy READ busy WRITE setBusy NOTIFY changed)
    Q_PROPERTY(double progress READ progress WRITE setProgress NOTIFY changed)
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY changed)
public:
    explicit Notification(QObject *parent = nullptr);
    ~Notification() override;
    Notification(const Notification &) = delete;
    Notification &operator=(const Notification &) = delete;
    Notification(Notification &&) = delete;
    Notification &operator=(Notification &&) = delete;

    [[nodiscard]] QString text() const { return m_text; }
    void setText(const QString &text);
    [[nodiscard]] bool busy() const noexcept { return (m_flags & Busy) != 0U; }
    void setBusy(bool busy);
    [[nodiscard]] double progress() const noexcept { return m_progress; }
    void setProgress(double progress);
    [[nodiscard]] bool isActive() const noexcept { return (m_flags & Active) != 0U; }
    void setActive(bool active);

signals:
    void changed();

private:
    static constexpr quint64 Busy{1U};
    static constexpr quint64 Active{2U};

    void setFlag(quint64 flag, bool on);
    void update();

    QString m_text;
    double m_progress{-1};
    quint64 m_flags{Active};
};

} // namespace kode::sdk
