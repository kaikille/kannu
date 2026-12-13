#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

#include "kannu/models/voice_room_model.h"

namespace kannu::views {

// Draws the pictures of a screen shared in the voice room, scaled to fit and centred, as
// ScreenView.swift does on the Mac. Nothing is drawn before the first picture.
class ScreenView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(kannu::models::ScreenFeed* feed READ feed WRITE setFeed NOTIFY feedChanged)

public:
    explicit ScreenView(QQuickItem* parent = nullptr);
    ~ScreenView() override;

    models::ScreenFeed* feed() const { return feed_; }
    void setFeed(models::ScreenFeed* feed);

signals:
    void feedChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* node, UpdatePaintNodeData* data) override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

private:
    void takePicture();

    QPointer<models::ScreenFeed> feed_;
    QImage picture_;
    bool isNewPicture_ = false;
};

}  // namespace kannu::views
