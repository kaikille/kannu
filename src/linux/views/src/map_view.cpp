#include "map_view.h"

#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGTexture>

#include <cmath>
#include <map>
#include <memory>
#include <utility>

namespace kannu::views {

namespace {

// Holds a node for each picture, and shows those under it. A transform node, though it moves
// nothing: the software renderer loses the place of what is added later under a plain one.
struct GroundNode final : QSGTransformNode {
    struct Picture {
        std::unique_ptr<QSGImageNode> node;
        qint64 cacheKey = 0;
    };
    std::map<MapPicture, Picture> pictures;

    ~GroundNode() override { removeAllChildNodes(); }
};

}  // namespace

MapView::MapView(QQuickItem* parent) : QQuickItem(parent) { setFlag(ItemHasContents); }

void MapView::setGround(models::MapGround* ground) {
    if (ground == ground_) return;
    if (ground_) disconnect(ground_, nullptr, this, nullptr);
    ground_ = ground;
    if (ground_) connect(ground_, &models::MapGround::drawnChanged, this, &QQuickItem::update);
    update();
    emit groundChanged();
}

QSGNode* MapView::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    auto* node = static_cast<GroundNode*>(old);
    const auto drawn = ground_ ? ground_->drawn() : std::vector<models::MapGround::Drawn>();
    if (drawn.empty()) {
        delete node;
        return nullptr;
    }
    if (!node) node = new GroundNode();
    // Taken out and put back in the order to draw them in, with the textures that are still good.
    node->removeAllChildNodes();
    auto before = std::exchange(node->pictures, {});
    const double pixels = window()->effectiveDevicePixelRatio();
    const auto snapped = [&](QPointF at) {
        return QPointF(std::round(at.x() * pixels), std::round(at.y() * pixels)) / pixels;
    };
    for (const auto& each : drawn) {
        auto& picture = node->pictures[each.picture];
        if (const auto found = before.find(each.picture); found != before.end())
            picture = std::move(found->second);
        if (!picture.node) {
            picture.node.reset(window()->createImageNode());
            picture.node->setFlag(QSGNode::OwnedByParent, false);
            picture.node->setOwnsTexture(true);
            picture.node->setFiltering(QSGTexture::Linear);
        }
        if (picture.cacheKey != each.image.cacheKey()) {
            picture.node->setTexture(window()->createTextureFromImage(each.image));
            picture.cacheKey = each.image.cacheKey();
        }
        // On whole pixels of the screen, so that no line shows between two pictures.
        picture.node->setRect({snapped(each.rect.topLeft()), snapped(each.rect.bottomRight())});
        node->appendChildNode(picture.node.get());
    }
    return node;
}

}  // namespace kannu::views
