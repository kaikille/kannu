#include "message_links.h"

#include <QAbstractTextDocumentLayout>
#include <QScopedValueRollback>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextLayout>

#include <algorithm>
#include <cmath>

#include "kannu/message_text.h"

namespace kannu::views {

void MessageLinks::setDocument(QQuickTextDocument* document) {
    if (document == document_) return;
    if (text()) {
        disconnect(text(), nullptr, this, nullptr);
        disconnect(text()->documentLayout(), nullptr, this, nullptr);
    }
    document_ = document;
    if (text()) {
        connect(text(), &QTextDocument::contentsChanged, this, &MessageLinks::mark);
        connect(text()->documentLayout(), &QAbstractTextDocumentLayout::update, this, [this] {
            if (!links_.isEmpty()) emit areasChanged();
        });
    }
    mark();
    emit documentChanged();
}

void MessageLinks::setColor(const QColor& color) {
    if (color == color_) return;
    color_ = color;
    mark();
    emit colorChanged();
}

void MessageLinks::mark() {
    if (isMarking_) return;
    QList<MessageLink> links;
    if (text()) {
        int at = 0;
        for (const auto& part : messageParts(text()->toPlainText().toStdString())) {
            const QString shown = QString::fromStdString(part.text);
            if (!part.address.empty())
                links.append({shown, QString::fromStdString(part.address), at});
            at += int(shown.size());
        }
    }
    if (links.isEmpty() && links_.isEmpty()) return;
    if (text()) {
        const QScopedValueRollback guard(isMarking_, true);
        QTextCursor cursor(text());
        cursor.beginEditBlock();
        // A new text takes the format that the one before it began with.
        cursor.select(QTextCursor::Document);
        cursor.setCharFormat({});
        for (const MessageLink& link : links) {
            QTextCharFormat format;
            format.setAnchor(true);
            format.setAnchorHref(link.address);
            format.setFontUnderline(true);
            format.setForeground(color_);
            cursor.setPosition(link.start);
            cursor.setPosition(link.start + int(link.text.size()), QTextCursor::KeepAnchor);
            cursor.setCharFormat(format);
        }
        cursor.endEditBlock();
    }
    if (links == links_) return;
    links_ = links;
    emit linksChanged();
    emit areasChanged();
}

QList<QRectF> MessageLinks::areas() const {
    QList<QRectF> areas;
    if (!text()) return areas;
    for (const MessageLink& link : links_) areas.append(areaOf(link));
    return areas;
}

QRectF MessageLinks::areaOf(const MessageLink& link) const {
    const QTextBlock block = text()->findBlock(link.start);
    if (!block.isValid()) return {};
    const QPointF corner = text()->documentLayout()->blockBoundingRect(block).topLeft();
    const int start = link.start - block.position();
    const int end = start + int(link.text.size());
    QRectF area;
    for (int i = 0; i < block.layout()->lineCount(); ++i) {
        const QTextLine line = block.layout()->lineAt(i);
        const int from = std::max(start, line.textStart());
        const int to = std::min(end, line.textStart() + line.textLength());
        if (from >= to) continue;
        const qreal one = line.cursorToX(from), other = line.cursorToX(to);
        area |= QRectF(std::min(one, other), line.y(), std::abs(other - one), line.height());
    }
    return area.translated(corner);
}

}  // namespace kannu::views
