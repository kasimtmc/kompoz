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

} // namespace kompoz::vico
