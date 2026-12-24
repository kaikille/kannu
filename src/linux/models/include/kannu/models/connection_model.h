#pragma once

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <chrono>
#include <memory>

#include "kannu/chat_service.h"
#include "kannu/connection_watch.h"

namespace kannu::models {

// Looks whether a relay is connected, from when it is made until it goes away.
class ConnectionModel final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The session makes it")
    // Whether there was none for so long that the chats say so.
    Q_PROPERTY(bool isLost READ isLost NOTIFY isLostChanged)

public:
    explicit ConnectionModel(std::shared_ptr<ChatService> service,
                             std::chrono::milliseconds interval = ConnectionWatch::interval,
                             QObject* parent = nullptr);

    bool isLost() const { return watch_.isLost(); }

signals:
    void isLostChanged();

private:
    void look();

    std::shared_ptr<ChatService> service_;
    ConnectionWatch watch_;
    QTimer next_;
};

}  // namespace kannu::models
