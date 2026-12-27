#include "../unit/terrain_test_surface.h"
#include "render_fixture.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

using namespace exo;
using namespace exo::render;
using test::Picture;
using test::RenderFixture;

namespace {

constexpr uvec2 kSize{160, 100};

void lookAt(Camera& c, const dvec3& from, const dvec3& direction, const dvec3& up) {
    const dvec3 f = glm::normalize(direction), r = glm::normalize(glm::cross(f, up)), u = glm::cross(r, f);
    c.position = from;
    c.orientation = glm::quat_cast(dmat3(r, u, -f));
}

// The pixel that shows a point given relative to the camera.
uvec2 pixelOf(const Camera& c, const dvec3& point, uvec2 size) {
    const vec4 clip =
        infiniteReversedProjection(c.verticalFov, static_cast<f32>(size.x) / static_cast<f32>(size.y), c.nearPlane) *
        cameraRelativeView(c.orientation) * vec4(vec3(point - c.position), 1.0f);
    const vec2 ndc = vec2(clip) / clip.w;
    REQUIRE(std::max(std::abs(ndc.x), std::abs(ndc.y)) < 1.0f);
    return uvec2((ndc.x * 0.5f + 0.5f) * static_cast<f32>(size.x), (0.5f - ndc.y * 0.5f) * static_cast<f32>(size.y));
}

f32 pixelsPerRadian(const Camera& c, uvec2 size) {
    return static_cast<f32>(size.y) / (2.0f * std::tan(c.verticalFov / 2.0f));
}

// Gives a WavePlanet two biomes, meeting where x = 0.
class TwoBiomes final : public PlanetSurface {
public:
    explicit TwoBiomes(f64 steepness = 0.01) : m_waves(1.5e6, 1e6, 2.0, steepness) {}
    const PlanetDesc& desc() const override { return m_waves.desc(); }
    f64 elevation(const dvec3& d, f64 w) const override { return m_waves.elevation(d, w); }
    SurfaceSample sample(const dvec3& d, f64 w) const override {
        SurfaceSample s = m_waves.sample(d, w);
        s.biomes[0] = d.x < 0.0 ? 0 : 1;
        return s;
    }

private:
    test::WavePlanet m_waves;
};

} // namespace

TEST_CASE("shadows: fall where they should, 1 AU from the origin, and surfaces don't shadow themselves") {
    RenderFixture f;
    const dvec3 origin(1.495978707e11, 0.0, 0.0);
    MeshHandle ground, block;
    MaterialHandle material;
    f.frame([&] {
        ground = *f.renderer->meshes().add(makeBox({15.0f, 0.5f, 15.0f}));
        block = *f.renderer->meshes().add(makeBox(vec3(1.0f)));
        material = f.renderer->addMaterial({});
    });
    f.scene.instances = {{ground, material, origin + dvec3(0, -0.5, 0)}, {block, material, origin + dvec3(3, 5, 0)}};
    f.scene.sunDirection = glm::normalize(vec3(1, 1, 0)); // so the shadow lies 5 m towards -x
    lookAt(f.scene.camera, origin + dvec3(0, 20, 0.01), {0, -1, 0}, {0, 0, -1});
    f.renderer->settings.debugView = DebugView::SunVisibility;
    f.renderer->settings.shadows.distance = 100.0f;

    const Picture with = f.render(kSize);
    const auto visibility = [&](const Picture& p, f64 x, f64 z) {
        const uvec2 at = pixelOf(f.scene.camera, origin + dvec3(x, 0, z), kSize);
        return p.linear(at.x, at.y).x;
    };
    CHECK(visibility(with, -2.0, 0.0) < 0.02f);
    CHECK(visibility(with, -2.6, 0.6) < 0.02f);
    for (const vec2 lit :
         {vec2(-4.5f, 0), vec2(0.5f, 0), vec2(-2, 1.6f), vec2(-2, -1.6f), vec2(8, 5), vec2(-8, -5), vec2(-8, 5)})
        CHECK(visibility(with, lit.x, lit.y) > 0.98f);

    // A low sun is the hardest case for self-shadowing.
    f.scene.instances.pop_back();
    f.scene.sunDirection = glm::normalize(vec3(1.0f, 0.08f, 0.3f));
    const Picture low = f.render(kSize);
    for (f64 x = -10; x <= 10; x += 2.5)
        for (f64 z = -6; z <= 6; z += 1.5) CHECK(visibility(low, x, z) > 0.98f);
}

TEST_CASE("shadows: a caster outside the view still counts") {
    RenderFixture f;
    f.frame([&] {
        const auto ground = *f.renderer->meshes().add(makeBox({40.0f, 0.5f, 40.0f}));
        const auto tower = *f.renderer->meshes().add(makeBox({2.0f, 60.0f, 2.0f}));
        const auto material = f.renderer->addMaterial({});
        f.scene.instances = {{ground, material, dvec3(0, -0.5, 0)}, {tower, material, dvec3(30, 60, 0)}};
    });
    f.scene.sunDirection = glm::normalize(vec3(1, 1, 0));
    lookAt(f.scene.camera, {0, 10, 0.01}, {0, -1, 0}, {0, 0, -1});
    f.renderer->settings.debugView = DebugView::SunVisibility;
    const Picture p = f.render(kSize);
    CHECK(p.linear(kSize.x / 2, kSize.y / 2).x < 0.02f);
    CHECK(p.linear(kSize.x / 2, 4).x > 0.98f);
    f.renderer->settings.shadows.enabled = false;
    CHECK(f.render(kSize).linear(kSize.x / 2, kSize.y / 2).x > 0.98f);
}

TEST_CASE("terrain: covers the ground without holes from orbit to eye height") {
    RenderFixture f;
    const TwoBiomes planet;
    test::TerrainStand stand(f, planet, 16, 12);
    f.frame([&] {
        MaterialDef red, blue;
        red.baseColor = {0.8f, 0.2f, 0.2f};
        blue.baseColor = {0.2f, 0.2f, 0.8f};
        const auto r = f.renderer->addMaterial(red), b = f.renderer->addMaterial(blue);
        const BiomeMaterials table[] = {{r, r}, {b, b}};
        f.renderer->terrain().setBiomes(table);
    });
    f.renderer->settings.debugView = DebugView::BaseColor;
    // Beside the border between the biomes, looking down with -x to the left.
    const dvec3 up = glm::normalize(dvec3(1e-9, 0.6, 0.8));
    const TangentFrame t = tangentFrame(up);
    const f64 ground = planet.desc().radius + planet.elevation(up, 0.0);
    for (const f64 altitude : {2.0, 37.0, 900.0, 23e3, 400e3}) {
        CAPTURE(altitude);
        lookAt(f.scene.camera, up * (ground + altitude), -up, t.north);
        stand.settle(f.scene.camera.position, pixelsPerRadian(f.scene.camera, kSize));
        const Picture p = f.render(kSize);
        const bool eastIsPlusX = t.east.x > 0;
        u32 holes = 0;
        for (u32 y = 0; y < kSize.y; ++y)
            for (u32 x = 0; x < kSize.x; ++x) holes += p.srgb(x, y).y < 0.3f;
        CHECK(holes == 0);
        const vec3 left = p.linear(8, 50), right = p.linear(kSize.x - 8, 50);
        if (altitude > 30.0) { // closer, the border is wider than the picture
            CHECK((eastIsPlusX ? left : right).x > 0.7f);
            CHECK((eastIsPlusX ? right : left).z > 0.7f);
        }
    }
    // Towards the horizon: terrain fills every column from the bottom up, with nothing missing in between.
    lookAt(f.scene.camera, up * (ground + 300.0), t.north - 0.15 * up, up);
    stand.settle(f.scene.camera.position, pixelsPerRadian(f.scene.camera, kSize));
    const Picture p = f.render(kSize);
    u32 holes = 0, terrainPixels = 0;
    for (u32 x = 0; x < kSize.x; ++x) {
        bool sky = false;
        for (u32 y = kSize.y; y-- > 0;) {
            const bool empty = p.srgb(x, y).y < 0.3f;
            holes += sky && !empty;
            sky = sky || empty;
            terrainPixels += !empty;
        }
    }
    CHECK(holes == 0);
    CHECK(terrainPixels > kSize.x * kSize.y / 2);

    // The night side is dark although no shadow map covers the planet's far side.
    f.renderer->settings.debugView = DebugView::SunVisibility;
    f.scene.sunDirection = vec3(-up);
    CHECK(f.render(kSize).linear(80, 90).x < 0.01f);
    f.scene.sunDirection = vec3(up);
    CHECK(f.render(kSize).linear(80, 90).x > 0.98f);
}

TEST_CASE("terrain: normal maps tilt the way the picture does, on every side of the planet") {
    RenderFixture f;
    const test::WavePlanet planet(1.5e6, 1e6, 1e6, 0.0); // a smooth sphere
    test::TerrainStand stand(f, planet, 16, 14);
    // Two textures of 4x4 texels: brightness grows to the right in red and towards the picture's top in green. The
    // normal leans right and up. With +Y up, as our normal maps have it, the leaning must follow both ramps.
    f.frame([&] {
        const auto ramp = f.device->createTexture({.width = 4, .height = 4, .name = "ramp"});
        std::vector<u8> texels;
        for (u32 y = 0; y < 4; ++y)
            for (u32 x = 0; x < 4; ++x) texels.insert(texels.end(), {u8(40 + 60 * x), u8(40 + 60 * (3 - y)), 0, 255});
        f.device->upload(ramp, 0, 0, std::as_bytes(std::span(texels)));
        MaterialTextures textures;
        textures.baseColor = ramp;
        textures.normal = f.solid(180, 180, 0);
        MaterialDef def;
        def.tileMetres = 8.0f;
        const auto m = f.renderer->addMaterial(def, textures);
        const BiomeMaterials table[] = {{m, m}};
        f.renderer->terrain().setBiomes(table);
    });
    for (int axis = 0; axis < 3; ++axis)
        for (const f64 side : {1.0, -1.0}) {
            CAPTURE(axis);
            CAPTURE(side);
            dvec3 up(0.02, 0.03, 0.01);
            up[axis] = side;
            up = glm::normalize(up);
            const TangentFrame t = tangentFrame(up);
            lookAt(f.scene.camera, up * (planet.desc().radius + 12.0), -up, t.north);
            stand.settle(f.scene.camera.position, pixelsPerRadian(f.scene.camera, kSize));
            f.renderer->settings.debugView = DebugView::BaseColor;
            const Picture color = f.render(kSize);
            f.renderer->settings.debugView = DebugView::Normal;
            const vec3 normal = f.render(kSize).linear(80, 50) * 2.0f - 1.0f;
            // Average change of each channel along the screen, without the steeper way back where the texture repeats.
            vec2 red(0.0f), green(0.0f);
            for (u32 y = 0; y + 1 < kSize.y; ++y)
                for (u32 x = 0; x + 1 < kSize.x; ++x) {
                    const vec3 c = color.linear(x, y), dx = color.linear(x + 1, y) - c, dy = c - color.linear(x, y + 1);
                    if (std::max(std::abs(dx.x), std::abs(dy.x)) < 0.02f) red += vec2(dx.x, dy.x);
                    if (std::max(std::abs(dx.y), std::abs(dy.y)) < 0.02f) green += vec2(dx.y, dy.y);
                }
            const dquat q = f.scene.camera.orientation;
            const vec3 screenRight(q * dvec3(1, 0, 0)), screenUp(q * dvec3(0, 1, 0));
            const vec3 towardsRed = glm::normalize(screenRight * red.x + screenUp * red.y);
            const vec3 towardsGreen = glm::normalize(screenRight * green.x + screenUp * green.y);
            CHECK(std::abs(glm::dot(towardsRed, towardsGreen)) < 0.2f); // the ground is not quite square to the axis
            CHECK(glm::dot(normal, towardsRed) > 0.25f);
            CHECK(glm::dot(normal, towardsGreen) > 0.25f);
            CHECK(glm::dot(normal, vec3(up)) > 0.5f);
        }
}

TEST_CASE("terrain storage: refuses to exceed its budget, waits for the GPU and returns memory") {
    RenderFixture f;
    const test::WavePlanet planet;
    const terrain::PatchMesher mesher(planet, {8}, std::vector<f64>(4, 1.0));
    const auto patch = mesher.build({0, 1, 0, 0}, 1, {});
    TerrainRenderer& terrain = f.renderer->terrain();
    std::vector<TerrainPatchHandle> handles;
    f.frame([&] {
        terrain.setTopology(8);
        terrain.setBudget(2 * 64 * terrain.gpuUse().bytesPerPatch); // two blocks
        for (int i = 0; i < 128; ++i) handles.push_back(*terrain.upload(*patch));
        CHECK_FALSE(terrain.upload(*patch).ok());
        for (const auto h : handles) terrain.remove(h);
        CHECK_FALSE(terrain.alive(handles[0]));
        CHECK(terrain.gpuUse().used == 0);
        CHECK(terrain.gpuUse().retired == 128 * terrain.gpuUse().bytesPerPatch);
        CHECK_FALSE(terrain.upload(*patch).ok()); // frames in flight may still read the old ones
    });
    f.render(kSize, gpu::kFramesInFlight + 1);
    CHECK(terrain.gpuUse().reserved == 0);
    f.frame([&] { CHECK(terrain.upload(*patch).ok()); });
}

TEST_CASE("texture streaming: small first, then as large as needed, within the budget") {
    RenderFixture f;
    std::vector<u32> sizes; // asked of the loader, in order
    const auto loader = [&](const std::string& path, u32 maxSize) -> Result<TextureData> {
        if (path == "missing") return Error{"missing: no such file"};
        sizes.push_back(maxSize);
        TextureData t;
        t.format = Format::R8Unorm;
        for (u32 s = std::min(maxSize, 1024u); s > 0; s /= 2) t.levels.push_back({0, size_t{s} * s, s, s});
        for (auto& l : t.levels) {
            l.offset = t.bytes.size();
            t.bytes.resize(l.offset + l.size, 128);
        }
        return t;
    };
    TextureStreamer streamer(*f.device, nullptr, loader);
    const auto near = streamer.acquire("near"), far = streamer.acquire("far"), missing = streamer.acquire("missing");
    CHECK(streamer.acquire("near") == near);
    CHECK(streamer.sampledIndex(near) == gpu::kNoTexture);
    const auto step = [&](u32 nearSize, u32 farSize) {
        f.frame([&] {
            streamer.want(near, nearSize, 1.0f);
            streamer.want(far, farSize, 0.01f);
            streamer.update();
        });
    };
    step(4096, 128);
    CHECK(streamer.residentSize(near) == kSmallestTexture);
    CHECK(streamer.failed(missing));
    CHECK(streamer.sampledIndex(missing) == gpu::kNoTexture);
    step(4096, 128);
    CHECK(streamer.residentSize(near) == 1024); // all the file has
    CHECK(streamer.residentSize(far) == 128);
    const size_t loads = sizes.size();
    for (int i = 0; i < 5; ++i) step(4096, 128);
    step(0, 0); // out of sight, but there is room
    CHECK(streamer.residentSize(near) == 1024);
    CHECK(sizes.size() == loads); // settled: nothing is read again

    streamer.setBudget(textureBytes(512, 1.0) + 2 * textureBytes(128, 1.0));
    step(4096, 4096);
    step(4096, 4096);
    CHECK(streamer.residentSize(near) == 512);
    CHECK(streamer.residentSize(far) == 128);
    streamer.release(near);
    CHECK(streamer.residentSize(near) == 512); // acquired twice
    streamer.release(near);
    streamer.release(far);
    streamer.release(missing);
    CHECK(streamer.stats().textures == 0);
}

TEST_CASE("texture streaming: loads on workers, and may be destroyed while they read") {
    RenderFixture f;
    std::atomic<int> started{0}, large{0};
    std::atomic<bool> destroyed{false}; // the streamer
    JobSystem jobs(3); // outlives the streamers
    const auto loader = [&](const std::string&, u32 maxSize) -> Result<TextureData> {
        ++started;
        if (maxSize == 512) { // the loads nobody collects: still reading when the streamer goes
            ++large;
            for (int i = 0; i < 5000 && !destroyed; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        TextureData t;
        t.format = Format::R8Unorm;
        t.levels.push_back({0, size_t{maxSize} * maxSize, maxSize, maxSize});
        t.bytes.resize(size_t{maxSize} * maxSize);
        return t;
    };
    {
        TextureStreamer streamer(*f.device, &jobs, loader);
        std::vector<StreamedTextureId> ids;
        for (int i = 0; i < 12; ++i) ids.push_back(streamer.acquire(std::to_string(i)));
        const auto settled = [&] {
            return std::all_of(ids.begin(), ids.end(), [&](auto id) { return streamer.residentSize(id) == 256; });
        };
        for (int i = 0; i < 2000 && !settled(); ++i) {
            f.frame([&] {
                for (const auto id : ids) streamer.want(id, 256, 1.0f);
                streamer.update();
            });
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(settled());
        for (const auto id : ids) streamer.want(id, 512, 1.0f);
        f.frame([&] { streamer.update(); }); // starts loads that nobody will collect
        // The destructor does not wait for them, so wait here until a worker has one.
        for (int i = 0; i < 5000 && large == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        CHECK(large > 0);
    }
    destroyed = true;
    CHECK(started > 24);
}

TEST_CASE("atmosphere: blue by day, red at sunset, dark at night, a rim of air from space") {
    RenderFixture f;
    constexpr f64 kRadius = 6.36e6;
    f.scene.atmosphere.groundRadius = kRadius;
    f.scene.clouds.enabled = false; // the sky alone
    f.scene.atmosphere.center = {0.0, -kRadius, 0.0};
    const auto pixel = [&](const Picture& p, u32 x, u32 y) { return p.srgb(x, y); };
    const u32 middleX = kSize.x / 2, middleY = kSize.y / 2;

    // Noon, looking up away from the sun.
    f.scene.sunDirection = glm::normalize(vec3(1, 1, 0));
    lookAt(f.scene.camera, {0, 2, 0}, {-1, 1, 0}, {0, 1, 0});
    const vec3 day = pixel(f.render(kSize, 2), middleX, middleY);
    CHECK(day.z > 0.2f);
    CHECK(day.z > day.x * 1.3f);

    // Sunset, looking just above the horizon beside the sun.
    f.scene.sunDirection = glm::normalize(vec3(1.0f, 0.02f, 0.0f));
    f.scene.exposureEv100 = 12.0f;
    lookAt(f.scene.camera, {0, 2, 0}, {1.0, 0.03, 0.12}, {0, 1, 0});
    const vec3 sunset = pixel(f.render(kSize), middleX, middleY);
    CHECK(sunset.x > 0.2f);
    CHECK(sunset.x > sunset.z * 1.3f);

    // Night.
    f.scene.sunDirection = glm::normalize(vec3(1, -1, 0));
    f.scene.exposureEv100 = 15.0f;
    const Picture dark = f.render(kSize);
    // Most of the night sky is nearly black, and some of it is stars.
    const auto blocksOf = [&](const Picture& p, u32 left, u32 top, u32 side) {
        std::vector<f32> brightest;
        for (u32 y = top; y < top + side; ++y)
            for (u32 x = left; x < left + side; ++x) {
                const vec3 c = pixel(p, x, y);
                brightest.push_back(std::max({c.x, c.y, c.z}));
            }
        std::sort(brightest.begin(), brightest.end());
        return brightest;
    };
    const std::vector<f32> sky = blocksOf(dark, middleX - 30, middleY - 30, 60);
    CHECK(sky[sky.size() / 2] < 0.06f);
    CHECK(sky.back() > sky[sky.size() / 2] + 0.1f);

    // From space, sun behind the camera: air shows just outside the planet's edge, and not far from it.
    f.scene.sunDirection = {0.0f, 0.0f, 1.0f};
    const dvec3 eye(0.0, -kRadius, 2.0e7);
    lookAt(f.scene.camera, eye, {0, 0, -1}, {0, 1, 0});
    f.scene.camera.verticalFov = 0.8f;
    const Picture space = f.render(kSize);
    const f64 edge = std::asin((kRadius + 20000.0) / 2.0e7); // 20 km above the ground
    const f64 rows = std::tan(edge) / std::tan(0.4) * (kSize.y / 2);
    const vec3 rim = pixel(space, middleX, middleY - static_cast<u32>(rows + 0.5));
    CHECK(rim.z > 0.05f);
    CHECK(rim.z > rim.x);
    // Black but for stars.
    const std::vector<f32> corner = blocksOf(space, 1, 1, 7);
    CHECK(corner[corner.size() / 2] < 0.01f);
    // Over the middle of the planet's disc there is haze, though nothing was drawn under it.
    CHECK(pixel(space, middleX, middleY).z > 0.02f);
}

namespace {
// Water everywhere at one level, over a bed at one depth: the sea at level 0, else a lake.
class FlatSea final : public PlanetSurface {
public:
    explicit FlatSea(f64 depth, f64 level = 0.0) : m_depth(depth), m_level(level) {
        m_desc.radius = 1.5e6;
        m_desc.hasOcean = true;
        m_desc.minElevation = m_desc.maxElevation = level - depth;
    }
    const PlanetDesc& desc() const override { return m_desc; }
    f64 elevation(const dvec3&, f64) const override { return m_level - m_depth; }
    SurfaceSample sample(const dvec3&, f64) const override {
        SurfaceSample s;
        s.elevation = m_level - m_depth;
        s.waterElevation = m_level;
        return s;
    }

private:
    f64 m_depth, m_level;
    PlanetDesc m_desc;
};
} // namespace

TEST_CASE("water: the bed shows through shallows, deep water is dark blue, and it mirrors the sky at a grazing angle") {
    const auto picture = [](f64 depth, const dvec3& direction, f64 level = 0.0) {
        RenderFixture f;
        const FlatSea surface(depth, level);
        MeshHandle bed;
        MaterialHandle white;
        f.frame([&] {
            bed = *f.renderer->meshes().add(makeBox({40.0f, 0.5f, 40.0f}));
            white = f.renderer->addMaterial({.baseColor = vec3(0.8f), .roughness = 1.0f});
        });
        f.scene.instances = {{bed, white, dvec3(0.0, -depth - 0.5, 0.0)}};
        f.scene.sunDirection = glm::normalize(vec3(-0.5f, 0.8f, 0.3f));
        lookAt(f.scene.camera, {0, 6, 0}, direction, {0, 0, -1});
        if (std::abs(direction.z) > 0.5) lookAt(f.scene.camera, {0, 6, 0}, direction, {0, 1, 0});
        const dvec3 center(0.0, -(surface.desc().radius + level), 0.0); // the camera is 6 m above the water
        f.scene.water.center = center;
        f.scene.water.waves = terrain::waterWaves(3.0, 9.81);
        test::WaterStand sea(f, surface);
        sea.settle(f.scene.camera.position - center, pixelsPerRadian(f.scene.camera, kSize));
        const Picture p = f.render(kSize, 2);
        CHECK(f.renderer->stats().waterPatches > 0);
        vec3 mean(0.0f);
        for (u32 y = 40; y < 60; ++y)
            for (u32 x = 60; x < 100; ++x) mean += p.srgb(x, y);
        return mean / 800.0f;
    };
    const vec3 shallow = picture(0.5, {0, -1, 0});
    const vec3 deep = picture(30.0, {0, -1, 0});
    const vec3 grazing = picture(30.0, {0.0, -0.08, -1.0});
    const vec3 lake = picture(0.5, {0, -1, 0}, 800.0); // drawn, with its bed, high above the sea
    CHECK(lake.y > deep.y + 0.2f);
    CHECK(shallow.y > deep.y + 0.2f);     // the white bed
    CHECK(shallow.y > shallow.x + 0.02f); // red goes first
    CHECK(deep.z > deep.x * 1.3f);
    CHECK(glm::dot(grazing, vec3(1.0f)) > glm::dot(deep, vec3(1.0f)) + 0.2f);
}

TEST_CASE("foliage: two-sided and cut-out materials draw and cast shadows as they should") {
    RenderFixture f;
    MeshHandle card, ground;
    MaterialHandle oneSided, twoSided, cutAway, kept, floor;
    f.frame([&] {
        // A square facing +y, seen from above and lit from above.
        MeshData quad;
        const u32 up = packOctahedral({0, 1, 0}), tangent = packTangent({1, 0, 0}, false);
        for (const vec2 c : {vec2(-1, -1), vec2(-1, 1), vec2(1, 1), vec2(1, -1)})
            quad.vertices.push_back({vec3(c.x, 0, c.y), up, c, tangent, 0xFFFFFFFFu});
        quad.indices = {0, 1, 2, 0, 2, 3};
        card = *f.renderer->meshes().add(quad);
        ground = *f.renderer->meshes().add(makeBox({15.0f, 0.5f, 15.0f}));
        floor = f.renderer->addMaterial({.baseColor = vec3(0.8f)});
        oneSided = f.renderer->addMaterial({.baseColor = vec3(0.8f)});
        twoSided = f.renderer->addMaterial({.baseColor = vec3(0.8f), .twoSided = true});
        MaterialTextures clear, solid;
        clear.baseColor = f.solid(255, 255, 255, Format::RGBA8Unorm, 0);
        solid.baseColor = f.solid(255, 255, 255);
        cutAway = f.renderer->addMaterial({.alphaCutoff = 0.5f}, clear);
        kept = f.renderer->addMaterial({.alphaCutoff = 0.5f}, solid);
    });
    f.scene.sunDirection = glm::normalize(vec3(1, 1, 0));
    f.renderer->settings.debugView = DebugView::SunVisibility;
    f.renderer->settings.shadows.distance = 100.0f;
    lookAt(f.scene.camera, {0, 20, 0.01}, {0, -1, 0}, {0, 0, -1});

    // The card 4 m above the ground throws its shadow 4 m towards -x. It shows as dark ground there.
    const auto shadowed = [&](MaterialHandle m, const dquat& turn) {
        MeshInstance i{card, m, {0, 4, 0}};
        i.orientation = quat(turn);
        f.scene.instances = {{ground, floor, {0, -0.5, 0}}, i};
        const Picture p = f.render(kSize);
        const uvec2 at = pixelOf(f.scene.camera, {-4, 0, 0}, kSize);
        return p.linear(at.x, at.y).x < 0.5f;
    };
    const dquat faceUp(1, 0, 0, 0), faceDown = glm::angleAxis(3.14159265358979, dvec3(1, 0, 0));
    CHECK(shadowed(oneSided, faceUp));
    CHECK_FALSE(shadowed(cutAway, faceUp));
    CHECK(shadowed(kept, faceUp));
    CHECK(shadowed(twoSided, faceDown)); // turned away from the sun, still in its way

    // Seen directly: is the card there? Its base colour is darker than the floor's in the base colour view.
    f.renderer->settings.debugView = DebugView::Normal;
    const auto normalAtCard = [&](MaterialHandle m, const dquat& turn) {
        MeshInstance i{card, m, {0, 4, 0}};
        i.orientation = quat(turn);
        f.scene.instances = {i};
        const Picture p = f.render(kSize);
        const uvec2 at = pixelOf(f.scene.camera, {0, 4, 0}, kSize);
        return p.linear(at.x, at.y);
    };
    CHECK(normalAtCard(kept, faceUp).y > 0.9f);
    CHECK(normalAtCard(cutAway, faceUp).y < 0.1f);      // nothing drawn
    CHECK(normalAtCard(oneSided, faceDown).y < 0.1f);   // culled
    CHECK(normalAtCard(twoSided, faceDown).y > 0.9f);   // its back, with the normal turned to the viewer
    CHECK(normalAtCard(kept, faceDown).y < 0.1f);       // cut out but not two-sided
}

TEST_CASE("anti-aliasing: a still picture gets smooth edges, and nothing trails when the camera moves") {
    RenderFixture f;
    MaterialDef def;
    def.baseColor = vec3(0.8f);
    render::MeshInstance instance;
    f.frame([&] {
        auto box = f.renderer->meshes().add(render::makeBox(vec3(1.0f)));
        REQUIRE(box.ok());
        instance.mesh = *box;
        instance.material = f.renderer->addMaterial(def);
    });
    instance.position = dvec3(0.0, 0.0, -5.0);
    instance.orientation = glm::angleAxis(0.4f, glm::normalize(vec3(0.3f, 0.2f, 1.0f))); // edges across the pixels
    f.scene.instances = {instance};
    f.scene.sunDirection = glm::normalize(vec3(0.2f, 0.3f, 1.0f));

    const uvec2 size{96, 96};
    // Pixels that are neither the black background nor anything as bright as the box.
    const auto between = [&](const Picture& p) {
        const f32 lit = p.srgb(48, 48).x;
        u32 count = 0;
        for (u32 y = 0; y < size.y; ++y)
            for (u32 x = 0; x < size.x; ++x)
                if (const f32 v = p.srgb(x, y).x; v > 0.15f * lit && v < 0.85f * lit) ++count;
        return count;
    };
    f.renderer->settings.antiAliasing = false;
    const Picture hard = f.render(size, 24);
    f.renderer->settings.antiAliasing = true;
    const Picture first = f.render(size, 1);
    const Picture smooth = f.render(size, 24);
    REQUIRE(hard.srgb(48, 48).x > 0.2f);
    CHECK(between(hard) == 0);
    CHECK(between(first) == 0); // nothing to blend with yet
    CHECK(between(smooth) > 40);
    CHECK(std::abs(smooth.srgb(48, 48).x - hard.srgb(48, 48).x) < 0.02f);

    // A step sideways: the box moves some 18 pixels. Away from edges the picture must be as it is without
    // anti-aliasing (no copy left behind), and the edges must be smooth at once, from the history moved with them.
    f.scene.camera.position = dvec3(1.0, 0.0, 0.0);
    const Picture moved = f.render(size, 1);
    const Picture settled = f.render(size, 24);
    f.renderer->settings.antiAliasing = false;
    const Picture reference = f.render(size, 1);
    const auto at = [](const Picture& p, u32 x, u32 y) { return p.srgb(x, y).x; };
    u32 trails = 0;
    f32 movedError = 0.0f, hardError = 0.0f; // against the settled picture
    for (u32 y = 1; y + 1 < size.y; ++y)
        for (u32 x = 1; x + 1 < size.x; ++x) {
            f32 low = 1.0f, high = 0.0f;
            for (u32 v = y - 1; v <= y + 1; ++v)
                for (u32 u = x - 1; u <= x + 1; ++u) {
                    low = std::min(low, at(reference, u, v));
                    high = std::max(high, at(reference, u, v));
                }
            if (high - low < 0.05f && std::abs(at(moved, x, y) - at(reference, x, y)) > 0.05f) ++trails;
            movedError += std::abs(at(moved, x, y) - at(settled, x, y));
            hardError += std::abs(at(reference, x, y) - at(settled, x, y));
        }
    MESSAGE("trails ", trails, ", error against settled: moved ", movedError, ", without ", hardError);
    CHECK(trails == 0);
    CHECK(movedError < 0.7f * hardError);

    // Another size, and back: the history is made again, and the first picture of a size is that of a single frame.
    f.renderer->settings.antiAliasing = true;
    const Picture larger = f.render({128, 112}, 3);
    CHECK(larger.size == uvec2(128, 112));
    const Picture again = f.render(size, 1);
    u32 changed = 0; // by more than the dithering, which differs from frame to frame
    for (size_t i = 0; i < again.pixels.size(); ++i)
        if (std::abs(int{again.pixels[i]} - int{reference.pixels[i]}) > 1) ++changed;
    CHECK(changed == 0);
}

// The test above passes even if the history is read a fraction of a pixel off, which only blurs. This one compares with
// the average of many points in every pixel, which is what anti-aliasing is after.
TEST_CASE("anti-aliasing: a still picture comes close to a supersampled one") {
    RenderFixture f;
    MaterialDef def;
    def.baseColor = vec3(0.8f);
    render::MeshInstance instance;
    f.frame([&] {
        auto box = f.renderer->meshes().add(render::makeBox(vec3(1.0f)));
        REQUIRE(box.ok());
        instance.mesh = *box;
        instance.material = f.renderer->addMaterial(def);
    });
    f.scene.sunDirection = glm::normalize(vec3(0.2f, 0.3f, 1.0f));
    for (int y = -3; y <= 3; ++y)
        for (int x = -3; x <= 3; ++x) { // boxes a few pixels wide, each turned differently
            instance.position = dvec3(0.5 * x, 0.5 * y, -6.0);
            instance.orientation = glm::angleAxis(0.3f * static_cast<f32>(x + 7 * y), glm::normalize(vec3(0.3f, 0.2f, 1.0f)));
            instance.scale = vec3(0.12f);
            f.scene.instances.push_back(instance);
        }
    constexpr u32 kSide = 128, kFactor = 8;
    f.renderer->settings.antiAliasing = false;
    const Picture fine = f.render({kSide * kFactor, kSide * kFactor}, 1);
    const Picture hard = f.render({kSide, kSide}, 1);
    f.renderer->settings.antiAliasing = true;
    const Picture smooth = f.render({kSide, kSide}, 48);
    f64 hardError = 0.0, smoothError = 0.0; // in linear light
    for (u32 y = 0; y < kSide; ++y)
        for (u32 x = 0; x < kSide; ++x) {
            f64 truth = 0.0;
            for (u32 v = 0; v < kFactor; ++v)
                for (u32 u = 0; u < kFactor; ++u) truth += fine.linear(x * kFactor + u, y * kFactor + v).x;
            truth /= kFactor * kFactor;
            hardError += std::abs(hard.linear(x, y).x - truth);
            smoothError += std::abs(smooth.linear(x, y).x - truth);
        }
    MESSAGE("error against supersampled: anti-aliased ", smoothError, ", without ", hardError);
    CHECK(smoothError < 0.6 * hardError);
}

TEST_CASE("clouds: white against the sky, seen from below and from space, hidden by what is nearer, and can be off") {
    RenderFixture f;
    constexpr f64 kRadius = 1.5e6;
    f.scene.atmosphere.groundRadius = kRadius;
    f.scene.atmosphere.center = {0.0, -kRadius, 0.0};
    f.scene.clouds.coverage = 1.0f; // overcast, so that it does not matter where one looks
    f.scene.camera.position = {0.0, 100.0, 0.0};
    f.scene.camera.orientation = glm::angleAxis(1.2, dvec3(1.0, 0.0, 0.0)); // up
    f.scene.sunDirection = glm::normalize(vec3(0.3f, 0.8f, 0.5f));
    const uvec2 size{64, 64};
    const auto colour = [&](const Picture& p) {
        vec3 sum(0.0f);
        for (u32 y = 16; y < 48; ++y)
            for (u32 x = 16; x < 48; ++x) sum += p.linear(x, y);
        return sum / (32.0f * 32.0f);
    };

    f.renderer->settings.clouds = false;
    const vec3 clear = colour(f.render(size));
    f.renderer->settings.clouds = true;
    const vec3 cloudy = colour(f.render(size, 16));
    CHECK(clear.z > 2.0f * clear.x);           // blue sky
    CHECK(cloudy.z < 1.4f * cloudy.x);         // grey to white cloud
    CHECK(cloudy.x > 2.0f * clear.x);

    // Inside the layer, in the thick of it: cloud all around, not sky.
    f.scene.camera.position = {0.0, 2500.0, 0.0};
    f.scene.camera.orientation = dquat(1.0, 0.0, 0.0, 0.0);
    const vec3 inside = colour(f.render(size, 4));
    CHECK(inside.z < 1.5f * inside.x);

    // From 400 km up, looking down on black ground: only air and cloud.
    f.scene.camera.position = {0.0, 4.0e5, 0.0};
    f.scene.camera.orientation = glm::angleAxis(-glm::half_pi<f64>(), dvec3(1.0, 0.0, 0.0));
    const vec3 above = colour(f.render(size, 4));
    f.renderer->settings.clouds = false;
    const vec3 below = colour(f.render(size));
    CHECK(above.x > below.x + 0.2f);

    // A wall below the clouds hides them. It glows rather than reflects, so that the clouds' shadow does not count.
    f.scene.camera.position = {0.0, 100.0, 0.0};
    f.scene.camera.orientation = dquat(1.0, 0.0, 0.0, 0.0);
    MaterialDef def;
    def.baseColor = vec3(0.0f);
    def.emissive = vec3(8000.0f);
    render::MeshInstance wall;
    f.frame([&] {
        auto box = f.renderer->meshes().add(render::makeBox(vec3(20.0f, 20.0f, 0.5f)));
        REQUIRE(box.ok());
        wall.mesh = *box;
        wall.material = f.renderer->addMaterial(def);
    });
    wall.position = dvec3(0.0, 100.0, -10.0);
    f.scene.instances = {wall};
    const vec3 wallClear = colour(f.render(size));
    f.renderer->settings.clouds = true;
    const vec3 wallCloudy = colour(f.render(size, 4));
    CHECK(std::abs(wallCloudy.x - wallClear.x) < 0.02f);

    // Under an overcast sky a lit surface gets less light than under a clear one.
    def.baseColor = vec3(0.5f);
    def.emissive = vec3(0.0f);
    f.frame([&] { wall.material = f.renderer->addMaterial(def); });
    f.scene.instances = {wall};
    f.scene.sunDirection = glm::normalize(vec3(0.0f, 0.8f, 0.6f)); // on the face towards the camera
    f.scene.clouds.coverage = 1.0f;
    const vec3 overcast = colour(f.render(size, 4));
    f.renderer->settings.clouds = false;
    const vec3 sunny = colour(f.render(size));
    CHECK(overcast.x < 0.9f * sunny.x);
}

TEST_CASE("ambient occlusion: darkens the corner between two surfaces, leaves open ground alone, and can be off") {
    RenderFixture f;
    MaterialDef def;
    def.baseColor = vec3(0.6f);
    render::MeshInstance floor, wall;
    f.frame([&] {
        auto slab = f.renderer->meshes().add(render::makeBox(vec3(20.0f, 0.5f, 20.0f)));
        auto side = f.renderer->meshes().add(render::makeBox(vec3(20.0f, 3.0f, 0.5f)));
        REQUIRE(slab.ok());
        REQUIRE(side.ok());
        floor.mesh = *slab;
        wall.mesh = *side;
        floor.material = wall.material = f.renderer->addMaterial(def);
    });
    floor.position = dvec3(0.0, -0.5, 0.0);
    wall.position = dvec3(0.0, 3.0, -0.5); // its face at z = 0
    f.scene.instances = {floor, wall};
    f.scene.sunDirection = {0.0f, -1.0f, 0.0f}; // below: only ambient light
    f.scene.ambientLuminance = vec3(8000.0f);
    f.scene.camera.position = {0.0, 4.0, 7.0};
    f.scene.camera.orientation = glm::angleAxis(-0.5, dvec3(1.0, 0.0, 0.0));
    const uvec2 size{160, 160};
    // The pixel that shows a point.
    const auto at = [&](const dvec3& world) {
        const dvec3 v = glm::conjugate(f.scene.camera.orientation) * (world - f.scene.camera.position);
        const f64 scale = 0.5 * size.y / std::tan(0.5 * f.scene.camera.verticalFov);
        return uvec2(static_cast<u32>(0.5 * size.x + v.x / -v.z * scale),
                     static_cast<u32>(0.5 * size.y - v.y / -v.z * scale));
    };
    const auto value = [&](const Picture& p, const dvec3& world) {
        const uvec2 c = at(world);
        f32 sum = 0.0f;
        for (u32 y = c.y - 1; y <= c.y + 1; ++y)
            for (u32 x = c.x - 2; x <= c.x + 2; ++x) sum += p.linear(x, y).x;
        return sum / 15.0f;
    };
    const dvec3 corner(0.0, 0.0, 0.25), open(0.0, 0.0, 4.0);

    f.renderer->settings.ambientOcclusion = false;
    const Picture off = f.render(size, 8);
    f.renderer->settings.ambientOcclusion = true;
    const Picture on = f.render(size, 24);
    MESSAGE("corner ", value(on, corner) / value(off, corner), ", open ground ", value(on, open) / value(off, open));
    CHECK(value(on, corner) < 0.8f * value(off, corner));
    CHECK(value(on, open) > 0.95f * value(off, open));

    // Sunlight is not occluded: the same corner in full sun keeps nearly all of its light.
    f.scene.sunDirection = glm::normalize(vec3(0.0f, 0.8f, 0.6f));
    f.scene.ambientLuminance = vec3(100.0f);
    const Picture sunny = f.render(size, 24);
    f.renderer->settings.ambientOcclusion = false;
    const Picture sunnyOff = f.render(size, 8);
    CHECK(value(sunny, corner) > 0.93f * value(sunnyOff, corner));
}

TEST_CASE("meshes: a table slot freed and taken again within one frame is uploaded without a hazard") {
    RenderFixture f; // its destructor checks that validation saw nothing
    f.frame([&] {
        auto first = f.renderer->meshes().add(makeSphere(1.0f, 4, 8));
        REQUIRE_MESSAGE(first.ok(), first.error());
        f.renderer->meshes().remove(*first);
        auto second = f.renderer->meshes().add(makeSphere(2.0f, 4, 8));
        REQUIRE_MESSAGE(second.ok(), second.error());
        CHECK(second->index == first->index);
    });
}
