#pragma once
// Places for the story: a landing area, wrecks, anything that needs particular ground. Gameplay says what each site
// needs; the planet finds it. Placement depends only on the surface and the requests, so saves need not store it.
#include "core/result.h"
#include "world/planet.h"

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace exo::planet {

struct SiteRequest {
    std::string id;         // unique; seeds this site's search, so adding another site leaves this one where it is
    std::vector<u8> biomes; // strongest biome at the centre must be one of these; empty for any
    f64 minElevation = 1.0; // metres
    f64 maxElevation = 1e9;
    f64 minSlope = 0.0;    // rise over run at the centre, before flattening
    f64 maxSlope = 0.2;    // over the whole pad
    f64 minDistance = 0.0; // metres along the sphere from the first site
    f64 maxDistance = 0.0; // ignored for the first site, which may be anywhere
    f64 minSpacing = 0.0;  // metres from every site placed before this one
    f64 padRadius = 30.0;  // metres of level ground around the centre
    // First site only: of the suitable places, take one with a view. Hills, cliffs or a mountain stand to the north,
    // the way a ship set down there with heading 0 faces, and the ground around is open.
    bool view = false;
};

struct PlacedSite {
    std::string id;
    dvec3 direction{0.0}; // unit, planet surface frame
    f64 elevation = 0.0;  // of the level pad
    f64 heading = 0.0;    // radians east of north
    f64 padRadius = 0.0;
};

// Places the sites in order; the first is the landing area the others are measured from. Every pad is on dry ground.
// Fails, naming the site, when no landing area has room for all of them.
[[nodiscard]] Result<std::vector<PlacedSite>> placeSites(const PlanetSurface& surface,
                                                         std::span<const SiteRequest> requests);

// A surface with the pads levelled: flat at the site's elevation within padRadius, blending back by twice that.
// Water beside lowered ground drops with it. Everything else is the base surface.
class SiteSurface final : public PlanetSurface {
public:
    SiteSurface(std::shared_ptr<const PlanetSurface> base, std::vector<PlacedSite> sites);

    [[nodiscard]] const PlanetDesc& desc() const override { return m_base->desc(); }
    [[nodiscard]] f64 elevation(const dvec3& direction, f64 minWavelength) const override;
    [[nodiscard]] SurfaceSample sample(const dvec3& direction, f64 minWavelength) const override;
    void elevations(std::span<const dvec3> directions, f64 minWavelength, std::span<f64> out) const override;
    void sampleBatch(std::span<const dvec3> directions, f64 minWavelength, std::span<SurfaceSample> out) const override;
    void elevationsAndWater(std::span<const dvec3> directions, f64 minWavelength, std::span<f64> ground,
                            std::span<f64> water) const override;

private:
    // Changes the base ground and water at one point; `slope` may be null.
    void level(const dvec3& direction, f64 minWavelength, f64& ground, dvec3* slope, f64* water) const;

    std::shared_ptr<const PlanetSurface> m_base;
    std::vector<PlacedSite> m_sites;
};

} // namespace exo::planet
