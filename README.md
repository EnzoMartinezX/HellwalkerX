# Hellwalker v3.0.0 & Mod Library — DOOM: The Dark Ages (Update 5)

**Hellwalker** es un mod completo para **DOOM: The Dark Ages (Steam Update 5)** con soporte para la campaña base y la campaña del **DLC1: Revelations**. Además del sistema de combate potenciado de **Escudo y Lanza de Cadenas** y la **Biblioteca Integrada de Mods (`Extras -> Mods`)**, la versión **v3.0.0** introduce dos nuevas dificultades extremas (**Purga** y **Ultrapurgatorio**), nuevos espacios de guardado, skins desbloqueables con efectos de fuego y rayos azules, mejoras visuales/VFX y la nueva **Rocola Hellwalker** personalizable.

---

## Novedades en v3.0.0

### 1. Nuevas dificultades: **Purga** y **Ultrapurgatorio**
Accesibles desde una pestaña propia en la pantalla de dificultad de campaña, con arte de calaveras personalizado y nombres propios en las tarjetas de **Campaña** y **Modificadores de Dificultad** (conservando automáticamente el indicador `(M)*` si modificás parámetros):
- **Purga** *(basada en Pesadilla)*:
  - **Jefes y líderes gemelos:** cada Campeón, Líder de estandarte y Minijefe de arena aparece junto a su gemelo.
  - **Sincronización justa:** los escudos de moral e invulnerabilidad se comparten entre gemelos; matar al primero no elimina al segundo ni a la arena, y las recompensas de **Esencia Demoníaca** (vida, armadura o munición máxima) se entregan una sola vez al caer el último gemelo.
  - **Tandas extra de demonios:** agrega una oleada adicional en las arenas de la campaña sin saturar el límite de entidades del motor.
  - **Barra de jefes múltiple en el HUD:** muestra las barras de vida apiladas de forma nativa cuando hay gemelos activos en combate.
- **Ultrapurgatorio** *(basada en Ultrapesadilla)*:
  - Combina la **muerte permanente** de Ultrapesadilla (si morís, se termina la partida) con todo el infierno de **Purga** (gemelos + tandas extra).
- Las partidas se guardan con formato 100 % compatible con vanilla en disco (el estado de Purga/Ultrapurgatorio por ranura se guarda aparte en `%LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\purga_slots.json`).

### 2. Nuevos espacios de guardado en Campaña
- Se agregó una nueva pestaña en el menú de **Campaña** para acceder a **espacios de guardado adicionales** (`AUTOSAVE10` y `AUTOSAVE11`) con tabla de coleccionables dedicada, sin sobrescribir tus partidas originales.

### 3. Recompensas de campaña base: Skins **Hellwalker** y **Hellwalker Dorado**
- Completar la campaña base en **Purga** desbloquea la skin **Hellwalker** para el Slayer y el Escudo (armadura y escudo con grietas y detalles en azul eléctrico, visor brillante y aura de fuego/relámpagos azules).
- Completar la campaña base en **Ultrapurgatorio** desbloquea tanto **Hellwalker** como **Hellwalker Dorado** (acabado dorado metálico con llamas y arcos eléctricos azules).
- Ambas skins se muestran en el menú principal, en **Extras -> Diseños del Slayer**, durante el juego y en cinemáticas, manteniéndose aisladas de los podios del DLC *Revelations* y del *Modo Masacre*.

### 4. Rocola Hellwalker (Música oficial + tu propia música)
Un reproductor e interfaz inspirados en la Rocola del *Desgarratorio 3.0* para personalizar qué suena cuando cargás el medidor Hellwalker al `100 %` y/o durante el combate:
- **Cómo abrirla:**
  - Desde el menú del juego en **`Extras -> Rocola`**.
  - En cualquier momento presionando **`F9`**.
  - O antes de abrir el juego ejecutando [`SurvivalShieldMod\RocolaHellwalker.bat`](SurvivalShieldMod/RocolaHellwalker.bat).
- **Banda sonora oficial (28 temas con sus títulos originales en inglés):**
  - 20 temas del juego base + 8 temas del **DLC1: Revelations**.
  - El verificador nativo del juego detecta automáticamente si poseés el DLC1: si no lo tenés, los temas del DLC quedan ocultos y el mod **nunca incluye ni redistribuye archivos de audio del juego**.
- **Tu propia música (con tiempos de inicio y loop configurables):**
  - Copiá tus archivos `.mp3`, `.wav`, `.flac`, `.m4a`, `.aac` o `.wma` dentro de [`SurvivalShieldMod/music/`](SurvivalShieldMod/music/).
  - Desde la pestaña **Tu Música** elegí qué temas activar en sobrecarga `100 %` y/o combate, y configurá a gusto:
    - **Punto de Inicio (`MM:SS`, por ejemplo `01:36`):** arranca el tema justo en el segundo que elijas.
    - **Fin del Loop (`MM:SS`):** al llegar a ese punto, la canción vuelve automáticamente al **Punto de Inicio** que configuraste (o al segundo `00:01` si dejaste el inicio en `00:00`).

### 5. Mejoras visuales y VFX
- **Fuego Azul Hellwalker y arcos eléctricos:** partículas y luces azules nativas integradas en las skins del Slayer y el Escudo, además del fuego azul reactivo en combate.
- **Indicadores visuales de carga:** brillo azul incandescente en la sierra/retícula de la lanza al llegar al `100 %` y HUD personalizable de 4 dígitos.
- **Protección de recursos y estabilidad:** fijado selectivo en memoria (*delta-pinning* en Heap 0) para mantener texturas, materiales y VFX intactos entre cambios de mapa sin crashes ni oscurecimiento al volver al menú.

---

## Mecánica de Combate Hellwalker (Escudo + Lanza de Cadenas)

Desde **`Extras -> Mods -> Hellwalker`** podés ajustar en tiempo real el **Escudo** y la **Lanza de Cadenas (DLC1)**:

### Escudo (Campaña base y DLC1)
- **Hellwalker (`Sí` / `No`):** habilita o deshabilita la mecánica durante la partida.
- **Carga objetivo de embestida:** puntuación necesaria para cargar la sobrecarga compartida (contador de 4 dígitos en el HUD).
- **Aporte por baja (menores / pesados / superpesados) y por `Parry`:** totalmente configurables.
- **Embestida potenciada + Quemadura:** al llegar al `100 %`, el próximo *Shield Bash* inflige daño crítico escalado por categoría (`100 %` menores, `35 %` pesados, `22 %` superpesados, `12 %` jefes) y aplica quemadura con VFX nativo (`8` ticks en `4 s`).

### Lanza de Cadenas (DLC1)
- Comparte la carga al `100 %` con el escudo en sus tres ataques potenciados (**Estocada**, **Lanzamiento cargado** y **Embate aéreo**), con daño crítico escalado, quemadura configurable y retícula central en **azul puro incandescente**.
- Si no poseés el DLC1, la sección **`LANZA DE CADENAS`** queda bloqueada en gris automáticamente mediante el verificador nativo (`idUICommand_IsDLC1Available`).

---

## Biblioteca y Gestor de Mods de la Comunidad

1. Copiá o descomprimí la carpeta de cualquier mod dentro de [`SurvivalShieldMod/mods/`](SurvivalShieldMod/mods/).
2. Desde **`Extras -> Mods -> Mods`** activá (`Sí`) o desactivá (`No`) cada mod sin mover archivos manualmente.
3. El lanzador guarda tus preferencias en `%LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\mods_menu_state.json` y empaqueta únicamente los mods activos.

---

## Instalación limpia y 100 % libre de archivos del juego

- **Cero archivos originales de DOOM en el repositorio:** no contiene ejecutables, `.resources`, texturas, audio ni `.decl` vanilla del juego. Todo arte derivado (calaveras, skins, fuego azul) y los parches de interfaz se generan **localmente en tu PC** a partir de tu propia instalación de Steam mediante [`generate_purga_art.py`](SurvivalShieldMod/bin/generate_purga_art.py).
- **Lanzador transaccional ([`PlaySurvivalShield.bat`](SurvivalShieldMod/bin/PlaySurvivalShield.bat)):** respalda los archivos base antes de iniciar y restaura automáticamente la carpeta de Steam a su estado **100 % vanilla** al cerrar el juego.
- Todas las cachés y configuraciones del usuario se guardan fuera del juego en `%LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\`.

---

## Requisitos y uso rápido

### Requisitos
- **DOOM: The Dark Ages** para PC (**Steam Update 5**). *(El DLC1: Revelations es opcional).*
- **Windows 10/11 x64** y **Python 3.10+**.
- **`AtlanModLoader.exe`** ([EntityAtlan](https://github.com/FlavorfulGecko5/EntityAtlan/releases)) ubicado en `%LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\tools\AtlanModLoader.exe`.

### Cómo jugar
- Ejecutá [`SurvivalShieldMod\bin\PlaySurvivalShield.bat`](SurvivalShieldMod/bin/PlaySurvivalShield.bat) (o el acceso directo de la carpeta principal).
- Para configurar tu música antes de abrir el juego, ejecutá [`SurvivalShieldMod\RocolaHellwalker.bat`](SurvivalShieldMod/RocolaHellwalker.bat).

### Compilar desde el código fuente (opcional, para desarrolladores)
```powershell
cmake -S SurvivalShieldMod/native -B SurvivalShieldMod/native/build
cmake --build SurvivalShieldMod/native/build --config Release --target SurvivalShield SurvivalShieldLoader SurvivalShieldTests
ctest --test-dir SurvivalShieldMod/native/build -C Release --output-on-failure
Copy-Item SurvivalShieldMod/native/build/Release/SurvivalShield.dll SurvivalShieldMod/bin/ -Force
Copy-Item SurvivalShieldMod/native/build/Release/SurvivalShieldLoader.exe SurvivalShieldMod/bin/ -Force
```

---

## Autor y Licencia

- **Autor:** **HellwalkerX**
- **Licencia:** Distribuido bajo [**Apache License 2.0**](LICENSE) (ver también [`NOTICE`](NOTICE)).
