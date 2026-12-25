#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QtQml/qqmlregistration.h>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <unordered_set>
#include <vector>

#include "kannu/message_text.h"
#include "kannu/models.h"

namespace kannu::models {

class RowList : public QAbstractListModel {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    using QAbstractListModel::QAbstractListModel;

    int count() const { return rowCount(); }
    // Where the row of that id stands, -1 when there is none.
    Q_INVOKABLE virtual int indexOf(const QString& id) const = 0;
    // Empty when no row stands there.
    Q_INVOKABLE virtual QString idAt(int index) const = 0;

signals:
    void countChanged();
    // Around all the changes one update brings.
    void updating();
    void updated();
};

// Rows with an id each. An update takes the rows that are gone out, moves those with another place
// and puts new ones in between, so a view keeps its items for the rows that stay, and the keyboard
// its place in one.
template <typename Row>
class Rows : public RowList {
public:
    using RowList::RowList;

    int rowCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : static_cast<int>(rows_.size());
    }

    const std::vector<Row>& rows() const { return rows_; }

    int indexOf(const QString& id) const override {
        const auto found = std::ranges::find(
            rows_, id.toStdString(), [this](const Row& row) { return key(row); });
        return found == rows_.end() ? -1 : int(found - rows_.begin());
    }
    QString idAt(int index) const override {
        if (index < 0 || index >= rowCount()) return {};
        return QString::fromStdString(key(rows_[static_cast<std::size_t>(index)]));
    }

    void replace(std::vector<Row> next) {
        emit updating();
        const std::size_t before = rows_.size();
        const Keys wanted = keysOf(next);
        if (wanted.size() == next.size() && keysOf(rows_).size() == before) {
            removeOthers(wanted);
            merge(std::move(next));
        } else {
            beginResetModel();
            rows_ = std::move(next);
            endResetModel();
        }
        if (rows_.size() != before) emit countChanged();
        emit updated();
    }

protected:
    virtual std::string key(const Row& row) const = 0;

    std::vector<Row> rows_;

private:
    using Keys = std::unordered_set<std::string>;

    Keys keysOf(const std::vector<Row>& rows) const {
        Keys keys;
        for (const Row& row : rows) keys.insert(key(row));
        return keys;
    }

    void removeOthers(const Keys& wanted) {
        const auto stays = [&](std::size_t i) { return wanted.contains(key(rows_[i])); };
        for (std::size_t end = rows_.size(); end > 0; --end) {
            if (stays(end - 1)) continue;
            std::size_t first = end - 1;
            while (first > 0 && !stays(first - 1)) --first;
            beginRemoveRows({}, int(first), int(end) - 1);
            rows_.erase(rows_.begin() + std::ptrdiff_t(first), rows_.begin() + std::ptrdiff_t(end));
            endRemoveRows();
            end = first + 1;
        }
    }

    // Every row there is stands in next.
    void merge(std::vector<Row> next) {
        const Keys here = keysOf(rows_);
        for (std::size_t i = 0; i < next.size(); ++i) {
            const auto at = [&](std::size_t place) {
                return rows_.begin() + std::ptrdiff_t(place);
            };
            const std::string id = key(next[i]);
            if (!here.contains(id)) {
                std::size_t end = i + 1;
                while (end < next.size() && !here.contains(key(next[end]))) ++end;
                beginInsertRows({}, int(i), int(end) - 1);
                rows_.insert(at(i), std::make_move_iterator(next.begin() + std::ptrdiff_t(i)),
                             std::make_move_iterator(next.begin() + std::ptrdiff_t(end)));
                endInsertRows();
                i = end - 1;
                continue;
            }
            std::size_t from = i;
            while (key(rows_[from]) != id) ++from;
            if (from != i) {
                beginMoveRows({}, int(from), int(from), {}, int(i));
                std::rotate(at(i), at(from), at(from + 1));
                endMoveRows();
            }
            if (rows_[i] == next[i]) continue;
            rows_[i] = std::move(next[i]);
            emit dataChanged(index(int(i)), index(int(i)));
        }
    }
};

class ChatRows final : public Rows<Chat> {
public:
    enum Role {
        ChatId = Qt::UserRole + 1,
        TitleKind,
        TitleName,
        // -1 when Marmot gave none.
        TitleMemberCount,
        IsInvitation,
        HasPreview,
        PreviewContentKind,
        PreviewText,
        PreviewSystemKind,
        PreviewActorName,
        PreviewSubjectName,
        PreviewGroupName,
        // Empty when Marmot gave none.
        PreviewSenderName,
        PreviewIsOwn,
        PreviewSentAt,
        Draft,
        UnreadCount,
        LastActivity,
    };

    using Rows::Rows;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    std::string key(const Chat& chat) const override { return chat.id; }
};

class MessageRows final : public Rows<MessageRow> {
public:
    enum Role {
        MessageId = Qt::UserRole + 1,
        SenderId,
        SenderName,
        IsOwn,
        ContentKind,
        Text,
        SystemKind,
        ActorName,
        SubjectName,
        GroupName,
        SentAt,
        // Whether the date stands above the message.
        StartsDay,
        Delivery,
    };

    using Rows::Rows;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    std::string key(const MessageRow& message) const override { return message.id; }
};

class MemberRows final : public Rows<Member> {
public:
    enum Role { MemberId = Qt::UserRole + 1, Npub };

    using Rows::Rows;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    std::string key(const Member& member) const override { return member.id; }
};

QDateTime dateTime(Timestamp seconds);

}  // namespace kannu::models
