#pragma once
// Runs the renderer without a window and returns the pictures it makes. Works on a software Vulkan driver, which shows
// whether a picture is right and nothing about speed.
#include "core/file.h"
#include "jobs/jobs.h"
#include "render/renderer.h"
#include "terrain/lod.h"
#include "terrain/patch_mesher.h"
#include "terrain/water.h"

#include <doctest.h>

#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace exo::test {

struct Picture {
    uvec2 size{0};
    std::vector<u8> pixels;
    [[nodiscard]] vec3 srgb(u32 x, u32 y) const {
        const u8* p = &pixels[(size_t{y} * size.x + x) * 4];
        return vec3(p[0], p[1], p[2]) / 255.0f;
    }
    // Undoes the sRGB encoding, which gives a debug view's value back to within 8 bits.
    [[nodiscard]] vec3 linear(u32 x, u32 y) const {
        vec3 c = srgb(x, y);
        for (int i = 0; i < 3; ++i) c[i] = c[i] <= 0.04045f ? c[i] / 12.92f : std::pow((c[i] + 0.055f) / 1.055f, 2.4f);
        return c;
    }
};

class RenderFixture {
public:
    RenderFixture() {
        gpu::DeviceDesc desc;
        desc.validation = true;
        desc.shaderDirectory = executableDirectory() + "/shaders";
        auto d = gpu::Device::create(desc);
        REQUIRE_MESSAGE(d.ok(), d.error());
        device = std::move(*d);
        auto r = render::Renderer::create(*device);
        REQUIRE_MESSAGE(r.ok(), r.error());
        renderer = std::move(*r);
    }
    ~RenderFixture() {
        device->waitIdle();
        renderer.reset();
        device->waitIdle();
        CHECK(device->validationErrors() == 0);
    }

    // Runs `work` inside a frame, for uploads.
    void frame(const std::function<void()>& work, uvec2 size = {64, 64}) {
        gpu::CommandList* cmd = device->beginFrame();
        REQUIRE(cmd);
        work();
        renderer->render(*cmd, scene, size);
        device->endFrame();
    }
    // Renders a few frames, so that streamed textures arrive and statistics catch up, and returns the last.
    Picture render(uvec2 size, u32 frames = 1) {
        Picture out;
        for (u32 i = 0; i < frames; ++i)
            frame(
                [&] {
                    if (i + 1 == frames)
                        renderer->requestCapture(
                            [&](uvec2 s, std::span<const u8> pixels) { out = {s, {pixels.begin(), pixels.end()}}; });
                },
                size);
        renderer->finishScreenshots(true);
        REQUIRE(out.size == size);
        return out;
    }

    // A one-colour texture. Test input only; the game's materials are photographs.
    gpu::TextureHandle solid(u8 r, u8 g, u8 b, Format format = Format::RGBA8Unorm, u8 a = 255) {
        const auto t = device->createTexture({.width = 1, .height = 1, .format = format, .name = "test"});
        const u8 pixel[4] = {r, g, b, a};
        device->upload(t, 0, 0, std::as_bytes(std::span(pixel)));
        return t;
    }

    std::unique_ptr<gpu::Device> device;
    std::unique_ptr<render::Renderer> renderer;
    render::RenderScene scene;
};

// Builds terrain for a camera at once: selects, generates and uploads until the selector is satisfied.
class TerrainStand final : public terrain::ResidentPatches {
public:
    TerrainStand(RenderFixture& f, const PlanetSurface& surface, u32 cells, u32 maxLevel)
        : m_fixture(f), m_surface(surface),
          m_errors(terrain::estimateLevelErrors(surface, {cells}, maxLevel, 0.99, 256)),
          m_mesher(surface, {cells}, m_errors),
          m_lod(surface.desc(), m_errors, {.maxLevel = maxLevel, .fadeSeconds = 0.0}) {
        f.frame([&] { f.renderer->terrain().setTopology(cells); });
    }
    std::optional<Elevations> find(const PatchId& id) const override {
        const auto it = m_resident.find(id.key());
        return it == m_resident.end() ? std::nullopt : std::optional(it->second.elevations);
    }
    // `position` is in the planet's surface frame.
    void settle(const dvec3& position, f64 pixelsPerRadian) {
        for (int round = 0; round < 64; ++round) {
            const auto& f = m_lod.update({position, pixelsPerRadian}, *this, 1.0);
            std::vector<PatchId> missing;
            for (const auto& r : f.requests)
                if (!m_resident.contains(r.id.key())) missing.push_back(r.id);
            if (missing.empty()) {
                if (f.drawn.size() == m_lastDrawn) break;
                m_lastDrawn = f.drawn.size();
                continue;
            }
            std::vector<std::unique_ptr<TerrainPatch>> built(missing.size());
            m_jobs.parallelFor(static_cast<u32>(missing.size()), 4, [&](u32 begin, u32 end) {
                for (u32 i = begin; i < end; ++i) built[i] = m_mesher.build(missing[i], 1, {});
            });
            m_fixture.scene.terrain.items.clear();
            m_fixture.frame([&] {
                for (const auto& p : built) {
                    auto handle = m_fixture.renderer->terrain().upload(*p);
                    REQUIRE_MESSAGE(handle.ok(), handle.error());
                    m_resident[p->id.key()] = {*handle, {p->minElevation, p->maxElevation}};
                }
            });
        }
        const auto& f = m_lod.update({position, pixelsPerRadian}, *this, 1.0);
        auto& t = m_fixture.scene.terrain;
        t.morph = f.morph;
        t.items.clear();
        for (const auto& d : f.drawn) t.items.push_back({m_resident.at(d.id.key()).handle, d});
    }

private:
    struct Entry {
        render::TerrainPatchHandle handle;
        Elevations elevations;
    };
    RenderFixture& m_fixture;
    const PlanetSurface& m_surface;
    std::vector<f64> m_errors;
    terrain::PatchMesher m_mesher;
    terrain::LodSelector m_lod;
    JobSystem m_jobs{3};
    std::map<u64, Entry> m_resident;
    size_t m_lastDrawn = 0;
};

// The same for the sea.
class WaterStand final : public terrain::ResidentPatches {
public:
    WaterStand(RenderFixture& f, const PlanetSurface& surface, u32 cells = 32)
        : m_fixture(f), m_mesher(surface, {cells}),
          m_lod(terrain::waterPlanet(surface.desc()),
                terrain::waterLevelErrors(surface.desc(), cells, terrain::waterMaxLevel(surface.desc(), cells)),
                {.maxLevel = terrain::waterMaxLevel(surface.desc(), cells), .fadeSeconds = 0.0}) {
        f.frame([&] { f.renderer->water().setTopology(cells); });
    }
    std::optional<Elevations> find(const PatchId& id) const override {
        const auto it = m_resident.find(id.key());
        return it != m_resident.end() ? std::optional(it->second.surface) : std::nullopt;
    }
    void settle(const dvec3& position, f64 pixelsPerRadian) {
        size_t lastDrawn = 0;
        for (int round = 0; round < 64; ++round) {
            const auto& f = m_lod.update({position, pixelsPerRadian}, *this, 1.0);
            std::vector<PatchId> missing;
            for (const auto& r : f.requests)
                if (!m_resident.contains(r.id.key())) missing.push_back(r.id);
            if (missing.empty() && f.drawn.size() == lastDrawn) break;
            lastDrawn = f.drawn.size();
            if (missing.empty()) continue;
            m_fixture.scene.water.items.clear();
            m_fixture.frame([&] {
                for (const PatchId& id : missing) {
                    const auto patch = m_mesher.build(id, 1, {});
                    m_resident[id.key()] = {m_fixture.renderer->water().upload(*patch),
                                            {patch->minSurface, patch->maxSurface}};
                }
            });
        }
        const auto& f = m_lod.update({position, pixelsPerRadian}, *this, 1.0);
        auto& w = m_fixture.scene.water;
        w.morph = f.morph;
        w.items.clear();
        for (const auto& d : f.drawn) w.items.push_back({m_resident.at(d.id.key()).patch, d});
    }

private:
    RenderFixture& m_fixture;
    terrain::WaterMesher m_mesher;
    terrain::LodSelector m_lod;
    struct Resident {
        render::WaterPatchHandle patch;
        Elevations surface;
    };
    std::map<u64, Resident> m_resident;
};

} // namespace exo::test
