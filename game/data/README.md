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
- Saves refer to ids. Renaming a name is safe; renaming an id loses that progress in existing saves.
- `#` starts a comment, so text cannot contain it.
