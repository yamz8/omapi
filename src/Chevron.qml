import QtQuick

// A small drawn arrow, so no control depends on a font having the glyph.
// Open points down; closed points at the row it would unfold.
Canvas {
    id: chevron
    property color color: theme.foreground
    property bool open: true
    width: 10
    height: 10
    rotation: !open && Qt.application.layoutDirection === Qt.RightToLeft ? 180 : 0
    onColorChanged: requestPaint()
    onOpenChanged: requestPaint()
    onPaint: {
        const g = getContext("2d")
        g.reset()
        g.strokeStyle = chevron.color
        g.lineWidth = 1.5
        g.lineCap = "round"
        g.lineJoin = "round"
        g.beginPath()
        if (chevron.open) {
            g.moveTo(2, 3.5)
            g.lineTo(5, 6.5)
            g.lineTo(8, 3.5)
        } else {
            g.moveTo(3.5, 2)
            g.lineTo(6.5, 5)
            g.lineTo(3.5, 8)
        }
        g.stroke()
    }
}
