#include "kannu/models/view_model.h"

namespace kannu::models {

KannuEnums::ErrorCode errorCode(Error::Code code) {
    using Code = KannuEnums::ErrorCode;
    switch (code) {
    case Error::Code::storageBusy:
        return Code::StorageBusy;
    case Error::Code::invalidMemberReference:
        return Code::InvalidMemberReference;
    case Error::Code::invalidSecretKey:
        return Code::InvalidSecretKey;
    case Error::Code::accountAlreadyOnDevice:
        return Code::AccountAlreadyOnDevice;
    case Error::Code::notReady:
        return Code::NotReady;
    case Error::Code::microphoneUnavailable:
        return Code::MicrophoneUnavailable;
    case Error::Code::screenNotPicked:
        return Code::ScreenNotPicked;
    case Error::Code::screenUnavailable:
        return Code::ScreenUnavailable;
    case Error::Code::guestRelaysUnreachable:
        return Code::GuestRelaysUnreachable;
    case Error::Code::other:
        break;
    }
    return Code::Other;
}

KannuEnums::LinkState linkState(const std::optional<CallLinkState>& link) {
    if (!link) return KannuEnums::LinkState::None;
    switch (*link) {
    case CallLinkState::connecting:
        return KannuEnums::LinkState::Connecting;
    case CallLinkState::connected:
        return KannuEnums::LinkState::Connected;
    case CallLinkState::failed:
        break;
    }
    return KannuEnums::LinkState::Failed;
}

void ViewModel::clearError() {
    if (error_ == KannuEnums::ErrorCode::None) return;
    error_ = KannuEnums::ErrorCode::None;
    errorDetail_.clear();
    emit errorChanged();
}

void ViewModel::fail(const Error& error) {
    error_ = errorCode(error.code());
    errorDetail_ = error_ == KannuEnums::ErrorCode::Other ? QString::fromUtf8(error.what())
                                                         : QString();
    emit errorChanged();
}

}  // namespace kannu::models
