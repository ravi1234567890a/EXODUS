# Game data

Names, dialogue, missions, factions and tuning. The design these come from is a set of proposals, so change them
freely. Every `*.ini` file here is read; a reference to something that does not exist stops the load with a message.

- Sections are `[kind.id]`: `item`, `scannable`, `faction`, `upgrade`, `objective`, `interactable`, `recipe`,
  `choice`, `option.<choice>`, `radio`, `heat`, plus `[tuning]`.
- `effects` and `cost`: `;`-separated, each one of `credits N`, `debt N`, `heat LEVEL`, `give ITEM N`, `take ITEM N`,
  `standing FACTION N`, `flag NAME`, `upgrade ID`, `radio ID`, `offer CHOICE`.
- Objective `tasks`: `has ITEM N`, `upgrade ID`, `flag NAME`, `scanned ID N`, `scanned_kind KIND N` (different ones),
  `on EVENT` (`entered_atmosphere`, `landed`, `took_off`, `reached_orbit`, `boarded`, `disembarked`).
  `on` counts only once the objective is open and its other tasks hold.
- `[site.ID]` places a story site: `min_elevation`, `max_elevation`, `max_slope`, `min_distance` and `max_distance`
  from the landing area (the lowest `order`), `min_spacing`, `pad_radius` and `biomes`. `view = 1` on the landing area
  picks one with something to look at to the north. Changing what a site asks for moves it, in saved games too.
- Saves refer to ids. Renaming a name is safe; renaming an id loses that progress in existing saves.
- `#` starts a comment, so text cannot contain it.
