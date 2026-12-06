# VideoAudioAligner

Herramienta en **C++20** multiplataforma (Windows / Visual Studio 2022, macOS y Linux) que decodifica el audio PCM de videos musicales mediante las librerías nativas de **FFmpeg** (`libavformat`, `libavcodec`, `libswresample`, `libavutil`), detecta el **inicio exacto del audio real** con precisión de milisegundos y calcula el **offset exacto de sincronización** para colocar cada toma secundaria en tu editor de video (Premiere Pro, DaVinci Resolve, Final Cut Pro, CapCut, etc.).



## Estructura del repositorio

```text
VideoAudioAligner/
├── CMakeLists.txt                   # Proyecto C++20 multiplataforma + copia automática de DLLs en Windows
├── CMakePresets.json                # Presets listos para Visual Studio 2022, Ninja, vcpkg, macOS y Linux
├── vcpkg.json                       # Manifiesto opcional si prefieres vcpkg integrado en Visual Studio
├── cmake/
│   └── FindFFmpeg.cmake             # Búsqueda automática de FFmpeg (local, FFMPEG_ROOT, vcpkg, Homebrew, pkg-config)
├── scripts/
│   └── setup_ffmpeg_windows.ps1     # Script de 1 paso para descargar el SDK de FFmpeg x64 en Windows
├── src/
│   ├── main.cpp                     # CLI, validación de carpetas, menú OpenShot y exportación
│   ├── types.hpp                    # Estructuras de configuración, análisis y reporte
│   ├── time_format.hpp              # Conversión dBFS <-> lineal y formato MM:SS.mmm
│   ├── audio_onset_detector.hpp/cpp # Detector streaming (filtro DC + RMS + confirmación + backtrack exacto)
│   ├── ffmpeg_audio_analyzer.hpp/cpp# Decodificador RAII con libavformat/libavcodec/libswresample
│   ├── sync_calculator.hpp/cpp      # Cálculo de offset de timeline, recorte inicial y frames
│   ├── report_writer.hpp/cpp        # Exportador a sync_report.json y sync_report.csv
│   ├── json_value.hpp/cpp           # Parser/escritor JSON ordenado sin pérdida para archivos .osp
│   └── openshot_project.hpp/cpp     # Escaneo, validación y sincronización segura de proyectos OpenShot (.osp)
├── tests/
│   └── unit_tests.cpp               # Pruebas unitarias (CTest) del detector y cálculo de offsets
├── inputsvideos/
│   ├── primary/                     # Coloca aquí el video de referencia principal
│   └── secondary/                   # Coloca aquí uno o más videos secundarios
└── FilesOutput/                     # Salida por defecto: sync_report.json y sync_report.csv
```

---

## Arquitectura y lógica de detección

1. **Decodificación nativa con FFmpeg (`FFmpegAudioAnalyzer`):**
   - Abre cualquier contenedor/codec soportado por FFmpeg (`.mp4`, `.mov`, `.mkv`, `.avi`, `.mts`, `.mxf`, `.wav`, `.mp3`, etc.).
   - Convierte el audio a **PCM Mono Float32 (`[-1.0, +1.0]`)** preservando la frecuencia de muestreo nativa (`44.1 kHz` / `48 kHz`) mediante `libswresample`, evitando latencia de remuestreo FIR.
   - Normaliza los timestamps (`best_effort_timestamp`) respecto al origen real del clip (`00:00.000` en el editor), descartando muestras negativas de *priming* AAC y normalizando contenedores con `start_time` no nulo (ej. MPEG-TS).
   - Procesa en **streaming** y se detiene justo después de confirmar el inicio del audio (y medir 250 ms post-inicio), analizando incluso videos largos en fracciones de segundo.

2. **Detección de inicio exacto (`AudioOnsetDetector`):**
   - **Filtro pasa-altos DC (~10 Hz):** elimina *DC offset* y vibraciones sub-audibles sin desplazar el ataque.
   - **Ventana RMS deslizante** (`--window-ms`, por defecto `10 ms`, paso `--hop-ms` de `1 ms`).
   - **Ventana de confirmación continua** (`--confirm-ms`, por defecto `40 ms`): la energía RMS debe mantenerse por encima del umbral durante toda la ventana para confirmar que arrancó la música y descartar clics aislados, golpes de micrófono o estática breve.
   - **Refinamiento al sample exacto (*backtracking*):** una vez confirmado el inicio, retrocede dentro de la ventana de ataque para localizar la primera muestra real que cruza el umbral, logrando precisión sub-milisegundo.

3. **Cálculo de sincronización y convención de signo (`sync_calculator`):**
   Asumiendo que colocas el video **`primary` en `00:00.000`** de la línea de tiempo:

   $$\text{timeline\_offset\_ms} = T_{\text{primary\_ms}} - T_{\text{secondary\_ms}}$$

   - **Offset negativo (`-`):** el video secundario tiene **más silencio inicial** que el primario.
     - *Ejemplo:* `primary` inicia en `12.450 s` y `secondary` en `15.100 s` → `offset = -2.650 s` (`-2650.000 ms`).
     - **En tu editor:** recorta los primeros **`00:02.650`** del inicio del clip secundario (*In-point* = `00:02.650`) y colócalo en **`00:00.000`** (o desplaza el clip completo `-2.650 s` respecto a `primary`).
   - **Offset positivo (`+`):** el video secundario tiene **menos silencio inicial** que el primario.
     - *Ejemplo:* `primary` inicia en `15.100 s` y `secondary` en `12.450 s` → `offset = +2.650 s` (`+2650.000 ms`).
     - **En tu editor:** coloca el inicio del clip secundario en **`00:02.650`** de la línea de tiempo (sin recorte).



## Compilación y ejecución en Visual Studio 2022 (Windows)

### Paso 1: Obtener e instalar FFmpeg (SDK con headers, `.lib` y `.dll`)

Ejecuta una sola vez desde PowerShell en la raíz del repositorio:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup_ffmpeg_windows.ps1
```

Esto descarga automáticamente el paquete oficial de desarrollo compartido de FFmpeg para Windows x64 (`include/`, `lib/*.lib`, `bin/*.dll`) en `third_party/ffmpeg/` (ignorado por Git).

> **Alternativa manual:** si ya tienes FFmpeg instalado en otra ruta (ej. `C:\ffmpeg` con carpetas `include`, `lib`, `bin`), puedes definir la variable de entorno `FFMPEG_ROOT=C:\ffmpeg` o pasar `-DFFMPEG_ROOT=C:/ffmpeg` a CMake.  
> **Alternativa vcpkg:** también se incluye `vcpkg.json` y el preset `windows-vcpkg` si prefieres compilar FFmpeg con el vcpkg integrado en Visual Studio.

### Paso 2A: Abrir y compilar directamente en Visual Studio 2022 (Modo Carpeta / CMake — Recomendado)

1. Abre **Visual Studio 2022**.
2. Ve a **Archivo → Abrir → Carpeta...** y selecciona la carpeta `VideoAudioAligner`.
3. Visual Studio detectará automáticamente `CMakeLists.txt` y `CMakePresets.json`.
4. En la barra superior, selecciona el preset **`Windows x64 (Visual Studio 2022 / Ninja - Release)`** (o `Debug`).
5. Espera a que CMake configure (verás `-- Found FFmpeg: .../third_party/ffmpeg/include`).
6. Selecciona **`VideoAudioAligner.exe`** como elemento de inicio y presiona **F5** (o **Ctrl+F5**).
   - CMake copia automáticamente las DLLs de FFmpeg (`avformat-*.dll`, `avcodec-*.dll`, `swresample-*.dll`, `avutil-*.dll`) junto al `.exe`.
   - El directorio de trabajo del depurador ya está configurado en la raíz del repositorio (`VS_DEBUGGER_WORKING_DIRECTORY`).

Paso 2B: Generar solución clásica `.sln` para Visual Studio 2022

Desde una terminal PowerShell o *Developer PowerShell for VS 2022*:

```powershell
cmake --preset windows-vs2022-sln
cmake --build --preset windows-vs2022-sln
```

Luego puedes abrir `build\windows-vs2022-sln\VideoAudioAligner.sln` en Visual Studio 2022 (o ejecutar el binario directamente en `build\windows-vs2022-sln\Release\VideoAudioAligner.exe`).


Compilación en macOS y Linux

### macOS (Apple Silicon / Intel)

```bash
brew install ffmpeg cmake
cmake --preset macos-release
cmake --build --preset macos-release
./build/macos-release/VideoAudioAligner
```

### Linux (Ubuntu / Debian)

```bash
sudo apt update && sudo apt install -y build-essential cmake pkg-config \
  libavformat-dev libavcodec-dev libswresample-dev libavutil-dev
cmake --preset linux-release
cmake --build --preset linux-release
./build/linux-release/VideoAudioAligner
```

---

## Uso y ajuste del `Threshold`

1. Coloca tu video de referencia principal en `inputsvideos/primary/`.
2. Coloca uno o más videos secundarios en `inputsvideos/secondary/`.
3. Ejecuta el programa:

```powershell
.\build\windows-vs2022-sln\Release\VideoAudioAligner.exe
```

4. Revisa el resumen en consola y los reportes exportados en `FilesOutput/sync_report.json` y `FilesOutput/sync_report.csv`.

### Parámetros CLI disponibles

| Flag | Default | Descripción |
| --- | --- | --- |
| `--threshold-db <dBFS>` | `-35.0` | Umbral de energía en dBFS (ej. `-45` más sensible, `-25` más estricto). |
| `--threshold-linear <v>` | *(derivado)* | Umbral en amplitud lineal `(0.0, 1.0]`, alternativa a `--threshold-db`. |
| `--confirm-ms <ms>` | `40.0` | Duración mínima continua sobre el umbral para confirmar música y rechazar clics. |
| `--window-ms <ms>` | `10.0` | Ventana de cálculo RMS en ms. |
| `--hop-ms <ms>` | `1.0` | Paso de evaluación RMS en ms. |
| `--input-dir <ruta>` | `inputsvideos` | Carpeta base que contiene `primary/` y `secondary/`. |
| `--output-dir <ruta>` | `FilesOutput` | Carpeta donde se guardan `sync_report.json` y `sync_report.csv`. |
| `--format <both\|json\|csv>` | `both` | Formatos de reporte a exportar. |
| `--no-dc-filter` | *(activo)* | Desactiva el filtro pasa-altos DC (~10 Hz). |
| `--no-backtrack` | *(activo)* | Usa el instante de la ventana RMS sin retroceder al sample exacto. |
| `--full-scan` | *(desactivado)* | Escanea el archivo completo en lugar de detenerse tras confirmar el inicio. |
| `--verbose` | *(desactivado)* | Muestra advertencias internas de FFmpeg. |
| `--openshot-dir <ruta>` | `C:\Users\YEYIAN\OpenshotP` | Carpeta donde busca proyectos OpenShot (`.osp`). |
| `--osp-file <ruta>` | *(interactivo)* | Sincroniza directamente un `.osp` específico sin mostrar el menú interactivo. |
| `--no-openshot` | *(activo)* | Omite la integración con OpenShot y solo genera consola + JSON/CSV. |
| `--snap-to-fps` | *(desactivado)* | Ajusta `position`/`start` al grid exacto de FPS del `.osp` en lugar de milésimas (`0.001 s`). |
| `--only-existing-clips` | *(desactivado)* | Solo mueve clips que ya estén en el timeline (no agrega archivos que solo estén en `files`). |
| `--no-backup` | *(crea `.bak`)* | Omite la creación del respaldo `<proyecto>.osp.bak` antes de sobrescribir. |

---

## Integración automática con OpenShot (`.osp`)

Después de calcular los offsets y exportar `sync_report.json` y `sync_report.csv`, el programa busca automáticamente todos los proyectos `.osp` dentro de `C:\Users\YEYIAN\OpenshotP` (configurable con `--openshot-dir`):

1. **Selección interactiva:** muestra la lista numerada de archivos `.osp` encontrados para que elijas cuál validar y modificar (o `0` para salir sin cambios).
2. **Validación estricta:** verifica que el `.osp` sea JSON válido de OpenShot (`files`, `clips`, `fps`) y que contenga videos cuyas rutas apunten a `inputsvideos/` con sus metadatos válidos (`path`, `pixel_format`, `pixel_ratio`). Si no coincide ningún video de `inputsvideos/`, marca el proyecto como **INVÁLIDO** y no lo modifica.
3. **Protección de otros assets (PNG, JPG, WEBP, videos externos):** cualquier archivo o clip del proyecto cuya ruta **no** provenga de `inputsvideos/` se conserva **100% intacto** (no se mueve, recorta ni elimina).
4. **Sincronización con precisión de milésima de segundo (`0.001 s`):**
   - **Clips ya colocados en el timeline (`clips`):** actualiza únicamente su `position` (y `start` si el offset es negativo para recortar el silencio inicial), conservando sus pistas, efectos, escala, rotación y keyframes.
   - **Videos importados en `files` pero aún no arrastrados al timeline:** los agrega automáticamente en pistas libres (creando pistas nuevas si hacen falta) ya ubicados en su posición exacta sincronizada.
   - Si deseas ajustar al grid exacto de cuadros por segundo del proyecto OpenShot, pasa `--snap-to-fps`.
5. **Respaldo automático:** antes de escribir cambios, guarda una copia de seguridad `<nombre>.osp.bak` junto al archivo original.

### Guía rápida para ajustar el `Threshold`

En cada ejecución, la herramienta imprime el diagnóstico del piso de ruido de cada clip:

```text
Piso de ruido   : RMS -58.5 dBFS (pico inicial -54.8 dBFS) | Post-inicio RMS: -8.9 dBFS
```

- **Regla práctica:** coloca `--threshold-db` aproximadamente **10 a 15 dB por encima del pico del piso de ruido inicial**, pero bien por debajo del nivel *Post-inicio RMS*.
  - *Ambiente muy silencioso / audio directo de línea (`< -60 dBFS`):* `-40` a `-35 dBFS` (default).
  - *Cámara con ruido de micrófono o aire acondicionado (`-45` a `-38 dBFS`):* sube a `-28` o `-25 dBFS` y aumenta `--confirm-ms 60`.
  - *Canción que arranca con un fade-in suave o nota acústica tenue:* baja a `-45` o `-50 dBFS`.
  - *Chasquidos o clics al presionar grabar antes de la música:* mantén `--confirm-ms` entre `40` y `80` ms.

