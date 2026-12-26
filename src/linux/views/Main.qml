pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Kannu.Models

ApplicationWindow {
    id: window

    required property SessionModel session
    readonly property bool isSigningOut: session.phase === Kannu.Phase.SigningOut
    readonly property bool canMute: session.voiceRoom !== null
                                    && ((content.item as ChatsView)?.showsMute ?? false)
    // In no item, since an open dialog or menu keeps an item's shortcuts from working.
    readonly property list<Shortcut> shortcuts: [
        Shortcut {
            sequence: "Ctrl+Shift+M"
            autoRepeat: false
            enabled: window.canMute
            onActivated: window.session.voiceRoom.switchMute()
        },
        Shortcut {
            sequence: "Ctrl+Shift+D"
            autoRepeat: false
            enabled: window.canMute
            onActivated: window.session.voiceRoom.switchDeafen()
        }
    ]
    // Closing waits for a sign-out under way, whose last step deletes what the account left, and
    // out of sight for what the session has to finish.
    property bool closesAfterSignOut: false
    property int closeAnywayAfter: 60000

    onClosing: close => {
        // Its own window would stay until the room is left.
        session.voiceRoom?.showScreenInRoom()
        if (isSigningOut) {
            close.accepted = false
            closesAfterSignOut = true
            session.closeOnceSignedOut()
        } else if (session.finish()) {
            close.accepted = false
            hide()
        }
    }
    onIsSigningOutChanged: if (!isSigningOut) Qt.callLater(endSignOut)

    // Stays open where the account, or data of it, is still here, while the clipboard may lose a
    // secret key, and where the sign-in with another key failed. One that began goes on at the
    // next start.
    function endSignOut() {
        const isGone = session.phase === Kannu.Phase.SigningIn
                     || (session.phase === Kannu.Phase.Welcome
                         && session.error === Kannu.ErrorCode.None
                         && (!session.hasSignOutNotice || session.signOutNotice.isRemoved))
        if (closesAfterSignOut && isGone && !session.isKeyOnlyCopied) close()
        closesAfterSignOut = false
    }

    width: 960
    height: 640
    minimumWidth: 360
    minimumHeight: 400
    visible: true
    title: "Kannu"

    KeyboardKeeper {}
    Loader {
        id: content

        anchors.fill: parent
        focus: true
        sourceComponent: {
            if (window.session.phase === Kannu.Phase.SigningOut) return signingOut
            if (window.session.hasSignOutNotice || window.session.isKeyOnlyCopied) return signedOut
            if (window.session.isSignOutUnfinished) return signOutUnfinished
            switch (window.session.phase) {
            case Kannu.Phase.Unavailable:
                return unavailable
            case Kannu.Phase.Welcome:
                return welcome
            case Kannu.Phase.SigningIn:
                return signingIn
            case Kannu.Phase.Ready:
                return chats
            }
            return loading
        }
    }

    Loader {
        active: (window.session.voiceRoom?.screenPlace ?? Kannu.ScreenPlace.Room)
                !== Kannu.ScreenPlace.Room

        sourceComponent: ScreenWindow {
            voice: window.session.voiceRoom
        }
    }

    Component {
        id: loading
        Item {
            BusyIndicator {
                anchors.centerIn: parent
                running: true
            }
        }
    }

    Component {
        id: unavailable
        Pane {
            Column {
                anchors.centerIn: parent
                width: Math.min(parent.width, 420)
                spacing: 12
                Label {
                    width: parent.width
                    text: qsTr("Kannu could not open its storage")
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
                Label {
                    width: parent.width
                    text: Texts.error(window.session.unavailableError, window.session.unavailableDetail)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    Component {
        id: welcome
        WelcomeView {
            session: window.session
        }
    }

    Component {
        id: signingIn
        SignInView {
            model: window.session.signIn
        }
    }

    Component {
        id: chats
        ChatsView {
            session: window.session
        }
    }

    Component {
        id: signingOut
        MessagePage {
            id: progress

            title: qsTr("Signing out")
            sentences: Texts.signingOut(window.closesAfterSignOut, isAsking,
                                        window.session.copiedKey)
            isWorking: true
            isAsking: false

            Timer {
                interval: window.closeAnywayAfter
                running: true
                onTriggered: progress.isAsking = true
            }
            Button {
                text: qsTr("Close anyway")
                onClicked: window.session.endWanted()
            }
        }
    }

    Component {
        id: signedOut
        MessagePage {
            title: qsTr("Signed out")
            sentences: Texts.keyOnClipboard(window.session.copiedKey)
                            .concat(Texts.signOutLeft(window.session.signOutNotice,
                                                      window.session.storageFolder))

            Button {
                focus: true
                text: qsTr("OK")
                onClicked: window.session.signOutWasRead()
            }
        }
    }

    Component {
        id: signOutUnfinished
        MessagePage {
            title: qsTr("Signing out did not finish")
            sentences: [qsTr("It stopped before your key and your messages were deleted from this device. You may have left some of your chats already, and Kannu goes on leaving those it had begun to leave, also if you stay signed in. Do you want to finish signing out?")]

            Button {
                focus: true
                text: qsTr("Stay signed in")
                onClicked: window.session.signOutWasRead()
            }
            Button {
                text: qsTr("Sign out")
                onClicked: window.session.signOut()
            }
        }
    }

    ErrorDialog {
        model: window.session
    }

    onActiveChanged: if (active) session.becameActive()
    Component.onCompleted: session.load()
}
