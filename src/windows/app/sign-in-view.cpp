#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using kannu::win::SignInModel;

// Marmot's checks on an existing key and the user's answers, as SignInView.qml on Linux.
class SignInView final : public View, public std::enable_shared_from_this<SignInView> {
public:
    explicit SignInView(std::shared_ptr<SignInModel> model) : model_(std::move(model)) {}

    void build();
    xaml::UIElement element() const override { return root_; }

private:
    void render();
    controls::StackPanel stepRow(const SignInProgress::Step& step);

    std::shared_ptr<SignInModel> model_;
    controls::Grid root_;
    controls::Button cancel_{nullptr};
    controls::InfoBar error_{nullptr};
    controls::StackPanel steps_;
    controls::Border proposal_{nullptr};
    controls::TextBlock proposalTitle_{nullptr};
    controls::StackPanel proposalRelays_;
    controls::TextBlock inconclusive_{nullptr};
    controls::Button approve_{nullptr};
    controls::Button discard_{nullptr};
    controls::Border deviceNotice_{nullptr};
    controls::TextBlock otherDevices_{nullptr};
    Connection changed_;
};

void SignInView::build() {
    controls::RowDefinition headerRow;
    headerRow.Height(xaml::GridLengthHelper::Auto());
    root_.RowDefinitions().Append(headerRow);
    root_.RowDefinitions().Append(controls::RowDefinition());

    controls::Grid header;
    header.Padding(xaml::ThicknessHelper::FromLengths(16, 12, 16, 12));
    header.ColumnDefinitions().Append(controls::ColumnDefinition());
    controls::ColumnDefinition cancelColumn;
    cancelColumn.Width(xaml::GridLengthHelper::Auto());
    header.ColumnDefinitions().Append(cancelColumn);
    auto title = label(L"Sign in", L"SubtitleTextBlockStyle");
    title.VerticalAlignment(xaml::VerticalAlignment::Center);
    header.Children().Append(title);
    cancel_ = button(L"Cancel");
    cancel_.Click(weakly(*this, [](SignInView& self) { self.model_->cancel(); }));
    controls::Grid::SetColumn(cancel_, 1);
    header.Children().Append(cancel_);
    root_.Children().Append(header);

    controls::StackPanel content;
    content.Spacing(16);
    content.MaxWidth(640);
    content.Padding(xaml::ThicknessHelper::FromLengths(16, 0, 16, 16));
    error_ = errorBar(std::weak_ptr<kannu::win::ViewModel>(model_));
    content.Children().Append(error_);

    controls::StackPanel checks;
    checks.Spacing(12);
    checks.Children().Append(heading(L"Checking your key"));
    steps_.Spacing(12);
    checks.Children().Append(steps_);
    checks.Children().Append(note(L"Kannu publishes nothing for this key before you approve it."));
    content.Children().Append(card(checks));

    controls::StackPanel proposal;
    proposal.Spacing(8);
    proposalTitle_ = heading(L"");
    proposal.Children().Append(proposalTitle_);
    proposalRelays_.Spacing(4);
    proposal.Children().Append(proposalRelays_);
    inconclusive_ = label(L"Not every relay answered, so a newer list of yours may exist somewhere. "
                          L"Approving replaces it at your own risk.",
                          L"BodyStrongTextBlockStyle");
    inconclusive_.TextWrapping(xaml::TextWrapping::Wrap);
    proposal.Children().Append(inconclusive_);
    controls::StackPanel answers;
    answers.Orientation(controls::Orientation::Horizontal);
    answers.Spacing(8);
    approve_ = button(L"Publish this list", true);
    approve_.Click(weakly(*this, [](SignInView& self) {
        self.model_->perform({SignInCommand::Kind::approveProposal});
    }));
    answers.Children().Append(approve_);
    discard_ = button(L"Discard");
    discard_.Click(weakly(*this, [](SignInView& self) {
        self.model_->perform({SignInCommand::Kind::discardProposal});
    }));
    answers.Children().Append(discard_);
    proposal.Children().Append(answers);
    proposal_ = card(proposal);
    content.Children().Append(proposal_);

    controls::StackPanel notice;
    notice.Spacing(8);
    notice.Children().Append(heading(L"Chats on this device"));
    auto restore = label(L"Signing in alone does not restore your existing chats or messages. If "
                         L"you use another device, keep its app and data until you have checked "
                         L"your chats here.");
    restore.TextWrapping(xaml::TextWrapping::Wrap);
    notice.Children().Append(restore);
    otherDevices_ = note(L"");
    notice.Children().Append(otherDevices_);
    deviceNotice_ = card(notice);
    content.Children().Append(deviceNotice_);

    controls::ScrollViewer scroll;
    scroll.Content(content);
    controls::Grid::SetRow(scroll, 1);
    root_.Children().Append(scroll);

    changed_ = Connection(model_, model_->changed,
                          weakly(*this, [](SignInView& self) { self.render(); }));
    render();
    model_->run();
}

controls::StackPanel SignInView::stepRow(const SignInProgress::Step& step) {
    controls::StackPanel row;
    row.Spacing(4);

    controls::Grid line;
    line.ColumnSpacing(8);
    line.ColumnDefinitions().Append(controls::ColumnDefinition());
    for (int i = 0; i < 2; ++i) {
        controls::ColumnDefinition column;
        column.Width(xaml::GridLengthHelper::Auto());
        line.ColumnDefinitions().Append(column);
    }
    line.Children().Append(label(texts::step(step.kind)));
    if (step.status == SignInProgress::Status::checking) {
        auto checking = ring(20);
        controls::Grid::SetColumn(checking, 1);
        line.Children().Append(checking);
    }
    const bool answer = kannu::win::needsAnswer(step);
    auto status = label(texts::status(step.status),
                        answer ? L"BodyStrongTextBlockStyle" : L"BodyTextBlockStyle");
    if (!answer) status.Foreground(brush(L"TextFillColorSecondaryBrush"));
    controls::Grid::SetColumn(status, 2);
    line.Children().Append(status);
    row.Children().Append(line);

    for (const auto problem : step.problems) {
        auto text = note(texts::signInProblem(problem));
        text.Style(style(L"CaptionTextBlockStyle"));
        text.Foreground(brush(L"TextFillColorSecondaryBrush"));
        text.TextWrapping(xaml::TextWrapping::Wrap);
        row.Children().Append(text);
    }
    if (answer && !step.actions.empty()) {
        controls::StackPanel actions;
        actions.Orientation(controls::Orientation::Horizontal);
        actions.Spacing(8);
        for (const auto action : step.actions) {
            auto choice = button(texts::action(action));
            choice.IsEnabled(!model_->isWorking());
            choice.Click(weakly(*this, [action, kind = step.kind](SignInView& self) {
                self.model_->performAction(action, kind);
            }));
            actions.Children().Append(choice);
        }
        row.Children().Append(actions);
    }
    return row;
}

void SignInView::render() {
    const auto& progress = model_->progress();
    const bool working = model_->isWorking();
    cancel_.IsEnabled(!working);
    showError(error_, *model_);

    steps_.Children().Clear();
    for (const auto& step : progress.steps) steps_.Children().Append(stepRow(step));

    proposal_.Visibility(visible(progress.proposal.has_value()));
    proposalRelays_.Children().Clear();
    if (progress.proposal) {
        proposalTitle_.Text(progress.proposal->step == SignInProgress::StepKind::inboxRelays
                                ? L"Proposed inbox relays"
                                : L"Proposed relays");
        for (const auto& relay : progress.proposal->relays)
            proposalRelays_.Children().Append(key(winrt::to_hstring(relay)));
        inconclusive_.Visibility(visible(progress.proposal->isInconclusive));
    }
    approve_.IsEnabled(!working);
    discard_.IsEnabled(!working);

    deviceNotice_.Visibility(visible(model_->showsDeviceNotice()));
    otherDevices_.Text(texts::otherDevices(progress.otherDevices));
}

}  // namespace

std::shared_ptr<View> signInView(std::shared_ptr<kannu::win::SignInModel> model) {
    auto view = std::make_shared<SignInView>(std::move(model));
    view->build();
    return view;
}

}  // namespace kannu::app
