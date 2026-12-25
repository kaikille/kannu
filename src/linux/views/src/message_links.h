#pragma once

#include <QColor>
#include <QList>
#include <QPointer>
#include <QQuickTextDocument>
#include <QRectF>
#include <QString>
#include <QTextDocument>
#include <QtQml/qqmlregistration.h>

namespace kannu::views {

// A web address in a message, and where it stands in the document.
class MessageLink {
    Q_GADGET
    QML_VALUE_TYPE(messageLink)
    Q_PROPERTY(QString text MEMBER text CONSTANT)
    Q_PROPERTY(QString address MEMBER address CONSTANT)
    Q_PROPERTY(int start MEMBER start CONSTANT)

public:
    bool operator==(const MessageLink&) const = default;

    QString text;
    QString address;
    int start = 0;
};

// Marks the web addresses in the plain text of a TextArea as links, which it then opens at a click.
class MessageLinks : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickTextDocument* document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(QList<kannu::views::MessageLink> links READ links NOTIFY linksChanged)
    // Around all lines of each link, in the document's coordinates.
    Q_PROPERTY(QList<QRectF> areas READ areas NOTIFY areasChanged)

public:
    using QObject::QObject;

    QQuickTextDocument* document() const { return document_; }
    void setDocument(QQuickTextDocument* document);
    QColor color() const { return color_; }
    void setColor(const QColor& color);
    const QList<MessageLink>& links() const { return links_; }
    QList<QRectF> areas() const;

signals:
    void documentChanged();
    void colorChanged();
    void linksChanged();
    void areasChanged();

private:
    QTextDocument* text() const { return document_ ? document_->textDocument() : nullptr; }
    void mark();
    QRectF areaOf(const MessageLink& link) const;

    QPointer<QQuickTextDocument> document_;
    QColor color_;
    QList<MessageLink> links_;
    bool isMarking_ = false;
};

}  // namespace kannu::views
