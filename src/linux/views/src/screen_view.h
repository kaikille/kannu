#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

#include "kannu/models/voice_room_model.h"

namespace kannu::views {

// Draws the pictures of a screen shared in the voice room where pictureRect says. Nothing is
// drawn before the first picture.
class ScreenView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(kannu::models::ScreenFeed* feed READ feed WRITE setFeed NOTIFY feedChanged)
    // In the item's coordinates.
    Q_PROPERTY(QRectF pictureRect READ pictureRect WRITE setPictureRect NOTIFY pictureRectChanged)

public:
    explicit ScreenView(QQuickItem* parent = nullptr);
    ~ScreenView() override;

    models::ScreenFeed* feed() const { return feed_; }
    void setFeed(models::ScreenFeed* feed);
    QRectF pictureRect() const { return pictureRect_; }
    void setPictureRect(const QRectF& rect);

signals:
    void feedChanged();
    void pictureRectChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* node, UpdatePaintNodeData* data) override;

private:
    void takePicture();

    QPointer<models::ScreenFeed> feed_;
    QImage picture_;
    bool isNewPicture_ = false;
    QRectF pictureRect_;
};

}  // namespace kannu::views
