#pragma once

#include <QPointer>
#include <QQuickItem>

#include "kannu/models/map_ground.h"

namespace kannu::views {

// Draws the pictures of a map where MapGround says they lie.
class MapView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(kannu::models::MapGround* ground READ ground WRITE setGround NOTIFY groundChanged)

public:
    explicit MapView(QQuickItem* parent = nullptr);

    models::MapGround* ground() const { return ground_; }
    void setGround(models::MapGround* ground);

signals:
    void groundChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;

private:
    QPointer<models::MapGround> ground_;
};

}  // namespace kannu::views
