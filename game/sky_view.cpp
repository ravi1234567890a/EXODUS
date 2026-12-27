#include "sky_view.h"

#include "core/random.h"

#include <algorithm>
#include <cmath>

namespace exo::game {
namespace {

constexpr f64 kSunlight = 120000.0;    // lux above the air at home
constexpr f64 kPlanetDistance = 5.0e8; // metres: planets are drawn here, shrunk to look their size
constexpr f64 kMorning = 0.38;         // radians: low enough for long shadows and warm light above the horizon when the game starts

// A ball of radius 1 with round craters pressed into it, so that the moon's phases show relief.
render::MeshData crateredSphere(Seed seed) {
    constexpr u32 kRings = 128, kSegments = 256;
    struct Crater {
        vec3 middle;
        f32 radius; // as a chord across the unit ball
    };
    Random random(seed.child("craters"));
    std::vector<Crater> craters;
    while (craters.size() < 220) {
        const vec3 p(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1));
        const f32 length = glm::length(p);
        if (length > 1.0f || length < 0.1f) continue;
        const auto r = static_cast<f32>(random.next01());
        craters.push_back({p / length, 0.03f + 0.3f * r * r * r * r}); // mostly small ones
    }

    render::MeshData mesh = render::makeSphere(1.0f, kRings, kSegments);
    for (shader::Vertex& v : mesh.vertices) {
        const vec3 n = v.position;
        f32 height = 0.0f;
        for (const Crater& c : craters) {
            const f32 d = glm::length(n - c.middle) / c.radius;
            if (d >= 1.6f) continue;
            const f32 bowl = d < 1.0f ? d * d - 1.0f : 0.0f;
            const f32 rim = std::exp(-(d - 1.0f) * (d - 1.0f) * 14.0f);
            height += c.radius * (0.12f * bowl + 0.035f * rim);
        }
        v.position = n * (1.0f + height);
    }

    // Normals of the pressed surface, from the triangles around each vertex.
    std::vector<vec3> normals(mesh.vertices.size(), vec3(0.0f));
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const u32 a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
        const vec3 face = glm::cross(mesh.vertices[b].position - mesh.vertices[a].position,
                                     mesh.vertices[c].position - mesh.vertices[a].position);
        for (const u32 corner : {a, b, c}) normals[corner] += face;
    }
    for (u32 r = 0; r <= kRings; ++r) { // the seam: its two columns are the same places
        const size_t first = size_t{r} * (kSegments + 1), last = first + kSegments;
        normals[first] = normals[last] = normals[first] + normals[last];
    }
    for (size_t i = 0; i < normals.size(); ++i) {
        const bool pole = i < kSegments + 1 || i + kSegments + 1 >= normals.size();
        const vec3 n = pole || glm::length(normals[i]) < 1e-12f ? glm::normalize(mesh.vertices[i].position)
                                                                : glm::normalize(normals[i]);
        mesh.vertices[i].normal = render::packOctahedral(n);
    }
    return mesh;
}

vec3 planetColor(universe::BodyKind kind) {
    switch (kind) {
    case universe::BodyKind::Home: return {0.25f, 0.45f, 0.85f};
    case universe::BodyKind::Scorched: return {0.45f, 0.22f, 0.12f};
    case universe::BodyKind::Ice: return {0.55f, 0.70f, 0.85f};
    case universe::BodyKind::GasGiant: return {0.70f, 0.55f, 0.35f};
    default: return {0.40f, 0.33f, 0.28f};
    }
}

} // namespace

Result<std::unique_ptr<SkyView>> SkyView::create(render::Renderer& renderer, const PlanetDesc& home, u64 seed,
                                                 const dvec3& start, const Config& settings) {
    std::unique_ptr<SkyView> sky(new SkyView(renderer));
    sky->m_system = universe::generateSystem(Seed{seed}.child("star system"), home);
    const universe::StarSystem& system = sky->m_system;

    const f64 dayMinutes = std::max(settings.getFloat("game.day_minutes", 40.0), 0.1);
    sky->m_rate = home.rotationPeriod / (dayMinutes * 60.0);
    sky->m_nightSpeed = std::max(settings.getFloat("game.night_speed", 8.0), 1.0);
    sky->m_time = universe::morningTime(system, system.home, start, kMorning) +
                  settings.getFloat("game.start_hours", 0.0) * 3600.0;

    sky->m_body = system.home;
    auto ball = renderer.meshes().add(render::makeSphere(1.0f, 12, 24));
    if (!ball) return Error{ball.error()};
    const u32 giant = system.iceMoon ? system.planetOf(*system.iceMoon) : system.home;
    for (u32 i = 0; i < system.bodies.size(); ++i) {
        const universe::Body& b = system.bodies[i];
        MaterialDef material;
        material.roughness = 1.0f;
        const u32 planet = system.planetOf(i);
        if (b.parent >= 0 && (planet == system.home || planet == giant)) {
            auto mesh = renderer.meshes().add(crateredSphere(b.desc.seed));
            if (!mesh) return Error{mesh.error()};
            material.baseColor = vec3(0.30f, 0.29f, 0.27f);
            sky->m_near.push_back({i, *mesh, renderer.addMaterial(material)});
        } else if (i == system.home || i == giant) { // seen from its moons
            // Round enough to be looked at from close by, on the way past.
            auto globe = renderer.meshes().add(render::makeSphere(1.0f, 128, 256));
            if (!globe) return Error{globe.error()};
            material.baseColor = i == system.home ? vec3(0.06f, 0.12f, 0.25f) : vec3(0.45f, 0.33f, 0.20f);
            sky->m_near.push_back({i, *globe, renderer.addMaterial(material)});
            material.baseColor = vec3(0.0f); // a point of light from further off
            sky->m_planets.push_back({i, *ball, renderer.addMaterial(material)});
        } else if (b.parent < 0) {
            material.baseColor = vec3(0.0f); // drawn by its own light, worked out in render()
            sky->m_planets.push_back({i, *ball, renderer.addMaterial(material)});
        }
    }
    return sky;
}

void SkyView::update(f64 delta, const dvec3& up) {
    // Past civil twilight there is little to see, so the dead of night goes by faster.
    const bool night = glm::dot(sunDirection(), up) < -0.1;
    m_time += delta * m_rate * (night ? m_nightSpeed : 1.0);
}

void SkyView::renderFromSpace(render::RenderScene& scene, u32 viewportHeight) {
    m_underfoot = false;
    render(scene, viewportHeight);
    m_underfoot = true;
}

void SkyView::render(render::RenderScene& scene, u32 viewportHeight) {
    const universe::Star& star = m_system.star;
    const dvec3 sun = sunDirection();
    const f64 distance = glm::length(m_system.state(m_body, m_time).position);
    // Eyes get used to the colour of their sun, so only part of the star's tint is kept.
    const vec3 tint = glm::mix(vec3(1.0f), star.color, 0.35f);
    const f32 luminance = glm::dot(tint, vec3(0.2126f, 0.7152f, 0.0722f));
    scene.stars = true;
    scene.sunDirection = vec3(sun);
    scene.sunIlluminance = tint * static_cast<f32>(kSunlight * m_system.sunlight(m_body, m_time)) / luminance;
    scene.sunAngularRadius = static_cast<f32>(star.radius / distance);

    // What is near is where it is, at its true size, lit like anything else.
    const u32 here = m_system.planetOf(m_body);
    bool nearby = false; // the planet here is drawn as a ball, with its moons
    for (const Shown& moon : m_near) {
        if (m_system.planetOf(moon.body) != here) continue;
        nearby = true;
        if (moon.body == m_body && m_underfoot) continue;
        render::MeshInstance i;
        i.mesh = moon.mesh;
        i.material = moon.material;
        i.position = m_system.seenFrom(m_body, moon.body, m_time);
        i.scale = vec3(static_cast<f32>(m_system.bodies[moon.body].desc.radius));
        scene.instances.push_back(i);
    }

    // Planets are points of light. The renderer has one sun direction, which is wrong for them, so each glows by
    // itself, brighter the more of its day side faces us.
    const f64 pixel = 2.0 * std::tan(0.5 * f64{scene.camera.verticalFov}) / viewportHeight; // radians
    const dvec3 fromStar = m_system.state(m_body, m_time).position;
    for (const Shown& planet : m_planets) {
        if (planet.body == m_body || (nearby && planet.body == here)) continue;
        const dvec3 there = m_system.state(planet.body, m_time).position;
        const dvec3 offset = m_system.seenFrom(m_body, planet.body, m_time);
        const f64 away = glm::length(offset);
        const f64 lit = 0.5 + 0.5 * glm::dot(glm::normalize(-there), glm::normalize(fromStar - there));
        const f64 real = m_system.bodies[planet.body].desc.radius / away; // angular radius
        const f64 shown = std::max(real, 1.2 * pixel);
        const f64 faint = std::max(real * real / (shown * shown), 0.15);

        MaterialDef material;
        material.baseColor = vec3(0.0f);
        material.roughness = 1.0f;
        material.emissive =
            planetColor(m_system.bodies[planet.body].kind) * static_cast<f32>(kSunlight / 3.14159265 * lit * faint);
        m_renderer.updateMaterial(planet.material, material);

        render::MeshInstance i;
        i.mesh = planet.mesh;
        i.material = planet.material;
        i.position = offset / away * kPlanetDistance + (m_underfoot ? dvec3(0.0) : scene.camera.position);
        i.scale = vec3(static_cast<f32>(shown * kPlanetDistance));
        scene.instances.push_back(i);
    }
}

} // namespace exo::game
