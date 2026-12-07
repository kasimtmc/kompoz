#pragma once

// What the Vico port's sources share beside the public headers.

#include <kompoz/vico.hpp>

#include <cmath>
#include <vector>

namespace kompoz::vico {

// Half away from zero at .5 of the magnitude (Vico's roundedToNearest).
inline double roundedToNearest(double v) {
    double a = std::abs(v);
    return (v < 0 ? -1 : 1) * (std::fmod(a, 1) >= 0.5 ? std::ceil(a) : std::floor(a));
}
// A rect from its edges (Compose's Rect(left, top, right, bottom)); whether two overlap, one is empty.
inline Rect ltrb(float left, float top, float right, float bottom) { return {left, top, right - left, bottom - top}; }
inline bool overlaps(const Rect& a, const Rect& b) { return a.right() > b.x && b.right() > a.x && a.bottom() > b.y && b.bottom() > a.y; }
inline bool isEmpty(const Rect& r) { return r.width <= 0 || r.height <= 0; }
inline Rect translated(Rect r, float dx, float dy) { return {r.x + dx, r.y + dy, r.width, r.height}; }

// The greatest common divisor of two x-deltas, to four decimals (Vico's gcdWith).
double gcdWith(double a, double b);
// A value as an axis labels it: never blank (Vico's formatForAxis).
std::string formatForAxis(const CartesianValueFormatter& formatter, const CartesianMeasuringContext& context, double value,
                          std::optional<AxisPosition> verticalAxisPosition);

// Vico's Position negations (-position): start and end, top and bottom swapped.
inline Position::Horizontal flipped(Position::Horizontal p) {
    return p == Position::Horizontal::Start ? Position::Horizontal::End : p == Position::Horizontal::End ? Position::Horizontal::Start : p;
}
inline Position::Vertical flipped(Position::Vertical p) {
    return p == Position::Vertical::Top ? Position::Vertical::Bottom : p == Position::Vertical::Bottom ? Position::Vertical::Top : p;
}
// Vico's Position.Vertical.inBounds: the position kept where something that tall fits in `bounds`
// `referenceDistance` from `referenceY`, else the other side.
inline Position::Vertical inBounds(Position::Vertical p, const Rect& bounds, float componentHeight, float referenceY, float referenceDistance = 0) {
    bool topFits = referenceY - referenceDistance - componentHeight >= bounds.y;
    bool centerFits = referenceY - componentHeight / 2 >= bounds.y && referenceY + componentHeight / 2 <= bounds.bottom();
    bool bottomFits = referenceY + referenceDistance + componentHeight <= bounds.bottom();
    switch (p) {
    case Position::Vertical::Top: return topFits ? p : Position::Vertical::Bottom;
    case Position::Vertical::Bottom: return bottomFits ? p : Position::Vertical::Top;
    case Position::Vertical::Center: return centerFits ? p : topFits ? Position::Vertical::Top : Position::Vertical::Bottom;
    }
    return p;
}
// A component's shape, where it is a ShapeComponent (a marker label's background's).
std::optional<Shape> shapeOf(const Component& component);
// A component's paint at its top (side 1) or bottom (−1) middle, `width` x `height` (Vico's
// extractColor: a marker indicator's color).
inline Color extractColor(const Fill& fill, float width, float height, int side = 1) {
    float w = std::max(width, 1.f), h = std::max(height, 1.f);
    return detail::colorAt(fill, {w, h}, {std::floor(w / 2), side == 1 ? 0.f : std::floor(h - 1)});
}
// How far the content can scroll past the layer area (Vico's getMaxScrollDistance).
float maxScrollDistance(const CartesianDrawingContext& context);

} // namespace kompoz::vico
