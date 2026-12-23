# Known issues

- **Not yet run on a real GPU.** See TESTING.md.
- Ambient light is one uniform colour, a stand-in until the atmosphere supplies sky light. There are no shadows.
- No anti-aliasing yet, so edges are jagged.
- Uploads use the main graphics queue. The copy and async compute queues are detected but not used.
- The window shows standard 8-bit colour. HDR displays are not supported yet.
- Terrain at eye height keeps about 2,330 patches, 600 MB, in system memory at the default detail. A scheduler with
  the default 512 MB budget refuses some of them, which costs detail.
- A GPU patch store smaller than the streaming budget fills up with cached patches and stalls new detail for up to
  600 updates. Give the scheduler a budget no larger than the store.
- While the camera moves, a single pixel of sky now and then shows through the terrain, probably between two patches.
  The descent test saw it in about 1 picture in 200 at 192 x 120.
- If terrain streams far slower than the camera flies down, the camera can end up under the coarse ground that is
  drawn, and the screen goes black until finer terrain arrives. Seen at 8 m in an instrumented (very slow) build.
- Textures are not in Git. Without them (`tools/assets/fetch_textures.py`, then `build_textures.py`) the planet is
  drawn in plain colours and looks pale grey.
- After a jump to another place, terrain takes seconds to reach full detail: 10 to 15 s with the 3 workers of the build
  machine. It has not been measured on the target laptop.
- Storage textures can have only one mip level.
- The debug overlay takes keyboard and mouse input only while the pointer is over it, and it is not available in headless runs.
- Paths containing characters outside the system's code page may fail on Windows.
