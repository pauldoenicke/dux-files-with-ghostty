pragma ComponentBehavior: Bound

import QtQuick
import Quickshell.Terminal
import qs.Common
import qs.DCommon.Widgets

Item {
    id: panel

    property string directory: ""
    property bool syncDirectory: true
    readonly property alias running: terminal.running

    signal closeRequested
    signal resized(real delta)
    signal directoryReported(string path)
    signal unsafePasteRequested(string text)

    function focusTerminal() {
        terminal.forceActiveFocus();
    }

    function pasteUnsafe(text) {
        terminal.paste(text, true);
        focusTerminal();
    }

    function open() {
        if (!terminal.running) {
            terminal.initialDirectory = directory;
            terminal.reloadConfig();
            terminal.restart();
        }
        focusTerminal();
    }

    onDirectoryChanged: {
        if (syncDirectory && directory !== "")
            terminal.changeDirectory(directory);
    }

    Keys.onEscapePressed: closeRequested()

    CardSegment {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
    }

    Item {
        id: header

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: FilesMetrics.cardPadding
        anchors.rightMargin: FilesMetrics.cardPadding
        height: FilesMetrics.topbarControlSize + FilesMetrics.cardPadding

        MouseArea {
            property real pressY: 0

            anchors.fill: parent
            anchors.topMargin: -Theme.spacingXS
            cursorShape: Qt.SplitVCursor
            onPressed: mouse => pressY = mouse.y
            onPositionChanged: mouse => {
                if (pressed)
                    panel.resized(pressY - mouse.y);
            }
        }

        DIcon {
            id: headerIcon

            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            name: "terminal"
            size: Theme.iconSizeSmall
            color: Theme.surfaceTextMedium
        }

        StyledText {
            anchors.left: headerIcon.right
            anchors.right: buttons.left
            anchors.leftMargin: Theme.spacingS
            anchors.rightMargin: Theme.spacingS
            anchors.verticalCenter: parent.verticalCenter
            text: terminal.title || terminal.currentDirectory || panel.directory
            color: Theme.surfaceTextMedium
            font.pixelSize: Theme.fontSizeSmall
            elide: Text.ElideMiddle
        }

        Row {
            id: buttons

            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter

            FlatButton {
                visible: !terminal.running
                iconName: "restart_alt"
                tooltipText: I18n.tr("Restart", "tooltip on the button restarting the shell in the terminal panel")
                onClicked: panel.open()
            }

            FlatButton {
                iconName: "close"
                tooltipText: I18n.tr("Close", "tooltip on the button closing the terminal panel")
                onClicked: panel.closeRequested()
            }
        }
    }

    TerminalView {
        id: terminal

        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: FilesMetrics.cardPadding
        anchors.rightMargin: FilesMetrics.cardPadding
        anchors.bottomMargin: FilesMetrics.cardPadding
        focus: true
        useGhosttyConfig: true
        fontFamily: Theme.monoFontFamily
        fontPixelSize: Theme.fontSizeMedium
        foregroundColor: Theme.surfaceText
        backgroundColor: Theme.foregroundColor(Theme.cardSurface, true)
        cursorColor: Theme.primary
        selectionColor: Theme.primary
        selectedTextColor: Theme.onPrimary
        passKeys: Shortcuts.entries.find(entry => entry.id === "toggleTerminal").keys
        unsetEnvironment: ["QT_WAYLAND_DISABLE_WINDOWDECORATION", "QSG_RENDER_LOOP", "QT_QUICK_CONTROLS_STYLE", "QML_DISK_CACHE_PATH", "DFILES_DBUS_ACTIVATED", "DFILES_KEEP_RUNNING"]
        onExited: exitCode => {
            if (exitCode === 0)
                panel.closeRequested();
        }
        onUnsafePasteRequested: text => panel.unsafePasteRequested(text)
        onCurrentDirectoryChanged: {
            if (panel.syncDirectory && currentDirectory !== "")
                panel.directoryReported(currentDirectory);
        }
    }
}
