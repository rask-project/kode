import QtQuick

import Rask.Controls as Rask
import Kode

// Rask's BarButton, known while the pointer is on it: the window is not
// dragged by its title bar over one (TitleBarButtons).
Rask.BarButton {
    id: button

    onHoveredChanged: TitleBarButtons.hover(button, button.hovered)
    Component.onDestruction: TitleBarButtons.hover(button, false)
}
