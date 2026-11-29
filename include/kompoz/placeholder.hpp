#pragma once

// Placeholders while content loads (skeletons), and the shimmer over them. Compose has neither
// since Accompanist's placeholder was retired; these are the APIs Compose apps took up instead:
//
// eygraber's compose-placeholder (Accompanist's, Material 3's defaults): the node drawn as a shape
// of one color, its content faded out, while `visible`; a highlight moving over it.
//   Text(name, modifier = Modifier.placeholder(visible = loading, highlight = PlaceholderHighlight.shimmer()))
//
// valentinilk's compose-shimmer: the content (a skeleton's grey boxes) masked by a bright band
// sweeping across it; all shimmers of one rememberShimmer (ShimmerBounds.Window: of the window) in
// step.
//   Column(modifier = Modifier.shimmer()) { Box(Modifier.size(48.dp).background(Color.LightGray)); … }

#include "animation.hpp"
#include "graphics.hpp"
#include "layout.hpp"
#include "named.hpp"
#include "runtime.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace kompoz {

// What moves over a placeholder (compose-placeholder's PlaceholderHighlight): a brush for the
// animation's progress (0..1) and the node's size, at an alpha for that progress, the progress
// run by `animationSpec` (infinitely repeated).
struct PlaceholderHighlight {
    std::optional<AnimationSpec> animationSpec;
    std::function<Brush(float progress, Size size)> brush;
    std::function<float(float progress)> alpha;

    // A color fading in and out over the whole placeholder. Without a color (Material 3's):
    // PlaceholderDefaults::fadeHighlightColor().
    static PlaceholderHighlight fade(Color highlightColor, AnimationSpec animationSpec);
    static PlaceholderHighlight fade(Color highlightColor);
    static PlaceholderHighlight fade();
    // A glow growing from the top start corner across it, brightest at progressForMaxAlpha of its
    // way. Without a color: PlaceholderDefaults::shimmerHighlightColor().
    static PlaceholderHighlight shimmer(Color highlightColor, AnimationSpec animationSpec, float progressForMaxAlpha = 0.6f);
    static PlaceholderHighlight shimmer(Color highlightColor);
    static PlaceholderHighlight shimmer();
    // fade(highlightColor = …, animationSpec = …), shimmer(…, progressForMaxAlpha = …): by name.
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    static PlaceholderHighlight fade(A&&... args);
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    static PlaceholderHighlight shimmer(A&&... args);

    // Equal when they are the same fade or shimmer (their kind, color and progressForMaxAlpha); one
    // of one's own (its brush and alpha set) equals none.
    friend bool operator==(const PlaceholderHighlight& a, const PlaceholderHighlight& b) { return !a.key_.empty() && a.key_ == b.key_; }
    std::vector<float> key_;
};

namespace PlaceholderDefaults {
// infiniteRepeatable(tween(600, delay 200), Reverse) and infiniteRepeatable(tween(1700, delay 200), Restart).
AnimationSpec fadeAnimationSpec();
AnimationSpec shimmerAnimationSpec();
// The placeholder's color: contentColor at contentAlpha over backgroundColor (Material 3's surface
// and what goes on it, at 10%).
Color color(std::optional<Color> backgroundColor = {}, std::optional<Color> contentColor = {}, float contentAlpha = 0.1f);
Color fadeHighlightColor(std::optional<Color> backgroundColor = {}, float alpha = 0.3f);   // surface at 30%
Color shimmerHighlightColor(std::optional<Color> backgroundColor = {}, float alpha = 0.75f);  // inverseSurface at 75%
} // namespace PlaceholderDefaults

// Modifier::placeholder's (unset color and shape: Material 3's PlaceholderDefaults::color() and
// shapes.small, 8 dp).
struct PlaceholderOptions {
    bool visible = true;
    std::optional<Color> color;
    std::optional<Shape> shape;
    std::optional<PlaceholderHighlight> highlight;
    AnimationSpec placeholderFadeAnimationSpec = spring();
    AnimationSpec contentFadeAnimationSpec = spring();
};

// Where a shimmer's band sweeps (compose-shimmer's ShimmerBounds): each node its own (View), the
// window (Window: all in step), or a rect the app sets (Custom: nothing drawn until it does).
enum class ShimmerBounds { View, Window, Custom };

// How a shimmer looks and moves (compose-shimmer's ShimmerTheme).
struct ShimmerTheme {
    AnimationSpec animationSpec;
    BlendMode blendMode = BlendMode::DstIn;
    float rotation = 15;  // degrees, 0 and up
    std::vector<Color> shaderColors;
    std::optional<std::vector<float>> shaderColorStops;
    float shimmerWidth = 400;  // dp
    friend bool operator==(const ShimmerTheme& a, const ShimmerTheme& b) {
        return a.blendMode == b.blendMode && a.rotation == b.rotation && a.shaderColors == b.shaderColors &&
               a.shaderColorStops == b.shaderColorStops && a.shimmerWidth == b.shimmerWidth;  // (the spec: as the theme's)
    }
};
// keyframes: 0 to 1 in durationMillis (easing), then 1 for delayMillis.
AnimationSpec shimmerSpec(int durationMillis = 300, int delayMillis = 0, Easing easing = LinearEasing);
// 800 ms linear and 1.5 s still, repeated; DstIn; 15°; white at 25%, 100%, 25%; 400 dp wide.
const ShimmerTheme& defaultShimmerTheme();
extern const KompozitionLocal<ShimmerTheme> LocalShimmerTheme;

// A shimmer's animation and bounds (compose-shimmer's Shimmer): Modifier::shimmer(it) on every
// node it sweeps over.
class Shimmer {
public:
    // ShimmerBounds::Custom's (in the window, dp); none: the node's own (as View).
    void updateBounds(std::optional<Rect> bounds) const;
    friend bool operator==(const Shimmer& a, const Shimmer& b) { return a.data_ == b.data_; }
    struct Data;
    std::shared_ptr<Data> data_;
};
Shimmer rememberShimmer(ShimmerBounds shimmerBounds, std::optional<ShimmerTheme> theme = {}, CallSite site = CallSite::current());
// rememberShimmer(shimmerBounds = ShimmerBounds.Window, theme = …): by name.
template <class... A>
    requires(detail::anyNamedArgument<A...>)
Shimmer rememberShimmer(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::ShimmerBounds, n::Theme>;
    static_assert(P::check<A...>());
    std::optional<ShimmerTheme> theme;
    P::set<n::Theme>(theme, args...);
    return rememberShimmer(ShimmerBounds(P::arg<n::ShimmerBounds>(args...)), theme);
}

// ---- by name ----

template <class... A>
    requires(detail::anyNamedArgument<A...>)
PlaceholderHighlight PlaceholderHighlight::fade(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::HighlightColor, n::AnimationSpec>;
    static_assert(P::check<A...>());
    Color color = P::get<n::HighlightColor>(PlaceholderDefaults::fadeHighlightColor(), args...);
    return fade(color, P::get<n::AnimationSpec>(PlaceholderDefaults::fadeAnimationSpec(), args...));
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
PlaceholderHighlight PlaceholderHighlight::shimmer(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::HighlightColor, n::AnimationSpec, n::ProgressForMaxAlpha>;
    static_assert(P::check<A...>());
    Color color = P::get<n::HighlightColor>(PlaceholderDefaults::shimmerHighlightColor(), args...);
    return shimmer(color, P::get<n::AnimationSpec>(PlaceholderDefaults::shimmerAnimationSpec(), args...),
                   float(P::get<n::ProgressForMaxAlpha>(0.6f, args...)));
}

template <class... A>
    requires(detail::anyNamedArgument<A...>)
Modifier Modifier::placeholder(A&&... args) const {
    namespace n = detail::names;
    using P = detail::Params<n::Visible, n::Color, n::Shape, n::Highlight, n::PlaceholderFadeAnimationSpec, n::ContentFadeAnimationSpec>;
    static_assert(P::check<A...>());
    PlaceholderOptions o;
    P::set<n::Visible>(o.visible, args...);
    P::set<n::Color>(o.color, args...);
    P::set<n::Shape>(o.shape, args...);
    if constexpr (P::given<n::Highlight, A...>()) {
        auto&& h = P::arg<n::Highlight>(args...);
        if constexpr (!requires { std::remove_cvref_t<decltype(h)>::kompozNull; }) o.highlight = PlaceholderHighlight(h);
    }
    P::set<n::PlaceholderFadeAnimationSpec>(o.placeholderFadeAnimationSpec, args...);
    P::set<n::ContentFadeAnimationSpec>(o.contentFadeAnimationSpec, args...);
    return placeholder(o);
}

} // namespace kompoz
