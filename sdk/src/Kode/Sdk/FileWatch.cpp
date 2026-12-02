#include "FileWatch.h"

#include "Host.h"

#include <algorithm>

namespace kode::sdk
{

namespace
{

[[nodiscard]] QList<QUrl> cleaned(const QList<QUrl> &urls)
{
    QList<QUrl> clean;
    std::ranges::transform(urls, std::back_inserter(clean), [](const QUrl &url) {
        return url.adjusted(QUrl::StripTrailingSlash);
    });
    clean.removeIf([](const QUrl &url) { return url.isEmpty(); });
    return clean;
}

} // namespace

FileWatch::FileWatch(QObject *parent) : QObject{parent}
{
    if (Host const *const host{Host::instance()}) {
        connect(host, &Host::fileChanged, this, [this](const QUrl &url) {
            if (m_urls.contains(url)) {
                emit changed(url);
            }
        });
    }
}

FileWatch::~FileWatch()
{
    setUrls({});
}

void FileWatch::setUrls(const QList<QUrl> &urls)
{
    QList<QUrl> clean{cleaned(urls)};
    if (clean == m_urls) {
        return;
    }
    if (Host *const host{Host::instance()}) {
        for (const QUrl &url : std::as_const(clean)) {
            host->watch(url);
        }
        for (const QUrl &url : std::as_const(m_urls)) {
            host->unwatch(url);
        }
    }
    m_urls = std::move(clean);
    emit urlsChanged();
}

} // namespace kode::sdk
