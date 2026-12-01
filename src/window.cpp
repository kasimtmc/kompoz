#include <kompoz/host.hpp>
#include <kompoz/state.hpp>
#include <kompoz/window.hpp>

#include <atomic>

namespace kompoz {

struct WindowState::Data {
    MutableState<Size> size;
    MutableState<bool> minimized;
    MutableState<WindowPlacement> placement;
    MutableState<int> frontRequests = mutableStateOf(0);  // toFront's, counted: the app core does each once
};

WindowState::WindowState(Size size, bool isMinimized, WindowPlacement placement)
    : data_(std::make_shared<Data>(Data{mutableStateOf(size), mutableStateOf(isMinimized), mutableStateOf(placement)})) {}
Size WindowState::size() const { return data_->size.get(); }
void WindowState::setSize(Size size) const { data_->size.set(size); }
bool WindowState::isMinimized() const { return data_->minimized.get(); }
void WindowState::setIsMinimized(bool minimized) const { data_->minimized.set(minimized); }
WindowPlacement WindowState::placement() const { return data_->placement.get(); }
void WindowState::setPlacement(WindowPlacement placement) const { data_->placement.set(placement); }
int WindowState::toFrontRequests() const {
    return data_->frontRequests.peek();
}
void WindowState::toFront() const {
    data_->minimized.set(false);
    data_->frontRequests.set(data_->frontRequests.peek() + 1);
}

WindowState detail::rememberWindowState(Size size, bool isMinimized, WindowPlacement placement, CallSite site) {
    return remember([&] { return WindowState(size, isMinimized, placement); }, site);
}

void detail::Window(std::function<void()> onCloseRequest, std::optional<WindowState> state, bool visible, std::string title,
                    const Content& content, std::optional<WindowPopup> popup, bool undecorated, bool transparent, CallSite site) {
    KompozableScope scope(site);
    static std::atomic<uint64_t> next{1};
    auto& request = remember([] {
        auto r = std::make_shared<WindowRequest>();
        r->id = next++;
        return r;
    });
    WindowState own = remember([] { return WindowState(); });
    KompozHost& host = Kompozer::require().host();
    // Kept up to date as the caller recomposes: the latest close request, content and composition
    // locals (the window's composition reads contentChanges, so it recomposes with them).
    bool changed = request->title != title || request->visible != visible;
    request->title = std::move(title);
    request->visible = visible;
    request->state = state.value_or(own);
    request->onCloseRequest = std::move(onCloseRequest);
    request->popup = std::move(popup);
    request->undecorated = undecorated || transparent;  // (Compose Desktop: transparent windows are undecorated)
    request->transparent = transparent;
    KompozitionLocalContext locals = currentKompozitionLocalContext();
    request->content = [locals, content] { KompozitionLocalProvider(locals, content); };
    SideEffect([request, changed, &host] {
        request->contentChanges.set(request->contentChanges.peek() + 1);
        if (changed) host.windowRequestChanged();
    });
    DisposableEffect(0, [request, &host]() -> std::function<void()> {
        host.addWindowRequest(request);
        return [request, &host] { host.removeWindowRequest(request.get()); };
    });
}

} // namespace kompoz
