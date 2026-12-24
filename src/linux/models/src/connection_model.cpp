#include "kannu/models/connection_model.h"

#include "background.h"

namespace kannu::models {

ConnectionModel::ConnectionModel(std::shared_ptr<ChatService> service,
                                 std::chrono::milliseconds interval, QObject* parent)
    : QObject(parent), service_(std::move(service)) {
    next_.setSingleShot(true);
    next_.setInterval(interval);
    connect(&next_, &QTimer::timeout, this, &ConnectionModel::look);
    look();
}

void ConnectionModel::look() {
    inBackground(
        this, [service = service_] { return service->isConnected(); },
        [this](bool isConnected) {
            const bool wasLost = isLost();
            watch_.look(isConnected);
            if (isLost() != wasLost) emit isLostChanged();
            next_.start();
        },
        // Marmot could not tell, which says nothing of the relays.
        [this](const Error&) { next_.start(); });
}

}  // namespace kannu::models
