#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using winrt::box_value;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Collections::IObservableVector;
using kannu::win::ConversationModel;
using kannu::win::RowChange;
using kannu::win::SessionModel;

controls::ColumnDefinition column(double stars) {
    controls::ColumnDefinition definition;
    definition.Width(xaml::GridLengthHelper::FromValueAndType(stars, xaml::GridUnitType::Star));
    return definition;
}

controls::ColumnDefinition autoColumn() {
    controls::ColumnDefinition definition;
    definition.Width(xaml::GridLengthHelper::Auto());
    return definition;
}

controls::RowDefinition row(xaml::GridLength height) {
    controls::RowDefinition definition;
    definition.Height(height);
    return definition;
}

template <typename T>
T fromXaml(const wchar_t* markup) {
    return xaml::Markup::XamlReader::Load(markup).as<T>();
}

controls::TextBlock caption(const winrt::hstring& text) {
    auto block = label(text, L"CaptionTextBlockStyle");
    block.Foreground(brush(L"TextFillColorSecondaryBrush"));
    return block;
}

// One chat's messages and the field to write in, as ConversationView.qml on Linux.
class ConversationView final : public View,
                               public std::enable_shared_from_this<ConversationView> {
public:
    ConversationView(std::shared_ptr<SessionModel> session,
                     std::shared_ptr<ConversationModel> model)
        : session_(std::move(session)), model_(std::move(model)) {}

    void build();
    xaml::UIElement element() const override { return root_; }

private:
    void buildList();
    void render();
    void syncMessages(const RowChange& change);
    void fillRow(const controls::Grid& grid, const ChatMessage& message) const;
    void scrollToEnd();
    void send();

    std::shared_ptr<SessionModel> session_;
    std::shared_ptr<ConversationModel> model_;
    controls::Grid root_;
    controls::InfoBar error_{nullptr};
    controls::TextBlock title_{nullptr};
    controls::Button invite_{nullptr};
    controls::ListView messages_;
    IObservableVector<IInspectable> items_{
        winrt::single_threaded_observable_vector<IInspectable>()};
    controls::ProgressRing loading_{nullptr};
    controls::TextBox draft_;
    controls::Button send_{nullptr};
    controls::Border voiceHost_;
    std::shared_ptr<View> voiceBar_;
    Connection changed_;
    Connection messagesChanged_;
};

void ConversationView::build() {
    root_.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));
    root_.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));
    root_.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));
    root_.RowDefinitions().Append(row(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    root_.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));

    controls::Grid header;
    header.Padding(xaml::ThicknessHelper::FromLengths(16, 12, 16, 8));
    header.ColumnSpacing(8);
    header.ColumnDefinitions().Append(column(1));
    header.ColumnDefinitions().Append(autoColumn());
    title_ = label(L"", L"SubtitleTextBlockStyle");
    title_.TextWrapping(xaml::TextWrapping::NoWrap);
    title_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    title_.VerticalAlignment(xaml::VerticalAlignment::Center);
    header.Children().Append(title_);
    invite_ = button(L"Invite");
    invite_.Click(weakly(*this, [](ConversationView& self) {
        showInvite(self.root_.XamlRoot(), self.session_->invite(self.model_->groupId()));
    }));
    controls::Grid::SetColumn(invite_, 1);
    header.Children().Append(invite_);
    root_.Children().Append(header);

    error_ = errorBar(std::weak_ptr<kannu::win::ViewModel>(model_));
    error_.Margin(xaml::ThicknessHelper::FromLengths(16, 0, 16, 8));
    controls::Grid::SetRow(error_, 1);
    root_.Children().Append(error_);

    controls::Grid::SetRow(voiceHost_, 2);
    root_.Children().Append(voiceHost_);

    buildList();

    loading_ = ring();
    loading_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    loading_.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetRow(loading_, 3);
    root_.Children().Append(loading_);

    controls::Grid composer;
    composer.Padding(xaml::ThicknessHelper::FromLengths(16, 8, 16, 16));
    composer.ColumnSpacing(8);
    composer.ColumnDefinitions().Append(column(1));
    composer.ColumnDefinitions().Append(autoColumn());
    draft_.PlaceholderText(L"Message");
    draft_.TextChanged(weakly(*this, [](ConversationView& self) {
        self.model_->setDraft(winrt::to_string(self.draft_.Text()));
    }));
    draft_.PreviewKeyDown(
        [weak = weak_from_this()](auto&&, xaml::Input::KeyRoutedEventArgs const& args) {
            if (args.Key() != winrt::Windows::System::VirtualKey::Enter) return;
            if (const auto self = weak.lock()) {
                args.Handled(true);
                self->send();
            }
        });
    composer.Children().Append(draft_);
    send_ = button(L"Send", true);
    send_.Click(weakly(*this, [](ConversationView& self) { self.send(); }));
    controls::Grid::SetColumn(send_, 1);
    composer.Children().Append(send_);
    controls::Grid::SetRow(composer, 4);
    root_.Children().Append(composer);

    changed_ = Connection(model_, model_->changed,
                          weakly(*this, [](ConversationView& self) { self.render(); }));
    messagesChanged_ = Connection(model_, model_->messages().changed,
                                  [weak = weak_from_this()](const RowChange& change) {
                                      if (const auto self = weak.lock()) self->syncMessages(change);
                                  });
    syncMessages({true});
    render();
    model_->observe();
}

void ConversationView::buildList() {
    messages_.ItemsSource(items_);
    messages_.ItemTemplate(gridTemplate());
    messages_.SelectionMode(controls::ListViewSelectionMode::None);
    messages_.IsItemClickEnabled(false);
    xaml::Automation::AutomationProperties::SetLabeledBy(messages_, title_);
    messages_.ItemsPanel(fromXaml<controls::ItemsPanelTemplate>(
        L"<ItemsPanelTemplate xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\">"
        L"<ItemsStackPanel ItemsUpdatingScrollMode=\"KeepLastItemInView\"/></ItemsPanelTemplate>"));
    messages_.ItemContainerStyle(fromXaml<xaml::Style>(
        L"<Style xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\" "
        L"TargetType=\"ListViewItem\">"
        L"<Setter Property=\"HorizontalContentAlignment\" Value=\"Stretch\"/>"
        L"<Setter Property=\"Padding\" Value=\"16,4,16,4\"/></Style>"));
    for (const auto* key : {L"ListViewItemBackgroundPointerOver", L"ListViewItemBackgroundPressed"})
        messages_.Resources().Insert(box_value(key),
                                     xaml::Media::SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    messages_.ContainerContentChanging(
        [weak = weak_from_this()](controls::ListViewBase const&,
                                  controls::ContainerContentChangingEventArgs const& args) {
            if (args.InRecycleQueue()) return;
            const auto self = weak.lock();
            if (!self) return;
            const auto& rows = self->model_->messages().rows();
            const auto index = static_cast<std::size_t>(args.ItemIndex());
            if (index >= rows.size()) return;
            const auto& message = rows[index];
            if (const auto grid = args.ItemContainer().ContentTemplateRoot().try_as<controls::Grid>())
                self->fillRow(grid, message);
            if (std::holds_alternative<SystemEvent>(message.content))
                nameRow(args.ItemContainer(), {texts::content(message.content)});
            else
                nameRow(args.ItemContainer(),
                        {message.isOwn ? winrt::hstring() : winrt::to_hstring(message.senderName),
                         texts::content(message.content), texts::time(message.sentAt),
                         message.delivery ? texts::delivery(*message.delivery) : winrt::hstring()});
            args.Handled(true);
            self->model_->appeared(message.id);
        });
    controls::Grid::SetRow(messages_, 3);
    root_.Children().Append(messages_);
}

void ConversationView::render() {
    showError(error_, *model_);
    const bool loaded = model_->isLoaded();
    title_.Text(loaded ? texts::title(model_->title()) : winrt::hstring());
    invite_.IsEnabled(model_->canInvite());
    loading_.Visibility(visible(!loaded));
    draft_.IsEnabled(loaded && !model_->isInvitation());
    const auto draft = winrt::to_hstring(model_->draft());
    if (draft_.Text() != draft) draft_.Text(draft);
    send_.IsEnabled(model_->canSend());
    if (const auto& voice = session_->voiceRoom(); voice && loaded && !voiceBar_) {
        voiceBar_ = voiceRoomBar(voice, model_->groupId());
        voiceHost_.Child(voiceBar_->element());
    }
}

void ConversationView::syncMessages(const RowChange& change) {
    const auto& rows = model_->messages().rows();
    const auto id = [&](std::size_t index) {
        return box_value(winrt::to_hstring(rows[index].id));
    };
    if (change.reset) {
        std::vector<IInspectable> ids;
        for (std::size_t i = 0; i < rows.size(); ++i) ids.push_back(id(i));
        items_.ReplaceAll(ids);
    } else {
        for (const auto index : change.changed)
            items_.SetAt(static_cast<uint32_t>(index), id(index));
        for (std::size_t i = rows.size() - change.appended; i < rows.size(); ++i)
            items_.Append(id(i));
    }
    if (change.reset || change.appended > 0) scrollToEnd();
}

void ConversationView::fillRow(const controls::Grid& grid, const ChatMessage& message) const {
    grid.Children().Clear();
    grid.ColumnDefinitions().Clear();

    if (std::holds_alternative<SystemEvent>(message.content)) {
        auto line = caption(texts::content(message.content));
        line.TextWrapping(xaml::TextWrapping::Wrap);
        line.TextAlignment(xaml::TextAlignment::Center);
        line.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        grid.Children().Append(line);
        return;
    }

    grid.ColumnDefinitions().Append(column(message.isOwn ? 1 : 3));
    grid.ColumnDefinitions().Append(column(message.isOwn ? 3 : 1));
    const int32_t side = message.isOwn ? 1 : 0;
    const auto alignment =
        message.isOwn ? xaml::HorizontalAlignment::Right : xaml::HorizontalAlignment::Left;

    controls::StackPanel bubble;
    bubble.Spacing(2);
    bubble.HorizontalAlignment(alignment);
    controls::Grid::SetColumn(bubble, side);
    if (!message.isOwn) {
        auto sender = label(winrt::to_hstring(message.senderName), L"CaptionTextBlockStyle");
        sender.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        bubble.Children().Append(sender);
    }

    controls::Border body;
    body.HorizontalAlignment(alignment);
    body.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(8));
    body.Padding(xaml::ThicknessHelper::FromLengths(12, 8, 12, 8));
    if (message.isOwn) {
        const auto accent = xaml::Application::Current()
                                .Resources()
                                .Lookup(box_value(L"SystemAccentColor"))
                                .as<winrt::Windows::UI::Color>();
        xaml::Media::SolidColorBrush fill(accent);
        fill.Opacity(0.25);
        body.Background(fill);
    } else {
        xaml::Media::SolidColorBrush fill(winrt::Windows::UI::Color{255, 128, 128, 128});
        fill.Opacity(0.15);
        body.Background(fill);
    }
    auto text = label(texts::content(message.content));
    text.TextWrapping(xaml::TextWrapping::Wrap);
    text.IsTextSelectionEnabled(true);
    if (std::holds_alternative<DeletedMessage>(message.content))
        text.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
    body.Child(text);
    bubble.Children().Append(body);

    controls::StackPanel footer;
    footer.Orientation(controls::Orientation::Horizontal);
    footer.Spacing(6);
    footer.HorizontalAlignment(alignment);
    footer.Children().Append(caption(texts::time(message.sentAt)));
    if (message.delivery) {
        auto delivery = caption(texts::delivery(*message.delivery));
        if (*message.delivery == Delivery::failed)
            delivery.Foreground(brush(L"SystemFillColorCriticalBrush"));
        footer.Children().Append(delivery);
    }
    bubble.Children().Append(footer);
    grid.Children().Append(bubble);
}

void ConversationView::scrollToEnd() {
    if (items_.Size() == 0) return;
    messages_.UpdateLayout();
    messages_.ScrollIntoView(items_.GetAt(items_.Size() - 1));
}

void ConversationView::send() {
    if (model_->canSend()) model_->send();
}

}  // namespace

std::shared_ptr<View> conversationView(std::shared_ptr<kannu::win::SessionModel> session,
                                       std::shared_ptr<kannu::win::ConversationModel> model) {
    auto view = std::make_shared<ConversationView>(std::move(session), std::move(model));
    view->build();
    return view;
}

}  // namespace kannu::app
