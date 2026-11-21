import bb.cascades 1.4
import "format.js" as Fmt

// One level's bar of a comment thread: there when the comment is deeper than `level`, thin, in
// the level's colour (the same colour at the same depth in every thread).
Container {
    id: bar
    property int level: 0
    property int depth: 0
    visible: bar.depth > bar.level
    verticalAlignment: VerticalAlignment.Fill
    preferredWidth: ui.px(4)
    minWidth: ui.px(4)
    rightMargin: ui.du(1)
    background: Color.create(Fmt.levelColor(bar.level))
}
