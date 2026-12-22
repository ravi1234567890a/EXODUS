# Known issues

- **Not yet run on a real GPU.** See TESTING.md.
- Ambient light is one uniform colour, a stand-in until the atmosphere supplies sky light. There are no shadows.
- No anti-aliasing yet, so edges are jagged.
- Uploads use the main graphics queue. The copy and async compute queues are detected but not used.
- The window shows standard 8-bit colour. HDR displays are not supported yet.
- No file loader for textures is registered yet; KTX2 is planned with the asset pipeline.
- Storage textures can have only one mip level.
- The debug overlay takes keyboard and mouse input only while the pointer is over it, and it is not available in headless runs.
- Paths containing characters outside the system's code page may fail on Windows.
