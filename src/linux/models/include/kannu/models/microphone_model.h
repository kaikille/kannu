#pragma once

#include <QTimer>

#include <chrono>
#include <functional>
#include <memory>

#include "kannu/call_engine.h"
#include "kannu/microphone_test.h"
#include "kannu/models/view_model.h"

namespace kannu::models {

// How loud the microphone is while the menu with its choices is open, and the test in which a person
// hears it as the others would. error says why a test did not start or ended by itself. The rules
// are kannu_core's MicrophoneTest.
class MicrophoneModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("CallChoicesModel makes it")
    // In decibels below the loudest there is, as CallChoicesModel's quietest. -1 while the
    // microphone is not open.
    Q_PROPERTY(int loudness READ loudness NOTIFY levelChanged)
    // Whether the sound goes out, or would outside a test.
    Q_PROPERTY(bool isSending READ isSending NOTIFY levelChanged)
    Q_PROPERTY(KannuEnums::MicrophoneTest test READ test NOTIFY testChanged)
    // Whether the microphone gives no sound at all.
    Q_PROPERTY(bool isSilent READ isSilent NOTIFY testChanged)
    // Set while the menu is open. Closing it ends the test.
    Q_PROPERTY(bool isShown READ isShown WRITE setShown NOTIFY isShownChanged)

public:
    MicrophoneModel(MicrophoneTest::MakeEngine makeEngine, std::shared_ptr<CallChoices> choices,
                    MicrophoneTest::Timing timing = {}, QObject* parent = nullptr);

    int loudness() const { return level_.loudness.value_or(-1); }
    bool isSending() const { return level_.isSending; }
    KannuEnums::MicrophoneTest test() const { return KannuEnums::MicrophoneTest(state_.phase); }
    bool isSilent() const { return state_.isSilent; }
    bool isShown() const { return isShown_; }

    Q_INVOKABLE void startTest();
    Q_INVOKABLE void stopTest() { test_.stop(); }
    void setShown(bool isShown);
    // Of the room this device is in, empty in none. It is asked while no test runs.
    void setRoom(std::function<MicrophoneLevel()> level);

signals:
    void levelChanged();
    void testChanged();
    void isShownChanged();

private:
    void install(const MicrophoneTest::State& state);
    void follow();
    void look();

    MicrophoneTest test_;
    MicrophoneTest::State state_;
    std::unique_ptr<Subscription> changes_;
    std::function<MicrophoneLevel()> room_;
    MicrophoneLevel level_;
    QTimer nextLook_;
    bool isShown_ = false;
};

}  // namespace kannu::models
