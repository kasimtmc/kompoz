// A row of stars to rate with (rating_bar.hpp: compose-ratingbar's RatingBar).

#include <kompoz/draw.hpp>
#include <kompoz/gestures.hpp>
#include <kompoz/rating_bar.hpp>
#include <kompoz/state.hpp>
#include <kompoz/widgets.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kompoz {

const RatingBarStyle RatingBarStyle::Default{RatingBarStyle::Stroke{}};

namespace detail {

float calculateStars(float x, float spaceBetween, int numOfStars, StepSize stepSize, float starSize) {
    if (x <= 0) return 0;
    float slot = starSize + 2 * spaceBetween;  // (a star and the space on its two sides)
    for (int i = 1; i <= numOfStars; ++i) {
        if (x < float(i) * slot) {
            if (stepSize == StepSize::ONE) return float(i);
            return x - float(i - 1) * slot <= starSize / 2 ? float(i) - 0.5f : float(i);
        }
    }
    return 0;
}

} // namespace detail

namespace {

// A star of five spikes in `size` (compose-ratingbar's Path.addStar): its outer points on half the
// smaller side, its inner ones on a fifth of it, the first at the top center.
Path starPath(Size size) {
    constexpr int spikes = 5;
    constexpr double pi = std::numbers::pi;
    double outer = std::min(size.width, size.height) * 0.5, inner = std::min(size.width, size.height) * 0.2;
    double cx = size.width / 2, cy = size.height / 2, angle = pi / 2, section = 2 * pi / spikes;
    Path path;
    path.moveTo(float(cx), 0);
    for (int i = 1; i <= spikes; ++i) {
        angle += section / 2;
        path.lineTo(float(cx + std::cos(angle) * inner), float(cy - std::sin(angle) * inner));
        angle += section / 2;
        path.lineTo(float(cx + std::cos(angle) * outer), float(cy - std::sin(angle) * outer));
    }
    path.close();
    return path;
}

// One star, `fraction` of it filled from its start side (compose-ratingbar's RatingStar).
void drawStar(DrawScope& d, float fraction, const RatingBarOptions& o, bool rtl) {
    Size size = d.size();
    float split = size.width * (rtl ? 1 - fraction : fraction);
    Rect filled = rtl ? Rect{split, 0, size.width - split, size.height} : Rect{0, 0, split, size.height};
    Rect empty = rtl ? Rect{0, 0, split, size.height} : Rect{split, 0, size.width - split, size.height};
    Path path = starPath(size);
    const auto* stroke = std::get_if<RatingBarStyle::Stroke>(&o.style.style);
    const auto* fill = std::get_if<RatingBarStyle::Fill>(&o.style.style);
    if (filled.width > 0)
        d.clipRect({filled.x, filled.y}, {filled.width, filled.height}, [&](DrawScope& c) {
            if (o.painterFilled) return o.painterFilled->draw(c, {size.height, size.height});
            Color active = o.style.activeColor();
            c.drawPath(path, active);
            c.drawPath(path, active, 1, Stroke(stroke ? stroke->width : 1));  // (its border)
        });
    if (empty.width > 0)
        d.clipRect({empty.x, empty.y}, {empty.width, empty.height}, [&](DrawScope& c) {
            if (o.painterEmpty) return o.painterEmpty->draw(c, {size.height, size.height});
            if (fill) c.drawPath(path, fill->inActiveColor);
            else if (stroke) c.drawPath(path, stroke->strokeColor, 1, Stroke(stroke->width));
        });
}

// A rating as it is read out: "3", "3.5".
std::string ratingText(float value) {
    float tenths = std::round(value * 10);
    if (std::fmod(tenths, 10.f) == 0) return std::to_string(int(tenths / 10));
    return std::to_string(int(tenths / 10)) + "." + std::to_string(int(std::fmod(tenths, 10.f)));
}

} // namespace

namespace detail {

void RatingBar(float value, const Modifier& modifier, const RatingBarOptions& options, std::function<void(float)> onValueChange,
               std::function<void(float)> onRatingChanged, CallSite site) {
    KompozableScope scope(site);
    bool rtl = LocalLayoutDirection.current() == LayoutDirection::Rtl;
    bool interactive = !options.isIndicator && !options.hideInactiveStars;
    struct Latest {
        RatingBarOptions options;
        std::function<void(float)> onValueChange, onRatingChanged;
        bool rtl = false;
    };
    auto latest = rememberUpdatedState(Latest{options, onValueChange, onRatingChanged, rtl});
    int n = std::max(0, options.numOfStars);

    // To accessibility services a slider of 0 to the stars, by its steps (here, not in the original).
    SemanticsProperties semantics{.stateDescription = ratingText(value) + " / " + std::to_string(n)};
    if (interactive) {
        int steps = n * (options.stepSize == StepSize::HALF ? 2 : 1) - 1;
        semantics.role = SemanticsRole::Slider;
        semantics.progressBarRangeInfo = ProgressBarRangeInfo{value, 0, float(n), std::max(0, steps)};
        semantics.setProgress = [latest, n](float v) {
            const Latest& l = latest.get();
            float step = l.options.stepSize == StepSize::HALF ? 0.5f : 1.f;
            float rating = std::clamp(std::round(v / step) * step, 0.f, float(n));
            if (l.onValueChange) l.onValueChange(rating);
            if (l.onRatingChanged) l.onRatingChanged(rating);
            return true;
        };
    }
    Modifier m = modifier.semantics(semantics);
    if (interactive) {
        // A press sets the rating, a drag across the stars changes it; letting go reports where it
        // ended (compose-ratingbar's two detectors, as one: a drag past the slop isn't a tap).
        m = m.pointerInput(0, [latest](PointerInputScope& s) -> Task {
            auto starsAt = [&](float x) {
                const Latest& l = latest.get();
                float width = s.size().width;
                x = std::clamp(x, -1.f, width);
                if (l.rtl) x = width - x;  // (mirrored: the first star is at the right)
                return calculateStars(x, l.options.spaceBetween, l.options.numOfStars, l.options.stepSize, l.options.size);
            };
            while (true) {
                PointerEvent down = co_await s.awaitPointerEvent();
                if (down.type != PointerEventType::Press) continue;
                float pressed = starsAt(down.change.position.x);
                if (latest.get().onValueChange) latest.get().onValueChange(pressed);
                float dragged = pressed, travelled = 0;
                bool dragging = false, released = false;
                while (true) {
                    PointerEvent e = co_await s.awaitPointerEvent();
                    if (e.type == PointerEventType::Cancel) break;
                    if (e.type == PointerEventType::Move) {
                        if (!dragging) {
                            if (e.change.isConsumed()) break;  // (taken by something else)
                            travelled += e.change.positionChange().x;
                            if (std::abs(travelled) <= s.viewConfiguration().touchSlop) continue;
                            dragging = true;
                        }
                        e.change.consume();
                        dragged = starsAt(e.change.position.x);
                        if (latest.get().onValueChange) latest.get().onValueChange(dragged);
                    }
                    if (e.type == PointerEventType::Release) {
                        released = !e.change.isConsumed() || dragging;
                        break;
                    }
                }
                if (released && latest.get().onRatingChanged) latest.get().onRatingChanged(dragging ? dragged : pressed);
            }
        });
    }
    RatingBarOptions o = options;
    Row(m, [o, value, n, rtl] {
        // Each star's share of the rating, the whole ones first (compose-ratingbar's ComposeStars).
        float remaining = value;
        for (int i = 1; i <= n; ++i) {
            float fraction;
            if (remaining == 0) fraction = 0;
            else if (remaining >= 1) {
                remaining -= 1;
                fraction = 1;
            } else {
                fraction = remaining;
                remaining = 0;
            }
            if (o.hideInactiveStars && fraction == 0) break;
            fraction = std::clamp(fraction, 0.f, 1.f);
            ::kompoz::Canvas(Modifier()
                       .padding(i > 1 ? o.spaceBetween : 0, 0, i < n ? o.spaceBetween : 0, 0)
                       .size(o.size)
                       .testTag("RatingStar"),
                   [o, fraction, rtl](DrawScope& d) { drawStar(d, fraction, o, rtl); });
        }
    });
}

} // namespace detail

} // namespace kompoz
