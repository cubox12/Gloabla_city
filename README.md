# GLOBAL CITY-BETA 0.1 — motor nativo GLOBAL ENGINE

GLOBAL CITY 0.6 se conserva como prototipo de referencia. La nueva línea de desarrollo es **GLOBAL CITY-BETA 0.1 / GLOBAL ENGINE**, un motor propio en C++17 que se desarrolla por separado y no carga el runtime de Godot.

El motor nativo ya incluye un mundo de 6144 × 6144 (96 × 96 sectores de 64 unidades) con streaming por sectores, seis distritos, patios y plazas, hitos urbanos, tráfico ligero y una historia jugable de cinco objetivos. También incorpora un ciclo de 24 horas, clima cambiante (nublado, lluvia, tormenta y niebla), iluminación y sombras ligadas al sol, farolas que proyectan luz cálida local de noche, superficies húmedas, relámpagos, ocho peatones con rutinas diarias, rutas A* por calles y puertas, interiores transitables, memoria sencilla de lugares/objetos y vínculos sociales básicos. Nico tiene una vivienda asignada y el juego comienza con una breve cinemática, cámara, subtítulos y audio procedural. El ciclo solar y los frentes meteorológicos controlan temperatura, humedad, viento, lluvia, niebla, truenos, reflejos de pavimento mojado, luces locales y faros nocturnos.

## Validar el núcleo nativo

```bash
cmake -S engine -B build-engine -DCMAKE_BUILD_TYPE=Release
cmake --build build-engine --parallel
ctest --test-dir build-engine --output-on-failure
```

El núcleo y las pruebas de estrés se validan en GitHub Actions. La compilación Android genera APK debug para arm64 y x86_64; los resultados de lanzamiento y captura en emulador se reportan por separado. Las mediciones de estrés del host no sustituyen pruebas físicas en teléfonos.

La migración es gradual: el proyecto anterior permanece intacto como referencia hasta que el motor nuevo reproduzca las funciones del juego. No se versionan APKs, bibliotecas compiladas ni cachés. Los APK de prueba se publican como artefactos temporales de GitHub Actions.

Detalles técnicos, controles, límites gráficos, rutinas NPC y estructura de la historia: [engine/README.md](engine/README.md).
