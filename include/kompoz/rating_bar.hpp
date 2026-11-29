#pragma once

// A row of stars to rate with, or to show a rating (a914-gowtham's compose-ratingbar, the rating
// bar Compose apps use; Compose has none):
//
//   var rating by remember { mutableStateOf(3.5f) }
//   RatingBar(value = rating, stepSize = StepSize.HALF, style = RatingBarStyle.Fill(),
//             onValueChange = { rating = it }, onRatingChanged = { save(it) })
//
// A press sets the rating at once and a drag across the stars changes it (onValueChange); when
// the finger is let go, onRatingChanged has the rating it ended on. An indicator (isIndicator)
// only shows one, a fraction of a star filled. Accessibility services see it as a slider of 0 to
// numOfStars, and set it so too.

#include "graphics.hpp"
#include "layout.hpp"
#include "named.hpp"
#include "runtime.hpp"

#include <functional>
#include <optional>
#include <variant>

namespace kompoz {

// How far one step of the rating goes (compose-ratingbar's StepSize): a whole star or half of one.
struct StepSize {
    int halves = 2;
    static const StepSize ONE, HALF;
    friend constexpr bool operator==(StepSize, StepSize) = default;
};
inline constexpr StepSize StepSize::ONE{2}, StepSize::HALF{1};

// How the stars look (compose-ratingbar's RatingBarStyle): Fill's, the inactive part of each star
// filled in a fainter color; Stroke's (the Default), outlined. Sizes in dp.
struct RatingBarStyle {
    struct Fill {
        Color activeColor = Color::argb(0xFFFFCA00);
        Color inActiveColor = Color::argb(0x66FFCA00);
        friend bool operator==(const Fill&, const Fill&) = default;
    };
    struct Stroke {
        float width = 1;
        Color activeColor = Color::argb(0xFFFFCA00);
        Color strokeColor = Color::argb(0xFF888888);
        friend bool operator==(const Stroke&, const Stroke&) = default;
    };
    static const RatingBarStyle Default;  // (Stroke())

    RatingBarStyle(Fill fill) : style(fill) {}
    RatingBarStyle(Stroke stroke) : style(stroke) {}
    Color activeColor() const { return std::visit([](const auto& s) { return s.activeColor; }, style); }
    std::variant<Fill, Stroke> style;
    friend bool operator==(const RatingBarStyle&, const RatingBarStyle&) = default;
};

// RatingBar's (a star `size` wide and high, `spaceBetween` on each side between them).
struct RatingBarOptions {
    int numOfStars = 5;
    float size = 32, spaceBetween = 6;
    bool isIndicator = false;
    StepSize stepSize = StepSize::ONE;
    bool hideInactiveStars = false;  // (the stars after the rating aren't drawn; it can't be changed)
    RatingBarStyle style = RatingBarStyle::Default;
    std::optional<Painter> painterEmpty, painterFilled;  // drawn in place of the stars (both, or neither)
    friend bool operator==(const RatingBarOptions&, const RatingBarOptions&) = default;
};

namespace detail {
// The rating a press or a drag at `x` (dp, from the start) gives (compose-ratingbar's
// RatingBarUtils.calculateStars): 0 before the first star, else the star it is over (or, by halves,
// the half).
float calculateStars(float x, float spaceBetween, int numOfStars, StepSize stepSize, float starSize);
void RatingBar(float value, const Modifier& modifier, const RatingBarOptions& options, std::function<void(float)> onValueChange,
               std::function<void(float)> onRatingChanged, CallSite site = CallSite::current());
struct RatingBarImpl {
    using P = Params<names::Value, names::Modifier, names::NumOfStars, names::Size, names::SpaceBetween, names::IsIndicator, names::StepSize,
                     names::HideInactiveStars, names::Style, names::PainterEmpty, names::PainterFilled, names::OnValueChange, names::OnRatingChanged,
                     BlockWith<float>>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        static_assert(!(P::template given<names::OnRatingChanged, A...>() && P::template blockGiven<A...>()),
                      "RatingBar: onRatingChanged by its name or as the block, not both");
        RatingBarOptions o;
        P::set<names::NumOfStars>(o.numOfStars, args...);
        P::set<names::Size>(o.size, args...);
        P::set<names::SpaceBetween>(o.spaceBetween, args...);
        P::set<names::IsIndicator>(o.isIndicator, args...);
        P::set<names::StepSize>(o.stepSize, args...);
        P::set<names::HideInactiveStars>(o.hideInactiveStars, args...);
        P::set<names::Style>(o.style, args...);
        if constexpr (P::template given<names::PainterEmpty, A...>()) o.painterEmpty = Painter(P::arg<names::PainterEmpty>(args...));
        if constexpr (P::template given<names::PainterFilled, A...>()) o.painterFilled = Painter(P::arg<names::PainterFilled>(args...));
        std::function<void(float)> onValueChange = P::arg<names::OnValueChange>(args...), onRatingChanged;
        if constexpr (P::template blockGiven<A...>()) onRatingChanged = std::get<sizeof...(A) - 1>(std::forward_as_tuple(std::forward<A>(args)...));
        else onRatingChanged = P::get<names::OnRatingChanged>(std::function<void(float)>([](float) {}), args...);
        RatingBar(float(P::arg<names::Value>(args...)), P::get<names::Modifier>(Modifier{}, args...), o, std::move(onValueChange),
                  std::move(onRatingChanged), site);
    }
};
} // namespace detail
inline constexpr Composable<detail::RatingBarImpl> RatingBar;

} // namespace kompoz
