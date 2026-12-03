# GLOBAL CITY-BETA 0.1 — GLOBAL ENGINE native runtime

Native C++17 / Android NativeActivity / OpenGL ES 3.0 runtime for GLOBAL CITY.

## Controls and camera
- Tap the sliders icon in the upper-right HUD to open settings; select first-person or third-person. The choice is saved in the app's private data. Drag with one finger on the right side to orbit the view. The follow-camera distance is fixed; there is no pinch or zoom gesture. The setting is saved automatically.

## Large-world architecture
- Procedural 6144 x 6144 world grid (96 x 96 chunks, each 64 world units). Macro-zones are spatially coherent: a dense central downtown, east-side industrial yards, a low-rise old quarter to the west, residential streets to the south, a market/office strip to the north and a mixed outer belt. Each zone uses different height ranges, facade palettes, ground tones, lot offsets and ground-floor architecture; warehouse shutters, historic cornices, home planters and market awnings break the repeated-block silhouette. Landmark chunks add a downtown mast, twin factory stacks, an old-quarter clock tower, a market gate canopy and a residential rooftop garden.
- Lazy chunk generation around the player; 5 x 5 active window (25 resident chunks maximum).
- Chunks outside the active window are evicted from CPU memory and their GPU buffers are released.
- Deterministic streets, dashed road markings, sidewalks, setback building masses, recessed window panels, selective balconies, restrained storefronts, rooftop equipment, cylindrical street lamps and rounded low-poly tree canopies. Tree envelopes are kept outside building footprints and carriageways.
- Visual pass: procedural zebra crossings at all avenue intersections, varied storefront signs and striped awnings, occasional rooftop water tanks, and a vertical sky/horizon fog gradient. Crosswalk paint is retained in the low-detail mesh.
- Low-detail chunk storage reserves capacity for the expanded street-marking set to avoid repeated vector growth during sector generation.
- Collision data is kept only for resident chunks.
- Separate high-detail and low-detail chunk meshes. Windows and small props are omitted in low LOD.
- GPU-side per-chunk VBO cache with distance-selected LOD; each sector keeps only its active high- or low-detail VBO, deleting the previous level on transitions to avoid duplicated geometry memory.
- Frustum-sphere and squared-distance culling before issuing draw calls. Building collision tests skip distant chunks and inspect only the current 3 x 3 chunk neighborhood, rather than scanning every resident building footprint on each movement axis.
- Six ambient traffic cars now circulate on separate avenue lanes, ease their speed, yield to pedestrians and the player ahead, and keep a safe gap from another vehicle. Eight ambient pedestrians use individual schedules and distinct home, workplace and shop destinations. Ground-floor rooms have accessible doors; a door-aware A* grid routes agents through streets and into enterable rooms instead of relying only on fixed patrol loops. Agents commute, work, shop, socialize, return home and shelter during heavy rain. They watch the player, yield to one another, and record successful building visits. Character silhouettes vary in height and build in addition to skin, hair, clothing and accessories. Procedural character proportions are tested separately from the shared base mesh. The protagonist and eight pedestrians use tapered head/skull, torso, arm and leg meshes with separately animated limbs, hands and shoes. A shared animation-clip pose driver provides idle, walk, run, sit, work, shop and sleep joint channels, which currently articulate procedural body segments rather than GPU-skinned authored meshes. The protagonist and pedestrians share close-up eyes, irises, pupils, eyebrows, nose, ears and mouth, with varied skin and hair tones. Rear hair volume and a shirt collar soften the head/neck silhouette. Dynamic character meshes share one VBO for the visible and shadow passes; the shadow shader discards transparent contact decals by alpha, avoiding a second copy of character geometry. Rounded parts are streamed through one dynamic VBO. The delivery car uses softened bodywork and cylindrical tyres alongside its windows, grille, bumpers, lamps and hubs. Curved geometry now uses distance-aware tessellation (8 x 12 ellipsoids near camera and 5 x 8 at distance; compact 6 x 10 foliage meshes) and softened boxes have four face subdivisions with a 7.5 cm maximum bevel, avoiding oversized rounded tower corners while keeping subtle vehicle bodywork radii. Character torsos are generated from a tapered profile with waist, chest and shoulder transitions; upper/lower arms and legs use rounded tapered limb profiles instead of ellipsoids; the protagonist and five pedestrians share detailed facial geometry, individualized skin/hair tones and more varied muted clothing colors. These remain procedural low-poly models rather than authored photorealistic assets; the shared pose controller is not yet a full weighted skinning rig. Low-cost contact-shadow decals are retained under moving characters and the parked car.
- The world now runs a deterministic 24-hour cycle (one in-game day in 45 real minutes) and a changing weather sequence: clear, cloudy, rain, storm and fog. Weather blends in over time, adds local rain streaks and shelter umbrellas, accumulates road wetness and thickens fog; storms create short lightning flashes. The GLES shader responds to time and weather with a moving sun direction, warm dawn/dusk color, night ambient light, glowing windows and street lamps, up to eight nearby warm point lights from street/interior lamps and vehicle headlamps, wind-driven tree canopy sway shared by the color and shadow passes, wet-road highlights and weather-softened shadows. Directional shadows use the 1536 x 1536 depth target and a five-sample PCF filter; they are faded out at night when the sun is below the horizon. The shadow target remains optional and falls back to PBR-lite lighting if a depth-only framebuffer is unavailable. The shadow pass reuses the dynamic character VBO and alpha-discards rain/contact decals instead of allocating duplicate shadow geometry. A cached bitmap HUD reports mission stage and distance; a compact live top-down minimap shows the road grid, player and mission objective. HUD/map geometry is preallocated to avoid per-frame growth. Shader compilation has a simpler fallback, EGL startup is logged, and failed GPU initialization keeps a visible diagnostic surface.
- Original synthesized audio feedback includes a rising pickup chime, a four-note delivery cue and short low-frequency footsteps.
- Camera follows the player. Android controls: large fixed-base virtual joystick in the lower-left with circular clamping and a small radial deadzone; pushing the stick close to its outer ring engages sprint, while smaller deflections walk. A separate green jump button is placed above the action buttons. Keyboard users can hold Shift to sprint, press Space to jump and press F to punch. The right side remains a separate camera-orbit region. Only one finger can control the camera at a time, and camera movement cannot steal the joystick finger. There is deliberately no pinch-to-zoom or on-screen zoom control; choose first- or third-person in settings.
- The simulation now advances in fixed 60 Hz steps, independent of display refresh, with a five-step catch-up ceiling after long stalls. The renderer interpolates the player, ambient residents, crowd pedestrians and moving traffic between simulation states; large position changes snap instead of visibly sliding across the world. Pause/resume clears stale accumulated time.
- The third-person camera now eases toward touch-orbit targets and shortens its arm before active building collision boxes, reducing wall clipping. The protagonist now has separate walk/run speeds, eased acceleration and braking, smoothed facing changes, turn anticipation through the chest and counter-swinging arms, independent elbow flexion, and a stride cycle tied to distance travelled, preventing foot cycling while nearly stationary. The player render path enables Nico's layered clothing details and blends walk/run poses continuously from the sprint threshold to full run speed. Walk/run gait now has alternating stance and swing phases: planted feet travel backward relative to the pelvis, swing feet lift with eased arcs, and foot placement blends between walk and run. Crowd gait cycles also follow distance travelled, and idle phases no longer keep legs walking in place. Traffic headway now uses stopping distance and relative speed to brake behind slower vehicles. Walk/run poses blend continuously near the speed threshold. Jumping uses vertical impulse, gravity, limited air control, a tucked airborne pose and a compressed landing recovery; the camera follows the vertical arc. Additional character detailing adds eye catchlights, a layered shirt collar and placket, buttons, belt hardware and pocket seams. The GLES shader adds restrained procedural skin, fabric and hair surface response (pore, weave and fibre variation). The character remains an original procedural mesh, not a photoreal scanned asset or weighted skeletal rig.

## Opening sequence and Nico's home
- A short opening cinematic introduces the neighborhood before the first delivery: a three-shot camera move, timed radio/caption beats, letterbox bars and a low procedural city/siren bed. Movement input can skip the sequence immediately.
- Nico is assigned a persistent home room from the streamed residential stock. The nearest home is kept as his address as chunks stream; a mailbox, number plaque and doormat mark the property in the world.
- The HUD reports live local temperature alongside the clock and weather.

## NPC awareness and simple relationships
- Each pedestrian tracks lightweight observations of the player, home, workplace, shops, weather, passing traffic, parked vehicles, nearby mission objects and other residents. Their current focus is exposed to the simulation and changes as they encounter these things.
- Familiarity with Nico grows slowly when he repeatedly stays nearby; residents also build small reciprocal social bonds when they meet during social hours. These values are intentionally simple and deterministic, not a full dialogue, memory-language or economic simulation.
- NPCs use their current focus to prioritize weather shelter, player awareness, social partners, room activities and nearby traffic.

## Expanded atmosphere and sound
- The 24-hour clock now drives a smoothed solar transition and sun azimuth. Weather fronts blend cloud cover, rain, fog, humidity, temperature, visibility, wind direction, gust strength and road wetness; rain streaks lean with the wind.
- Storm lightning has a delayed thunder envelope. The GLES renderer uses wind-driven ripple distortion in wet-surface sky reflections, sunlight/cloud color grading and local night lights; vehicle headlamps also illuminate nearby geometry after dusk.
- Android synthesizes a short opening atmosphere, a procedural neighborhood/wind/rain bed and delayed thunder, in addition to footsteps and mission cues. No external audio files are required.

## Chapter 01 — La última ruta

The first playable chapter now contains five connected objectives rather than ending immediately after the doorstep delivery:

1. **La última ruta:** Nico is two months behind on rent. An anonymous contact sends him to a blue car at (96, -6). He takes a sealed parcel and is warned not to open it.
2. **El paso viejo:** the green-lit shutter at (176, -59) accepts the parcel. The radio exchange reveals that the delivery was bait. After the signal disappears, Mara asks Nico to meet her in the old quarter at (-256, -96). Mara appears as a named, individually dressed story character.
3. **La caja negra:** Mara explains that the package was used to identify them. Nico is sent east to an industrial warehouse at (288, -192) to retrieve a black evidence case. The case is represented in the world while this objective is active, with a dedicated warehouse guard visible on approach; once recovered it remains strapped to Nico's back during the safehouse objective.
4. **El refugio:** the radio warns that the district is being closed. Nico crosses into the southern residential area and reaches the safehouse at (128, 256). The evidence case remains visible on his back, but Mara reveals there is one more stop.
5. **Señal en el mercado:** Nico crosses the city to the northern commercial strip and recovers a radio transmitter at (32, -320). The device appears in the market square, then remains on Nico's shoulder after pickup. The chapter ends only after this last objective.

The HUD now names each active objective, shows distance and keeps the next action visible. The parcel remains at the original green shutter after delivery instead of disappearing when the later objectives begin. Objectives are proximity-triggered, and routes are placed on the connected street grid.

## City variation and characters

The city still streams a maximum 5 x 5 chunk window, but chunks now belong to six broad, coordinate-stable districts. Downtown buildings are taller; industrial blocks are wider and lower with loading doors and roof exhausts; the old quarter uses warmer low-rise facades and cornices; residential buildings gain planters; the market uses striped awnings; and the outer belt retains a mixed palette. Lot positions are deterministically offset so adjacent blocks do not form the same four-building silhouette; selected parcels are not buildings at all, becoming residential courtyards with fountains and planting, industrial loading yards with freight containers, or open market stalls. These spaces keep street lighting and walkable routes instead of repeating the same four-lot building pattern. The ambient pedestrians retain distinct faces, skin/hair tones, variable height/build, outfits and accessories; one checks a phone while moving, pedestrians yield sidewalk space to one another, and simple daily schedules react to the clock and rain. Selected ground floors are fully traversable rooms with perimeter wall collision and a clear doorway. Room use determines furniture: homes include beds and living areas, workplaces include desks and storage, and shops include counters and display shelving. The same room descriptors are used by player collision checks and pedestrian navigation. Mara is a separate mission character with long hair, a burgundy coat, scarf and earpiece. A warehouse guard named Tavo appears near the evidence objective.

## Build and tests
```bash
cmake -S engine -B build-engine -DCMAKE_BUILD_TYPE=Release
cmake --build build-engine --parallel
ctest --test-dir build-engine --output-on-failure
```

## Low-end stress profile
`global_engine_stress` simulates prolonged traversal, chunk creation/eviction and a synthetic crowd workload. It reports CPU frame-time percentiles on the machine running the test and checks the resident chunk cap. It is a repeatable CPU-side stress test, not a GPU/thermal benchmark and not a substitute for profiling on a physical low-end Android device.

## Current limits
The world grid is finite and generated on demand. The renderer remains an original procedural geometry pipeline with lightweight PBR-lite materials and generated surface variation. It does not yet have authored texture atlases, normal/roughness maps, photorealistic character assets or weighted GPU skinning. NPC A* routing is door-aware inside the currently streamed 5 x 5 neighborhood; its obstacle lookup uses compact flat cell ranges to reduce per-route allocation overhead, and malformed coordinates are rejected before grid conversion. It is not yet a persistent, city-wide transit/navigation service. Daily routines are deterministic schedules, and relationships are small proximity-based counters rather than a full needs/economy/dialogue simulation. Wet-road response uses specular and sky-environment approximation, not screen-space reflections. Nearby point lights currently do not each own a shadow map; directional sun shadows remain the main real-time shadow system. The five-objective chapter is still the only complete story chapter; the opening cinematic is a short camera/caption/audio sequence rather than a long authored movie. Directional real-time shadows are optional and fall back safely if the GLES depth framebuffer is unavailable. Traffic remains a compact scripted lane simulation with improved relative-speed braking rather than full vehicle physics, and mission logic is a compact five-objective chapter state machine rather than a general scripting framework. There is no skeletal rig. Android requires OpenGL ES 3.0. Emulator smoke tests use Google SwiftShader; the Adreno 610 still needs physical-device performance, thermal and touch-feel testing. The host low-end stress profile estimates active scene VBOs plus a 9 MiB D24 shadow target; the exact result is printed by the CI stress run and remains a conservative estimate; this is a conservative geometry estimate, not a measured Adreno allocation.


## Walkable interiors and resident routines
- Furnished ground floors now have a perimeter collision layout instead of a solid building footprint. Their front opening is a real doorway, with side/rear walls still blocking movement; the player can enter and leave without disabling collision for the whole building.
- Procedural room use is divided into homes, shops and workplaces. Homes receive beds and seating, workplaces receive desks, screens and storage, while shops retain counters and shelving. Interior floor, ceiling soffit and warm fixture make the space read as an enclosed room.
- Eight ambient pedestrians have distinct appearance palettes and local home/work/shop assignments. A street-side waypoint route takes them to the frontage, through the doorway and to an interior activity point; on schedule changes they leave the current room and travel to the next destination.
- Daily routines now include work, shopping/social time and returning home. Rain-shelter behavior still overrides the schedule for selected agents.
- NPCs use a lightweight procedural bone-chain animation (upper/lower arms and legs, elbows/knees, wrists/ankles) rather than a true imported skeletal rig. The room navigation is waypoint-based on the sidewalk grid, not a general-purpose navmesh or city-wide A* solver.
- Local point lights remain unshadowed beyond the existing sun shadow map; screen-space reflections and reflection probes are not yet implemented; wet-road reflections are wind-rippled sky-color approximations. Those remain separate renderer milestones, not effects that this pass claims to have completed.
- Pedestrian facial detail uses a two-tier visual LOD: the closest agent keeps full close-up eye/ear detail, while the other seven retain compact low-poly facial features. The skeletal pose and body silhouette remain active on all eight.


## City-life and mobile-performance pass
- Pedestrians have individual curiosity, sociability, patience and caution profiles. These traits affect attention range, social distance, walking speed, player affinity and greetings.
- The first nearby resident interaction is a two-turn exchange between an NPC and Nico. Android uses system TextToSpeech in Spanish (`es-MX` with Spanish fallback); availability and voice quality depend on installed speech data. Captions also appear in the HUD.
- Character poses include a dedicated talking gesture. Current characters remain procedural articulated segments rather than weighted skeletal meshes.
- The in-game day lasts 45 real minutes and weather fronts persist for several minutes; this is a gameplay timescale, not real-time 24-hour simulation.
- Crosswalks align to the road grid, with deterministic manhole covers and asphalt repairs adding local variation.
- GLES selects a GPU profile from renderer identity and texture limits. Older mobile GPUs use a 768px shadow map, shorter view/shadow ranges, tighter high-detail distance and fewer local lights; stronger hardware retains 1536px shadows.
- Initial dynamic-geometry reserve is reduced to avoid holding several extra MiB when idle. Existing chunk LOD and frustum culling remain enabled.

- The streamed city bounds grow from 4,096 × 4,096 to 6,144 × 6,144 world units (96 × 96 chunks). The active 5 × 5 chunk window stays unchanged, so the larger world does not multiply resident chunk memory.


## Acciones directas, variedad de residentes e interiores

El boton de accion tactil permite iniciar conversaciones con vecinos, entrar por puertas y activar acciones dentro de viviendas, comercios y oficinas. Nico cambia a animaciones de descanso, trabajo, compras o sueño; los residentes mantienen horarios ligeramente distintos y registran si estan usando una cama, mostrador o escritorio. Las conversaciones siguen usando TTS del dispositivo Android y los dialogos existentes, ligados a la historia y misiones.

Se eleva la proporcion de edificios con planta baja amueblada y accesible a cerca del 75%. Las marcas de los cruces peatonales se bajan para quedar mas cerca del nivel del asfalto. El ciclo de dia y noche se conserva en unos 45 minutos reales por jornada; el renderer ya selecciona sombras de 768/1024/1536 px, distancias de dibujo y luces locales segun el hardware.

Limitaciones: el dialogo sigue siendo corto y guionizado, no una conversacion libre; las voces dependen del motor TTS y los paquetes instalados en Android. Los objetos se representan con animaciones y props ligeros, no con fisica completa. La ciudad mantiene ocho residentes cercanos con memoria, horarios, interiores y relaciones, mas 24 peatones de fondo que recorren aceras en ciclos ligeros. La multitud de fondo no hace pathfinding ni usa una matriz de relaciones, y se reposiciona al cambiar el sector activo.

- Street greetings stay out of the way of play: entering an interior or starting a furniture action closes the active exchange and clears its HUD caption.


## Sandbox urbano: variedad, vehículos y búsqueda policial
- La generación por lotes es determinista y ahora mezcla manzanas genéricas con parques de bolsillo, estacionamientos marcados con vehículos decorativos, obras con andamios/grúa, calles de casas adosadas y talleres/garajes. Las fachadas también varían en anchura, profundidad, altura por plantas y equipo de azotea (tinacos, HVAC, paneles solares y antenas). No se crean todos los tipos en todos los barrios: la mezcla depende del distrito y de la semilla espacial.
- El coche azul de la misión se puede abordar con el botón de acción. Una vez dentro, el joystick izquierdo controla dirección y aceleración: arriba acelera, abajo frena y permite reversa, izquierda/derecha gira. El mismo botón permite salir.
- Los coches de tráfico también se pueden robar con el botón de acción cuando están cerca. Robar uno activa un nivel de búsqueda (hasta 3); la primera respuesta es una patrulla con luces, sirena y persecución básica, que puede perder interés tras mantener suficiente distancia.
- El manejo es arcade/procedural. La persecución escala su velocidad y capacidad de giro con el nivel de búsqueda; una patrulla puede interceptar a Nico a pie y detenerlo si logra mantener contacto. No es todavía una simulación policial completa.
- El primer combate es cuerpo a cuerpo y no letal: un botón separado permite lanzar un golpe corto; si alcanza a un peatón, este huye y el nivel de búsqueda sube. No hay armas de fuego, daño letal, inventario ni animaciones de combate completas todavía.
- La interfaz táctil adapta el tamaño y la posición de los botones al tamaño de pantalla; acción e impacto ya tienen zonas independientes. El joystick mantiene zona muerta y movimiento limitado.
- La escena mantiene geometría procedural low-poly, LOD por distancia, oclusión por frustum, VBO dinámicos reutilizados y un máximo de 25 chunks residentes; los cambios visuales agregan destellos y distintivos de patrulla de coste bajo.
- La ventana de streaming se conserva en 25 chunks; la ciudad no mantiene todo el mapa cargado en memoria.


## Adaptive frame pacing, reconstruction and NPC LOD

The native runtime measures each presented frame from the start of the game update through eglSwapBuffers. It exposes a smoothed FPS estimate in the HUD and feeds frame time into a hysteretic quality controller. This is an end-to-end frame-pacing measurement, not a GPU timer-query measurement.

- Startup warm-up: the first 60 frames are ignored for adaptation.
- The controller uses a time-based exponential average and a 60 Hz-compatible hysteresis band: it steps down after sustained averages above 19.2 ms and recovers after sustained averages below 16.9 ms. Cooldowns and a 9-second recovery hold avoid oscillation.
- Seven resolution tiers now step down gradually: 100%, 96%, 92%, 88%, 84%, 80% and 76%. A single tier is only a 4% change, rather than a sudden 10-20% drop.
- The scene is rendered into an OpenGL ES 3 framebuffer. When available, a lightweight 5-tap edge-preserving sharpening pass reconstructs the full-size image; a native-resolution HUD and touch layer are drawn afterward. Drivers that reject the optional shader retain the ordinary linear framebuffer blit.
- Render distance, high-detail distance, shadow coverage and local-light count are reduced progressively. Directional shadows remain enabled across the tiers, with a shrinking coverage radius rather than being switched off abruptly.
- Ambient pedestrians keep full articulated geometry near the camera, use a compact moving silhouette at distance, omit small accessories/shadows when far away, and are culled beyond the local visibility range. Their simulation schedules and navigation continue independently of visual LOD.

The controller targets stable 60 Hz presentation. Real FPS, thermals and GPU behavior still need measurements on physical Android devices; an emulator smoke test validates startup/rendering paths but is not a device performance benchmark.


## Population, traffic and street-detail pass

- Eight named residents retain their schedules, interiors, memory and relationships. A separate 24-person sidewalk crowd fills the active neighborhood; those walkers use deterministic loop routes and shared animation poses rather than allocating A* routes or relationship graphs.
- Traffic yields to the player, the eight residents and background pedestrians. Its stopping distance follows current speed and braking capability rather than a fixed linear estimate.
- Pedestrian animation includes subtle head turns in addition to limb motion, giving idle, walking, working, shopping, talking and resting poses more life.
- Selected chunks include bus shelters with glazing, benches, route markers and planters, supplementing existing crosswalks, lamp posts, trees, parks, parking lots and building variants.
- The fragment shader evaluates wall, asphalt and foliage noise only for those material classes. Ambient fill also uses a softer sky/ground hemisphere blend.

The 24 background pedestrians are moving simulated entities, not static billboards. This is a local crowd budget, not a claim that all 32 pedestrians remain fully simulated throughout the entire 6,144 × 6,144 world.
