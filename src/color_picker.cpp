// Color pickers (color_picker.hpp: colorpicker-compose's).

#include <kompoz/color_picker.hpp>
#include <kompoz/gestures.hpp>
#include <kompoz/state.hpp>
#include <kompoz/widgets.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kompoz {

namespace detail {

std::string hexCode(Color color) {
    auto hex = [](float c) {
        static const char* digits = "0123456789abcdef";
        int v = std::clamp(int(c * 255), 0, 255);
        return std::string{digits[v / 16], digits[v % 16]};
    };
    return hex(color.alpha()) + hex(color.red()) + hex(color.green()) + hex(color.blue());
}

std::array<float, 3> toHSV(Color color) {
    float r = color.red(), g = color.green(), b = color.blue();
    float cmax = std::max({r, g, b}), cmin = std::min({r, g, b}), diff = cmax - cmin;
    float h = diff == 0 ? 0.f
              : cmax == r ? std::fmod(60 * ((g - b) / diff) + 360, 360.f)
              : cmax == g ? std::fmod(60 * ((b - r) / diff) + 120, 360.f)
                          : std::fmod(60 * ((r - g) / diff) + 240, 360.f);
    return {h, cmax == 0 ? 0.f : diff / cmax, cmax};
}

} // namespace detail

namespace {

constexpr float kPi = std::numbers::pi_v<float>;
float angleToHue(float angle) { return std::fmod(-angle * 180 / kPi + 360, 360.f); }
float hueToAngle(float hue) { return -hue * kPi / 180; }
Offset fromAngle(float radians, float magnitude) { return {std::cos(radians) * magnitude, std::sin(radians) * magnitude}; }
Offset hsvToCoord(float h, float s, Offset center) { return fromAngle(hueToAngle(h), s * std::min(center.x, center.y)) + center; }

// colorpicker-compose's SliderAttachment: how many sliders of a kind use the controller.
struct SliderAttachment {
    int count = 0;
    bool isAttached() const { return count > 0; }
    bool attach() { return count++ == 0; }
    bool detach() {
        if (count == 0 || --count > 0) return false;
        return true;
    }
};

} // namespace

struct ColorPickerController::Data {
    Size canvasSize;
    MutableState<Offset> selectedPoint{Offset{}};
    MutableState<Color> selectedColor{colors::Transparent};
    MutableState<Color> pureSelectedColor{colors::Transparent};
    MutableState<float> alpha{1}, brightness{1}, saturation{1};
    MutableState<std::optional<ImageBitmap>> paletteBitmap{std::nullopt}, wheelBitmap{std::nullopt};
    MutableState<std::optional<int64_t>> debounce{std::nullopt};
    MutableState<float> wheelRadius{12};
    MutableState<Paint> wheelPaint{Paint{.color = colors::White}};
    MutableState<bool> enabled{true};
    SliderAttachment alphaSliders, brightnessSliders, saturationSliders;
    MutableState<int> reviseTick{0};
    MutableStateFlow<std::optional<ColorEnvelope>> colorEvents{std::nullopt};
    std::function<std::optional<std::pair<Color, Offset>>(Offset)> coordToColor;
    bool isSetUp = false;
    std::optional<Color> pendingColor;

    bool isReady() const { return coordToColor && canvasSize.width != 0 && canvasSize.height != 0; }
    void revise() { reviseTick.set(reviseTick.peek() + 1); }

    // A new canvas size: the point scaled with it (the center the first time).
    void setCanvasSize(Size value) {
        Size previous = canvasSize;
        if (value == previous) return;
        canvasSize = value;
        if (previous.width == 0 || previous.height == 0) {
            selectedPoint.set({value.width / 2, value.height / 2});
            return;
        }
        Offset current = selectedPoint.peek();
        Offset scaled{current.x * value.width / previous.width, current.y * value.height / previous.height};
        auto picked = coordToColor ? coordToColor(scaled) : std::nullopt;
        selectedPoint.set(picked ? picked->second : scaled);
    }

    Color applyHSVFactors(Color color) const {
        auto [h, s, v] = detail::toHSV(color);
        float actualS = saturationSliders.isAttached() ? saturation.peek() : s;
        float actualV = brightnessSliders.isAttached() ? brightness.peek() : v;
        return Color::hsv(h, actualS, actualV, alphaSliders.isAttached() ? alpha.peek() : 1);
    }

    void notifyColorChanged(bool fromUser, ColorChangeSource source = ColorChangeSource::Programmatic) {
        Color color = selectedColor.peek();
        colorEvents.setValue(ColorEnvelope{color, detail::hexCode(color), fromUser, source});
    }
    void onAttachmentChanged(bool changed) {
        if (!changed || !enabled.peek()) return;
        Color color = applyHSVFactors(pureSelectedColor.peek());
        if (selectedColor.peek() != color) {
            selectedColor.set(color);
            notifyColorChanged(false);
        }
    }

    bool selectByCoordinate(Offset point) {
        if (!enabled.peek() || !coordToColor) return false;
        auto picked = coordToColor(point);
        if (!picked) return false;
        selectedPoint.set(picked->second);
        if (pureSelectedColor.peek() == picked->first) return false;
        selectedColor.set(applyHSVFactors(picked->first));
        pureSelectedColor.set(picked->first);
        return true;
    }
    bool setAlpha(float a) {
        if (!enabled.peek() || alpha.peek() == a) return false;
        alpha.set(a);
        selectedColor.set(selectedColor.peek().copy(a));
        return true;
    }
    bool setHue(float hue) {
        if (!enabled.peek()) return false;
        Color color = Color::hsv(hue * 360, 1, 1);
        selectedColor.set(applyHSVFactors(color));
        pureSelectedColor.set(color);
        return true;
    }
    bool setBrightness(float b) {
        if (!enabled.peek() || brightness.peek() == b) return false;
        brightness.set(b);
        auto [h, s, v] = detail::toHSV(pureSelectedColor.peek());
        float actualS = saturationSliders.isAttached() ? saturation.peek() : s;
        selectedColor.set(Color::hsv(h, actualS, b, alpha.peek()));
        return true;
    }
    bool setSaturation(float s) {
        if (!enabled.peek() || saturation.peek() == s) return false;
        saturation.set(s);
        auto [h, s0, v] = detail::toHSV(pureSelectedColor.peek());
        float actualV = brightnessSliders.isAttached() ? brightness.peek() : v;
        selectedColor.set(Color::hsv(h, s, actualV, alpha.peek()));
        return true;
    }

    // A picker's way from a point to a color (and the point it settles on); the point picked
    // (kept when set up again), and a color asked for before it was ready.
    void setup(Offset initialPosition, std::function<std::optional<std::pair<Color, Offset>>(Offset)> coordinateToColor, ColorPickerController self) {
        coordToColor = std::move(coordinateToColor);
        Offset position = isSetUp ? selectedPoint.peek() : initialPosition;
        isSetUp = true;
        self.selectByCoordinate(position, false);
        if (auto color = std::exchange(pendingColor, std::nullopt)) self.selectByColor(*color, false);
        revise();
    }
};

ColorPickerController::ColorPickerController() : data_(std::make_shared<Data>()) {}

Offset ColorPickerController::selectedPoint() const { return data_->selectedPoint.get(); }
Color ColorPickerController::selectedColor() const { return data_->selectedColor.get(); }
std::optional<ImageBitmap> ColorPickerController::paletteBitmap() const { return data_->paletteBitmap.get(); }
std::optional<ImageBitmap> ColorPickerController::wheelBitmap() const { return data_->wheelBitmap.get(); }
void ColorPickerController::setWheelBitmap(std::optional<ImageBitmap> bitmap) const { data_->wheelBitmap.set(std::move(bitmap)); }
std::optional<int64_t> ColorPickerController::debounceDuration() const { return data_->debounce.get(); }
void ColorPickerController::setDebounceDuration(std::optional<int64_t> millis) const { data_->debounce.set(millis); }
float ColorPickerController::wheelRadius() const { return data_->wheelRadius.get(); }
void ColorPickerController::setWheelRadius(float radius) const {
    data_->wheelRadius.set(radius);
    data_->revise();
}
Paint ColorPickerController::wheelPaint() const { return data_->wheelPaint.get(); }
void ColorPickerController::setWheelPaint(Paint paint) const {
    data_->wheelPaint.set(std::move(paint));
    data_->revise();
}
Color ColorPickerController::wheelColor() const { return data_->wheelPaint.get().color; }
void ColorPickerController::setWheelColor(Color color) const {
    Paint p = data_->wheelPaint.peek();
    p.color = color;
    setWheelPaint(p);
}
float ColorPickerController::wheelAlpha() const { return data_->wheelPaint.get().color.alpha(); }
void ColorPickerController::setWheelAlpha(float alpha) const {
    Paint p = data_->wheelPaint.peek();
    p.color = p.color.copy(alpha);
    setWheelPaint(p);
}
bool ColorPickerController::enabled() const { return data_->enabled.get(); }
void ColorPickerController::setEnabled(bool enabled) const { data_->enabled.set(enabled); }

Flow<ColorEnvelope> ColorPickerController::getColorFlow(int64_t debounceDuration) const {
    int64_t millis = data_->debounce.peek().value_or(debounceDuration);
    MutableStateFlow<std::optional<ColorEnvelope>> events = data_->colorEvents;
    Flow<ColorEnvelope> flow([events](FlowCollector<ColorEnvelope> emit) -> Task {
        co_await events.collect([emit](const std::optional<ColorEnvelope>& e) -> Task {
            if (e) co_await emit(*e);
        });
    });
    return millis > 0 ? flow.debounce(std::chrono::milliseconds(millis)) : flow;
}

void ColorPickerController::selectByCoordinate(float x, float y, bool fromUser) const { selectByCoordinate(Offset{x, y}, fromUser); }
void ColorPickerController::selectByCoordinate(Offset point, bool fromUser, ColorChangeSource source) const {
    if (data_->selectByCoordinate(point)) data_->notifyColorChanged(fromUser, source);
}
void ColorPickerController::selectCenter(bool fromUser) const {
    selectByCoordinate(Offset{data_->canvasSize.width / 2, data_->canvasSize.height / 2}, fromUser);
}
void ColorPickerController::selectByColor(Color color, bool fromUser) const {
    auto [h, s, v] = detail::toHSV(color);
    selectByHsv(h, s, v, color.alpha(), fromUser);
}
void ColorPickerController::selectByHsv(std::array<float, 3> hsv, float alpha, bool fromUser) const { selectByHsv(hsv[0], hsv[1], hsv[2], alpha, fromUser); }
void ColorPickerController::selectByHsv(float h, float s, float v, float alpha, bool fromUser) const {
    Data& d = *data_;
    if (!d.isReady()) {
        d.pendingColor = Color::hsv(h, s, v, alpha);
        return;
    }
    bool changed = d.selectByCoordinate(hsvToCoord(h, s, {d.canvasSize.width / 2, d.canvasSize.height / 2}));
    changed = d.setAlpha(alpha) || changed;
    changed = d.setBrightness(v) || changed;
    if (changed) d.notifyColorChanged(fromUser);
}
void ColorPickerController::setAlpha(float alpha, bool fromUser, ColorChangeSource source) const {
    if (data_->setAlpha(alpha)) data_->notifyColorChanged(fromUser, source);
}
void ColorPickerController::setHue(float hue, bool fromUser, ColorChangeSource source) const {
    if (data_->setHue(hue)) data_->notifyColorChanged(fromUser, source);
}
void ColorPickerController::setBrightness(float brightness, bool fromUser, ColorChangeSource source) const {
    if (data_->setBrightness(brightness)) data_->notifyColorChanged(fromUser, source);
}
void ColorPickerController::setSaturation(float saturation, bool fromUser, ColorChangeSource source) const {
    if (data_->setSaturation(saturation)) data_->notifyColorChanged(fromUser, source);
}
void ColorPickerController::setPaletteImageBitmap(ImageBitmap imageBitmap) const {
    if (imageBitmap.width() == 0 || imageBitmap.height() == 0) throw std::runtime_error("Can't set an ImageBitmap before initializing the canvas");
    data_->setCanvasSize({float(imageBitmap.width()), float(imageBitmap.height())});
    data_->paletteBitmap.set(imageBitmap);
    selectCenter(false);
    data_->revise();
}

ColorPickerController rememberColorPickerController(CallSite site) {
    KompozableScope scope(site);
    return remember([] { return ColorPickerController(); });
}

namespace {

// colorpicker-compose's ObserveColorChanges: the controller's color flow (debounced as it says)
// to the callback, while composed.
void observeColorChanges(const ColorPickerController& controller, std::function<void(const ColorEnvelope&)> onColorChanged, CallSite site) {
    KompozableScope scope(site);
    auto callback = rememberUpdatedState(std::move(onColorChanged));
    std::optional<int64_t> debounce = controller.debounceDuration();
    LaunchedEffect(std::tuple(controller, debounce), [controller, callback, debounce]() -> Task {
        co_await controller.getColorFlow(debounce.value_or(0)).collect([callback](const ColorEnvelope& e) {
            if (callback.get()) callback.get()(e);
        });
    });
}

// The selector at the point: the wheel bitmap centered on it and/or a circle in the paint.
void drawWheel(DrawScope& d, Offset point, const std::optional<ImageBitmap>& wheel, bool drawDefault, float radius, const Paint& paint) {
    if (wheel) d.drawImage(*wheel, Offset{point.x - wheel->width() / 2.f, point.y - wheel->height() / 2.f});
    if (drawDefault) d.drawCircle(paint.color, radius, point);
}

// colorpicker-compose's ColorPicker: the palette drawn (clipped), the selector over it; a tap
// picks where it lands, a drag follows the finger (one handler: a drag past the slop isn't a tap).
void colorPicker(const Modifier& modifier, const ColorPickerController& controller, const ColorPickerOptions& o, std::function<void(Size)> sizeChanged,
                 std::function<void()> setup, std::function<void(DrawScope&, Size)> draw) {
    auto& initialized = remember([] { return std::make_shared<bool>(false); });
    std::optional<ImageBitmap> wheelImage = o.wheelImageBitmap;
    SideEffect([controller, wheelImage] { controller.setWheelBitmap(wheelImage); });
    observeColorChanges(controller, o.onColorChanged, CallSite::current());
    DisposableEffect(controller, [controller]() -> std::function<void()> {
        return [controller] {
            controller.setWheelBitmap(std::nullopt);
            controller.data_->paletteBitmap.set(std::nullopt);
        };
    });
    bool drawDefault = o.drawDefaultWheelIndicator.value_or(!o.wheelImageBitmap && !o.drawOnPosSelected);
    auto onFinished = o.onColorPickingFinished;
    auto onStart = o.onStart, onFinish = o.onFinish;
    auto drawOnPos = o.drawOnPosSelected;
    std::shared_ptr<bool> init = initialized;
    auto envelope = [controller](ColorChangeSource source) {
        Color c = controller.data_->selectedColor.peek();
        return ColorEnvelope{c, detail::hexCode(c), true, source};
    };
    Modifier m = modifier
                     .onSizeChanged([controller, sizeChanged, setup, init](Size size) {
                         if (size.width == 0 || size.height == 0) return;
                         if (sizeChanged) sizeChanged(size);
                         controller.data_->setCanvasSize(size);
                         if (!*init) {
                             *init = true;
                             setup();
                         }
                     })
                     .pointerInput(controller, [controller, onFinished, onStart, onFinish, envelope](PointerInputScope& s) -> Task {
                         while (true) {
                             PointerEvent down = co_await s.awaitPointerEvent();
                             if (down.type != PointerEventType::Press) continue;
                             Offset start = down.change.position;
                             bool dragging = false;
                             while (true) {
                                 PointerEvent e = co_await s.awaitPointerEvent();
                                 if (e.type == PointerEventType::Cancel) {
                                     if (dragging) {
                                         if (onFinish) onFinish();
                                         if (onFinished) onFinished(envelope(ColorChangeSource::Drag));
                                     }
                                     break;
                                 }
                                 if (e.type == PointerEventType::Move) {
                                     Offset p = e.change.position;
                                     if (!dragging && std::hypot(p.x - start.x, p.y - start.y) > s.viewConfiguration().touchSlop && !e.change.isConsumed()) {
                                         dragging = true;
                                         if (onStart) onStart();
                                     }
                                     if (dragging) {
                                         e.change.consume();
                                         controller.selectByCoordinate(p, true, ColorChangeSource::Drag);
                                     }
                                 }
                                 if (e.type == PointerEventType::Release) {
                                     if (dragging) {
                                         if (onFinish) onFinish();
                                         if (onFinished) onFinished(envelope(ColorChangeSource::Drag));
                                     } else if (!e.change.isConsumed()) {
                                         controller.selectByCoordinate(e.change.position, true, ColorChangeSource::Tap);
                                         if (onFinished) onFinished(envelope(ColorChangeSource::Tap));
                                     }
                                     break;
                                 }
                             }
                         }
                     });
    Canvas(m, [controller, draw, drawDefault, drawOnPos](DrawScope& d) {
        const auto& data = *controller.data_;
        data.reviseTick.get();
        Size size = d.size();
        d.clipRect({0, 0}, size, [&](DrawScope& c) { draw(c, size); });
        drawWheel(d, data.selectedPoint.get(), data.wheelBitmap.get(), drawDefault, data.wheelRadius.get(), data.wheelPaint.get());
        if (drawOnPos) drawOnPos(d);
    });
}

} // namespace

namespace detail {

void HsvColorPicker(const Modifier& modifier, const ColorPickerController& controller, const ColorPickerOptions& o, CallSite site) {
    KompozableScope scope(site);
    auto& geometry = remember([] { return std::make_shared<std::pair<float, Offset>>(0.f, Offset{}); });  // the radius and center
    std::shared_ptr<std::pair<float, Offset>> g = geometry;
    std::optional<Color> initialColor = o.initialColor;
    colorPicker(
        modifier.fillMaxSize(), controller, o,
        [g](Size size) { *g = {std::min(size.width, size.height) / 2, Offset{size.width / 2, size.height / 2}}; },
        [controller, g, initialColor] {
            Offset center = g->second;
            Offset initial = center;
            if (initialColor) {
                auto [h, s, v] = toHSV(*initialColor);
                initial = hsvToCoord(h, s, center);
            }
            controller.data_->setup(initial,
                                    [g](Offset point) -> std::optional<std::pair<Color, Offset>> {
                                        auto [radius, center] = *g;
                                        Offset v = point - center;
                                        float angle = std::atan2(v.y, v.x);
                                        float hue = angleToHue(angle), sat = std::min(std::hypot(v.x, v.y) / radius, 1.f);
                                        if (!std::isfinite(sat)) sat = 0;
                                        return std::pair{Color::hsv(hue, sat, 1), fromAngle(angle, sat * radius) + center};
                                    },
                                    controller);
            if (initialColor) controller.selectByColor(*initialColor, false);
        },
        [](DrawScope& d, Size size) {
            // The hues around (a sweep from red at 3 o'clock, clockwise: magenta, blue, cyan, green,
            // yellow) and white fading out from the middle.
            Offset center{size.width / 2, size.height / 2};
            float radius = std::min(size.width, size.height) / 2;
            d.drawCircle(Brush::sweepGradient({{0.000f, colors::Red}, {0.166f, colors::Magenta}, {0.333f, colors::Blue}, {0.499f, colors::Cyan},
                                               {0.666f, colors::Green}, {0.833f, colors::Yellow}, {0.999f, colors::Red}},
                                              center),
                         radius, center);
            d.drawCircle(Brush::radialGradient({Color::argb(0xFFFFFFFF), Color::argb(0x00FFFFFF)}, center, radius), radius, center);
        });
}

void ImageColorPicker(const Modifier& modifier, const ColorPickerController& controller, ImageBitmap paletteImageBitmap, const ColorPickerOptions& o,
                      CallSite site) {
    KompozableScope scope(site);
    ImageBitmap image = controller.paletteBitmap().value_or(paletteImageBitmap);
    auto& metrics = remember([] { return std::make_shared<std::pair<float, Offset>>(1.f, Offset{}); });  // scale and offset
    std::shared_ptr<std::pair<float, Offset>> mt = metrics;
    auto pixels = std::make_shared<PixelMap>(image.toPixelMap());
    int width = image.width(), height = image.height();
    auto paletteColorAt = [mt, pixels, width, height](Offset point) -> std::optional<std::pair<Color, Offset>> {
        auto [scale, offset] = *mt;
        Offset orig = (point - offset) / scale;
        int x = int(std::floor(orig.x)), y = int(std::floor(orig.y));
        if (x < 0 || x >= width || y < 0 || y >= height) return std::nullopt;
        Color c = (*pixels)(x, y);
        if (c.alpha() == 0) return std::nullopt;
        return std::pair{c, point};
    };
    LaunchedEffect(image, [controller, paletteColorAt]() -> Task {
        controller.data_->setup(Offset{controller.data_->canvasSize.width / 2, controller.data_->canvasSize.height / 2}, paletteColorAt, controller);
        co_return;
    });
    PaletteContentScale fit = o.paletteContentScale;
    colorPicker(
        modifier, controller, o,
        [mt, fit, width, height](Size target) {
            // Fit: all of the image (scaled to the width or the height, centered across); crop: all of the picker.
            bool wider = float(width) * target.height > target.width * float(height);
            bool byWidth = fit == PaletteContentScale::FIT ? wider : !wider;
            if (byWidth) {
                float scale = target.width / float(width);
                *mt = {scale, Offset{0, (target.height - float(height) * scale) / 2}};
            } else {
                float scale = target.height / float(height);
                *mt = {scale, Offset{(target.width - float(width) * scale) / 2, 0}};
            }
        },
        [controller, paletteColorAt] {
            controller.data_->setup(Offset{controller.data_->canvasSize.width / 2, controller.data_->canvasSize.height / 2}, paletteColorAt, controller);
        },
        [image, mt](DrawScope& d, Size) {
            auto [scale, offset] = *mt;
            d.drawImage(image, IntOffset{0, 0}, IntSize{image.width(), image.height()}, Offset{std::round(offset.x), std::round(offset.y)},
                        Size{float(image.width()) * scale, float(image.height()) * scale});
        });
}

namespace {

// A checkerboard of `tile` squares: odd ones (the top left one) and even ones.
void drawTiles(DrawScope& d, Size size, float tile, Color odd, Color even) {
    if (tile <= 0) return;
    for (int y = 0; float(y) * tile < size.height; ++y)
        for (int x = 0; float(x) * tile < size.width; ++x)
            d.drawRect((x + y) % 2 == 0 ? odd : even, Offset{float(x) * tile, float(y) * tile},
                       Size{std::min(tile, size.width - float(x) * tile), std::min(tile, size.height - float(y) * tile)});
}

} // namespace

void ColorSlider(ColorSliderKind kind, const Modifier& modifier, const ColorPickerController& controller, const ColorSliderOptions& o, CallSite site) {
    KompozableScope scope(site);
    bool vertical = o.orientation == SliderOrientation::Vertical;
    // The sliders that set a factor of the color hold it while they are there.
    DisposableEffect(controller, [controller, kind]() -> std::function<void()> {
        auto& d = *controller.data_;
        SliderAttachment* a = kind == ColorSliderKind::Alpha ? &d.alphaSliders : kind == ColorSliderKind::Brightness ? &d.brightnessSliders
                              : kind == ColorSliderKind::Saturation        ? &d.saturationSliders
                                                                           : nullptr;
        if (!a) return [] {};
        d.onAttachmentChanged(a->attach());
        return [controller, kind] {
            auto& d = *controller.data_;
            if (kind == ColorSliderKind::Alpha) {
                if (d.alphaSliders.detach()) d.alpha.set(1), d.onAttachmentChanged(true);
            } else if (kind == ColorSliderKind::Brightness) {
                if (d.brightnessSliders.detach()) d.brightness.set(toHSV(d.pureSelectedColor.peek())[2]), d.onAttachmentChanged(true);
            } else if (d.saturationSliders.detach()) {
                d.saturation.set(toHSV(d.pureSelectedColor.peek())[1]), d.onAttachmentChanged(true);
            }
        };
    });
    if (kind != ColorSliderKind::Hue) observeColorChanges(controller, o.onColorChanged, CallSite::current());
    auto& initialized = remember([] { return std::make_shared<bool>(false); });
    std::shared_ptr<bool> init = initialized;
    Paint wheelPaint = o.wheelPaint.value_or(Paint{.color = o.wheelColor.copy(o.wheelAlpha * o.wheelColor.alpha())});
    float thumbInset = o.wheelImageBitmap ? float(vertical ? o.wheelImageBitmap->height() : o.wheelImageBitmap->width()) * 0.5f : o.wheelRadius;
    auto getValue = [kind](const ColorPickerController::Data& d) {
        switch (kind) {
        case ColorSliderKind::Alpha: return d.alpha.get();
        case ColorSliderKind::Brightness: return d.brightness.get();
        case ColorSliderKind::Saturation: return d.saturation.get();
        case ColorSliderKind::Hue: return toHSV(d.pureSelectedColor.get())[0] / 360;
        }
        return 0.f;
    };
    auto setValue = [kind](const ColorPickerController& c, float v, bool fromUser, ColorChangeSource source) {
        switch (kind) {
        case ColorSliderKind::Alpha: return c.setAlpha(v, fromUser, source);
        case ColorSliderKind::Brightness: return c.setBrightness(v, fromUser, source);
        case ColorSliderKind::Saturation: return c.setSaturation(v, fromUser, source);
        case ColorSliderKind::Hue: return c.setHue(v, fromUser, source);
        }
    };
    auto computeInitial = [kind](Color c) {
        switch (kind) {
        case ColorSliderKind::Alpha: return c.alpha();
        case ColorSliderKind::Brightness: return std::max({c.red(), c.green(), c.blue()});
        case ColorSliderKind::Saturation: return toHSV(c)[1];
        case ColorSliderKind::Hue: return toHSV(c)[0] / 360;
        }
        return 0.f;
    };
    auto gradient = [kind](const ColorPickerController::Data& d) -> std::vector<Color> {
        Color pure = d.pureSelectedColor.get();
        auto [h, s, v] = toHSV(pure);
        switch (kind) {
        case ColorSliderKind::Alpha: return {pure.copy(0), pure.copy(1)};
        case ColorSliderKind::Brightness: return {colors::Black, Color::hsv(h, d.saturationSliders.isAttached() ? d.saturation.get() : s, 1)};
        case ColorSliderKind::Saturation: {
            float value = d.brightnessSliders.isAttached() ? d.brightness.get() : 1.f;
            return {Color::hsv(h, 0, value), Color::hsv(h, 1, value)};
        }
        case ColorSliderKind::Hue: return {colors::Red, colors::Yellow, colors::Green, colors::Cyan, colors::Blue, colors::Magenta, colors::Red};
        }
        return {};
    };
    auto travelOf = [vertical, thumbInset](Size size) { return std::max((vertical ? size.height : size.width) - 2 * thumbInset, 1.f); };
    auto onHue = o.onHueChanged;
    auto onStart = o.onStart, onFinish = o.onFinish;
    std::optional<Color> initialColor = o.initialColor;
    auto setAt = [controller, vertical, thumbInset, travelOf, setValue, onHue](float point, Size size, ColorChangeSource source) {
        if (size.width == 0 || size.height == 0) return;
        float fraction = (point - thumbInset) / travelOf(size);
        float position = std::clamp(vertical ? 1 - fraction : fraction, 0.f, 1.f);
        setValue(controller, position, true, source);
        if (onHue) onHue(source, position);
    };
    Modifier m = modifier.then(vertical ? Modifier().fillMaxHeight() : Modifier().fillMaxWidth())
                     .clip(RoundedCornerShape(o.borderRadius))
                     .onSizeChanged([controller, init, initialColor, computeInitial, setValue](Size size) {
                         if (size.width == 0 || size.height == 0 || !initialColor || *init) return;
                         *init = true;
                         setValue(controller, computeInitial(*initialColor), false, ColorChangeSource::Programmatic);
                     })
                     .pointerInput(std::tuple(controller, int(o.orientation)), [vertical, setAt, onStart, onFinish](PointerInputScope& s) -> Task {
                         while (true) {
                             PointerEvent down = co_await s.awaitPointerEvent();
                             if (down.type != PointerEventType::Press) continue;
                             float start = vertical ? down.change.position.y : down.change.position.x;
                             bool dragging = false;
                             while (true) {
                                 PointerEvent e = co_await s.awaitPointerEvent();
                                 float along = vertical ? e.change.position.y : e.change.position.x;
                                 if (e.type == PointerEventType::Cancel) {
                                     if (dragging && onFinish) onFinish();
                                     break;
                                 }
                                 if (e.type == PointerEventType::Move) {
                                     if (!dragging && std::abs(along - start) > s.viewConfiguration().touchSlop && !e.change.isConsumed()) {
                                         dragging = true;
                                         if (onStart) onStart();
                                     }
                                     if (dragging) {
                                         e.change.consume();
                                         setAt(along, s.size(), ColorChangeSource::Drag);
                                     }
                                 }
                                 if (e.type == PointerEventType::Release) {
                                     if (dragging) {
                                         if (onFinish) onFinish();
                                     } else if (!e.change.isConsumed()) {
                                         setAt(along, s.size(), ColorChangeSource::Tap);
                                     }
                                     break;
                                 }
                             }
                         }
                     });
    // The background (the alpha slider's tiles) and its border, the gradient over them, the thumb.
    float radius = o.borderRadius, borderSize = o.borderSize, tile = o.tileSize;
    Color border = o.borderColor, odd = o.tileOddColor, even = o.tileEvenColor;
    std::optional<ImageBitmap> wheelImage = o.wheelImageBitmap;
    float wheelRadius = o.wheelRadius;
    ::kompoz::Canvas(m, [=](DrawScope& d) {
        const auto& data = *controller.data_;
        Size size = d.size();
        if (size.width == 0 || size.height == 0) return;
        if (kind == ColorSliderKind::Alpha) {
            Path rounded;
            rounded.addRoundRect(RoundRect(Rect{0, 0, size.width, size.height}, CornerRadius(radius)));
            d.clipPath(rounded, [&](DrawScope& c) { drawTiles(c, size, tile, odd, even); });
        }
        d.drawRoundRect(border, Offset{}, size, CornerRadius(radius), ::kompoz::Stroke(borderSize));
        Offset from = vertical ? Offset{size.width / 2, size.height} : Offset{0, size.height / 2};
        Offset to = vertical ? Offset{size.width / 2, 0} : Offset{size.width, size.height / 2};
        d.drawRoundRect(Brush::linearGradient(gradient(data), from, to), Offset{}, size, CornerRadius(radius));
        float fraction = std::clamp(getValue(data), 0.f, 1.f);
        float along = thumbInset + (vertical ? 1 - fraction : fraction) * travelOf(size);
        Offset thumb = vertical ? Offset{size.width / 2, along} : Offset{along, size.height / 2};
        if (wheelImage) d.drawImage(*wheelImage, Offset{thumb.x - wheelImage->width() / 2.f, thumb.y - wheelImage->height() / 2.f});
        else d.drawCircle(wheelPaint.color, wheelRadius, thumb);
    });
}

void AlphaTile(const Modifier& modifier, std::optional<ColorPickerController> controller, Color selectedColor, Color tileOddColor, Color tileEvenColor,
               float tileSize, CallSite site) {
    KompozableScope scope(site);
    ::kompoz::Canvas(modifier.fillMaxSize(), [=](DrawScope& d) {
        Size size = d.size();
        drawTiles(d, size, tileSize, tileOddColor, tileEvenColor);
        d.drawRect(controller ? controller->data_->selectedColor.get() : selectedColor, Offset{}, size);
    });
}

} // namespace detail

} // namespace kompoz
