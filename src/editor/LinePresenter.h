#pragma once

#include <Kode/Sdk/LineLook.h>

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

// How a document's lines look in an EditorView (its `presenter`): a
// plugin's presenter (sdk::Presenter), through PluginHost.
class LinePresenter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("From Plugins.presenterFor().")
public:
    using QObject::QObject;

    // How `line` looks now; asked while laying out the lines in view.
    [[nodiscard]] virtual sdk::LineLook look(qsizetype line) = 0;

signals:
    // Lines look otherwise for a reason other than an edit.
    void changed();
    // Lines `first` to `last` look otherwise.
    void linesChanged(qsizetype first, qsizetype last);
};

} // namespace kode
