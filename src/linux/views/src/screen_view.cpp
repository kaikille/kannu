#include "screen_view.h"

#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGTexture>

namespace kannu::views {

namespace {

// Owns the texture of the image node under it, so each new picture's texture replaces the last.
struct PictureNode final : QSGNode {
    QSGImageNode* image = nullptr;
    QSGTexture* texture = nullptr;

    ~PictureNode() override { delete texture; }
};

}  // namespace

ScreenView::ScreenView(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
}

ScreenView::~ScreenView() {
    if (feed_) feed_->unwatch();
}

void ScreenView::setFeed(models::ScreenFeed* feed) {
    if (feed == feed_) return;
    if (feed_) {
        disconnect(feed_, nullptr, this, nullptr);
        feed_->unwatch();
    }
    feed_ = feed;
    if (feed_) {
        connect(feed_, &models::ScreenFeed::pictureChanged, this, &ScreenView::takePicture);
        feed_->watch();
    }
    takePicture();
    emit feedChanged();
}

void ScreenView::takePicture() {
    picture_ = feed_ ? feed_->picture() : QImage();
    isNewPicture_ = true;
    update();
}

void ScreenView::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    update();
}

QSGNode* ScreenView::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    auto* node = static_cast<PictureNode*>(old);
    if (picture_.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = new PictureNode();
        node->image = window()->createImageNode();
        node->image->setFiltering(QSGTexture::Linear);
        node->appendChildNode(node->image);
        isNewPicture_ = true;
    }
    if (isNewPicture_) {
        QSGTexture* made = window()->createTextureFromImage(picture_);
        node->image->setTexture(made);
        delete node->texture;
        node->texture = made;
        isNewPicture_ = false;
    }
    const QSizeF fitted = QSizeF(picture_.size()).scaled(size(), Qt::KeepAspectRatio);
    node->image->setRect(QRectF(QPointF((width() - fitted.width()) / 2,
                                        (height() - fitted.height()) / 2),
                                fitted));
    return node;
}

}  // namespace kannu::views
