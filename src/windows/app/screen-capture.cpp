#include "pch.h"

#include "screen-capture.h"

#include <d3d11.h>
#include <dxgi.h>
#include <shobjidl.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Graphics.DirectX.h>

#include <condition_variable>
#include <future>
#include <thread>

#include "kannu/models.h"

namespace kannu::app {

namespace {

namespace capturing = winrt::Windows::Graphics::Capture;
namespace directx = winrt::Windows::Graphics::DirectX;
using winrt::Microsoft::UI::Dispatching::DispatcherQueue;
using winrt::Windows::Foundation::AsyncStatus;
using winrt::Windows::Graphics::SizeInt32;
using Clock = std::chrono::steady_clock;

// One picture waits, one is read, and one is free for Windows to draw the next in.
constexpr int buffers = 3;
constexpr auto pixelFormat = directx::DirectXPixelFormat::B8G8R8A8UIntNormalized;

kannu::Error unavailable(const winrt::hresult_error& error) {
    return kannu::Error(kannu::Error::Code::screenUnavailable, winrt::to_string(error.message()));
}

winrt::com_ptr<ID3D11Device> makeDevice() {
    winrt::com_ptr<ID3D11Device> device;
    const auto make = [&](D3D_DRIVER_TYPE type) {
        return D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr,
                                 0, D3D11_SDK_VERSION, device.put(), nullptr, nullptr);
    };
    if (FAILED(make(D3D_DRIVER_TYPE_HARDWARE))) winrt::check_hresult(make(D3D_DRIVER_TYPE_WARP));
    return device;
}

directx::Direct3D11::IDirect3DDevice forWinRt(const winrt::com_ptr<ID3D11Device>& device) {
    winrt::com_ptr<::IInspectable> made;
    winrt::check_hresult(
        CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), made.put()));
    return made.as<directx::Direct3D11::IDirect3DDevice>();
}

std::wstring titleOf(HWND hwnd) {
    std::wstring title(static_cast<std::size_t>(GetWindowTextLengthW(hwnd)) + 1, L'\0');
    title.resize(static_cast<std::size_t>(
        GetWindowTextW(hwnd, title.data(), static_cast<int>(title.size()))));
    return title;
}

// Whether a window is one of the program that shows Windows' picker.
bool isOfPicker(HWND hwnd) {
    DWORD id = 0;
    GetWindowThreadProcessId(hwnd, &id);
    const winrt::handle process{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id)};
    wchar_t file[MAX_PATH]{};
    DWORD length = MAX_PATH;
    if (!process || !QueryFullProcessImageNameW(process.get(), 0, file, &length)) return false;
    constexpr std::wstring_view name = L"\\CapturePicker.exe";
    const std::wstring_view whole(file, length);
    return whole.size() >= name.size() &&
           CompareStringOrdinal(whole.data() + whole.size() - name.size(),
                                static_cast<int>(name.size()), name.data(),
                                static_cast<int>(name.size()), TRUE) == CSTR_EQUAL;
}

// Asks the picker that names this program in its title to close, as its own Cancel does. Its frame
// is a window of the desktop's, and the picker is inside.
void closePicker(const std::wstring& program) {
    EnumWindows(
        [](HWND frame, LPARAM name) -> BOOL {
            if (!IsWindowVisible(frame) ||
                titleOf(frame).find(*reinterpret_cast<const std::wstring*>(name)) ==
                    std::wstring::npos)
                return TRUE;
            bool holdsPicker = false;
            EnumChildWindows(
                frame,
                [](HWND inside, LPARAM found) -> BOOL {
                    if (!isOfPicker(inside)) return TRUE;
                    *reinterpret_cast<bool*>(found) = true;
                    return FALSE;
                },
                reinterpret_cast<LPARAM>(&holdsPicker));
            if (holdsPicker) PostMessageW(frame, WM_CLOSE, 0, 0);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&program));
}

}  // namespace

// Windows' picker, until the person is done with it or a stop takes it down.
class CapturedScreenSource::Pick : public std::enable_shared_from_this<Pick> {
public:
    explicit Pick(DispatcherQueue queue) : queue_(std::move(queue)) {}

    // Empty when nothing was picked. Blocks until it is over.
    capturing::GraphicsCaptureItem run(const std::function<HWND()>& owner) {
        const bool isAsked = queue_.TryEnqueue([pick = shared_from_this(), owner] {
            try {
                pick->show(owner());
            } catch (const winrt::hresult_error&) {
                pick->end(nullptr, std::current_exception());
            }
        });
        if (!isAsked) return nullptr;
        std::unique_lock lock(mutex_);
        wakes_.wait(lock, [this] { return isOver_; });
        if (failure_) std::rethrow_exception(failure_);
        return item_;
    }

    void cancel() {
        end(nullptr);
        queue_.TryEnqueue([pick = shared_from_this()] { pick->takeDown(); });
    }

private:
    void show(HWND owner) {
        capturing::GraphicsCapturePicker picker;
        winrt::check_hresult(picker.as<::IInitializeWithWindow>()->Initialize(owner));
        {
            std::lock_guard lock(mutex_);
            if (isOver_) return;
        }
        program_ = titleOf(owner);
        isShown_ = true;
        picker.PickSingleItemAsync().Completed([pick = shared_from_this()](const auto& done,
                                                                          AsyncStatus status) {
            pick->isShown_ = false;
            try {
                pick->end(status == AsyncStatus::Canceled ? nullptr : done.GetResults());
            } catch (const winrt::hresult_error&) {
                pick->end(nullptr, std::current_exception());
            }
        });
    }

    // On the queue's thread. Cancelling the operation would leave the window on the screen, and
    // Kannu's own shut under it. The window comes up some time after it was asked for.
    void takeDown() {
        if (!isShown_) return;
        closePicker(program_);
        const auto timer = queue_.CreateTimer();
        timer.Interval(std::chrono::milliseconds(100));
        timer.Tick([pick = shared_from_this(), looks = 0](const auto& again, auto&&) mutable {
            if (!pick->isShown_ || ++looks > 100) return again.Stop();
            closePicker(pick->program_);
        });
        timer.Start();
    }

    // The first to say so ends it.
    void end(capturing::GraphicsCaptureItem item, std::exception_ptr failure = nullptr) {
        std::lock_guard lock(mutex_);
        if (std::exchange(isOver_, true)) return;
        item_ = std::move(item);
        failure_ = std::move(failure);
        wakes_.notify_all();
    }

    const DispatcherQueue queue_;
    // Kannu's name as its window has it.
    std::wstring program_;
    std::atomic<bool> isShown_ = false;
    std::mutex mutex_;
    std::condition_variable wakes_;
    capturing::GraphicsCaptureItem item_{nullptr};
    std::exception_ptr failure_;
    bool isOver_ = false;
};

// One share, on a thread of its own that hands over at most as many pictures a second as asked
// for, each time the newest.
class CapturedScreenSource::Capture {
public:
    Capture(capturing::GraphicsCaptureItem item, const std::atomic<int>& rate,
            std::function<void(const kannu::ScreenPicture&)> onPicture,
            std::function<void()> onEnded)
        : item_(std::move(item)),
          rate_(rate),
          onPicture_(std::move(onPicture)),
          onEnded_(std::move(onEnded)) {
        std::promise<void> begun;
        auto begins = begun.get_future();
        thread_ = std::thread([this, begun = std::move(begun)]() mutable { run(begun); });
        try {
            begins.get();
        } catch (...) {
            thread_.join();
            throw;
        }
    }
    ~Capture() {
        inbox_->end(&Inbox::isStopped);
        thread_.join();
    }

private:
    // What Windows' threads leave for the capture's own. Theirs may still run after the capture
    // stopped listening.
    struct Inbox {
        std::mutex mutex;
        std::condition_variable wakes;
        capturing::Direct3D11CaptureFrame newest{nullptr};
        bool isStopped = false;
        bool hasEnded = false;

        void take(const capturing::Direct3D11CaptureFramePool& pool) {
            std::lock_guard lock(mutex);
            // The pool may be closed by then.
            if (isOver()) return;
            const auto frame = pool.TryGetNextFrame();
            if (!frame) return;
            // Closing one gives its buffer back.
            if (const auto passed = std::exchange(newest, frame)) passed.Close();
            wakes.notify_one();
        }
        void end(bool Inbox::*how) {
            std::lock_guard lock(mutex);
            this->*how = true;
            wakes.notify_one();
        }
        bool isOver() const { return isStopped || hasEnded; }
    };

    void run(std::promise<void>& begun);
    void send(const capturing::Direct3D11CaptureFrame& frame, const SizeInt32& size);

    const capturing::GraphicsCaptureItem item_;
    const std::atomic<int>& rate_;
    const std::function<void(const kannu::ScreenPicture&)> onPicture_;
    const std::function<void()> onEnded_;
    const std::shared_ptr<Inbox> inbox_ = std::make_shared<Inbox>();
    winrt::com_ptr<ID3D11Device> device_;
    winrt::com_ptr<ID3D11DeviceContext> context_;
    // Where the processor reads a picture, as large as the last one.
    winrt::com_ptr<ID3D11Texture2D> readable_;
    std::thread thread_;
};

void CapturedScreenSource::Capture::run(std::promise<void>& begun) {
    bool hasBegun = false;
    try {
        device_ = makeDevice();
        device_->GetImmediateContext(context_.put());
        const auto device = forWinRt(device_);
        auto size = item_.Size();
        const auto pool = capturing::Direct3D11CaptureFramePool::CreateFreeThreaded(
            device, pixelFormat, buffers, size);
        const auto session = pool.CreateCaptureSession(item_);
        auto arrives = pool.FrameArrived(
            winrt::auto_revoke, [inbox = inbox_](const auto& from, auto&&) {
                try {
                    inbox->take(from);
                } catch (const winrt::hresult_error&) {
                    // The graphics card is gone, as the capture's own thread finds too.
                }
            });
        const auto closes = item_.Closed(
            winrt::auto_revoke, [inbox = inbox_](auto&&, auto&&) { inbox->end(&Inbox::hasEnded); });
        session.StartCapture();
        hasBegun = true;
        begun.set_value();

        auto due = Clock::now();
        std::unique_lock lock(inbox_->mutex);
        for (;;) {
            inbox_->wakes.wait(lock, [&] { return inbox_->isOver() || inbox_->newest; });
            if (inbox_->wakes.wait_until(lock, due, [&] { return inbox_->isOver(); })) break;
            const auto frame = std::exchange(inbox_->newest, nullptr);
            lock.unlock();
            const auto pause = std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(1.0 / std::max(1, rate_.load())));
            due = std::max(due + pause, Clock::now());
            const auto content = frame.ContentSize();
            send(frame, content);
            frame.Close();
            if (content != size && content.Width > 0 && content.Height > 0) {
                size = content;
                pool.Recreate(device, pixelFormat, buffers, size);
            }
            lock.lock();
        }
        inbox_->newest = nullptr;
        lock.unlock();
        // A closed pool answers this with an exception that nothing can catch.
        arrives.revoke();
        session.Close();
        pool.Close();
    } catch (const winrt::hresult_error& error) {
        // The graphics card may go in the middle of a share, as when its driver is updated.
        if (!hasBegun) return begun.set_exception(std::make_exception_ptr(unavailable(error)));
        inbox_->end(&Inbox::hasEnded);
    }
    {
        std::lock_guard lock(inbox_->mutex);
        if (inbox_->isStopped) return;
    }
    onEnded_();
}

void CapturedScreenSource::Capture::send(const capturing::Direct3D11CaptureFrame& frame,
                                         const SizeInt32& size) {
    winrt::com_ptr<ID3D11Texture2D> texture;
    winrt::check_hresult(
        frame.Surface()
            .as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>()
            ->GetInterface(IID_PPV_ARGS(texture.put())));
    D3D11_TEXTURE2D_DESC all{};
    texture->GetDesc(&all);
    // A window that grew is cut at the edge of the buffer until the pool has larger ones, and past
    // the content of one that shrank lies what was there before.
    const auto width = std::min<UINT>(all.Width, std::max(0, size.Width));
    const auto height = std::min<UINT>(all.Height, std::max(0, size.Height));
    if (width == 0 || height == 0) return;
    D3D11_TEXTURE2D_DESC last{};
    if (readable_) readable_->GetDesc(&last);
    if (last.Width != width || last.Height != height) {
        auto wanted = all;
        wanted.Width = width;
        wanted.Height = height;
        wanted.Usage = D3D11_USAGE_STAGING;
        wanted.BindFlags = 0;
        wanted.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        wanted.MiscFlags = 0;
        readable_ = nullptr;
        winrt::check_hresult(device_->CreateTexture2D(&wanted, nullptr, readable_.put()));
    }
    const D3D11_BOX content{0, 0, 0, width, height, 1};
    context_->CopySubresourceRegion(readable_.get(), 0, 0, 0, 0, texture.get(), 0, &content);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    winrt::check_hresult(context_->Map(readable_.get(), 0, D3D11_MAP_READ, 0, &mapped));
    onPicture_({static_cast<int>(width), static_cast<int>(height),
                static_cast<int>(mapped.RowPitch), static_cast<const std::uint8_t*>(mapped.pData)});
    context_->Unmap(readable_.get(), 0);
}

CapturedScreenSource::CapturedScreenSource(DispatcherQueue queue, std::function<HWND()> owner)
    : queue_(std::move(queue)), owner_(std::move(owner)) {}

CapturedScreenSource::~CapturedScreenSource() {
    stop();
}

bool CapturedScreenSource::start(std::function<void(const kannu::ScreenPicture&)> onPicture,
                                 std::function<void()> onEnded) {
    stop();
    try {
        if (!capturing::GraphicsCaptureSession::IsSupported())
            throw kannu::Error(kannu::Error::Code::screenUnavailable, "capture is not supported");
        const auto pick = std::make_shared<Pick>(queue_);
        {
            std::lock_guard lock(mutex_);
            pick_ = pick;
        }
        const auto item = pick->run(owner_);
        if (!item) return false;
        auto capture =
            std::make_unique<Capture>(item, rate_, std::move(onPicture), std::move(onEnded));
        std::lock_guard lock(mutex_);
        capture_ = std::move(capture);
        return true;
    } catch (const winrt::hresult_error& error) {
        throw unavailable(error);
    }
}

void CapturedScreenSource::stop() {
    std::unique_ptr<Capture> ended;
    std::shared_ptr<Pick> pick;
    {
        std::lock_guard lock(mutex_);
        ended = std::move(capture_);
        pick = std::exchange(pick_, nullptr);
    }
    if (pick) pick->cancel();
}

}  // namespace kannu::app
