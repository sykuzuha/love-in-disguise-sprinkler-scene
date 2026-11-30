// Six sprinklers on a ring. Each one sprays two continuous, mirrored jets. The aim of the nozzle sweeps from
// the cleft of a heart down to its tip, and every droplet is aimed so that it reaches its own point on the
// heart outline at one shared moment t*. The two jets cross over each other near the top, and at t* all of the
// water forms a vertical, camera-facing heart (tip at the sprinkler) that then falls. Raised side-angle 3D view.
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <fstream>
#include <random>
#include <vector>

namespace {
// ---------- output / timing ----------
constexpr int   W = 960, H = 540;
constexpr int   fps = 60;
constexpr int   substeps = 3;                 // physics steps per frame (smooth motion + motion blur)
constexpr float slowdown = 2.0f;              // 1 = real time, 2 = half speed, 3 = a third of the speed, ...

// ---------- scene (world units = metres, y is up) ----------
constexpr float PI = 3.14159265f;
constexpr float g = 9.81f;
constexpr int   numSprinklers = 6;
constexpr float ringRadius = 3.4f;
constexpr float nozzleHeight = 0.5f;
constexpr float dropRadius = 0.045f;          // world-space droplet radius

// ---------- heart sweep ----------
// Droplet k leaves the nozzle at time tau_k and is aimed at heart point k so that it arrives there at the shared
// moment t*. Its flight time is T_k = t* - tau_k, and the launch velocity is v = (target - p0)/T_k + 0.5*g*T_k.
// The first droplet (aimed at the cleft) flies longest, the last one (aimed at the tip) flies shortest.
constexpr float heartScale = 0.075f;          // metres per heart-curve unit (design heart ~2.4 m wide, 2.2 m tall)
constexpr float simDt = 1.0f / (fps * substeps * slowdown);   // simulated seconds per physics step
constexpr float flightMax = 0.85f;            // flight time of the first droplet fired (aimed at the cleft)
constexpr float flightMin = 0.25f;            // flight time of the last droplet fired (aimed at the tip)
constexpr int   emitSteps = static_cast<int>((flightMax - flightMin) / simDt + 0.5f);   // steps spent sweeping
constexpr int   pauseSteps = 0;               // >0 = gap with no water between hearts
constexpr int   cycleLen = emitSteps + pauseSteps;
constexpr int   staggerSteps = 0;             // e.g. cycleLen / numSprinklers makes hearts ripple around the ring
constexpr float maxAge = 2.0f;                // droplets fade out and vanish by this age
constexpr int   cyclesInVideo = 6;
constexpr int   frames = cyclesInVideo * cycleLen / substeps;   // video loops seamlessly (cycleLen should divide by substeps)
constexpr int   warmupCycles = 4;             // simulate a few cycles before frame 0 so the scene is already running

// ---------- camera: raised, from the side ----------
constexpr float camYawDeg = 0.0f, camPitchDeg = 28.0f, camDist = 17.5f, focal = 1089.0f;

struct Vec3 { float x, y, z; };
Vec3  operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3  operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3  operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3  cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec3  normalize(Vec3 a) { return a * (1.0f / std::sqrt(dot(a, a))); }

struct Camera {
    Vec3 pos, fwd, right, up;
    bool project(Vec3 p, float& sx, float& sy, float& depth) const {
        const Vec3 v = p - pos;
        depth = dot(v, fwd);
        if (depth < 0.1f) return false;
        sx = W * 0.5f + focal * dot(v, right) / depth;
        sy = H * 0.5f - focal * dot(v, up) / depth;
        return true;
    }
};

Camera makeCamera() {
    const float yaw = camYawDeg * PI / 180.0f, pitch = camPitchDeg * PI / 180.0f;
    const Vec3 target{0.0f, 0.9f, 0.0f};
    Camera c;
    c.pos = target + Vec3{std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)} * camDist;
    c.fwd = normalize(target - c.pos);
    c.right = normalize(cross(c.fwd, Vec3{0, 1, 0}));
    c.up = cross(c.right, c.fwd);
    return c;
}

struct Particle { Vec3 p, v; float life; bool splash; };

float smoothstep(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
Vec3 nozzlePos(int i) {
    const float a = 2.0f * PI * i / numSprinklers;
    return {ringRadius * std::cos(a), nozzleHeight, ringRadius * std::sin(a)};
}

// Right half of the heart outline in its own 2D plane: u = sideways, v = up (tip at 0,0). The curve runs from
// the cleft (top centre) down the right lobe to the tip. Sampled evenly by arc length so the droplets are spaced
// evenly along the outline. The left half is the mirror image (u -> -u).
struct HeartPt { float u, v; };
std::vector<HeartPt> makeHalfHeart(int count) {
    auto point = [](float t) {
        const float u = heartScale * 16.0f * std::pow(std::sin(t), 3.0f);
        const float zf = 13.0f * std::cos(t) - 5.0f * std::cos(2 * t) - 2.0f * std::cos(3 * t) - std::cos(4 * t);
        return HeartPt{u, heartScale * (zf + 17.0f)};          // +17 puts the tip at v = 0
    };
    constexpr int fine = 4000;
    std::vector<HeartPt> pts(fine + 1);
    std::vector<float> len(fine + 1, 0.0f);
    for (int i = 0; i <= fine; ++i) {
        pts[i] = point(PI * i / fine);                         // half the curve: cleft -> tip
        if (i) len[i] = len[i - 1] + std::hypot(pts[i].u - pts[i - 1].u, pts[i].v - pts[i - 1].v);
    }
    std::vector<HeartPt> out(count);
    int j = 1;
    for (int k = 0; k < count; ++k) {
        const float target = len[fine] * (k + 0.5f) / count;
        while (j < fine && len[j] < target) ++j;
        const float f = (target - len[j - 1]) / std::max(1e-9f, len[j] - len[j - 1]);
        out[k] = {pts[j - 1].u + f * (pts[j].u - pts[j - 1].u), pts[j - 1].v + f * (pts[j].v - pts[j - 1].v)};
    }
    return out;
}

// ---------- static background: lawn, small stone pads, nozzle bases, warm lights ----------
void buildBackground(const Camera& cam, std::vector<unsigned char>& bg) {
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const Vec3 dir = normalize(cam.fwd + cam.right * ((x + 0.5f - W * 0.5f) / focal)
                                               - cam.up * ((y + 0.5f - H * 0.5f) / focal));
            float col[3];
            if (dir.y > -1e-3f) {
                col[0] = 20; col[1] = 32; col[2] = 52;
            } else {
                const float t = -cam.pos.y / dir.y;
                const float gx = cam.pos.x + t * dir.x, gz = cam.pos.z + t * dir.z;

                const float stripe = 0.5f + 0.5f * std::sin(gx * 2.2f);          // soft mowing stripes
                float c[3] = {22.0f + 6.0f * stripe, 50.0f + 14.0f * stripe, 36.0f + 8.0f * stripe};

                float glow = 0.0f;
                for (int i = 0; i < numSprinklers; ++i) {
                    const Vec3 n = nozzlePos(i);
                    const float d = std::hypot(gx - n.x, gz - n.z);
                    const float pad = 1.0f - smoothstep(0.36f, 0.42f, d);        // small round stone pad
                    const float rim = 1.0f - smoothstep(0.02f, 0.06f, std::fabs(d - 0.34f));
                    const float stone[3] = {66.0f + 40.0f * rim, 72.0f + 40.0f * rim, 78.0f + 38.0f * rim};
                    for (int k = 0; k < 3; ++k) c[k] += pad * (stone[k] - c[k]);
                    const float base = 1.0f - smoothstep(0.14f, 0.19f, d);
                    const float metal[3] = {120, 130, 132};
                    for (int k = 0; k < 3; ++k) c[k] += base * (metal[k] - c[k]);
                    glow += std::exp(-d * d / (2.0f * 0.8f * 0.8f));
                }
                const float warm[3] = {255, 190, 120};
                for (int k = 0; k < 3; ++k) c[k] += std::min(glow, 1.0f) * 0.10f * (warm[k] - c[k]);

                const float fog = std::clamp(1.15f - 0.014f * t, 0.55f, 1.1f);   // depth fog + vignette
                const float nx = (x - W * 0.5f) / (W * 0.5f), ny = (y - H * 0.5f) / (H * 0.5f);
                const float vig = 1.0f - 0.35f * (nx * nx + ny * ny) * 0.5f;
                for (int k = 0; k < 3; ++k) col[k] = c[k] * fog * vig;
            }
            const int i = (y * W + x) * 3;
            for (int k = 0; k < 3; ++k) bg[i + k] = static_cast<unsigned char>(std::clamp(col[k], 0.0f, 255.0f));
        }
}

void drawDisc(std::vector<unsigned char>& img, float cx, float cy, float rad, const float color[3]) {
    for (int y = std::max(0, int(cy - rad - 1)); y <= std::min(H - 1, int(cy + rad + 1)); ++y)
        for (int x = std::max(0, int(cx - rad - 1)); x <= std::min(W - 1, int(cx + rad + 1)); ++x) {
            const float a = std::clamp(rad + 0.5f - std::hypot(x + 0.5f - cx, y + 0.5f - cy), 0.0f, 1.0f);
            for (int k = 0; k < 3; ++k) {
                unsigned char& px = img[(y * W + x) * 3 + k];
                px = static_cast<unsigned char>(px + a * (color[k] - px));
            }
        }
}

void drawRisers(const Camera& cam, std::vector<unsigned char>& bg) {
    for (int i = 0; i < numSprinklers; ++i) {
        const Vec3 n = nozzlePos(i);
        for (int s = 0; s <= 10; ++s) {                       // short pipe from ground up to the nozzle
            const float h = nozzleHeight * s / 10.0f;
            float sx, sy, d;
            if (!cam.project({n.x, h, n.z}, sx, sy, d)) continue;
            const float shade = 130.0f + 60.0f * s / 10.0f;
            const float col[3] = {shade, shade + 6.0f, shade + 4.0f};
            drawDisc(bg, sx, sy, std::max(1.5f, 0.05f * focal / d), col);
        }
        float sx, sy, d;
        if (cam.project(n, sx, sy, d)) {
            const float col[3] = {230, 236, 232};
            drawDisc(bg, sx, sy, std::max(2.0f, 0.07f * focal / d), col);
        }
    }
}

// ---------- water rendering: soft splats accumulated over the substeps ----------
std::vector<float> coverage(W * H);
void splat(float cx, float cy, float radius, float strength) {
    const int x0 = std::max(0, int(std::floor(cx - radius))), x1 = std::min(W - 1, int(std::ceil(cx + radius)));
    const int y0 = std::max(0, int(std::floor(cy - radius))), y1 = std::min(H - 1, int(std::ceil(cy + radius)));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy) / radius;
            if (d < 1.0f) { const float f = 1.0f - d * d; coverage[y * W + x] += strength * f * f; }
        }
}
}  // namespace

int main() {
    const Camera cam = makeCamera();
    std::vector<unsigned char> bg(W * H * 3), image(W * H * 3);
    buildBackground(cam, bg);
    drawRisers(cam, bg);
    // The posed GLB is baked once at this camera angle to keep cluster rendering headless.
    std::vector<unsigned char> model(W * H * 4);
    std::ifstream modelFile("assets/models/poses-layer.rgba", std::ios::binary);
    if (!modelFile.read(reinterpret_cast<char*>(model.data()), model.size())) {
        std::cerr << "Could not read assets/models/poses-layer.rgba; run from the project root.\n";
        return 1;
    }
    for (int i = 0; i < W * H; ++i) {
        const float alpha = model[i * 4 + 3] / 255.0f;
        for (int k = 0; k < 3; ++k)
            bg[i * 3 + k] = static_cast<unsigned char>(bg[i * 3 + k] * (1.0f - alpha) + model[i * 4 + k] * alpha);
    }

    const std::vector<HeartPt> heart = makeHalfHeart(emitSteps);   // heart[e]: cleft (e = 0) -> tip (e = last)
    // The heart faces the camera: its sideways axis is the camera's horizontal "right" direction.
    const float yaw = camYawDeg * PI / 180.0f;
    const Vec3 planeX{std::cos(yaw), 0.0f, -std::sin(yaw)};     // sideways, in the heart's plane
    const Vec3 planeN{-std::sin(yaw), 0.0f, -std::cos(yaw)};    // out of the heart's plane (away from camera)

    std::vector<Particle> particles, next;
    std::mt19937 rng(12345);
    std::uniform_real_distribution<float> U(-1.0f, 1.0f), U01(0.0f, 1.0f);

    // Emit water (continuous jets), apply physics, handle landings. Splatting is done separately by the caller.
    auto advance = [&](long step) {
        // Draw random values in a fixed order, independent of thread scheduling.
        std::array<std::array<float, 2>, numSprinklers * 2> randomValues{};
        std::array<Particle, numSprinklers * 2> emitted{};
        std::array<bool, numSprinklers> active{};
        for (int i = 0; i < numSprinklers; ++i) {
            const int e = static_cast<int>((step + static_cast<long>(i) * staggerSteps) % cycleLen);
            active[i] = e < emitSteps;
            if (active[i]) for (int side = 0; side < 2; ++side) {
                randomValues[i * 2 + side][0] = U(rng);
                randomValues[i * 2 + side][1] = U(rng);
            }
        }
        // Each sprinkler writes only its own two slots; merge them in order below.
        #pragma omp parallel for schedule(static)
        for (int i = 0; i < numSprinklers; ++i) {
            if (!active[i]) continue;
            const int e = static_cast<int>((step + static_cast<long>(i) * staggerSteps) % cycleLen);
            const HeartPt& h = heart[e];
            const float T = flightMax - (e + 0.5f) * simDt;
            for (int side = 0; side < 2; ++side) {
                const int index = i * 2 + side;
                const float jit = 1.0f + 0.006f * randomValues[index][0];
                const Vec3 vel = planeX * ((side == 0 ? -1 : 1) * h.u / T * jit)
                               + Vec3{0.0f, (h.v / T + 0.5f * g * T) * jit, 0.0f}
                               + planeN * (0.05f * randomValues[index][1]);
                emitted[index] = {nozzlePos(i), vel, 0.0f, false};
            }
        }
        for (int i = 0; i < numSprinklers; ++i)
            if (active[i]) for (int side = 0; side < 2; ++side)
                particles.push_back(emitted[i * 2 + side]);

        const int count = static_cast<int>(particles.size());
        #pragma omp parallel for schedule(static)            // each particle is independent
        for (int i = 0; i < count; ++i) {
            Particle& q = particles[i];
            q.p = q.p + q.v * simDt + Vec3{0, -0.5f * g * simDt * simDt, 0};
            q.v.y -= g * simDt;
            q.life += simDt;
        }

        next.clear();
        for (const Particle& q : particles) {
            if (q.splash) { if (q.life < 0.4f && q.p.y > 0.0f) next.push_back(q); }
            else if (q.p.y <= 0.0f) {                         // landed: small splash
                if (q.life < maxAge)
                    for (int k = 0; k < 2; ++k)
                        next.push_back({{q.p.x, 0.01f, q.p.z}, {0.5f * U(rng), 1.3f * U01(rng), 0.5f * U(rng)}, 0.0f, true});
            } else if (q.life < maxAge) next.push_back(q);
        }
        particles.swap(next);
    };

    long step = 0;
    for (const long warm = static_cast<long>(warmupCycles) * cycleLen; step < warm; ++step) advance(step);

    for (int frame = 0; frame < frames; ++frame) {
        std::fill(coverage.begin(), coverage.end(), 0.0f);
        for (int s = 0; s < substeps; ++s, ++step) {
            advance(step);
            for (const Particle& q : particles) {
                float sx, sy, depth;
                if (!cam.project(q.p, sx, sy, depth)) continue;
                const float rpx = std::max(1.2f, (q.splash ? 0.025f : dropRadius) * focal / depth);
                float strength;
                if (q.splash) strength = 0.25f * std::max(0.0f, 1.0f - q.life / 0.4f);
                else          strength = 0.17f * (1.0f - smoothstep(1.4f, maxAge, q.life));   // old water fades out
                splat(sx, sy, rpx, strength);
            }
        }
        image = bg;
        for (int i = 0; i < W * H; ++i) {
            const float a = 1.0f - std::exp(-coverage[i]);
            if (a <= 0.002f) continue;
            image[i * 3 + 0] = static_cast<unsigned char>(image[i * 3 + 0] + a * (170 - image[i * 3 + 0]));
            image[i * 3 + 1] = static_cast<unsigned char>(image[i * 3 + 1] + a * (225 - image[i * 3 + 1]));
            image[i * 3 + 2] = static_cast<unsigned char>(image[i * 3 + 2] + a * (255 - image[i * 3 + 2]));
        }
        std::cout.write(reinterpret_cast<const char*>(image.data()), image.size());
        if (!std::cout) return 1;
    }
}