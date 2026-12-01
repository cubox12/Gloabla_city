# GLOBAL CITY-BETA 0.1 — GLOBAL ENGINE native runtime

Native C++17 / Android NativeActivity / OpenGL ES 3.0 runtime for GLOBAL CITY.

## Large-world architecture
- Procedural 4096 x 4096 world grid (64 x 64 chunks, each 64 world units).
- Lazy chunk generation around the player; 5 x 5 active window (25 resident chunks maximum).
- Chunks outside the active window are evicted from CPU memory and their GPU buffers are released.
- Deterministic streets, dashed road markings, sidewalks, setback building masses, recessed window panels, selective balconies, restrained storefronts, rooftop equipment, cylindrical street lamps and rounded low-poly tree canopies. Tree envelopes are kept outside building footprints and carriageways.
- Visual pass: procedural zebra crossings at all avenue intersections, varied storefront signs and striped awnings, occasional rooftop water tanks, and a vertical sky/horizon fog gradient. Crosswalk paint is retained in the low-detail mesh.
- Low-detail chunk storage reserves capacity for the expanded street-marking set to avoid repeated vector growth during sector generation.
- Collision data is kept only for resident chunks.
- Separate high-detail and low-detail chunk meshes. Windows and small props are omitted in low LOD.
- GPU-side per-chunk VBO cache with distance-selected LOD; each sector keeps only its active high- or low-detail VBO, deleting the previous level on transitions to avoid duplicated geometry memory.
- Frustum-sphere and squared-distance culling before issuing draw calls.
- Three ambient traffic cars now circulate on separate avenue lanes, ease their speed, yield to pedestrians and the player ahead, and keep a safe gap from another vehicle. Five ambient pedestrians use deterministic sidewalk routes, individual walking speeds, endpoint pauses, and player-awareness behavior: they turn to look at the player and make room at close range instead of orbiting the camera. The city also places a small public bench and a street bin on each streamed block. The protagonist and five pedestrians use tapered head/skull, torso, arm and leg meshes with separately animated limbs, hands and shoes. The protagonist and pedestrians share close-up eyes, irises, pupils, eyebrows, nose, ears and mouth, with varied skin and hair tones. Rear hair volume and a shirt collar soften the head/neck silhouette. Dynamic character meshes share one VBO for the visible and shadow passes; the shadow shader discards transparent contact decals by alpha, avoiding a second copy of character geometry. Rounded parts are streamed through one dynamic VBO. The delivery car uses softened bodywork and cylindrical tyres alongside its windows, grille, bumpers, lamps and hubs. Curved geometry now uses distance-aware tessellation (8 x 12 ellipsoids near camera and 5 x 8 at distance; compact 6 x 10 foliage meshes) and softened boxes have four face subdivisions with a 7.5 cm maximum bevel, avoiding oversized rounded tower corners while keeping subtle vehicle bodywork radii. Character torsos are generated from a tapered profile with waist, chest and shoulder transitions; upper/lower arms and legs use rounded tapered limb profiles instead of ellipsoids; the protagonist and five pedestrians share detailed facial geometry, individualized skin/hair tones and more varied muted clothing colors. These remain procedural models rather than authored photorealistic assets or a skeletal rig. Low-cost contact-shadow decals are retained under moving characters and the parked car.
- Saturated facade colors, stronger warm color grading, height-aware light tint and distance fog improve depth/readability without texture memory or shadow-map passes. The GLES renderer now carries world-space vertex normals and evaluates a per-pixel diffuse/hemisphere/specular response, smooth procedural surface variation and derivative-based micro-normal detail for asphalt, vegetation and plaster facades, plus a 1536 x 1536 directional depth shadow map with a five-tap softened PCF comparison tuned for nearer scene geometry. The shadow target is optional: devices that cannot create a depth-only framebuffer fall back to unshadowed PBR-lite lighting. The shadow pass reuses the dynamic character VBO and alpha-discards translucent contact decals rather than allocating a second dynamic shadow buffer. This remains a lightweight mobile material pass, not a full metallic-roughness texture workflow. A cached bitmap HUD reports mission stage and distance; a compact live top-down minimap shows the road grid, player and mission objective. HUD/map geometry is preallocated to avoid per-frame growth. Shader compilation has a simpler fallback, EGL startup is logged, and failed GPU initialization keeps a visible diagnostic surface.
- Original synthesized audio feedback includes a rising pickup chime, a four-note delivery cue and short low-frequency footsteps.
- Camera follows the player. Android controls: large fixed-base virtual joystick in the lower-left with circular clamping and a small radial deadzone; the right side remains a separate camera-drag region. Touch pointers are tracked independently so camera movement cannot steal the joystick finger. Pinch zoom is disabled; camera distance is fixed.

## First playable mission — mission 01
`Misión 01: La última ruta` introduces Nico, a courier finishing his shift, and Mara, a voice on the radio. Subtitles change with progress: the opening delivery, the warning not to open the package, Mara's warning near the destination, then a paced post-delivery exchange reveals the empty package and closes on a lost radio signal. These are contextual text dialogues rather than recorded voice acting. The mission has a complete search-pickup-delivery loop:
1. Start on the city avenue and follow the HUD distance to the blue delivery car at (96, -6).
2. Enter its 4.25-unit pickup radius. The parcel appears on the character and the objective moves to (160, -64).
3. Follow the cyan beacon to the delivery area. Entering its 4.25-unit radius completes the mission and turns the beacon green.
4. Original synthesized sound effects play on footsteps, pickup and delivery.

Pickup and delivery are proximity-triggered. This slice still has no recorded voice acting, vehicle driving, traffic AI, a skeletal rig, or save/load. The minimap is available; character motion is still procedural rather than a reusable animation rig.

## Build and tests
```bash
cmake -S engine -B build-engine -DCMAKE_BUILD_TYPE=Release
cmake --build build-engine --parallel
ctest --test-dir build-engine --output-on-failure
```

## Low-end stress profile
`global_engine_stress` simulates prolonged traversal, chunk creation/eviction and a synthetic crowd workload. It reports CPU frame-time percentiles on the machine running the test and checks the resident chunk cap. It is a repeatable CPU-side stress test, not a GPU/thermal benchmark and not a substitute for profiling on a physical low-end Android device.

## Current limits
The world grid is finite and generated on demand. The renderer remains an original procedural geometry pipeline with lightweight PBR-lite materials and generated surface variation. It does not yet have texture atlases, authored normal/roughness maps, photorealistic authored character meshes or a skeletal animation rig. The material system still lacks authored texture atlases and artist-authored normal/roughness maps. Directional real-time shadows are optional and fall back safely if the GLES depth framebuffer is unavailable. There is no traffic AI, vehicle physics, skeletal rig or mission scripting framework. Android requires OpenGL ES 3.0. Emulator smoke tests use Google SwiftShader; the Adreno 610 still needs physical-device performance, thermal and touch-feel testing. The host low-end stress profile estimates 30.2 MiB for active scene VBOs plus a 9 MiB D24 shadow target (39.2 MiB combined); this is a conservative geometry estimate, not a measured Adreno allocation.
