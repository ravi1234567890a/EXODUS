// Four points of an Earth-like planet at a time. Included by earthlike_avx2.cpp and earthlike_portable.cpp after
// noise/lanes.inl. A branch may only skip work whose result would be exactly zero in every lane; that keeps results
// independent of which points share a batch.

constexpr f64 kLapseRate = 0.0065; // kelvin per metre of altitude

// Identity up to `knee`, then bends smoothly towards `limit` without reaching it. Makes the planet's bounds exact.
Jet4 softLimit(const Jet4& a, f64 knee, f64 limit) {
    const f64 room = limit - knee;
    const F4 t = max((a.value - F4(knee)) * F4(1.0 / room), F4(0.0));
    const F4 s = F4(1.0) / (F4(1.0) + t);
    const Mask4 over = F4(0.0) < t;
    return chain(a, select(over, F4(knee) + F4(room) * t * s, a.value), select(over, s * s, F4(1.0)));
}

Jet4 continent(const EarthlikeFields& f, const Vec4& p, f64 minWavelength, CornerCache& cache) {
    const Warped warped = warp(f.continentWarp, p, minWavelength, cache);
    return warped.pullBack(fbm(f.continent, warped.position, minWavelength, cache));
}

// Warped sand ridges. Sampling y at half rate stretches crests north to south; deserts stay away from the poles, where
// that direction would point out of the ground.
Jet4 dunes(const EarthlikeFields& f, const Vec4& p, f64 minWavelength, CornerCache& cache) {
    constexpr f64 kStretch = 0.47;
    const Warped warped = warp(f.duneWarp, p, minWavelength, cache);
    const Vec4 q{warped.position.x, warped.position.y * F4(kStretch), warped.position.z};
    const auto layer = [&](const Fractal& field, f64 wavelength, f64 height) {
        const f64 w = noise::detailWeight(wavelength, minWavelength);
        if (w == 0.0) return Jet4(0.0);
        Jet4 n = fbm(field, q, 0.0, cache);
        n.gradient.y = n.gradient.y * F4(kStretch);
        const Jet4 crest = smoothstep(1.7, 0.0, softAbs(warped.pullBack(n), 0.004));
        return crest * (height * w);
    };
    return layer(f.duneLarge, 950, 42) + layer(f.duneSmall, 260, 9);
}

// Cliffs and ledges: heights are drawn towards level beds of rock `bed` metres thick, each a ledge below a steep face.
Jet4 terraces(const Jet4& height, const Jet4& wobble, f64 bed) {
    const Jet4 t = (height + wobble) * (1.0 / bed);
    const F4 whole = floor4(t.value);
    const Jet4 step = smoothstep(0.3, 0.7, chain(t, t.value - whole, F4(1.0)));
    return chain(step, (whole + step.value) * F4(bed), F4(bed)) - wobble;
}

void evaluate(const EarthlikeFields& f, const dvec3 (&directions)[4], f64 cut, CornerCache& cache, Ground4& out) {
    f64 x[4], y[4], z[4];
    for (int n = 0; n < 4; ++n) {
        x[n] = directions[n].x;
        y[n] = directions[n].y;
        z[n] = directions[n].z;
    }
    const Vec4 d{load(x), load(y), load(z)};
    const Vec4 p = d * F4(f.radius);

    // --- Continents. `inland` is 0 at the coast and grows by standard deviations.
    const Jet4 inland = (continent(f, p, cut, cache) - f.shore) * f.continentScale;
    const Jet4 land = smoothstep(-0.06, 0.12, inland);
    // Abyssal plain, continental slope, shelf, coastal plain, interior: the two-level shape of a real crust.
    Jet4 height = -4000.0 + 3860.0 * smoothstep(-1.0, -0.12, inland) + 480.0 * smoothstep(-0.15, 0.25, inland) +
                 800.0 * smoothstep(0.2, 1.9, inland);

    // --- Mountain belts follow the zero lines of a slow field, so they are long, thin and connected.
    const Jet4 nearBelt = smoothstep(0.55, 0.05, softAbs(fbm(f.belt, p, cut, cache), 0.0004));
    Jet4 mountain(0.0);
    if (anyPositive(nearBelt) && anyPositive(land))
        mountain = nearBelt * smoothstep(-0.02, 0.3, inland) * smoothstep(-0.9, 0.2, fbm(f.beltGate, p, cut, cache));

    // --- Climate at the scale that shapes land. It must not depend on small relief, or dunes would follow bumps.
    const Jet4 sinLatitude(d.y, {F4(0.0), F4(1.0 / f.radius), F4(0.0)});
    const Jet4 polar = square(sinLatitude);
    const Jet4 seaLevelTemperature = f.equatorTemperature +
                                    (f.poleTemperature - f.equatorTemperature) * polar +
                                    2.5 * fbm(f.temperature, p, cut, cache);
    // Wet tropics, dry subtropics, wet middle latitudes, dry poles; drier inland.
    const Jet4 moisture = 0.24 + 0.46 * smoothstep(0.12, 0.004, polar) + 0.36 * smoothstep(0.27, 0.52, polar) -
                         0.25 * smoothstep(0.7, 0.95, polar) - 0.14 * smoothstep(0.3, 1.6, inland) +
                         0.16 * fbm(f.moisture, p, cut, cache);
    const Jet4 humid = smoothstep(-0.35, 1.25, moisture);
    const Jet4 broadTemperature = seaLevelTemperature - kLapseRate * (land * 500.0 + mountain * 2000.0);
    const Jet4 arid = land * smoothstep(0.36, 0.22, humid) * smoothstep(281, 289, broadTemperature);

    // --- Volcanic provinces.
    Jet4 volcanic(0.0);
    if (anyPositive(land)) volcanic = land * smoothstep(1.35, 2.2, fbm(f.volcanicProvince, p, cut, cache));

    if (anyPositive(mountain)) {
        // Uneven crest height breaks the closed loops that ridged noise forms.
        const Jet4 crestNoise = fbm(f.crest, p, cut, cache);
        const Jet4 crest = 0.45 + 0.75 * smoothstep(-1.4, 1.6, crestNoise);
        const Jet4 ridge = crest * ridged(f.range, p, cut, cache);
        // A broad swell along the belt carries the ridges. Ridges alone would read as a web of cells from orbit.
        const Jet4 swell = 0.4 * square(mountain);
        height += f.mountainHeight * (swell + mountain * (0.2 * ridge + 0.75 * square(ridge)));

        // Erosion: ridged noise turned upside down cuts branching V-shaped gullies, deepest high up the range.
        const Jet4 carve = ridged(f.gully, p, cut, cache) - noise::kRidgeMean;
        const Jet4 eroded = smoothstep(0.02, 0.35, mountain);
        height = height - eroded * (90.0 + 280.0 * smoothstep(0.1, 0.8, ridge)) * carve;

        // Beds of harder rock stand out as cliffs, in two thicknesses. The gullies tilt them off the level.
        const f64 thick = noise::detailWeight(900.0, cut), thin = noise::detailWeight(250.0, cut);
        const Jet4 cliffy = eroded * smoothstep(-0.9, 1.0, crestNoise);
        if (thick > 0.0) height += cliffy * (0.5 * thick) * (terraces(height, 130.0 * carve, 340.0) - height);
        if (thin > 0.0) height += cliffy * (0.35 * thin) * (terraces(height, 60.0 * carve, 110.0) - height);
    }
    if (anyPositive(volcanic)) height += volcanic * (150.0 + 1500.0 * square(ridged(f.volcanic, p, cut, cache)));

    // --- Hills, from near-flat plains to rugged country. The deep sea floor keeps gentle ones.
    const Jet4 rugged = smoothstep(-0.9, 1.6, fbm(f.roughness, p, cut, cache));
    height += (0.25 + 0.75 * land) * (12.0 + 150.0 * rugged) * (1.0 - 0.75 * arid) * fbm(f.hills, p, cut, cache);

    Jet4 saltBasin(0.0);
    if (anyPositive(arid)) {
        const Jet4 province = fbm(f.mesaProvince, p, cut, cache);
        const Jet4 mesas = arid * smoothstep(0.1, 0.5, province);
        const Jet4 flats = arid * smoothstep(-0.7, -1.1, province);
        if (anyPositive(mesas)) {
            // A narrow threshold on ragged noise gives cliff lines; two of them give a terrace.
            const Jet4 m = fbm(f.mesa, p, cut, cache);
            height += mesas * (130.0 * smoothstep(0.55, 0.70, m) + 170.0 * smoothstep(0.95, 1.12, m));
            const Jet4 gorge = softAbs(fbm(f.canyon, p, cut, cache), 0.0001);
            height += mesas * smoothstep(0.35, 0.9, inland) *
                      (-190.0 * smoothstep(0.10, 0.07, gorge) - 230.0 * smoothstep(0.055, 0.02, gorge));
        }
        const Jet4 sand = arid * (1.0 - smoothstep(-0.1, 0.2, province)) * (1.0 - flats) * (1.0 - mountain);
        if (anyPositive(sand)) height += sand * dunes(f, p, cut, cache);
        saltBasin = flats;
    }

    // --- Ground detail, in patches so that smooth and rough ground alternate.
    const Jet4 patches = 0.35 + 0.65 * smoothstep(-0.7, 1.15, fbm(f.patches, p, cut, cache));
    const Jet4 amplitude = (0.45 + 0.9 * rugged + 2.2 * mountain + 1.6 * volcanic) * (1.0 - 0.6 * arid);
    height += (0.2 + 0.8 * land) * amplitude * patches * fbm(f.bumps, p, cut, cache);

    height = softLimit(height, 0.75 * kEarthlikeMaxElevation, kEarthlikeMaxElevation);
    const Jet4 elevation = -softLimit(-height, -0.75 * kEarthlikeMinElevation, -kEarthlikeMinElevation);

    const Vec4& g = elevation.gradient;
    const F4 radial = (g.x * d.x + g.y * d.y) + g.z * d.z;
    store(out.elevation, elevation.value);
    store(out.slopeX, g.x - d.x * radial);
    store(out.slopeY, g.y - d.y * radial);
    store(out.slopeZ, g.z - d.z * radial);
    store(out.temperature, seaLevelTemperature.value - F4(kLapseRate) * max(elevation.value, F4(0.0)));
    store(out.moisture, humid.value);
    store(out.mountain, mountain.value);
    store(out.volcanic, volcanic.value);
    store(out.saltBasin, saltBasin.value);

    if (cut < kNoWaterWavelength) {
        const Warped meander = warp(f.meander, p, 0.0, cache);
        const Jet4* axes[3] = {&meander.x, &meander.y, &meander.z};
        const F4 position[3] = {p.x, p.y, p.z};
        for (int i = 0; i < 3; ++i) {
            store(out.shift[i], axes[i]->value - position[i]);
            const Vec4& s = axes[i]->gradient;
            store(out.shiftSlope[i][0], s.x - F4(i == 0 ? 1.0 : 0.0));
            store(out.shiftSlope[i][1], s.y - F4(i == 1 ? 1.0 : 0.0));
            store(out.shiftSlope[i][2], s.z - F4(i == 2 ? 1.0 : 0.0));
        }
    }
}
