pragma Singleton

import QtQuick

// What in the title bar the pointer is on (bar buttons, the panel's header;
// briefly two while it moves from one to the next). The window can be
// dragged by its title bar only when none: a button there must get the
// click. A set, not a count: a leave arriving twice (an item destroyed while
// hovered) or before its enter cannot leave it wrong.
QtObject {
    property var items: []
    readonly property int hovered: items.length

    function hover(item: QtObject, on: bool) {
        const others = items.filter(other => other && other !== item);
        items = on ? others.concat([item]) : others;
    }
}
