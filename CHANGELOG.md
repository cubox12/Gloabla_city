## Adaptive performance pass

- Measures presented frame time around game update, GLES rendering and eglSwapBuffers; shows smoothed FPS and render resolution scale in the HUD.
- Adds a 4-tier dynamic-resolution path (100/90/80/70%) using an OpenGL ES 3 offscreen framebuffer and linear upscale; UI remains at native display resolution.
- Uses sustained slow/fast windows and cooldowns to avoid quality oscillation from isolated frame spikes.
- Automatically reduces view/detail distances and local lights, then disables directional shadows at lower tiers; falls back safely if the scene framebuffer is unsupported.
- Adds deterministic core tests for spike rejection, downshift, recovery and resolution tiers.

# Changelog

## GLOBAL CITY-BETA 0.1 — motor nativo experimental

- Introduce un motor C++17 independiente, separado de la implementación anterior en Godot.
- Añade un mundo procedural de 16 edificios, geometría de ciudad, jugador y colisión AABB.
- Añade pruebas automatizadas del núcleo con CMake y CTest.
- La migración conserva temporalmente los archivos de GLOBAL CITY 0.6 como referencia.
- El núcleo se valida en Linux; la compilación Android y las pruebas en el dispositivo quedan como hitos separados.

## 0.6 — Primera ciudad construida
- Sustituye las parcelas vacías por 16 edificios low-poly con alturas y fachadas variadas.
- Añade ventanas, entradas y colisiones para impedir que el jugador atraviese los edificios.
- Añade árboles estilizados, farolas y bancas con geometría agrupada por material.
- Conserva controles móviles, peatones, calles y texturas de la versión anterior.
- Perfil gráfico Godot Compatibility para Android; falta medir rendimiento en dispositivo real.

## 0.5 — movilidad, peatones y materiales
- El personaje usa CharacterBody3D, colisión cápsula, aceleración y movimiento relativo a la cámara.
- Añadidos controles táctiles y teclado WASD/flechas.
- La cámara sigue al personaje conservando giro y zoom.
- Añadidos cinco peatones low-poly con recorridos circulares ligeros.
- Añadida colisión física del suelo y texturas procedurales.
- Sin mediciones FPS reales; pendiente probar en Android físico.

## Native city expansion

- Added six coordinate-stable city districts with distinct building heights, palettes, paving, lot placement and ground-floor details.
- Added the connected story objectives "El paso viejo", "La caja negra" and "El refugio" after the initial parcel delivery.
- Added Mara as a dedicated story character, a recoverable evidence case, safehouse entrance dressing and persistent parcel placement.
- Updated the HUD to show all chapter stages and optimized collision checks to skip distant chunks.
- Expanded core tests to traverse the district-to-district mission route.

## Chapter and city variation pass

- Extended the chapter to five connected objectives, ending with a transmitter recovery in the northern market.
- Added Mara's custom outfit/hair, Tavo at the warehouse, a carried evidence case and a persistent shoulder radio.
- Added skyline landmarks and deterministic non-building parcels: residential courtyards, industrial loading yards and market stalls.
- Preserved the streamed 5 x 5 chunk window and added route tests across the new districts.

## Market finale and non-repeating block layouts

- Adds the fifth objective "Señal en el mercado", with a visible transmitter pickup and carried-radio state.
- Replaces selected residential, industrial and market building lots with courtyards, freight yards and stalls.
- Adds deterministic tests for the open lots, district landmarks and the five-objective route.

## Day/night, weather and living streets

- Adds a 24-hour in-game clock and deterministic transitions between clear, cloudy, rain, storm and fog.
- Drives the sun direction, dawn/dusk color, night ambient light, emissive windows/street lamps, fog and wet-road highlights from world environment state.
- Keeps 1536px directional PCF shadows for daylight, softens them in adverse weather and fades them below the horizon; storm lightning briefly raises ambient and sky illumination.
- Adds rain streaks, accumulated wetness and umbrellas for pedestrians seeking shelter.
- Gives the five ambient pedestrians role-based routines that change between commuting, working, socializing, resting and sheltering.
- Varies character height/build, and replaces selected shop fronts with framed open rooms containing counters, shelves, stools, side/rear walls and warm interior lamps (still not enterable).
- Extends automated tests for time, weather, lightning, umbrellas, NPC schedules, character proportions and storefront displays.

## Night lighting and furnished shop rooms

- Selects up to eight nearby street/shop lamps and adds warm distance-attenuated point lighting at dusk and night.
- Replaces selected shop-front facades with framed open-front rooms; interiors sit inside the building shell and remain blocked to traversal.


## Interior life, street navigation and character poses

- Makes selected ground-floor homes, shops and workplaces traversable through clear door openings, with collision walls and differentiated interior furniture.
- Expands the local ambient crowd to eight pedestrians with distinct destinations and daily schedules for commuting, working, shopping, socializing, sheltering and returning home.
- Adds door-aware grid A* route solving for pedestrian trips through the active streamed neighborhood, keeping closed buildings blocked and enterable rooms connected only through their entrances.
- Adds a shared animation-clip pose driver for idle, walk, run, sit, work, shop and sleep; current low-poly body segments consume its joint channels without claiming full weighted skinning.
- Reduces tapered character mesh tessellation to control mobile vertex and VBO memory growth.
- Tests portal-only navigation, closed-door blocking, animation pose channels, interior traversal and NPC building visits.
- Documents current limits: no city-wide persistent path service, authored texture atlases, screen-space reflections, per-point-light shadow maps or fully skinned character assets yet.


## Neighborhood life, opening cinematic and dynamic atmosphere

- Assigns Nico a persistent starter home and marks its entrance with a mailbox, house number and doormat.
- Adds an opening three-shot camera sequence with captions, letterbox bars, a synthesized neighborhood/siren bed and movement-to-skip control.
- Gives pedestrians lightweight focus/memory slots for the player, home, workplace, shops, weather, traffic and other residents; repeated proximity builds familiarity and social encounters create simple reciprocal bonds.
- Improves the 24-hour solar transition and adds sun azimuth, temperature, humidity, visibility, wind direction/speed, gusting rain and delayed thunder state.
- Tilts rain streaks with wind, adds temperature/weather to the HUD and wind-ripple distortion to wet-road sky reflections.
- Adds procedural wind/rain/city ambience, opening atmosphere and thunder audio; local nighttime lights now also consider dynamic vehicle headlamps.
- Extends native tests for home assignment, cinematic locking/skipping, climate awareness and simple NPC/player familiarity.
- Keeps clear limitations: no advanced dialogue or economic simulation, no authored audio recordings, no screen-space reflections and no per-light shadow maps.
