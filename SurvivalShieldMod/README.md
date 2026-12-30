# Estructura Técnica — SurvivalShieldMod (Hellwalker v3.0.0)

Esta carpeta contiene los componentes del mod **Hellwalker v3.0.0** (Escudo + Lanza de Cadenas DLC1, modos **Purga** y **Ultrapurgatorio**, **Rocola Hellwalker**, espacios de guardado extra, skins desbloqueables, VFX de Fuego Azul y gestor integrado de mods) para **DOOM: The Dark Ages (Steam Update 5)**.

Para la guía general de uso, instalación y novedades de la v3.0.0, consultá el [`README.md`](../README.md) principal en la raíz del proyecto.

---

## Organización de carpetas

- [`PlaySurvivalShield.bat`](PlaySurvivalShield.bat) — Acceso directo principal para iniciar el juego con Hellwalker y tu biblioteca de mods.
- [`RocolaHellwalker.bat`](RocolaHellwalker.bat) — Abre la interfaz de la **Rocola Hellwalker** para configurar música oficial y pistas propias (inicio/loop) fuera del juego.
- [`music/`](music/) — Carpeta donde el jugador copia sus propios archivos de audio (`.mp3`, `.wav`, `.flac`, `.m4a`, `.aac`, `.wma`); solo incluye `LEEME.txt` en el repositorio.
- [`bin/`](bin/)
  - [`PlaySurvivalShield.bat`](bin/PlaySurvivalShield.bat) — Lanzador de sesión de Hellwalker.
  - [`hellwalker_session.ps1`](bin/hellwalker_session.ps1) — Lanzador transaccional que gestiona respaldo/restauración 100 % vanilla, *staging* de mods activos y caché en `%LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\`.
  - [`generate_purga_art.py`](bin/generate_purga_art.py) — Generador local (en la PC del jugador) del arte de calaveras Purga/Ultrapurgatorio, texturas de las skins Hellwalker/Hellwalker Dorado, partículas de Fuego Azul y parches dinámicos de UI sobre la instalación local de Steam (cero archivos vanilla en el repo).
  - [`generate_mods_menu.ps1`](bin/generate_mods_menu.ps1) — Escanea [`mods/`](mods/), normaliza mods de terceros, sincroniza el estado activado/desactivado (`.off`) y genera dinámicamente **`Extras -> Mods`**.
  - [`apply_intro_skip.ps1`](bin/apply_intro_skip.ps1) — Sincroniza el estado de `SkipIntro` con `com_skipIntroVideo`.
  - [`build_release_zip.ps1`](bin/build_release_zip.ps1) — Empaqueta el `.zip` listo para jugadores de GitHub Releases.
  - [`SurvivalShield.dll`](bin/SurvivalShield.dll) y [`SurvivalShieldLoader.exe`](bin/SurvivalShieldLoader.exe) — Binarios compilados en C++20 (núcleo gameplay/UI/VFX/delta-pinning y cargador + interfaz de Rocola).
- [`mods/`](mods/)
  - [`mods/Hellwalker/`](mods/Hellwalker/) — Paquete base de decls 100 % custom (menús, strings localizados, dificultades, recompensas y FX cosméticos).
  - [`mods/SkipIntro/`](mods/SkipIntro/) — Entrada de biblioteca para activar o desactivar la omisión de intros.
- [`assets/`](assets/)
  - [`assets/static/decls/`](assets/static/decls/) — Plantillas `.decl` 100 % originales del mod.
  - [`assets/fonts/`](assets/fonts/), [`assets/hud/`](assets/hud/) y [`assets/hellwalker_icon.ico`](assets/hellwalker_icon.ico) — Recursos propios del HUD y del ícono.
- [`native/`](native/)
  - Código fuente C++20 completo (`SurvivalShield`, `SurvivalShieldLoader`, `SurvivalShieldTests`, `MusicController`, `RocolaUi`, `PurgaMode`, `GameplayBridge`, `BuildGuard`, etc.).
  - [`native/tools/patch_u5.py`](native/tools/patch_u5.py) — Generador local del ejecutable en caché con los *thunks* estáticos de Update 5.
- [`docs/`](docs/) — Documentación técnica de referencia y capturas del HUD.
