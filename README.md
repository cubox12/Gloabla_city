# GLOBAL CITY-BETA 0.1 — motor nativo GLOBAL ENGINE

GLOBAL CITY 0.6 se conserva como prototipo de referencia. La nueva línea de desarrollo es **GLOBAL CITY-BETA 0.1 / GLOBAL ENGINE**, un motor propio en C++17 que se desarrolla por separado y no carga el runtime de Godot.

El motor nativo ya incluye un mundo de 4096 × 4096 con streaming por sectores, seis distritos con arquitectura y alturas distintas, patios y plazas que sustituyen algunas manzanas, hitos urbanos reconocibles, tráfico ligero, peatones con variaciones y una historia jugable de cinco objetivos: reparto, encuentro con Mara, recuperación de la caja negra, llegada al refugio y búsqueda del transmisor en el mercado.

## Validar el núcleo nativo

```bash
cmake -S engine -B build-engine -DCMAKE_BUILD_TYPE=Release
cmake --build build-engine --parallel
ctest --test-dir build-engine --output-on-failure
```

El núcleo y las pruebas de estrés se validan en GitHub Actions. La compilación Android genera APK debug para arm64 y x86_64; los resultados de lanzamiento y captura en emulador se reportan por separado. Las mediciones de estrés del host no sustituyen pruebas físicas en teléfonos.

La migración es gradual: el proyecto anterior permanece intacto como referencia hasta que el motor nuevo reproduzca las funciones del juego. No se versionan APKs, bibliotecas compiladas ni cachés. Los APK de prueba se publican como artefactos temporales de GitHub Actions.

Detalles técnicos, controles, límites gráficos y estructura de la historia: [engine/README.md](engine/README.md).
