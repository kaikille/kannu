#pragma once

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QHostAddress>
#include <QImage>
#include <QPointer>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>

#include <algorithm>
#include <functional>
#include <map>
#include <utility>
#include <vector>

namespace kannu::test {

inline QByteArray png(QColor color, int side = 256) {
    QImage image(side, side, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

// A server of pictures on 127.0.0.1.
class PictureServer {
public:
    struct Answer {
        int status = 200;
        QByteArray body{};
        QByteArray headers{};
        bool isHeld = false;
    };

    PictureServer() {
        server_.listen(QHostAddress::LocalHost);
        QObject::connect(&server_, &QTcpServer::newConnection, &server_, [this] {
            while (QTcpSocket* socket = server_.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                QObject::connect(socket, &QTcpSocket::readyRead, &server_,
                                 [this, socket] { read(socket); });
            }
        });
    }

    std::function<Answer(const QByteArray& path)> answer = [](const QByteArray&) {
        return Answer{.body = png(Qt::red),
                      .headers = "Cache-Control: max-age=700000\r\nETag: \"1\"\r\n"};
    };
    // The whole of each request, in lower case but for its first line.
    std::vector<QByteArray> requests;
    std::vector<QByteArray> paths;

    QString address() const {
        return QString("http://127.0.0.1:%1/{z}/{x}/{y}.png").arg(server_.serverPort());
    }
    int open() const {
        return int(std::ranges::count_if(held_, [](const auto& socket) {
            return socket && socket->state() == QAbstractSocket::ConnectedState;
        }));
    }
    void release() {
        for (const auto& socket : std::exchange(held_, {}))
            if (socket) send(socket, answer({}));
    }

private:
    void read(QTcpSocket* socket) {
        QByteArray& text = unread_[socket];
        text += socket->readAll();
        for (qsizetype end; (end = text.indexOf("\r\n\r\n")) >= 0; text.remove(0, end + 4)) {
            const QByteArray request = text.left(end + 2);
            const qsizetype line = request.indexOf("\r\n");
            const QByteArray path = request.left(line).split(' ').value(1);
            requests.push_back(request.left(line) + request.mid(line).toLower());
            paths.push_back(path);
            const Answer given = answer(path);
            given.isHeld ? held_.push_back(socket) : send(socket, given);
        }
    }
    static void send(QTcpSocket* socket, const Answer& answer) {
        socket->write("HTTP/1.1 " + QByteArray::number(answer.status) + " x\r\n" + answer.headers +
                      "Content-Length: " + QByteArray::number(answer.body.size()) + "\r\n\r\n" +
                      answer.body);
    }

    QTcpServer server_;
    std::map<QTcpSocket*, QByteArray> unread_;
    std::vector<QPointer<QTcpSocket>> held_;
};

}  // namespace kannu::test
