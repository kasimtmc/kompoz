#pragma once

// What kompoz_tests' files share: TEST and CHECK, the registry main() runs, and helpers. (The tests are in
// more than one file: GCC's sanitized compile of one file of them all ran CI's 16 GB runner out of memory.)

#include <kompoz/adaptive.hpp>
#include <kompoz/kompoz.hpp>
#include <kompoz/kotlin.hpp>
#include <kompoz/testing.hpp>

#include <atomic>
#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#endif
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <numeric>
#include <fstream>
#include <functional>
#include <numbers>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace kompoz;
using kompoz::testing::KompozTestRule;

// The tests of every file of kompoz_tests, and the failed checks: one of each for the program.
inline int failures = 0;
inline std::vector<std::pair<const char*, void (*)()>>& registry() {
    static std::vector<std::pair<const char*, void (*)()>> tests;
    return tests;
}
struct Register {
    Register(const char* name, void (*fn)()) { registry().emplace_back(name, fn); }
};


#define TEST(name)                                \
    static void name();                           \
    static Register register_##name(#name, name); \
    static void name()

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "  %s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                            \
        }                                                                          \
    } while (0)

inline bool near(float a, float b) { return std::abs(a - b) < 0.5f; }
inline bool near(float a, float b, float tolerance) { return std::abs(a - b) < tolerance; }
// The same in 8 bits: as an sRGB color keeps a channel (its alpha, a component), a half up.
inline bool near8(float a, float b) { return std::lround(a * 255) == std::lround(b * 255); }
// A gradient's color between two of its colors: each sRGB component along (Skia's).
inline Color alongGradient(Color a, Color b, float t) {
    return {lerp(a.red(), b.red(), t), lerp(a.green(), b.green(), t), lerp(a.blue(), b.blue(), t), lerp(a.alpha(), b.alpha(), t)};
}

// What a recorded transform (pushTransform's matrix, a graphicsLayer's) does: its scale across and
// down, its turn (degrees, clockwise), how far it moves the origin, and the point it scales and
// turns about (absolute; where it only moves: none).
struct Placed {
    float scaleX = 1, scaleY = 1, turn = 0;
    Offset moved;
    std::optional<Offset> pivot;
    std::optional<float> pivotX, pivotY;
};
inline Placed placedOf(const Matrix& m) {
    Placed p;
    float a = m(0, 0), b = m(0, 1), c = m(1, 0), d = m(1, 1), tx = m(3, 0), ty = m(3, 1);
    p.scaleX = std::hypot(a, b);
    p.scaleY = std::hypot(c, d);
    p.turn = std::atan2(b, a) * 180 / std::numbers::pi_v<float>;
    p.moved = {tx, ty};
    float det = (1 - a) * (1 - d) - c * b;  // (I - A) pivot = translation
    if (std::abs(det) > 1e-6f) p.pivot = Offset{((1 - d) * tx + c * ty) / det, (b * tx + (1 - a) * ty) / det};
    // Only scaled: where it scales about across and down, each where it scales that way.
    if (b == 0 && c == 0 && std::abs(1 - a) > 1e-6f) p.pivotX = tx / (1 - a);
    if (b == 0 && c == 0 && std::abs(1 - d) > 1e-6f) p.pivotY = ty / (1 - d);
    return p;
}

// ---- Helpers of tests in both files ----

// A vector's paths (in its groups too), each with where its groups put it (to the viewport, by
// Compose's group matrices) and the clips it is drawn inside (in viewport units, outermost first).
struct PlacedPath {
    const VectorPath* path;
    Matrix m;
    std::vector<Path> clips;
    std::vector<Offset> points() const {  // its path's points (ends of its segments), placed
        std::vector<Offset> out;
        Path drawn = toPath(path->pathData);
        for (const PathCommand& c : drawn.commands())
            if (c.verb != PathCommand::Verb::Close) out.push_back(m.map(Offset{c.x, c.y}));
        return out;
    }
    Rect box() const {
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (Offset p : points()) x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y);
        return {x0, y0, x1 - x0, y1 - y0};
    }
};
inline std::vector<PlacedPath> placedPaths(const VectorGroup& g, const Matrix& outer = {}, const std::vector<Path>& clips = {}) {
    Matrix m;
    m.translate(g.translationX + g.pivotX, g.translationY + g.pivotY);
    m.rotateZ(g.rotation);
    m.scale(g.scaleX, g.scaleY, 1);
    m.translate(-g.pivotX, -g.pivotY);
    m *= outer;  // (its own, then its parents')
    std::vector<Path> in = clips;
    if (!g.clipPathData.empty()) {
        in.push_back(toPath(g.clipPathData));
        in.back().transform(m);
    }
    std::vector<PlacedPath> out;
    for (const VectorNode& n : g) {
        if (const VectorPath* p = n.path()) {
            out.push_back({p, m, in});
        } else {
            std::vector<PlacedPath> inner = placedPaths(*n.group(), m, in);
            out.insert(out.end(), inner.begin(), inner.end());
        }
    }
    return out;
}
inline std::vector<PlacedPath> placedPaths(const ImageVector& v) { return placedPaths(v.root()); }

// What a painter draws `v` as into all of a `size` dp scope at `density`: the bitmap it keeps
// for that size, drawn (`screen`), and what was drawn into it, replayed (`bitmap`, in its
// pixels; no renderer here, so it waits for one).
struct VectorDrawing {
    testing::RecordingCanvas screen, bitmap;
    ImageBitmap image;
};
inline void drawVectorAt(VectorDrawing& d, const ImageVector& v, Size size, float density = 1, std::optional<ColorFilter> filter = {},
                  LayoutDirection direction = LayoutDirection::Ltr) {
    DrawScope scope(d.screen, {0, 0, size.width, size.height}, nullptr, {density}, direction);
    detail::drawVector(scope, v, 1, filter);
    if (d.screen.drawnImages.empty()) return;
    d.image = d.screen.drawnImages.back();
    for (const auto& list : detail::bitmaps::pending(d.image)) list->replay(d.bitmap);
}
// The colors of the paths drawn into the vectors' bitmaps that `canvas` drew.
inline std::vector<Color> vectorPathColors(const testing::RecordingCanvas& canvas) {
    std::vector<Color> colors;
    for (const ImageBitmap& image : canvas.drawnImages) {
        if (!detail::vectorDrawnInto(image)) continue;
        testing::RecordingCanvas drawn;
        for (const auto& list : detail::bitmaps::pending(image)) list->replay(drawn);
        colors.insert(colors.end(), drawn.pathColors.begin(), drawn.pathColors.end());
    }
    return colors;
}


inline bool sameRect(Rect a, Rect b) { return near(a.x, b.x) && near(a.y, b.y) && near(a.width, b.width) && near(a.height, b.height); }

// How far a scroll container's own stretch is pulled along an axis (0 vertical, 1 horizontal).
inline float stretchOf(const LayoutNode* node, int axis) {
    auto* stretch = dynamic_cast<const detail::StretchOverscroll*>(node->stretch.get());
    return stretch ? stretch->amount[axis] : 0;
}


inline void tap(KompozTestRule& rule, Offset p) {
    rule.host().pointerDown(p);
    rule.advanceFrame();
    rule.host().pointerUp(p);
    rule.advanceFrame();
}
using Log = std::shared_ptr<std::vector<std::string>>;

inline void slowDrag(KompozTestRule& rule, Offset from, Offset to, int frames = 20) {
    rule.host().pointerDown(from);
    for (int i = 1; i <= frames; ++i) {
        rule.advanceFrame();
        float t = float(i) / float(frames);
        rule.host().pointerMove({from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t});
    }
    rule.advanceTimeBy(200);
    rule.host().pointerUp(to);
    rule.advanceFrame();
}
