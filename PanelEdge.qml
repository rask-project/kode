import QtQuick

// A panel's edge toward the splits: dragged, its extent (the right panel's
// width, the bottom one's height) grows toward the splits.
Item {
    id: edge

    property bool vertical: false
    // The extent when the drag starts from.
    property real extent: 0

    signal resized(real extent)
    signal finished

    HoverHandler {
        cursorShape: edge.vertical ? Qt.SplitVCursor : Qt.SplitHCursor
    }
    DragHandler {
        id: drag

        property real start: 0

        target: null
        xAxis.enabled: !edge.vertical
        yAxis.enabled: edge.vertical
        onActiveChanged: {
            if (active)
                drag.start = edge.extent;
            else
                edge.finished();
        }
        onTranslationChanged: {
            if (active)
                edge.resized(drag.start - (edge.vertical ? translation.y : translation.x));
        }
    }
}
