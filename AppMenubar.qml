import QtQuick
import QSkin.Foundation 1.0
import QSkin.Contracts 1.0

QSkinMenubar {
    property Repeater titles
    Component.onCompleted: {
        for (const row of children) {
            if (!(row instanceof QSkinRow)) continue
            for (const item of row.data) {
                if (!(item instanceof Repeater)) continue
                titles = item
                for (let i = 0; i < titles.count; ++i) {
                    const button = titles.itemAt(i)
                    button.variant = "text"
                    // 只由 activeIndex 控制高亮，避免按钮自行切换并覆盖 checked 绑定。
                    button.checkable = false
                }
            }
        }
    }
    property int lastMenu: 0
    onActiveIndexChanged: {
        if (activeIndex >= 0) lastMenu = activeIndex
        // 弹出菜单接管鼠标时，标题可能收不到退出事件。
        if (titles) {
            for (let i = 0; i < titles.count; ++i)
                titles.itemAt(i).hovered = false
        }
    }
    onTriggered: (menu, item) => {
        const command = model[menu < 0 ? lastMenu : menu].items[item]
        if (command && command.run) command.run()
    }
}
