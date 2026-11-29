// Placeholders while content loads, and the shimmer (placeholder.hpp).

#include <kompoz/animation.hpp>
#include <kompoz/draw.hpp>
#include <kompoz/placeholder.hpp>
#include <kompoz/widgets.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kompoz {

// ---- PlaceholderHighlight ------------------------------------------------------------------

PlaceholderHighlight PlaceholderHighlight::fade(Color highlightColor, AnimationSpec animationSpec) {
    PlaceholderHighlight h;
    h.animationSpec = std::move(animationSpec);
    h.brush = [highlightColor](float, Size) { return Brush::solid(highlightColor); };
    h.alpha = [](float progress) { return progress; };
    h.key_ = {0, highlightColor.red(), highlightColor.green(), highlightColor.blue(), highlightColor.alpha()};
    return h;
}
PlaceholderHighlight PlaceholderHighlight::fade(Color highlightColor) { return fade(highlightColor, PlaceholderDefaults::fadeAnimationSpec()); }
PlaceholderHighlight PlaceholderHighlight::fade() { return fade(PlaceholderDefaults::fadeHighlightColor()); }

PlaceholderHighlight PlaceholderHighlight::shimmer(Color highlightColor, AnimationSpec animationSpec, float progressForMaxAlpha) {
    PlaceholderHighlight h;
    h.animationSpec = std::move(animationSpec);
    // A radial glow from the top start corner, as wide as twice the node's longer side at the end.
    h.brush = [highlightColor](float progress, Size size) {
        float radius = std::max(0.01f, std::max(size.width, size.height) * progress * 2);
        return Brush::radialGradient({highlightColor.copy(0), highlightColor, highlightColor.copy(0)}, Offset{0, 0}, radius);
    };
    // Brighter up to progressForMaxAlpha of the way, fainter after it.
    float peak = std::clamp(progressForMaxAlpha, 0.001f, 0.999f);
    h.alpha = [peak](float progress) { return progress <= peak ? progress / peak : 1 - (progress - peak) / (1 - peak); };
    h.key_ = {1, highlightColor.red(), highlightColor.green(), highlightColor.blue(), highlightColor.alpha(), progressForMaxAlpha};
    return h;
}
PlaceholderHighlight PlaceholderHighlight::shimmer(Color highlightColor) {
    return shimmer(highlightColor, PlaceholderDefaults::shimmerAnimationSpec());
}
PlaceholderHighlight PlaceholderHighlight::shimmer() { return shimmer(PlaceholderDefaults::shimmerHighlightColor()); }

namespace PlaceholderDefaults {

AnimationSpec fadeAnimationSpec() { return infiniteRepeatable(tween(600, 200), RepeatMode::Reverse); }
AnimationSpec shimmerAnimationSpec() { return infiniteRepeatable(tween(1700, 200), RepeatMode::Restart); }

Color color(std::optional<Color> backgroundColor, std::optional<Color> contentColor, float contentAlpha) {
    Color background = backgroundColor.value_or(colorScheme().surface);
    Color content = contentColor.value_or(contentColorFor(background));
    return content.copy(contentAlpha).compositeOver(background);
}
Color fadeHighlightColor(std::optional<Color> backgroundColor, float alpha) { return backgroundColor.value_or(colorScheme().surface).copy(alpha); }
Color shimmerHighlightColor(std::optional<Color> backgroundColor, float alpha) {
    return backgroundColor.value_or(colorScheme().inverseSurface).copy(alpha);
}

} // namespace PlaceholderDefaults

// ---- Modifier::placeholder -----------------------------------------------------------------

namespace {

// Fades by `alpha` what `draw` draws (nothing below 1%, as it is above 99%).
void faded(GraphicsContext& g, const Rect& b, float alpha, const std::function<void()>& draw) {
    if (alpha < 0.01f) return;
    if (alpha >= 0.99f) return draw();
    g.pushLayer(b, CornerRadii(), alpha);
    draw();
    g.popLayer();
}

struct PlaceholderElement final : ModifierElement {
    Color color;
    Shape shape = RectangleShape;
    std::optional<PlaceholderHighlight> highlight;
    std::function<float()> placeholderAlpha, contentAlpha, progress;  // (read as it is drawn: each frame of their animations)

    void draw(GraphicsContext& g, const Rect& b, const LayoutNode& node, const std::function<void()>& drawContent) const override {
        faded(g, b, contentAlpha(), drawContent);
        faded(g, b, placeholderAlpha(), [&] {
            DrawScope d(g, b, node);
            Path outline = shape.createOutline(d.size(), node.rtl ? LayoutDirection::Rtl : LayoutDirection::Ltr).asPath();
            d.drawPath(outline, color);
            if (highlight && highlight->brush && highlight->alpha) {
                float p = progress ? progress() : 0.f;
                d.drawPath(outline, highlight->brush(p, d.size()), highlight->alpha(p));
            }
        });
    }
    bool equals(const ModifierElement& other) const override {
        auto* o = dynamic_cast<const PlaceholderElement*>(&other);
        return o && o->color == color && o->shape == shape && o->highlight == highlight;
    }
};

} // namespace

Modifier Modifier::placeholder(bool visible, CallSite site) const { return placeholder(PlaceholderOptions{.visible = visible}, site); }

Modifier Modifier::placeholder(const PlaceholderOptions& o, CallSite site) const {
    KompozableScope scope(site);
    // The placeholder and the content cross-fade as it shows and goes.
    auto placeholderAlpha = animateFloatAsState(o.visible ? 1.f : 0.f, o.placeholderFadeAnimationSpec);
    auto contentAlpha = animateFloatAsState(o.visible ? 0.f : 1.f, o.contentFadeAnimationSpec);
    auto e = std::make_shared<PlaceholderElement>();
    e->color = o.color.value_or(PlaceholderDefaults::color());
    e->shape = o.shape.value_or(RoundedCornerShape(8));  // (Material 3's shapes.small)
    e->highlight = o.highlight;
    e->placeholderAlpha = [placeholderAlpha] { return placeholderAlpha.value(); };
    e->contentAlpha = [contentAlpha] { return contentAlpha.value(); };
    // The highlight's progress, while the placeholder shows (or is going).
    auto transition = rememberInfiniteTransition();
    if (o.highlight && o.highlight->animationSpec && (o.visible || placeholderAlpha.value() >= 0.01f)) {
        InfiniteState<float> progress = transition.animateFloat(0.f, 1.f, *o.highlight->animationSpec);
        e->progress = [progress] { return progress.value(); };
    }
    return then(std::move(e));
}

// ---- Shimmer -------------------------------------------------------------------------------

AnimationSpec shimmerSpec(int durationMillis, int delayMillis, Easing easing) {
    std::vector<Keyframe> frames{{0, 0.f, easing}, {float(durationMillis), 1.f}};
    if (delayMillis > 0) frames.push_back({float(durationMillis + delayMillis), 1.f});
    return keyframes(float(durationMillis + std::max(0, delayMillis)), std::move(frames));
}

const ShimmerTheme& defaultShimmerTheme() {
    static const ShimmerTheme theme{.animationSpec = infiniteRepeatable(shimmerSpec(800, 1500, LinearEasing), RepeatMode::Restart),
                                    .blendMode = BlendMode::DstIn,
                                    .rotation = 15,
                                    .shaderColors = {colors::White.copy(0.25f), colors::White, colors::White.copy(0.25f)},
                                    .shaderColorStops = std::vector<float>{0, 0.5f, 1},
                                    .shimmerWidth = 400};
    return theme;
}
const KompozitionLocal<ShimmerTheme> LocalShimmerTheme{[] { return defaultShimmerTheme(); }};

struct Shimmer::Data {
    ShimmerTheme theme;
    ShimmerBounds kind = ShimmerBounds::View;
    std::optional<Rect> custom;  // Custom's, once set (none: nothing drawn)
    bool customSet = false;
    Size window;                 // Window's
    std::function<float()> progress;
};

void Shimmer::updateBounds(std::optional<Rect> bounds) const {
    data_->custom = bounds;
    data_->customSet = true;
}

Shimmer rememberShimmer(ShimmerBounds shimmerBounds, std::optional<ShimmerTheme> theme, CallSite site) {
    KompozableScope scope(site);
    auto& data = remember([] { return std::make_shared<Shimmer::Data>(); });
    data->theme = theme.value_or(LocalShimmerTheme.current());
    data->kind = shimmerBounds;
    data->window = LocalWindowSize.current();
    // Its sweep (0..1), the same for every node it is on.
    InfiniteState<float> progress = rememberInfiniteTransition().animateFloat(0.f, 1.f, data->theme.animationSpec);
    data->progress = [progress] { return progress.value(); };
    return Shimmer{data};
}

namespace {

struct ShimmerElement final : ModifierElement {
    std::shared_ptr<Shimmer::Data> data;
    ShimmerTheme theme;

    void draw(GraphicsContext& g, const Rect& b, const LayoutNode& node, const std::function<void()>& drawContent) const override {
        const Shimmer::Data& d = *data;
        // Where it sweeps, in the window: the node, the window, or the app's rect (Custom: none
        // yet, nothing drawn, its content neither).
        Rect view = node.bounds();
        Rect area = view;
        if (d.kind == ShimmerBounds::Window) area = {0, 0, d.window.width, d.window.height};
        if (d.kind == ShimmerBounds::Custom) {
            if (!d.customSet || (d.custom && (d.custom->width <= 0 || d.custom->height <= 0))) return;
            if (d.custom) area = *d.custom;
        }
        if (area.width <= 0 || area.height <= 0) return drawContent();
        // The band's way: across the area along its rotated axis, from wholly before it to wholly
        // after it (compose-shimmer's translationDistance).
        float rotation = std::fmod(std::max(0.f, theme.rotation), 180.f);
        rotation = 90 - std::abs(rotation - 90);  // (0..90..0)
        float radians = rotation * std::numbers::pi_v<float> / 180;
        float halfW = area.width / 2, halfH = area.height / 2;
        float toCorner = std::sqrt(halfW * halfW + halfH * halfH);
        float beta = std::acos(halfW / toCorner);
        float distance = std::cos(beta - radians) * toCorner * 2 + theme.shimmerWidth;
        float progress = d.progress ? d.progress() : 0.f;
        float along = -distance / 2 + distance * progress;
        float theta = theme.rotation * std::numbers::pi_v<float> / 180;
        Offset axis{std::cos(theta), std::sin(theta)};
        // The area's center where this node is drawn.
        Offset pivot{b.x + (area.x + area.width / 2 - view.x), b.y + (area.y + area.height / 2 - view.y)};
        auto at = [&](float t) { return Offset{pivot.x + axis.x * t - b.x, pivot.y + axis.y * t - b.y}; };
        Offset start = at(along - theme.shimmerWidth / 2), end = at(along + theme.shimmerWidth / 2);
        Brush brush = [&] {
            if (theme.shaderColorStops && theme.shaderColorStops->size() == theme.shaderColors.size()) {
                std::vector<ColorStop> stops;
                for (size_t i = 0; i < theme.shaderColors.size(); ++i) stops.push_back({(*theme.shaderColorStops)[i], theme.shaderColors[i]});
                return Brush::linearGradient(std::move(stops), start, end);
            }
            return Brush::linearGradient(theme.shaderColors, start, end);
        }();
        // The content in a layer, the band blended into it (DstIn: the content as opaque as the band).
        g.pushLayer(b, CornerRadii(), 1);
        drawContent();
        DrawScope scope(g, b, node);
        scope.drawRect(brush, Offset{}, std::nullopt, 1, Fill, std::nullopt, theme.blendMode);
        g.popLayer();
    }
    bool equals(const ModifierElement& other) const override {
        auto* o = dynamic_cast<const ShimmerElement*>(&other);
        return o && o->data == data && o->theme == theme;
    }
};

} // namespace

Modifier Modifier::shimmer(CallSite site) const { return shimmer(rememberShimmer(ShimmerBounds::View, std::nullopt, site), site); }

Modifier Modifier::shimmer(const Shimmer& customShimmer, CallSite) const {
    auto e = std::make_shared<ShimmerElement>();
    e->data = customShimmer.data_;
    e->theme = customShimmer.data_->theme;
    return then(std::move(e));
}

} // namespace kompoz
