# Scatter

Rocks, plants and trees. No GPU code: the output is a list of objects per cell, for rendering to draw and gameplay to
query.

## Use

    auto rules = scatter::Rules::load("assets/scatter/earthlike.scatter");
    auto placer = std::make_shared<scatter::Placer>(surface, *rules);
    scatter::ScatterStreamer streamer(scheduler, placer);
    each frame: streamer.update(cameraInPlanetFrame); scheduler.update();
    for each layer and request: cell = scheduler.find(layer.handle, request.id);
                                collected.forEachPresent(*cell.content, draw);

A world position is `cell.origin + instance.position`.

## Rules

- A kind belongs to one range, which sets how far away it exists. Trees are in the far range, so they are also there
  up close: nothing is placed twice.
- Objects and ids depend on the planet seed, the kind's name, its range's level and its density. Changing those changes
  the world, and saved ids stop matching.
- Gameplay kinds are never refused memory and ignore graphics settings. Cosmetic kinds thin out at lower density, and a
  lower density is a subset of a higher one.
- Collected objects are filtered when read, so collecting one rebuilds nothing. Saving the set to disk is not done yet.
- Priorities are on the terrain's scale (pixels of error), so near scenery ranks below coarse terrain.

## Drawing

`visible.h` picks what to draw and at which level of detail. The game (`game/scenery.cpp`) draws it with the models
named in `assets/scatter/earthlike.models`. Models are built locally with `tools/assets/fetch_models.py` and
`build_models.py`; without them the planet is drawn bare. Broadleaf and pine trees have no model yet.
