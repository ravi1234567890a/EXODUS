#include "planet_view.h"

#include "planet/crater_surface.h"
#include "planet/desert_surface.h"
#include "planet/ice_surface.h"

#include "core/profiler.h"
#include "core/random.h"
#include "render/biome_materials.h"
#include "render/terrain_renderer.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/quaternion.hpp>

namespace exo::game {
namespace {

constexpr u64 kPatchStore = u64{768} << 20; // GPU memory for terrain patches
constexpr u64 kStreamingBudget = u64{640} << 20; // below the store: removed patches linger while frames are in flight
constexpr u32 kUploadsPerFrame = 24;
constexpr f64 kLowestAltitude = 2.0;
constexpr f64 kAboveDrawnGround = 0.5; // the camera must not slip under a coarse mesh that is still on screen

u64 pack(render::TerrainPatchHandle h) { return (u64{h.generation} << 32) | h.index; }
render::TerrainPatchHandle unpack(u64 h) { return {static_cast<u32>(h), static_cast<u32>(h >> 32)}; }

// A pleasant place to arrive: dry, but not on top of a mountain.
dvec3 landingSpot(const PlanetSurface& surface, u64 seed) {
    Random random(Seed{seed}.child("landing spot"));
    dvec3 best(0, 0, 1);
    for (u32 i = 0; i < 2000; ++i) {
        dvec3 d{0.0};
        d.x = random.range(-1, 1);
        d.y = random.range(-0.6, 0.6); // away from the ice caps
        d.z = random.range(-1, 1);
        if (glm::length(d) < 0.1) continue;
        d = glm::normalize(d);
        const f64 height = surface.elevation(d, 1000.0) - surface.desc().seaLevel;
        if (height > 100.0 && height < 900.0) return d;
    }
    return best;
}

} // namespace

Result<std::unique_ptr<PlanetView>> PlanetView::create(render::Renderer& renderer, JobSystem& jobs, FrameId frame,
                                                       const std::string& assetDirectory,
                                                       const PlanetViewSettings& settings) {
    std::unique_ptr<PlanetView> view(new PlanetView(renderer, frame));
    std::vector<std::string> biomes;
    view->m_living = !settings.airless && !settings.desert && !settings.ice;
    view->m_dusty = settings.desert.has_value();
    view->m_icy = settings.ice.has_value();
    view->m_iceExposure = static_cast<f32>(13.9 + std::log2(std::max(settings.sunlight, 0.01)));
    if (settings.ice) {
        view->m_surface = std::make_shared<planet::IceSurface>(*settings.ice);
        for (const char* name : planet::kIceBiomeNames) biomes.emplace_back(name);
    } else if (settings.desert) {
        view->m_surface = std::make_shared<planet::DesertSurface>(*settings.desert);
        for (const char* name : planet::kDesertBiomeNames) biomes.emplace_back(name);
    } else if (settings.airless) {
        view->m_surface = std::make_shared<planet::CraterSurface>(*settings.airless);
        for (const char* name : planet::kCraterBiomeNames) biomes.emplace_back(name);
    } else {
        view->m_surface =
            std::make_shared<planet::EarthlikeSurface>(planet::EarthlikeRecipe{.seed = Seed{settings.seed}});
        if (!settings.sites.empty()) {
            auto placed = planet::placeSites(*view->m_surface, settings.sites);
            if (!placed) return Error{placed.error()};
            view->m_sites = *placed;
            view->m_surface = std::make_shared<planet::SiteSurface>(view->m_surface, std::move(*placed));
        }
        for (int i = 0; i < planet::kBiomeCount; ++i)
            biomes.emplace_back(planet::biomeName(static_cast<planet::Biome>(i)));
    }

    renderer.terrain().setTopology(view->m_cells);
    renderer.terrain().setBudget(kPatchStore);
    const char* table = settings.ice       ? "terrain/ice.biomes"
                        : settings.desert  ? "terrain/desert.biomes"
                        : settings.airless ? "terrain/moon.biomes"
                                           : "terrain/earthlike.biomes";
    auto materials = render::loadBiomeMaterials(renderer, assetDirectory, table, biomes);
    if (!materials) return Error{materials.error()};
    for (const render::MaterialHandle h : *materials) view->m_assets.adopt(h);

    auto creatures = CreatureView::create(renderer, *view->m_surface, assetDirectory);
    if (!creatures) return Error{creatures.error()};
    view->m_creatures = std::move(*creatures);

    view->m_executor = std::make_unique<streaming::JobSystemExecutor>(jobs);
    view->m_scheduler = std::make_unique<streaming::Scheduler>(
        *view->m_executor,
        streaming::SchedulerConfig{.memoryBudget = kStreamingBudget, .maxJobs = 4 * jobs.workerCount()});
    view->m_terrain = std::make_unique<landscape::PlanetTerrain>(
        view->m_surface, *view->m_scheduler,
        landscape::PlanetTerrainSettings{.mesh = {view->m_cells},
                                         .lod = {.pixelError = settings.pixelError},
                                         .sink = view.get()});

    if (!settings.airless) {
        auto scenery =
            settings.ice      ? Scenery::create(renderer, *view->m_scheduler, *view->m_surface, assetDirectory,
                                                "ice.scatter", planet::kIceBiomeNames)
            : settings.desert ? Scenery::create(renderer, *view->m_scheduler, *view->m_surface, assetDirectory,
                                                "desert.scatter", planet::kDesertBiomeNames)
                              : Scenery::create(renderer, *view->m_scheduler, *view->m_surface, assetDirectory);
        if (!scenery) return Error{scenery.error()};
        view->m_scenery = std::move(*scenery);
        view->m_scenery->view.maxParts = settings.sceneryInstances;
        view->m_scenery->view.maxTriangles = settings.sceneryTriangles;

        for (size_t i = 1; i < view->m_sites.size(); ++i) { // the first is open ground to land on
            const planet::PlacedSite& site = view->m_sites[i];
            view->m_scenery->clearings.push_back(
                {site.direction * (view->m_surface->desc().radius + site.elevation), site.padRadius});
        }
    }

    const dvec3 up = !view->m_sites.empty() ? view->m_sites[0].direction
                     : settings.startUp     ? *settings.startUp
                                            : landingSpot(*view->m_surface, settings.seed);
    const f64 ground = std::max(view->m_surface->elevation(up, 0.0), view->m_surface->desc().seaLevel);
    view->m_position = up * (view->m_surface->desc().radius + ground + std::max(settings.startAltitude, kLowestAltitude));
    const TangentFrame here = tangentFrame(up);
    view->m_heading = here.north;
    // Until something with a clock calls setSun(): mid-morning, lit from the side.
    view->m_sun = glm::normalize(up * 0.6 + here.east * 0.7 + here.north * 0.2);
    return view;
}

PlanetView::~PlanetView() {
    m_scenery.reset();
    m_terrain.reset();
    m_scheduler.reset();
}

f64 PlanetView::altitude() const {
    const f64 radius = glm::length(m_position);
    const f64 ground = std::max(m_surface->elevation(m_position / radius, 0.0), m_surface->desc().seaLevel);
    return radius - m_surface->desc().radius - ground;
}

void PlanetView::setCamera(const dvec3& position, const dquat& orientation) {
    m_position = position;
    m_placed = orientation;
}

// While terrain lags behind a descent, the coarse ground on screen can stand above the true ground.
dvec3 PlanetView::aboveDrawnGround(const dvec3& position) const {
    const f64 distance = glm::length(position);
    if (const auto drawn = m_terrain->drawnElevation(position / distance)) {
        const f64 lowest = m_surface->desc().radius + *drawn + kAboveDrawnGround;
        if (distance < lowest) return position * (lowest / distance);
    }
    return position;
}

f64 PlanetView::yaw() const {
    const TangentFrame here = tangentFrame(glm::normalize(m_position));
    // Where something else placed the camera, unless it looks straight up or down.
    const dvec3 up = glm::normalize(m_position);
    dvec3 level = m_placed ? viewDirection() - up * glm::dot(viewDirection(), up) : m_heading;
    if (glm::length(level) < 1e-6) level = m_heading;
    return std::atan2(glm::dot(level, here.east), glm::dot(level, here.north));
}

f64 PlanetView::pitch() const {
    if (!m_placed) return m_pitch;
    return std::asin(glm::clamp(glm::dot(viewDirection(), glm::normalize(m_position)), -1.0, 1.0));
}

void PlanetView::setPose(const dvec3& position, f64 yaw, f64 pitch) {
    if (!(glm::length(position) > 1.0)) return; // a save from before the player had a place
    m_position = position;
    m_placed.reset();
    const TangentFrame here = tangentFrame(glm::normalize(position));
    m_heading = here.north * std::cos(yaw) + here.east * std::sin(yaw);
    m_pitch = glm::clamp(pitch, -1.55, 1.55);
}

dquat PlanetView::orientation() const {
    if (m_placed) return *m_placed;
    const dvec3 up = glm::normalize(m_position);
    const dvec3 right = glm::normalize(glm::cross(m_heading, up));
    const dvec3 forward = std::cos(m_pitch) * m_heading + std::sin(m_pitch) * up;
    const dvec3 top = glm::cross(right, forward);
    return glm::quat_cast(glm::dmat3(right, top, -forward));
}

void PlanetView::update(const Input& input, f64 delta) {
    const dvec3 up = glm::normalize(m_position);
    if (m_placed) { // take over looking the same way
        const dvec3 forward = *m_placed * dvec3(0, 0, -1);
        const dvec3 level = forward - up * glm::dot(forward, up);
        m_heading = glm::length(level) > 1e-6 ? glm::normalize(level) : tangentFrame(up).north;
        m_pitch = glm::clamp(std::asin(glm::clamp(glm::dot(forward, up), -1.0, 1.0)), -1.55, 1.55);
        m_placed.reset();
    }
    const f64 turn = input.value("stick.x") * 2.0 * delta +
                     (input.down("look.enable") ? input.value("look.x") * 0.0025 : 0.0);
    const f64 tilt = input.value("stick.y") * 2.0 * delta +
                     (input.down("look.enable") ? input.value("look.y") * 0.0025 : 0.0);
    m_heading = glm::angleAxis(-turn, up) * m_heading;
    m_pitch = glm::clamp(m_pitch - tilt, -1.55, 1.55);

    // Faster the higher up: seconds, not hours, from orbit to the ground.
    const f64 speed = std::max(altitude() * 0.8, 15.0) * (input.down("fly.fast") ? 4.0 : 1.0);
    const dvec3 right = glm::normalize(glm::cross(m_heading, up));
    const dvec3 forward = std::cos(m_pitch) * m_heading + std::sin(m_pitch) * up;
    m_position += (forward * static_cast<f64>(input.value("fly.forward")) +
                   right * static_cast<f64>(input.value("fly.right")) + up * static_cast<f64>(input.value("fly.up"))) *
                  (speed * delta);

    if (const f64 height = altitude(); height < kLowestAltitude)
        m_position += glm::normalize(m_position) * (kLowestAltitude - height);
    // Keep the heading level as the ground curves away underneath.
    const dvec3 newUp = glm::normalize(m_position);
    m_heading = glm::normalize(m_heading - newUp * glm::dot(m_heading, newUp));

    // The free camera counts as a person on foot near the ground, and as something louder above it.
    const bool low = altitude() < 4.0;
    updateCreatures(delta, m_position, low ? 1.0 : 2.0, low);
}

void PlanetView::solidsNear(const dvec3& position, f64 radius, std::vector<scatter::Solid>& out) const {
    if (m_scenery) m_scenery->solidsNear(position, radius, out);
}

void PlanetView::keepClear(const dvec3& centre, f64 radius) {
    if (m_scenery) m_scenery->clearings.push_back({centre, radius});
}

void PlanetView::updateCreatures(f64 delta, const dvec3& position, f64 loudness, bool low) {
    if (!m_living) return;
    m_creatures->update(delta, {position, loudness, low}, {m_sun, false});
}

void PlanetView::render(render::RenderScene& scene, u32 viewportHeight, f64 delta) {
    scene.camera.frame = m_frame;
    scene.camera.orientation = orientation();
    scene.camera.verticalFov = glm::radians(60.0f);
    scene.sunDirection = vec3(m_sun);
    // Without air the sky is black and nothing scatters light, so a little is given to the shadows: the glare of the
    // ground around them.
    const bool air = m_surface->desc().atmosphereHeight > 0.0;
    scene.atmosphere.enabled = air;
    if (m_dusty) {
        // Dust, not gas, colours this sky: butterscotch by day, and bluish round a low sun.
        scene.atmosphere.height = static_cast<f32>(m_surface->desc().atmosphereHeight);
        scene.atmosphere.rayleighScattering = vec3(7.5e-6f, 5.0e-6f, 3.0e-6f);
        scene.atmosphere.rayleighScaleHeight = 10000.0f;
        scene.atmosphere.mieScattering = 18.0e-6f;
        scene.atmosphere.mieAbsorption = 2.5e-6f;
        scene.atmosphere.mieScaleHeight = 4000.0f;
        scene.atmosphere.miePhaseG = 0.7f;
        scene.atmosphere.ozoneAbsorption = vec3(0.0f);
    }
    if (m_icy) {
        // Little air and little in it: a deep blue overhead that pales at the horizon.
        scene.atmosphere.height = static_cast<f32>(m_surface->desc().atmosphereHeight);
        scene.atmosphere.rayleighScattering = vec3(2.0e-6f, 5.0e-6f, 12.0e-6f);
        scene.atmosphere.rayleighScaleHeight = 6000.0f;
        scene.atmosphere.mieScattering = 3.0e-6f;
        scene.atmosphere.mieAbsorption = 0.3e-6f;
        scene.atmosphere.mieScaleHeight = 1500.0f;
        scene.atmosphere.miePhaseG = 0.75f;
        scene.atmosphere.ozoneAbsorption = vec3(0.0f);
    }
    if (air && !m_dusty && !m_icy) {
        // Thicker haze near the ground than clean air has, so that hills a few kilometres off stand back.
        scene.atmosphere.mieScattering = 18.0e-6f;
        scene.atmosphere.miePhaseG = 0.76f;
    }
    scene.clouds.enabled = m_living;
    if (m_dusty)
        scene.grade = {.tint = {1.03f, 0.99f, 0.94f}, .saturation = 1.05f, .shadowLift = 0.025f};
    else if (air && !m_icy)
        scene.grade = {.tint = {1.02f, 1.0f, 0.97f}, .saturation = 1.06f, .shadowLift = 0.02f};
    scene.ambientLuminance = air ? vec3(0.0f) : vec3(600.0f);
    scene.exposureEv100 = 13.6f; // brighter than the renderer's sunny-day 15, so that daytime and shade read well
    if (m_dusty) scene.exposureEv100 = 12.8f; // further from the sun, over dark ground: open up to match
    if (m_icy) scene.exposureEv100 = m_iceExposure;

    // Eyes open up as the sun gets low, up to a stop and a half. Once it has set, night is left as dark as it is.
    if (air && !m_icy) { // the ice moon has its own exposure
        const f64 high = glm::dot(m_sun, glm::normalize(m_position)); // sine of the sun's height
        const f64 stops = std::clamp(std::log2((std::max(high, 0.0) + 0.15) / 0.75), -1.5, 0.2);
        scene.exposureEv100 += static_cast<f32>(stops * glm::smoothstep(-0.05, 0.1, high));
    }

    m_uploadsLeft = kUploadsPerFrame;
    const terrain::LodView view{m_position,
                                viewportHeight / (2.0 * std::tan(0.5 * f64{scene.camera.verticalFov}))};
    const terrain::LodFrame& lod = [&]() -> const terrain::LodFrame& {
        PROFILE_ZONE("terrain selection");
        return m_terrain->update(view, delta);
    }();
    if (m_scenery) {
        PROFILE_ZONE("scenery streaming");
        m_scenery->stream(m_position);
    }
    {
        PROFILE_ZONE("streaming jobs and uploads");
        m_scheduler->update();
    }
    // Only the eye is lifted, so the lift ends when finer terrain arrives.
    const dvec3 eye = aboveDrawnGround(m_position);
    scene.camera.position = eye;
    if (m_scenery) {
        PROFILE_ZONE("scenery draw list");
        m_scenery->draw(scene, view.pixelsPerRadian);
    }

    scene.terrain.morph = lod.morph;
    for (const terrain::DrawnPatch& d : lod.drawn)
        scene.terrain.items.push_back({unpack(m_terrain->uploaded(d.id)), d});
    m_drawn = static_cast<u32>(lod.drawn.size());
    PROFILE_ZONE("creatures");
    m_creatures->render(scene, eye);
}

std::optional<u64> PlanetView::upload(const TerrainPatch& patch) {
    if (m_uploadsLeft == 0) return std::nullopt;
    auto handle = m_renderer.terrain().upload(patch);
    if (!handle) return std::nullopt;
    --m_uploadsLeft;
    return pack(*handle);
}

void PlanetView::remove(u64 handle) { m_renderer.terrain().remove(unpack(handle)); }

size_t PlanetView::bytesPerPatch() const { return terrain::patchVertexCount(m_cells) * sizeof(shader::TerrainGpuVertex); }

} // namespace exo::game
