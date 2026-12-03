import QtQuick

// Dragging an empty part of the title bar moves the window. The window is not
// movable by AppKit: it would start moving on a press over a bar's button too,
// keep the release and leave the button pressed.
DragHandler {
    id: handler

    target: null
    onActiveChanged: {
        if (handler.active)
            handler.parent.Window.window?.startSystemMove();
    }
}
