#include "FileDecorations.h"

#include <QCoreApplication>
#include <QJSEngine>

#include <memory>

namespace kode
{

namespace
{

QString keyOf(const QUrl &url)
{
    return url.adjusted(QUrl::StripTrailingSlash | QUrl::NormalizePathSegments).toString();
}

} // namespace

FileDecorations::FileDecorations(QObject *parent) : QObject{parent} {}

FileDecorations &FileDecorations::shared()
{
    // The application's child, as Hosts: gone after the QML engine.
    static FileDecorations *const instance{std::make_unique<FileDecorations>(QCoreApplication::instance()).release()};
    return *instance;
}

FileDecorations *FileDecorations::create(QQmlEngine * /*qmlEngine*/, QJSEngine * /*jsEngine*/)
{
    FileDecorations &decorations{shared()};
    QJSEngine::setObjectOwnership(&decorations, QJSEngine::CppOwnership);
    return &decorations;
}

void FileDecorations::set(const QUrl &folder, const QList<File> &files)
{
    const QString key{keyOf(folder)};
    if (files.isEmpty() && !m_sets.contains(key)) {
        return;
    }
    if (files.isEmpty()) {
        m_sets.remove(key);
    } else {
        m_sets.insert(key, files);
    }
    rebuild();
    ++m_revision;
    emit changed();
}

void FileDecorations::rebuild()
{
    m_entries.clear();
    for (auto set{m_sets.cbegin()}; set != m_sets.cend(); ++set) {
        const QString &root{set.key()};
        for (const File &file : set.value()) {
            const QString path{root + u'/' + file.path};
            m_entries.insert(path, {.letter = file.letter, .color = file.color, .flags = file.flags, .under = 0});
            if ((file.flags & Dimmed) != 0U) {
                continue;
            }
            // Each folder up to the root: the first file's color.
            for (qsizetype slash{path.lastIndexOf(u'/')}; slash > root.size();
                 slash = path.lastIndexOf(u'/', slash - 1)) {
                Entry &folder{m_entries[path.first(slash)]};
                if (folder.under == 0 && folder.letter.isEmpty()) {
                    folder.color = file.color;
                }
                ++folder.under;
            }
        }
    }
}

QVariantMap FileDecorations::at(const QUrl &url) const
{
    const auto found{m_entries.constFind(keyOf(url))};
    if (found == m_entries.cend()) {
        return {};
    }
    return {
        {QStringLiteral("letter"), found->letter},
        {QStringLiteral("color"), found->color},
        {QStringLiteral("dimmed"), (found->flags & Dimmed) != 0U},
        {QStringLiteral("folder"), found->under > 0 && found->letter.isEmpty()},
    };
}

} // namespace kode
