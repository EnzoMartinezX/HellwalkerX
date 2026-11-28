# Hellwalker v2.0.0 & Mod Library — DOOM: The Dark Ages (Update 5)

**Hellwalker** es un proyecto para **DOOM: The Dark Ages (Steam Update 5)** con soporte completo para la campaña base y la campaña del **DLC1**, con dos objetivos principales:

1. **Mecánica de combate Hellwalker (Escudo + Lanza de Cadenas del DLC1):** añade un sistema de carga ofensiva compartido entre el escudo y la Lanza de Cadenas, alimentado por bajas del Slayer, parrys y esquives perfectos, que potencia el impacto con daño crítico escalado, efectos de área y quemadura nativa.
2. **Biblioteca y Gestor Integrado de Mods (`Extras -> Mods`):** incorpora un apartado nativo dentro del menú del juego para organizar, activar (`Sí`) o desactivar (`No`) mods propios o de terceros sin mover ni borrar archivos manualmente antes de cada partida.

---

## Novedades en v2.0.0

- **Integración completa de la Lanza de Cadenas (DLC1):**
  - Comparte el mismo marcador de 4 dígitos y la misma carga al `100 %` que el escudo: gastarla con la embestida del escudo **o** con cualquier ataque potenciado de la lanza reinicia el contador.
  - **Tres ataques potenciados integrados:**
    - **Estocada (*Stab*):** daño crítico escalado + fuego configurable + explosión eléctrica (*Shock*, `+20 %` daño recibido / tambaleo) + explosión de ruptura de espectro (*break_spectre*, 30 m).
    - **Lanzamiento cargado (*Throw*):** daño crítico escalado + ventana de ráfaga AoE (`400 ms`) cubriendo *Ignición de ectoplasma* (`spear_break_spectre_splash`) y *Rompemuros* (`throw_wall_break_splash`) + fuego configurable en sobrevivientes.
    - **Embate aéreo (*Slam*):** impacto aéreo potenciado + onda expansiva + fuego configurable en sobrevivientes.
  - **Cargas de marcador desde la lanza:** cada parry con la barrida (*Revés / Slapshot*), esquive perfecto (*Perfect Dodge*), desvío hitscan, ejecución (*Tributo de sangre*) y gema de arma suma puntos al marcador con porcentajes configurables por el jugador.
- **Indicador visual en la retícula central (azul puro incandescente):**
  - Al alcanzar el `100 %` de la carga Hellwalker, las barritas centrales de la lanza cambian en tiempo real a **azul puro incandescente** y vuelven automáticamente a su color original al consumir la carga.
- **Nuevo subapartado `LANZA DE CADENAS` en `Extras -> Mods -> Hellwalker`:**
  - `Lanza de cadenas Hellwalker` (`Sí` / `No`)
  - `Daño de fuego de la lanza` (`0 % – 100 %`, 8 ticks en 4 s con VFX nativo)
  - `Aporte por parry de lanza` (`0 % – 100 %` de la carga objetivo)
  - `Aporte por esquive perfecto` (`0 % – 100 %` de la carga objetivo)
- **Detección nativa y ultra ligera del DLC1:**
  - Si el jugador no posee el DLC1, la sección **`LANZA DE CADENAS`** sigue visible en el menú pero **en gris y bloqueada** de forma nativa (`idUICommand_IsDLC1Available`).
  - La verificación en tiempo de ejecución es *one-shot* (corre una sola vez al iniciar el juego y se detiene por completo: cero polling continuo, cero consumo extra de RAM y cero archivos en disco).
- **Soporte completo para campaña del DLC1 (`GAME_TYPE_DLC1`):** el contador y la mecánica se activan automáticamente en misiones de campaña base y del DLC1, pausándose limpiamente en el menú principal y modos ajenos a la historia.

---

## 1. Biblioteca y Gestor de Mods de la Comunidad

El proyecto está pensado para funcionar como base y repositorio local de mods de terceros:

### ¿Cómo agregar un mod externo?
1. Copiá o descomprimí la carpeta del mod dentro de [`SurvivalShieldMod/mods/`](SurvivalShieldMod/mods/).
2. **El nombre que le pongas a la carpeta será el nombre que verás dentro del juego.**
   - Ejemplo: si llamás a la carpeta `SkipIntro`, en el menú **`Extras -> Mods -> Mods`** aparecerá como **`SkipIntro`**.
   - Si el mod incluye un archivo `darkagesmod.txt` con el nombre original del paquete, autor o versión, esos datos se mostrarán automáticamente en el panel de descripción lateral al seleccionar el mod.
   - Si descargaste un mod que solo trae la carpeta `decls/` (sin `darkagesmod.txt`) o quedó metido dentro de una subcarpeta al descomprimir el `.zip`, el lanzador lo normaliza y genera el manifiesto automáticamente.

### ¿Cómo activar o desactivar mods desde el juego?
- Entrá a **`Extras -> Mods`** y cambiá a la pestaña **`Mods`**.
- Elegí **`Sí`** (habilitado) o **`No`** (deshabilitado) en cada mod de tu lista.
- La preferencia queda guardada en `%LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\mods_menu_state.json`.
- En el siguiente inicio, el lanzador renombra automáticamente los mods desactivados a `.off` y empaqueta **únicamente** los mods activos.

---

## 2. Mecánica de Combate Hellwalker

Desde **`Extras -> Mods -> Hellwalker`** podés configurar en tiempo real tanto el **Escudo** como la **Lanza de Cadenas (DLC1)**:

### Escudo (Campaña base y DLC1)
- **Hellwalker (`Sí` / `No`):** habilita o deshabilita la mecánica del escudo durante la partida.
- **Carga objetivo de embestida:** puntuación necesaria para cargar la sobrecarga compartida (mostrada en el contador de 4 dígitos del HUD).
- **Aporte por baja (Demonios menores / pesados / superpesados):** porcentaje de puntos que otorga cada categoría cuando la baja la realiza el Slayer (`100` base en menores, `300` en pesados, `1000` en superpesados y jefes).
- **Aporte por bloqueo (`Parry`):** porcentaje de la carga objetivo que suma cada bloqueo exitoso con el escudo.
- **Embestida potenciada + Quemadura:**
  - Al llegar al `100 %` de la carga objetivo, el próximo *Shield Bash* consume la carga e inflige daño crítico escalado según la vida máxima y categoría del demonio (`100 %` en menores, `35 %` en pesados, `22 %` en superpesados, `12 %` en jefes).
  - Si el demonio sobrevive al impacto, queda envuelto en llamas con el efecto visual nativo del motor y recibe **8 ticks** de quemadura (`3 %` de su vida máxima por tick, `24 %` adicional en `4` segundos).

### Lanza de Cadenas (DLC1)
- **Lanza de cadenas Hellwalker (`Sí` / `No`):** activa la mecánica compartida en los 3 ataques potenciados de la lanza (*Estocada*, *Lanzamiento cargado* y *Embate aéreo*).
- **Daño de fuego de la lanza (`0 % – 100 %`):** porcentaje total de vida máxima que inflige la quemadura de la lanza repartido en 8 ticks de 500 ms (con el VFX de fuego nativo del motor).
- **Aporte por parry de lanza (`0 % – 100 %`):** porcentaje de la carga objetivo sumado por cada parry con la barrida (*Revés / Slapshot*).
- **Aporte por esquive perfecto (`0 % – 100 %`):** porcentaje de la carga objetivo sumado por cada esquive perfecto (*Perfect Dodge*) o desvío hitscan.
- **Indicador en retícula:** al alcanzar el `100 %`, las barritas de carga de la lanza en el centro de la pantalla brillan en **azul puro incandescente** hasta que se consuma la sobrecarga.

---

## 3. Instalación limpia y segura (100 % Vanilla en reposo)

- **Sin archivos propietarios en el repositorio:** este repositorio no contiene ejecutables ni archivos `.resources` originales del juego.
- **Lanzador transaccional ([`PlaySurvivalShield.bat`](SurvivalShieldMod/bin/PlaySurvivalShield.bat)):**
  - Antes de abrir el juego, respalda los archivos base de Steam y monta los mods activos en una sesión temporal.
  - Al cerrar el juego (o ante cualquier cierre inesperado), restaura automáticamente la carpeta de `DOOMTheDarkAges` a su estado original 100 % vanilla.
  - Todas las cachés generadas (`exe-cache`, `atlan-cache`, `session-backup`) se almacenan fuera del repositorio en `%LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\`.

---

## 4. Requisitos y uso rápido

### Requisitos
- **DOOM: The Dark Ages** para PC (Steam Update 5). *(El DLC1 es opcional: sin el DLC1, la sección de la Lanza aparece bloqueada en gris y todo el resto de Hellwalker funciona con normalidad).*
- **Windows 10/11 x64** y **Python 3.10+**.
- **`AtlanModLoader.exe`** ([EntityAtlan](https://github.com/FlavorfulGecko5/EntityAtlan/releases)) copiado en `%LOCALAPPDATA%\DOOMTheDarkAges\SurvivalShield\tools\AtlanModLoader.exe`.

### Para iniciar el juego con Hellwalker y tu biblioteca de mods
Ejecutá [`SurvivalShieldMod\bin\PlaySurvivalShield.bat`](SurvivalShieldMod/bin/PlaySurvivalShield.bat).

### Compilar desde el código fuente (opcional, para desarrolladores)
```powershell
cmake -S SurvivalShieldMod/native -B SurvivalShieldMod/native/build
cmake --build SurvivalShieldMod/native/build --config Release --target SurvivalShield SurvivalShieldLoader SurvivalShieldTests
ctest --test-dir SurvivalShieldMod/native/build -C Release --output-on-failure
Copy-Item SurvivalShieldMod/native/build/Release/SurvivalShield.dll SurvivalShieldMod/bin/ -Force
Copy-Item SurvivalShieldMod/native/build/Release/SurvivalShieldLoader.exe SurvivalShieldMod/bin/ -Force
```

---

## 5. Autor y Licencia

- **Autor:** **HellwalkerX**
- **Licencia:** Distribuido bajo la licencia [**Apache License 2.0**](LICENSE) (ver también [`NOTICE`](NOTICE)).
