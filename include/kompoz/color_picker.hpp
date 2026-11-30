#pragma once

// Color pickers (skydoves' colorpicker-compose, the color picker Compose apps use; Material has
// none): an HSV wheel or a palette image to pick from, sliders for the hue, saturation, brightness
// and alpha, and a tile showing the color over a checkerboard, all sharing one controller:
//
//   val controller = rememberColorPickerController()
//   HsvColorPicker(modifier = Modifier.size(240.dp), controller = controller,
//                  onColorChanged = { envelope -> color = envelope.color })
//   BrightnessSlider(modifier = Modifier.fillMaxWidth().height(32.dp), controller = controller)
//   AlphaTile(modifier = Modifier.size(48.dp), controller = controller)
//
// A tap picks where it lands, a drag follows the finger (onStart, onFinish), and
// onColorPickingFinished has the color once it is let go; onColorChanged hears every change
// (debounced by the controller's debounceDuration). Sizes are in dp, as everything here.

#include "coroutines.hpp"
#include "draw.hpp"
#include "flow.hpp"
#include "graphics.hpp"
#include "layout.hpp"
#include "named.hpp"
#include "runtime.hpp"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace kompoz {

// What changed the color (colorpicker-compose's ColorChangeSource).
enum class ColorChangeSource { Tap, Drag, Programmatic };

// A picked color (colorpicker-compose's ColorEnvelope): the color, its AARRGGBB hex code (lower
// case), whether the user picked it, and how.
struct ColorEnvelope {
    Color color;
    std::string hexCode;
    bool fromUser = false;
    ColorChangeSource source = ColorChangeSource::Programmatic;
    friend bool operator==(const ColorEnvelope&, const ColorEnvelope&) = default;
};

enum class SliderOrientation { Horizontal, Vertical };
// How a palette image fills an ImageColorPicker: all of it (FIT) or all of the picker (CROP).
enum class PaletteContentScale { FIT, CROP };

namespace detail {
// A color's AARRGGBB hex code, as colorpicker-compose writes it ("ffff0000").
std::string hexCode(Color color);
// A color's hue (0..360), saturation and value (0..1), as colorpicker-compose computes them.
std::array<float, 3> toHSV(Color color);
} // namespace detail

// What the pickers, sliders and tiles share (colorpicker-compose's ColorPickerController): the
// selected point and color, the wheel (the selector: a circle of wheelRadius in wheelPaint, or a
// bitmap), whether it takes input, and the color's flow. Copies share it.
class ColorPickerController {
public:
    ColorPickerController();
    Offset selectedPoint() const;  // (observed)
    Color selectedColor() const;   // (observed)
    std::optional<ImageBitmap> paletteBitmap() const;
    std::optional<ImageBitmap> wheelBitmap() const;
    void setWheelBitmap(std::optional<ImageBitmap> bitmap) const;
    std::optional<int64_t> debounceDuration() const;  // ms
    void setDebounceDuration(std::optional<int64_t> millis) const;
    float wheelRadius() const;
    void setWheelRadius(float radius) const;
    Paint wheelPaint() const;
    void setWheelPaint(Paint paint) const;
    Color wheelColor() const;
    void setWheelColor(Color color) const;
    float wheelAlpha() const;
    void setWheelAlpha(float alpha) const;
    bool enabled() const;
    void setEnabled(bool enabled) const;

    // Each color as it changes, debounced (by debounceDuration when set).
    Flow<ColorEnvelope> getColorFlow(int64_t debounceDuration = 0) const;

    void selectByCoordinate(float x, float y, bool fromUser) const;
    void selectByCoordinate(Offset point, bool fromUser, ColorChangeSource source = ColorChangeSource::Programmatic) const;
    void selectCenter(bool fromUser) const;
    void selectByColor(Color color, bool fromUser) const;
    void selectByHsv(std::array<float, 3> hsv, float alpha, bool fromUser) const;
    void selectByHsv(float h, float s, float v, float alpha, bool fromUser) const;
    void setAlpha(float alpha, bool fromUser, ColorChangeSource source = ColorChangeSource::Programmatic) const;
    void setHue(float hue, bool fromUser, ColorChangeSource source = ColorChangeSource::Programmatic) const;  // (0..1)
    void setBrightness(float brightness, bool fromUser, ColorChangeSource source = ColorChangeSource::Programmatic) const;
    void setSaturation(float saturation, bool fromUser, ColorChangeSource source = ColorChangeSource::Programmatic) const;
    // An ImageColorPicker's palette from now on (its size the canvas's; the center picked).
    void setPaletteImageBitmap(ImageBitmap imageBitmap) const;
    // By name, as Kotlin writes them: selectByColor(color, fromUser = false), setAlpha(0.5f, fromUser = true,
    // source = …), selectByCoordinate(point = …, fromUser = …), selectByHsv(h, s, v, alpha, fromUser = …), …
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void selectByColor(A&&... args) const {
        using P = detail::Params<detail::names::Color, detail::names::FromUser>;
        static_assert(P::check<A...>());
        selectByColor(Color(P::arg<detail::names::Color>(args...)), bool(P::arg<detail::names::FromUser>(args...)));
    }
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void selectByCoordinate(A&&... args) const {
        using P = detail::Params<detail::names::Point, detail::names::FromUser, detail::names::Source>;
        static_assert(P::check<A...>());
        selectByCoordinate(Offset(P::arg<detail::names::Point>(args...)), bool(P::arg<detail::names::FromUser>(args...)),
                           P::get<detail::names::Source>(ColorChangeSource::Programmatic, args...));
    }
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void selectCenter(A&&... args) const {
        using P = detail::Params<detail::names::FromUser>;
        static_assert(P::check<A...>());
        selectCenter(bool(P::arg<detail::names::FromUser>(args...)));
    }
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void selectByHsv(A&&... args) const {
        using P = detail::Params<detail::names::H, detail::names::S, detail::names::V, detail::names::Alpha, detail::names::FromUser>;
        static_assert(P::check<A...>());
        selectByHsv(float(P::arg<detail::names::H>(args...)), float(P::arg<detail::names::S>(args...)), float(P::arg<detail::names::V>(args...)),
                    float(P::arg<detail::names::Alpha>(args...)), bool(P::arg<detail::names::FromUser>(args...)));
    }
#define KOMPOZ_COLOR_SETTER(name, Tag)                                                                                    \
    template <class... A>                                                                                                 \
        requires(detail::anyNamedArgument<A...>)                                                                          \
    void name(A&&... args) const {                                                                                        \
        using P = detail::Params<detail::names::Tag, detail::names::FromUser, detail::names::Source>;                     \
        static_assert(P::check<A...>());                                                                                  \
        name(float(P::arg<detail::names::Tag>(args...)), bool(P::arg<detail::names::FromUser>(args...)),                  \
             P::get<detail::names::Source>(ColorChangeSource::Programmatic, args...));                                    \
    }
    KOMPOZ_COLOR_SETTER(setAlpha, Alpha)
    KOMPOZ_COLOR_SETTER(setHue, Hue)
    KOMPOZ_COLOR_SETTER(setBrightness, Brightness)
    KOMPOZ_COLOR_SETTER(setSaturation, Saturation)
#undef KOMPOZ_COLOR_SETTER
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    Flow<ColorEnvelope> getColorFlow(A&&... args) const {
        using P = detail::Params<detail::names::DebounceDuration>;
        static_assert(P::check<A...>());
        return getColorFlow(int64_t(P::arg<detail::names::DebounceDuration>(args...)));
    }

    friend bool operator==(const ColorPickerController& a, const ColorPickerController& b) { return a.data_ == b.data_; }
    struct Data;
    std::shared_ptr<Data> data_;
};
ColorPickerController rememberColorPickerController(CallSite site = CallSite::current());

// A picker's (HsvColorPicker's, ImageColorPicker's). drawDefaultWheelIndicator unset: when there is
// neither a wheel bitmap nor drawOnPosSelected.
struct ColorPickerOptions {
    std::optional<ImageBitmap> wheelImageBitmap;
    std::function<void(DrawScope&)> drawOnPosSelected;
    std::optional<bool> drawDefaultWheelIndicator;
    std::function<void(const ColorEnvelope&)> onColorChanged, onColorPickingFinished;
    std::function<void()> onStart, onFinish;
    std::optional<Color> initialColor;  // (HsvColorPicker's)
    PaletteContentScale paletteContentScale = PaletteContentScale::FIT;  // (ImageColorPicker's)
    std::optional<Painter> previewImagePainter;  // (ImageColorPicker's: shown in previews; unused here)
};

// A slider's (the four sliders'): its border (dp), wheel (the thumb), orientation and initial color;
// the alpha slider's tiles.
struct ColorSliderOptions {
    float borderRadius = 6, borderSize = 5;
    Color borderColor = colors::LightGray;
    std::optional<ImageBitmap> wheelImageBitmap;
    float wheelRadius = 12;
    Color wheelColor = colors::White;
    float wheelAlpha = 1;
    std::optional<Paint> wheelPaint;  // unset: wheelColor at wheelAlpha
    Color tileOddColor = Color::argb(0xFFFFFFFF), tileEvenColor = Color::argb(0xFFCBCBCB);
    float tileSize = 12;
    std::optional<Color> initialColor;
    SliderOrientation orientation = SliderOrientation::Horizontal;
    std::function<void(const ColorEnvelope&)> onColorChanged;
    std::function<void(ColorChangeSource, float)> onHueChanged;  // (HueSlider's onColorChanged)
    std::function<void()> onStart, onFinish;
};

namespace detail {
enum class ColorSliderKind { Alpha, Brightness, Saturation, Hue };
void HsvColorPicker(const Modifier& modifier, const ColorPickerController& controller, const ColorPickerOptions& options,
                    CallSite site = CallSite::current());
void ImageColorPicker(const Modifier& modifier, const ColorPickerController& controller, ImageBitmap paletteImageBitmap,
                      const ColorPickerOptions& options, CallSite site = CallSite::current());
void ColorSlider(ColorSliderKind kind, const Modifier& modifier, const ColorPickerController& controller, const ColorSliderOptions& options,
                 CallSite site = CallSite::current());
void AlphaTile(const Modifier& modifier, std::optional<ColorPickerController> controller, Color selectedColor, Color tileOddColor,
               Color tileEvenColor, float tileSize, CallSite site = CallSite::current());

template <class P, class... A>
void setPickerOptions(ColorPickerOptions& o, A&... args) {
    if constexpr (P::template given<names::WheelImageBitmap, A...>()) {
        auto&& b = P::template arg<names::WheelImageBitmap>(args...);
        if constexpr (!requires { std::remove_cvref_t<decltype(b)>::kompozNull; }) o.wheelImageBitmap = ImageBitmap(b);
    }
    if constexpr (P::template given<names::DrawOnPosSelected, A...>()) {
        auto&& f = P::template arg<names::DrawOnPosSelected>(args...);
        if constexpr (!requires { std::remove_cvref_t<decltype(f)>::kompozNull; }) o.drawOnPosSelected = f;
    }
    if constexpr (P::template given<names::DrawDefaultWheelIndicator, A...>()) o.drawDefaultWheelIndicator = bool(P::template arg<names::DrawDefaultWheelIndicator>(args...));
    P::template set<names::OnColorChanged>(o.onColorChanged, args...);
    P::template set<names::OnColorPickingFinished>(o.onColorPickingFinished, args...);
    P::template set<names::OnStart>(o.onStart, args...);
    P::template set<names::OnFinish>(o.onFinish, args...);
}

struct HsvColorPickerImpl {
    using P = Params<names::Modifier, names::Controller, names::WheelImageBitmap, names::DrawOnPosSelected, names::DrawDefaultWheelIndicator,
                     names::OnColorChanged, names::OnColorPickingFinished, names::OnStart, names::OnFinish, names::InitialColor>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        ColorPickerOptions o;
        setPickerOptions<P>(o, args...);
        if constexpr (P::template given<names::InitialColor, A...>()) {
            auto&& c = P::arg<names::InitialColor>(args...);
            if constexpr (!requires { std::remove_cvref_t<decltype(c)>::kompozNull; }) o.initialColor = Color(c);
        }
        HsvColorPicker(P::arg<names::Modifier>(args...), P::arg<names::Controller>(args...), o, site);
    }
};
struct ImageColorPickerImpl {
    using P = Params<names::Modifier, names::Controller, names::PaletteImageBitmap, names::WheelImageBitmap, names::DrawOnPosSelected,
                     names::DrawDefaultWheelIndicator, names::PaletteContentScale, names::PreviewImagePainter, names::OnColorChanged,
                     names::OnColorPickingFinished, names::OnStart, names::OnFinish>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        ColorPickerOptions o;
        setPickerOptions<P>(o, args...);
        P::set<names::PaletteContentScale>(o.paletteContentScale, args...);
        if constexpr (P::template given<names::PreviewImagePainter, A...>()) {
            auto&& p = P::arg<names::PreviewImagePainter>(args...);
            if constexpr (!requires { std::remove_cvref_t<decltype(p)>::kompozNull; }) o.previewImagePainter = Painter(p);
        }
        ImageColorPicker(P::arg<names::Modifier>(args...), P::arg<names::Controller>(args...), ImageBitmap(P::arg<names::PaletteImageBitmap>(args...)), o,
                         site);
    }
};
template <ColorSliderKind Kind>
struct ColorSliderImpl {
    using P = Params<names::Modifier, names::Controller, names::BorderRadius, names::BorderSize, names::BorderColor, names::WheelImageBitmap,
                     names::WheelRadius, names::WheelColor, names::WheelAlpha, names::WheelPaint, names::TileOddColor, names::TileEvenColor,
                     names::TileSize, names::InitialColor, names::Orientation, names::OnColorChanged, names::OnStart, names::OnFinish>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        static_assert(Kind == ColorSliderKind::Alpha || !(P::template given<names::TileOddColor, A...>() || P::template given<names::TileEvenColor, A...>() ||
                                                          P::template given<names::TileSize, A...>()),
                      "only AlphaSlider has tiles");
        ColorSliderOptions o;
        P::set<names::BorderRadius>(o.borderRadius, args...);
        P::set<names::BorderSize>(o.borderSize, args...);
        P::set<names::BorderColor>(o.borderColor, args...);
        if constexpr (P::template given<names::WheelImageBitmap, A...>()) {
            auto&& b = P::arg<names::WheelImageBitmap>(args...);
            if constexpr (!requires { std::remove_cvref_t<decltype(b)>::kompozNull; }) o.wheelImageBitmap = ImageBitmap(b);
        }
        P::set<names::WheelRadius>(o.wheelRadius, args...);
        P::set<names::WheelColor>(o.wheelColor, args...);
        P::set<names::WheelAlpha>(o.wheelAlpha, args...);
        if constexpr (P::template given<names::WheelPaint, A...>()) o.wheelPaint = Paint(P::arg<names::WheelPaint>(args...));
        P::set<names::TileOddColor>(o.tileOddColor, args...);
        P::set<names::TileEvenColor>(o.tileEvenColor, args...);
        P::set<names::TileSize>(o.tileSize, args...);
        if constexpr (P::template given<names::InitialColor, A...>()) {
            auto&& c = P::arg<names::InitialColor>(args...);
            if constexpr (!requires { std::remove_cvref_t<decltype(c)>::kompozNull; }) o.initialColor = Color(c);
        }
        P::set<names::Orientation>(o.orientation, args...);
        if constexpr (Kind == ColorSliderKind::Hue) P::set<names::OnColorChanged>(o.onHueChanged, args...);
        else P::set<names::OnColorChanged>(o.onColorChanged, args...);
        P::set<names::OnStart>(o.onStart, args...);
        P::set<names::OnFinish>(o.onFinish, args...);
        ColorSlider(Kind, P::get<names::Modifier>(Modifier{}, args...), P::arg<names::Controller>(args...), o, site);
    }
};
struct AlphaTileImpl {
    using P = Params<names::Modifier, names::Controller, names::SelectedColor, names::TileOddColor, names::TileEvenColor, names::TileSize>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        std::optional<ColorPickerController> controller;
        if constexpr (P::template given<names::Controller, A...>()) {
            auto&& c = P::arg<names::Controller>(args...);
            if constexpr (!requires { std::remove_cvref_t<decltype(c)>::kompozNull; }) controller = ColorPickerController(c);
        }
        AlphaTile(P::arg<names::Modifier>(args...), controller, P::get<names::SelectedColor>(colors::Transparent, args...),
                  P::get<names::TileOddColor>(Color::argb(0xFFFFFFFF), args...), P::get<names::TileEvenColor>(Color::argb(0xFFCBCBCB), args...),
                  float(P::get<names::TileSize>(12.f, args...)), site);
    }
};
} // namespace detail

// The HSV wheel: the hue around it, the saturation out from its middle (at full brightness: a
// BrightnessSlider lowers it).
inline constexpr Composable<detail::HsvColorPickerImpl> HsvColorPicker;
// A palette image's pixels to pick from (transparent ones aren't picked).
inline constexpr Composable<detail::ImageColorPickerImpl> ImageColorPicker;
inline constexpr Composable<detail::ColorSliderImpl<detail::ColorSliderKind::Alpha>> AlphaSlider;
inline constexpr Composable<detail::ColorSliderImpl<detail::ColorSliderKind::Brightness>> BrightnessSlider;
inline constexpr Composable<detail::ColorSliderImpl<detail::ColorSliderKind::Saturation>> SaturationSlider;
inline constexpr Composable<detail::ColorSliderImpl<detail::ColorSliderKind::Hue>> HueSlider;
// The controller's color (or selectedColor) over a checkerboard, its alpha showing.
inline constexpr Composable<detail::AlphaTileImpl> AlphaTile;

} // namespace kompoz
