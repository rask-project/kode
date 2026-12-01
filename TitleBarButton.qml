import QtQuick

import Rask.Controls as Rask
import Kode

// Rask's BarButton, counted while the pointer is on it: the window is not
// dragged by its title bar over one (TitleBarButtons).
Rask.BarButton {
    onHoveredChanged: TitleBarButtons.hovered = Math.max(0, TitleBarButtons.hovered + (hovered ? 1 : -1))
    Component.onDestruction: {
        if (hovered)
            TitleBarButtons.hovered = Math.max(0, TitleBarButtons.hovered - 1);
    }
}
