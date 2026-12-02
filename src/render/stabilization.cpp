#include <bl_render/stabilization.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace bl {

namespace {

constexpr int kBlockSize = 16;
constexpr int kSearchRadius = 8;
constexpr int kSmoothWindow = 5;  // half-width-ish: total window = 2*w+1

// Clamp helper.
inline int clampInt(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

// Sum of absolute differences between two blocks. Returns large value if out of bounds.
double blockSad(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b,
                int w, int h, int bpp, int ax, int ay, int bx, int by) {
    // bounds check
    if (ax < 0 || ay < 0 || bx < 0 || by < 0) return 1e12;
    if (ax + kBlockSize > w || ay + kBlockSize > h) return 1e12;
    if (bx + kBlockSize > w || by + kBlockSize > h) return 1e12;
    double sad = 0.0;
    for (int y = 0; y < kBlockSize; ++y) {
        for (int x = 0; x < kBlockSize; ++x) {
            int ia = ((ay + y) * w + (ax + x)) * bpp;
            int ib = ((by + y) * w + (bx + x)) * bpp;
            // compare luma-ish: average of channels (ignore alpha)
            for (int c = 0; c < bpp && c < 3; ++c) {
                sad += std::abs(static_cast<int>(a[ia + c]) -
                                static_cast<int>(b[ib + c]));
            }
        }
    }
    return sad;
}

// Estimate translation (motion vector) from frame A (prev) to frame B (next).
// Returns (dx, dy) content motion.
void estimateMotion(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b,
                    int w, int h, int bpp, double& outDx, double& outDy) {
    outDx = 0.0;
    outDy = 0.0;
    if (w < kBlockSize || h < kBlockSize) return;

    std::vector<double> dxs;
    std::vector<double> dys;
    const int step = kBlockSize;  // non-overlapping blocks

    for (int by = 0; by + kBlockSize <= h; by += step) {
        for (int bx = 0; bx + kBlockSize <= w; bx += step) {
            double bestSad = 1e18;
            int bestOx = 0;
            int bestOy = 0;
            for (int oy = -kSearchRadius; oy <= kSearchRadius; ++oy) {
                for (int ox = -kSearchRadius; ox <= kSearchRadius; ++ox) {
                    double s = blockSad(a, b, w, h, bpp, bx, by, bx + ox, by + oy);
                    if (s < bestSad) {
                        bestSad = s;
                        bestOx = ox;
                        bestOy = oy;
                    }
                }
            }
            // Accept if not too large (avoid outliers from flat regions): keep all.
            dxs.push_back(static_cast<double>(bestOx));
            dys.push_back(static_cast<double>(bestOy));
        }
    }

    if (dxs.empty()) return;

    // Median
    std::vector<double> sx = dxs, sy = dys;
    std::sort(sx.begin(), sx.end());
    std::sort(sy.begin(), sy.end());
    size_t m = sx.size() / 2;
    outDx = sx[m];
    outDy = sy[m];
}

} // namespace

StabilizationAnalyzer::StabilizationAnalyzer() = default;

StabilizationCurve StabilizationAnalyzer::analyze(
    const std::vector<std::vector<uint8_t>>& frames, int w, int h) {
    StabilizationCurve curve;
    const size_t n = frames.size();
    curve.perFrame.assign(n, StabilizationTransform{});

    if (n == 0 || w <= 0 || h <= 0) return curve;

    // Determine bytes per pixel.
    int bpp = 4;
    if (!frames.empty() && !frames[0].empty()) {
        size_t expected = static_cast<size_t>(w) * h;
        if (expected > 0 && frames[0].size() % expected == 0) {
            bpp = static_cast<int>(frames[0].size() / expected);
            if (bpp < 1) bpp = 4;
        }
    }

    // Cumulative motion (camera path) per frame.
    std::vector<double> cumX(n, 0.0), cumY(n, 0.0);
    // relative motion for frame i (i>=1): motion from frames[i-1] to frames[i]
    for (size_t i = 1; i < n; ++i) {
        // ensure frames valid
        if (frames[i - 1].empty() || frames[i].empty()) {
            cumX[i] = cumX[i - 1];
            cumY[i] = cumY[i - 1];
            continue;
        }
        double dx = 0, dy = 0;
        estimateMotion(frames[i - 1], frames[i], w, h, bpp, dx, dy);
        cumX[i] = cumX[i - 1] + dx;
        cumY[i] = cumY[i - 1] + dy;
    }

    // Smooth cumulative path with moving average.
    std::vector<double> smX(n, 0.0), smY(n, 0.0);
    int half = kSmoothWindow;
    for (size_t i = 0; i < n; ++i) {
        double sx = 0, sy = 0;
        int count = 0;
        int start = static_cast<int>(i) - half;
        int end = static_cast<int>(i) + half;
        if (start < 0) start = 0;
        if (end >= static_cast<int>(n)) end = static_cast<int>(n) - 1;
        for (int j = start; j <= end; ++j) {
            sx += cumX[j];
            sy += cumY[j];
            ++count;
        }
        if (count > 0) {
            smX[i] = sx / count;
            smY[i] = sy / count;
        } else {
            smX[i] = cumX[i];
            smY[i] = cumY[i];
        }
    }

    // Correction transform = smoothed - cumulative (inverse of residual).
    for (size_t i = 0; i < n; ++i) {
        curve.perFrame[i].tx = smX[i] - cumX[i];
        curve.perFrame[i].ty = smY[i] - cumY[i];
        curve.perFrame[i].rotation = 0.0;
        curve.perFrame[i].scale = 1.0;
    }

    return curve;
}

void StabilizationApplier::apply(std::vector<uint8_t>& frame, int w, int h,
                                 const StabilizationTransform& t) {
    if (w <= 0 || h <= 0 || frame.empty()) return;
    size_t expected = static_cast<size_t>(w) * h;
    if (expected == 0) return;
    if (frame.size() % expected != 0) return;
    int bpp = static_cast<int>(frame.size() / expected);
    if (bpp < 1) return;

    int itx = static_cast<int>(std::lround(t.tx));
    int ity = static_cast<int>(std::lround(t.ty));

    std::vector<uint8_t> out = frame;  // copy (background = original edge? we'll zero moved? )
    // Initialize output to zeros (black) for vacated pixels.
    std::fill(out.begin(), out.end(), 0);

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int sx = x - itx;
            int sy = y - ity;
            if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
            size_t si = (static_cast<size_t>(sy) * w + sx) * bpp;
            size_t di = (static_cast<size_t>(y) * w + x) * bpp;
            for (int c = 0; c < bpp; ++c) {
                out[di + c] = frame[si + c];
            }
        }
    }
    frame.swap(out);
}

} // namespace bl