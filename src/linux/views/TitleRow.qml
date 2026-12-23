import QtQuick
import QtQuick.Layouts

// A title with its buttons beside it, or below it where both do not fit.
GridLayout {
    id: row

    required property Item heading
    required property Item actions

    columns: heading.implicitWidth + columnSpacing + actions.implicitWidth <= width ? 2 : 1
    columnSpacing: 8
    rowSpacing: 4
}
