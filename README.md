# AVAOC

> **ES:** *Alineador Video Audio y Otras Cosas* | **EN:** *Aligner Video Audio and Other Cases*

**Idioma / Language:** [Español](#español) | [English](#english)

---

<a id="español"></a>
## Español

**AVAOC (Alineador Video Audio y Otras Cosas)** es una herramienta en **C++20** multiplataforma (Windows / Visual Studio 2022, macOS y Linux) que decodifica el audio PCM de videos musicales mediante las librerías nativas de **FFmpeg** (`libavformat`, `libavcodec`, `libswresample`, `libavutil`), detecta el **inicio exacto del audio real** con precisión de milisegundos, calcula el **offset exacto de sincronización** para tu editor de video y puede sincronizar directamente proyectos de **OpenShot (`.osp`)**.

### Estructura del repositorio

```text
AVAOC/
├── CMakeLists.txt                   # Proyecto C++20 multiplataforma + copia automática de DLLs en Windows
├── CMakePresets.json                # Presets listos para Visual Studio 2022, Ninja, vcpkg, macOS y Linux
├── vcpkg.json                       # Manifiesto opcional si prefieres vcpkg integrado en Visual Studio
├── cmake/
│   └── FindFFmpeg.cmake             # Búsqueda automática de FFmpeg (local, FFMPEG_ROOT, vcpkg, Homebrew, pkg-config)
├── scripts/
│   └── setup_ffmpeg_windows.ps1     # Script de 1 paso para descargar el SDK de FFmpeg x64 en Windows
├── src/
│   ├── main.cpp                     # Punto de entrada minimalista: menú inicial y despacho de modo
│   ├── cli_options.hpp/cpp          # Parseo de argumentos CLI, ayuda y resolución de carpetas
│   ├── console_ui.hpp/cpp           # Menús de consola, prompts numéricos y selector de .osp
│   ├── mode_align.hpp/cpp           # Flujo completo del modo Alinear (inputsvideos/ -> reportes + .osp)
│   ├── mode_ordenar.hpp/cpp         # Flujo directo del modo Ordenar (ordenar/ -> segundos + layer + .osp)
│   ├── types.hpp                    # Estructuras de configuración, análisis y reporte
│   ├── time_format.hpp              # Conversión dBFS <-> lineal y formato MM:SS.mmm
│   ├── audio_onset_detector.hpp/cpp # Detector streaming (filtro DC + RMS + confirmación + backtrack exacto)
│   ├── ffmpeg_audio_analyzer.hpp/cpp# Decodificador RAII con libavformat/libavcodec/libswresample
│   ├── media_probe.hpp/cpp          # Lector de dimensiones, FPS y duración con FFmpeg para Ordenar
│   ├── sync_calculator.hpp/cpp      # Cálculo de offset de timeline, recorte inicial y frames
│   ├── report_writer.hpp/cpp        # Exportador a sync_report.json y sync_report.csv
│   ├── json_value.hpp/cpp           # Parser/escritor JSON ordenado sin pérdida para archivos .osp
│   ├── openshot_common.hpp/cpp      # Utilidades OpenShot: orden alfanumérico, layers (1,2,3...), clips y guardado
│   ├── openshot_sync.hpp/cpp        # Validación y sincronización por offset de audio en .osp
│   └── openshot_ordenar.hpp/cpp     # Secuenciador alfanumérico en un solo layer en .osp
├── tests/
│   └── unit_tests.cpp               # Pruebas unitarias (CTest) del detector, offsets y OpenShot (.osp)
├── inputsvideos/
│   ├── primary/                     # Coloca aquí el video de referencia principal
│   └── secondary/                   # Coloca aquí uno o más videos secundarios
├── ordenar/                         # Coloca aquí imágenes/videos para ordenar alfanuméricamente en OpenShot
└── FilesOutput/                     # Salida por defecto: sync_report.json y sync_report.csv
```

### Arquitectura y lógica de detección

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

### Compilación y ejecución en Visual Studio 2022 (Windows)

#### Paso 1: Obtener e instalar FFmpeg (SDK con headers, `.lib` y `.dll`)

Ejecuta una sola vez desde PowerShell en la raíz del repositorio:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup_ffmpeg_windows.ps1
```

Esto descarga automáticamente el paquete oficial de desarrollo compartido de FFmpeg para Windows x64 (`include/`, `lib/*.lib`, `bin/*.dll`) en `third_party/ffmpeg/` (ignorado por Git).

> **Alternativa manual:** si ya tienes FFmpeg instalado en otra ruta (ej. `C:\ffmpeg` con carpetas `include`, `lib`, `bin`), puedes definir la variable de entorno `FFMPEG_ROOT=C:\ffmpeg` o pasar `-DFFMPEG_ROOT=C:/ffmpeg` a CMake.  
> **Alternativa vcpkg:** también se incluye `vcpkg.json` y el preset `windows-vcpkg` si prefieres compilar FFmpeg con el vcpkg integrado en Visual Studio.

#### Paso 2A: Abrir y compilar directamente en Visual Studio 2022 (Modo Carpeta / CMake — Recomendado)

1. Abre **Visual Studio 2022**.
2. Ve a **Archivo → Abrir → Carpeta...** y selecciona la carpeta `AVAOC`.
3. Visual Studio detectará automáticamente `CMakeLists.txt` y `CMakePresets.json`.
4. En la barra superior, selecciona el preset **`Windows x64 (Visual Studio 2022 / Ninja - Release)`** (o `Debug`).
5. Espera a que CMake configure (verás `-- Found FFmpeg: .../third_party/ffmpeg/include`).
6. Selecciona **`AVAOC.exe`** como elemento de inicio y presiona **F5** (o **Ctrl+F5**).
   - CMake copia automáticamente las DLLs de FFmpeg (`avformat-*.dll`, `avcodec-*.dll`, `swresample-*.dll`, `avutil-*.dll`) junto al `.exe`.
   - El directorio de trabajo del depurador ya está configurado en la raíz del repositorio (`VS_DEBUGGER_WORKING_DIRECTORY`).

#### Paso 2B: Generar solución clásica `.sln` para Visual Studio 2022

Desde una terminal PowerShell o *Developer PowerShell for VS 2022*:

```powershell
cmake --preset windows-vs2022-sln
cmake --build --preset windows-vs2022-sln
```

Luego puedes abrir `build\windows-vs2022-sln\AVAOC.sln` en Visual Studio 2022 (o ejecutar el binario directamente en `build\windows-vs2022-sln\Release\AVAOC.exe`).

### Compilación en macOS y Linux

#### macOS (Apple Silicon / Intel)

```bash
brew install ffmpeg cmake
cmake --preset macos-release
cmake --build --preset macos-release
./build/macos-release/AVAOC
```

#### Linux (Ubuntu / Debian)

```bash
sudo apt update && sudo apt install -y build-essential cmake pkg-config \
  libavformat-dev libavcodec-dev libswresample-dev libavutil-dev
cmake --preset linux-release
cmake --build --preset linux-release
./build/linux-release/AVAOC
```

### Uso y ajuste del `Threshold`

1. Coloca tu video de referencia principal en `inputsvideos/primary/`.
2. Coloca uno o más videos secundarios en `inputsvideos/secondary/`.
3. Ejecuta el programa:

```powershell
.\build\windows-vs2022-sln\Release\AVAOC.exe
```

4. Revisa el resumen en consola y los reportes exportados en `FilesOutput/sync_report.json` y `FilesOutput/sync_report.csv`.

#### Parámetros CLI disponibles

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
| `--mode <align\|ordenar>` | *(menú)* | Elige el modo directamente sin mostrar el menú inicial (`align` u `ordenar`). |
| `--ordenar-dir <ruta>` | `ordenar` | Carpeta con archivos a colocar en orden alfanumérico (modo `ordenar`). |
| `--image-duration <seg>` | `10.0` | Duración en segundos por imagen en el timeline (modo `ordenar`). |
| `--layer <numero>` | *(libre)* | Número simple de layer en OpenShot (ej. `1`, `2`, `3`, `4`, `5`) para modo `ordenar`. |
| `--openshot-dir <ruta>` | `C:\Users\YEYIAN\OpenshotP` | Carpeta donde busca proyectos OpenShot (`.osp`). |
| `--osp-file <ruta>` | *(interactivo)* | Sincroniza directamente un `.osp` específico sin mostrar el menú interactivo. |
| `--no-openshot` | *(activo)* | Omite la integración con OpenShot y solo genera consola + JSON/CSV. |
| `--snap-to-fps` | *(desactivado)* | Ajusta `position`/`start` al grid exacto de FPS del `.osp` en lugar de milésimas (`0.001 s`). |
| `--only-existing-clips` | *(desactivado)* | Solo mueve clips que ya estén en el timeline (no agrega archivos que solo estén en `files`). |
| `--no-backup` | *(crea `.bak`)* | Omite la creación del respaldo `<proyecto>.osp.bak` antes de sobrescribir. |

### Integración automática con OpenShot (`.osp`)

Después de calcular los offsets y exportar `sync_report.json` y `sync_report.csv`, el programa busca automáticamente todos los proyectos `.osp` dentro de `C:\Users\YEYIAN\OpenshotP` (configurable con `--openshot-dir`):

1. **Selección interactiva:** muestra la lista numerada de archivos `.osp` encontrados para que elijas cuál validar y modificar (o `0` para salir sin cambios).
2. **Validación estricta:** verifica que el `.osp` sea JSON válido de OpenShot (`files`, `clips`, `fps`) y que contenga videos cuyas rutas apunten a `inputsvideos/` con sus metadatos válidos (`path`, `pixel_format`, `pixel_ratio`). Si no coincide ningún video de `inputsvideos/`, marca el proyecto como **INVÁLIDO** y no lo modifica.
3. **Protección de otros assets (PNG, JPG, WEBP, videos externos):** cualquier archivo o clip del proyecto cuya ruta **no** provenga de `inputsvideos/` se conserva **100% intacto** (no se mueve, recorta ni elimina).
4. **Sincronización con precisión de milésima de segundo (`0.001 s`):**
   - **Clips ya colocados en el timeline (`clips`):** actualiza únicamente su `position` (y `start` si el offset es negativo para recortar el silencio inicial), conservando sus pistas, efectos, escala, rotación y keyframes.
   - **Videos importados en `files` pero aún no arrastrados al timeline:** los agrega automáticamente en pistas libres (creando pistas nuevas si hacen falta) ya ubicados en su posición exacta sincronizada.
   - Si deseas ajustar al grid exacto de cuadros por segundo del proyecto OpenShot, pasa `--snap-to-fps`.
5. **Respaldo automático:** antes de escribir cambios, guarda una copia de seguridad `<nombre>.osp.bak` junto al archivo original.

### Modo `Ordenar` (`ordenar/` → un solo layer en OpenShot)

Al iniciar `AVAOC.exe`, aparece el menú inicial con dos opciones: **`[1] Alinear audio y video`** y **`[2] Ordenar`**.

Al elegir **`[2] Ordenar`** (o ejecutar con `--mode ordenar`):

1. Lee todos los archivos compatibles de la carpeta `ordenar/` (imágenes `.png`, `.jpg`, `.jpeg`, `.webp`, `.bmp`, `.gif`, `.tif` y videos/audios).
2. Los ordena con **orden alfanumérico natural** (`1.png`, `2.png`, `3.png`, …, `9.png`, `10.png`, `11.png` — nunca pone `10.png` antes que `2.png`).
3. Te permite elegir el proyecto `.osp` en `C:\Users\YEYIAN\OpenshotP`, indicar **cuántos segundos dura cada archivo** (por defecto `10 s`) y **en qué número de layer colocarlo** (`1`, `2`, `3`, `4`, `5`… — convertido automáticamente al formato interno de OpenShot).
4. Importa automáticamente los archivos que aún no estén en `files` (usando `QtImageReader` para PNG/JPG y `FFmpegReader` para WEBP/videos, leyendo sus dimensiones con FFmpeg) y los coloca directamente **secuencialmente uno tras otro en ese mismo layer**, sin tocar el resto de clips del proyecto y generando su respaldo `.osp.bak`.

#### Guía rápida para ajustar el `Threshold`

En cada ejecución, la herramienta imprime el diagnóstico del piso de ruido de cada clip:

```text
Piso de ruido   : RMS -58.5 dBFS (pico inicial -54.8 dBFS) | Post-inicio RMS: -8.9 dBFS
```

- **Regla práctica:** coloca `--threshold-db` aproximadamente **10 a 15 dB por encima del pico del piso de ruido inicial**, pero bien por debajo del nivel *Post-inicio RMS*.
  - *Ambiente muy silencioso / audio directo de línea (`< -60 dBFS`):* `-40` a `-35 dBFS` (default).
  - *Cámara con ruido de micrófono o aire acondicionado (`-45` a `-38 dBFS`):* sube a `-28` o `-25 dBFS` y aumenta `--confirm-ms 60`.
  - *Canción que arranca con un fade-in suave o nota acústica tenue:* baja a `-45` o `-50 dBFS`.
  - *Chasquidos o clics al presionar grabar antes de la música:* mantén `--confirm-ms` entre `40` y `80` ms.

### Licencia

Este proyecto está licenciado bajo la **GNU Affero General Public License v3.0 o posterior (GNU AGPLv3)**.  
Consulta el archivo [LICENSE](LICENSE) para ver los términos completos.

```text
AVAOC (Aligner Video Audio and Other Cases) - Exact audio start detector and timeline synchronizer for musical videos and OpenShot (.osp).
Copyright (C) 2026  Diego Teren Lara Montero (Flamesdostuff)

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU Affero General Public License as published
by the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
```

---

<a id="english"></a>
## English

**AVAOC (Aligner Video Audio and Other Cases)** is a cross-platform **C++20** tool (Windows / Visual Studio 2022, macOS, and Linux) that decodes PCM audio from musical videos using native **FFmpeg** libraries (`libavformat`, `libavcodec`, `libswresample`, `libavutil`), detects the **exact start of real audio** with millisecond precision, computes the **exact timeline sync offset** for your video editor (Premiere Pro, DaVinci Resolve, Final Cut Pro, CapCut, etc.), and directly synchronizes **OpenShot (`.osp`)** project files.

### Repository Structure

```text
AVAOC/
├── CMakeLists.txt                   # Cross-platform C++20 build + automatic FFmpeg DLL copy on Windows
├── CMakePresets.json                # Ready-to-use presets for Visual Studio 2022, Ninja, vcpkg, macOS, and Linux
├── vcpkg.json                       # Optional manifest if you prefer Visual Studio's built-in vcpkg
├── cmake/
│   └── FindFFmpeg.cmake             # Automatic FFmpeg discovery (local SDK, FFMPEG_ROOT, vcpkg, Homebrew, pkg-config)
├── scripts/
│   └── setup_ffmpeg_windows.ps1     # 1-step script to download the FFmpeg x64 shared dev SDK on Windows
├── src/
│   ├── main.cpp                     # Minimal entry point: startup menu and mode dispatch
│   ├── cli_options.hpp/cpp          # CLI argument parsing, help text, and default path resolution
│   ├── console_ui.hpp/cpp           # Console menus, numeric prompts, and .osp project picker
│   ├── mode_align.hpp/cpp           # Full Align mode workflow (inputsvideos/ -> reports + .osp)
│   ├── mode_ordenar.hpp/cpp         # Direct Ordenar mode workflow (ordenar/ -> seconds + layer + .osp)
│   ├── types.hpp                    # Configuration, analysis, and report data structures
│   ├── time_format.hpp              # dBFS <-> linear conversions and MM:SS.mmm formatting
│   ├── audio_onset_detector.hpp/cpp # Streaming detector (DC filter + RMS + confirmation + sample backtracking)
│   ├── ffmpeg_audio_analyzer.hpp/cpp# RAII decoder using libavformat/libavcodec/libswresample
│   ├── media_probe.hpp/cpp          # FFmpeg metadata prober (resolution, FPS, duration) for Ordenar
│   ├── sync_calculator.hpp/cpp      # Timeline offset, head-trim, and frame-count calculations
│   ├── report_writer.hpp/cpp        # Exporters for sync_report.json and sync_report.csv
│   ├── json_value.hpp/cpp           # Lossless ordered JSON parser/serializer for .osp files
│   ├── openshot_common.hpp/cpp      # Shared OpenShot helpers (natural sort, layer 1..N, clip/file builders, save)
│   ├── openshot_sync.hpp/cpp        # OpenShot (.osp) validation and audio-offset timeline sync
│   └── openshot_ordenar.hpp/cpp     # OpenShot (.osp) alphanumeric single-layer sequencer
├── tests/
│   └── unit_tests.cpp               # Unit tests (CTest) for onset detection, offsets, and OpenShot (.osp)
├── inputsvideos/
│   ├── primary/                     # Place your main reference video here
│   └── secondary/                   # Place one or more secondary takes here
├── ordenar/                         # Place images/videos here to arrange alphanumerically on one OpenShot layer
└── FilesOutput/                     # Default output folder: sync_report.json and sync_report.csv
```

### Architecture & Detection Logic

1. **Native FFmpeg Decoding (`FFmpegAudioAnalyzer`):**
   - Opens any container/codec supported by FFmpeg (`.mp4`, `.mov`, `.mkv`, `.avi`, `.mts`, `.mxf`, `.wav`, `.mp3`, etc.).
   - Converts audio to **Mono Float32 PCM (`[-1.0, +1.0]`)** at the stream's native sample rate (`44.1 kHz` / `48 kHz`) via `libswresample`, avoiding FIR resampling latency.
   - Normalizes timestamps (`best_effort_timestamp`) relative to the clip's true origin (`00:00.000` in your NLE), discarding negative AAC priming samples and normalizing containers with non-zero `start_time` (e.g., MPEG-TS).
   - Processes audio in **streaming** fashion and stops right after onset confirmation (+250 ms post-onset measurement), analyzing even long recordings in fractions of a second.

2. **Exact Audio Onset Detection (`AudioOnsetDetector`):**
   - **DC High-Pass Filter (~10 Hz):** removes DC offset and sub-audible rumble without shifting attack timing.
   - **Sliding RMS Window** (`--window-ms`, default `10 ms`, hop `--hop-ms` of `1 ms`).
   - **Continuous Confirmation Window** (`--confirm-ms`, default `40 ms`): RMS energy must stay continuously above threshold across the window to confirm real music and reject isolated clicks, handling noise, or brief static pops.
   - **Sample-Accurate Backtracking:** once confirmed, walks back inside the leading attack window to locate the exact first sample crossing the threshold for sub-millisecond accuracy.

3. **Timeline Sync Math & Sign Convention (`sync_calculator`):**
   Assuming your **`primary` clip sits at `00:00.000`** on the timeline:

   $$\text{timeline\_offset\_ms} = T_{\text{primary\_ms}} - T_{\text{secondary\_ms}}$$

   - **Negative offset (`-`):** the secondary clip has **more leading silence** than primary.
     - *Example:* `primary` starts at `12.450 s` and `secondary` at `15.100 s` → `offset = -2.650 s` (`-2650.000 ms`).
     - **In your editor:** trim the first **`00:02.650`** from the start of the secondary clip (*In-point* = `00:02.650`) and place it at **`00:00.000`** (or shift the untrimmed clip `-2.650 s` relative to `primary`).
   - **Positive offset (`+`):** the secondary clip has **less leading silence** than primary.
     - *Example:* `primary` starts at `15.100 s` and `secondary` at `12.450 s` → `offset = +2.650 s` (`+2650.000 ms`).
     - **In your editor:** place the start of the secondary clip at **`00:02.650`** on the timeline (no head trim required).

### Building & Running in Visual Studio 2022 (Windows)

#### Step 1: Download and Install the FFmpeg SDK (headers, `.lib`, and `.dll`)

Run once from PowerShell in the repository root:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup_ffmpeg_windows.ps1
```

This automatically downloads the official Windows x64 shared development build of FFmpeg (`include/`, `lib/*.lib`, `bin/*.dll`) into `third_party/ffmpeg/` (ignored by Git).

> **Manual alternative:** if you already have FFmpeg installed elsewhere (e.g. `C:\ffmpeg` with `include`, `lib`, `bin`), set the `FFMPEG_ROOT=C:\ffmpeg` environment variable or pass `-DFFMPEG_ROOT=C:/ffmpeg` to CMake.  
> **vcpkg alternative:** `vcpkg.json` and the `windows-vcpkg` preset are also included if you prefer compiling FFmpeg with Visual Studio's built-in vcpkg.

#### Step 2A: Open & Build Directly in Visual Studio 2022 (Open Folder / CMake — Recommended)

1. Open **Visual Studio 2022**.
2. Go to **File → Open → Folder...** and select `AVAOC`.
3. Visual Studio automatically detects `CMakeLists.txt` and `CMakePresets.json`.
4. Select the **`Windows x64 (Visual Studio 2022 / Ninja - Release)`** (or `Debug`) preset from the top toolbar.
5. Wait for CMake configuration (`-- Found FFmpeg: .../third_party/ffmpeg/include`).
6. Select **`AVAOC.exe`** as the startup item and press **F5** (or **Ctrl+F5**).
   - CMake automatically copies the FFmpeg DLLs (`avformat-*.dll`, `avcodec-*.dll`, `swresample-*.dll`, `avutil-*.dll`) next to the `.exe`.
   - The debugger working directory is preconfigured to the repository root (`VS_DEBUGGER_WORKING_DIRECTORY`).

#### Step 2B: Generate a Classic Visual Studio 2022 `.sln` Solution

From PowerShell or *Developer PowerShell for VS 2022*:

```powershell
cmake --preset windows-vs2022-sln
cmake --build --preset windows-vs2022-sln
```

You can then open `build\windows-vs2022-sln\AVAOC.sln` in Visual Studio 2022, or run `build\windows-vs2022-sln\Release\AVAOC.exe` directly.

### Building on macOS & Linux

#### macOS (Apple Silicon / Intel)

```bash
brew install ffmpeg cmake
cmake --preset macos-release
cmake --build --preset macos-release
./build/macos-release/AVAOC
```

#### Linux (Ubuntu / Debian)

```bash
sudo apt update && sudo apt install -y build-essential cmake pkg-config \
  libavformat-dev libavcodec-dev libswresample-dev libavutil-dev
cmake --preset linux-release
cmake --build --preset linux-release
./build/linux-release/AVAOC
```

### Usage & Tuning the `Threshold`

1. Place your primary reference video in `inputsvideos/primary/`.
2. Place one or more secondary videos in `inputsvideos/secondary/`.
3. Run the executable:

```powershell
.\build\windows-vs2022-sln\Release\AVAOC.exe
```

4. Review the console summary and exported reports in `FilesOutput/sync_report.json` and `FilesOutput/sync_report.csv`.

#### CLI Options

| Flag | Default | Description |
| --- | --- | --- |
| `--threshold-db <dBFS>` | `-35.0` | Energy threshold in dBFS (e.g., `-45` more sensitive, `-25` stricter). |
| `--threshold-linear <v>` | *(derived)* | Linear amplitude threshold in `(0.0, 1.0]`, alternative to `--threshold-db`. |
| `--confirm-ms <ms>` | `40.0` | Minimum continuous duration above threshold to confirm music and reject clicks. |
| `--window-ms <ms>` | `10.0` | RMS analysis window size in ms. |
| `--hop-ms <ms>` | `1.0` | RMS evaluation hop size in ms. |
| `--input-dir <path>` | `inputsvideos` | Base input directory containing `primary/` and `secondary/`. |
| `--output-dir <path>` | `FilesOutput` | Output folder for `sync_report.json` and `sync_report.csv`. |
| `--format <both\|json\|csv>` | `both` | Report formats to export. |
| `--no-dc-filter` | *(enabled)* | Disables the ~10 Hz DC high-pass filter. |
| `--no-backtrack` | *(enabled)* | Uses the RMS window trigger without sample-level attack backtracking. |
| `--full-scan` | *(disabled)* | Decodes the entire file instead of stopping early after onset confirmation. |
| `--verbose` | *(disabled)* | Prints internal FFmpeg warnings. |
| `--mode <align\|ordenar>` | *(menu)* | Runs the selected mode directly without the startup menu (`align` or `ordenar`). |
| `--ordenar-dir <path>` | `ordenar` | Input folder with files to place in natural alphanumeric order (`ordenar` mode). |
| `--image-duration <sec>` | `10.0` | Duration in seconds per image clip on the timeline (`ordenar` mode). |
| `--layer <number>` | *(auto free)* | Simple OpenShot layer number (e.g., `1`, `2`, `3`, `4`, `5`) for `ordenar` mode. |
| `--openshot-dir <path>` | `C:\Users\YEYIAN\OpenshotP` | Directory scanned for OpenShot (`.osp`) projects. |
| `--osp-file <path>` | *(interactive)* | Directly synchronizes a specific `.osp` file without the interactive menu. |
| `--no-openshot` | *(enabled)* | Skips the OpenShot `.osp` step and only prints/exports the sync reports. |
| `--snap-to-fps` | *(disabled)* | Snaps `position`/`start` to the `.osp` project's exact FPS frame grid instead of `0.001 s`. |
| `--only-existing-clips` | *(disabled)* | Only moves clips already on the timeline (does not add unplaced `files`). |
| `--no-backup` | *(creates `.bak`)* | Skips creating the `<project>.osp.bak` backup before saving. |

### Automatic OpenShot (`.osp`) Integration

After computing offsets and exporting `sync_report.json` and `sync_report.csv`, the tool automatically scans `C:\Users\YEYIAN\OpenshotP` (or `--openshot-dir`) for `.osp` projects:

1. **Interactive Selection:** lists all discovered `.osp` files so you can pick which project to validate and synchronize (or `0` to exit without changes).
2. **Strict Validation:** verifies that the selected `.osp` is valid OpenShot JSON (`files`, `clips`, `fps`) and contains video entries whose paths point to `inputsvideos/` with valid metadata (`path`, `pixel_format`, `pixel_ratio`). If no analyzed `inputsvideos/` videos match, the project is flagged as **INVALID** and left untouched.
3. **Protection of Other Assets (PNG, JPG, WEBP, External Videos):** any file or clip in the project whose path is **not** inside `inputsvideos/` is preserved **100% untouched** (never moved, trimmed, or modified).
4. **Millisecond-Precision Timeline Sync (`0.001 s`):**
   - **Clips already on the timeline (`clips`):** updates only `position` (and `start` when the offset is negative to trim leading silence), keeping all tracks, effects, scale, rotation, and keyframes intact.
   - **Imported videos in `files` not yet placed on the timeline:** automatically adds them onto free tracks (creating extra layers if needed) at their exact synchronized positions.
   - Pass `--snap-to-fps` if you prefer snapping positions directly to the project's FPS frame grid.
5. **Automatic Backup:** creates a `<project>.osp.bak` backup alongside the original file before saving.

### `Ordenar` Mode (`ordenar/` → Single OpenShot Layer)

Launching `AVAOC.exe` displays a startup menu with **`[1] Alinear audio y video`** and **`[2] Ordenar`**.

Selecting **`[2] Ordenar`** (or running with `--mode ordenar`):

1. Scans all supported files inside `ordenar/` (images `.png`, `.jpg`, `.jpeg`, `.webp`, `.bmp`, `.gif`, `.tif` as well as videos/audio).
2. Sorts them using **natural alphanumeric order** (`1.png`, `2.png`, `3.png`, …, `9.png`, `10.png`, `11.png` — never placing `10.png` before `2.png`).
3. Lets you pick the target `.osp` project from `C:\Users\YEYIAN\OpenshotP`, specify **how many seconds each item lasts** (default `10 s`), and enter the **simple layer number** (`1`, `2`, `3`, `4`, `5`… — automatically mapped to OpenShot's internal layer ID).
4. Automatically imports any missing files into OpenShot's `files` array (`QtImageReader` for PNG/JPG, `FFmpegReader` for WEBP/videos, probing exact dimensions via FFmpeg) and places all clips immediately **back-to-back on that single layer**, leaving all other clips untouched and creating a `.osp.bak` backup.

#### Quick Threshold Tuning Guide

Each run prints the opening noise-floor diagnostics for every clip:

```text
Piso de ruido   : RMS -58.5 dBFS (pico inicial -54.8 dBFS) | Post-inicio RMS: -8.9 dBFS
```

- **Rule of thumb:** set `--threshold-db` roughly **10 to 15 dB above the opening noise-floor peak**, and well below the *Post-onset RMS* level.
  - *Very quiet room / direct line-in (`< -60 dBFS`):* `-40` to `-35 dBFS` (default).
  - *Camera mic hiss or AC noise (`-45` to `-38 dBFS`):* raise to `-28` or `-25 dBFS` and increase `--confirm-ms 60`.
  - *Soft fade-in or quiet acoustic intro:* lower to `-45` or `-50 dBFS`.
  - *Clicks or button pops before the music starts:* keep `--confirm-ms` between `40` and `80` ms.

### License

This project is licensed under the **GNU Affero General Public License v3.0 or later (GNU AGPLv3)**.  
See the [LICENSE](LICENSE) file for the full license text.

```text
AVAOC (Aligner Video Audio and Other Cases) - Exact audio start detector and timeline synchronizer for musical videos and OpenShot (.osp).
Copyright (C) 2026  Diego Teren Lara Montero (Flamesdostuff)

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU Affero General Public License as published
by the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
```
