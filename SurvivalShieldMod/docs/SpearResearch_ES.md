# Investigación técnica — Lanza de cadenas (DLC) y explosión de energía

Documento generado a partir del análisis directo del binario **DOOM: The Dark Ages — Update 5** (`DOOMTheDarkAges.exe`, SHA-256 `D998C7C3D7B7E2C767824E51621C7F0AA3CDAD3A5805BCDC7CD8C18F273E140E`) y de los archivos `common_patch2.resources` / `common_patch1.resources`.

---

## 1. Medidor de potenciación de la lanza (las 2 / 3 barritas bajo la retícula)

En memoria, las barritas de potenciación de la lanza alrededor/debajo de la retícula pertenecen a un objeto embebido dentro de `idPlayer`:

| Elemento | Detalle verificado (Update 5) |
|---|---|
| Clase RTTI | `idAmpedMeter` (subclase de `idPlayerMeter`) |
| Vtable RVA | `0x0383F988` (única de `idAmpedMeter`) |
| Offset dentro de `idPlayer` | `+0x17D20` *(nota: existe otro `idAmpedMeter` en `+0x17688`, por eso el mod valida `IsLocalSlayer(meter - 0x17D20)`)* |
| Campos clave | `+0x08` (`float currentCharge`), `+0x0C` (`float prevCharge`), `+0x58` (`int baseMaxPips`), `+0xF8` (`idManagedClassPtr<idPlayer>`), `+0x380` (`bool locked`), `+0x384` (`int tierLevel`) |
| Máximo de barritas (2 → 3) | `idPlayerMeter::GetMaxPips` @ `0x019D44F0` devuelve `2` base y `3` con el perk `perk/slayer/spear/upgrade_empowerment_plus_one` (*Proveedor / Earner*). |
| Carga máxima total | `idAmpedMeter::GetMaxCharge` (`vtbl[+0x30]`) @ `0x019CE150`. Una barrita completa equivale a `maxCharge / maxPips`. |
| Punto central de carga | **`idPlayerMeter::AddCharge`** @ RVA `0x019D47F0` (`bool __fastcall(void* meter, float amount, bool force)`), prólogo PI de 5 bytes `48 89 5C 24 08`. |

### Todas las formas en que el juego carga las barritas de la lanza

Todas las fuentes de carga de potenciación desembocan en `idPlayerMeter::AddCharge` (`0x019D47F0`) con `amount > 0.0f` **incluso cuando las 2 o 3 barritas ya están llenas** (el clamp ocurre adentro de `AddCharge`, después del prólogo):

1. **Esquiva perfecta (*Perfect Dodge*)** — `idChainSpear::OnPerfectDodge` (`0x01FB7290`) → `0x019CFC90` (`STAT_SPEAR_PERFECT_DODGES`, `0x1EC`) → `0x019D47F0`.
2. **Parry con la barrida / Tajo (*Revés / Slapshot*)** — `idChainSpear::OnShieldParry` (`0x01FB7740`) → `0x019CFF40` (`STAT_SPEAR_PARRIES`, `0x1EB`), requiere `perk/slayer/spear/upgrade_slash_reflect_hell_surge` → `0x019D47F0`.
3. **Parry con el escudo teniendo la lanza** — `idPlayerMechanicShieldParry::ExecuteParry` (`0x01AD76C0`, invoca `OnShieldParry` vía `vtbl[+0x560]` y además `0x01AD9C7B`) → `0x019CFD00` / `0x019CFD70` / `0x019D47F0`. *(El mod deduplica con ventana de 350 ms para que un mismo parry nunca sume doble).*
4. **Desvío de disparos hitscan al esquivar (*Dash Deflection*)** — `idChainSpear::PerformHitscanCounter` (`0x01FB9D30`, `0x01FBA209`, perk `upgrade_dash_reflection`) → `0x019D47F0`.
5. **Ejecuciones (*Tributo de sangre / Blood Tax*)** — `0x019CF97F` (`idAmpedMeter::Increase` @ `0x019CE6C0`, perk `upgrade_empowerment_on_damage` / `upgrade_all_execute_empowerment`) → `0x019D47F0`.
6. **Estocada de oleada infernal (*Vendaval / Flurry*) y Tajo ejecutor (*Segador / Reaper*)** — `0x01FB7220` → `0x019CFDE0` → `0x019D47F0`.
7. **Gema de arma *Destreza / Destreza mayor* (*Prowess / Greater Prowess*)** — `0x0207D160` (`0x0207D32B`, `gemDamageForSpearEmpowermentPip`) → `0x019D47F0` en incrementos fraccionales proporcionales al daño infligido.

> Las reducciones/gastos de barras (`0x019D1B5F`) pasan `amount < 0.0f`, y la entrega inicial (`idUseableItemComponent::GiveItem`, `0x014E1E80..0x014E3DE6`) se ignora explícitamente.

---

## 2. Los 3 ataques potenciados de la lanza integrados en Hellwalker

Todos pasan por `idAI::DeferredDamage` (`0x00EF9750`) con `idDeclDamage*` en `[damageInfo + 0x350]` y multiplicador en `[damageInfo + 0x358]`:

1. **Estocada (*Stab*)**: `damage/spear/spear_thrust_level_1..3`, `*_armor_heat`, `spear_thrust_hellsurge_counter*`, `spear_thrust_armor_overheat_splash`, `spear_thrust_vs_summons`, `stab_summon_radial`.
2. **Lanzamiento cargado (*Throw*)**: `damage/spear/throw_charged_level_1..3`, `throw_charged_level_1..3_splash`, `spear_throw_splinter`, `spear_throw_splinter_splash`, `throw_headshot_radial`, `throw_insta_kill`. *(Excluye `damage/spear/chain_spear`, que es el gancho sin potenciar).*
3. **Embate aéreo / Colisión en el suelo (*Slam*)**: `damage/spear/spear_slam_base_splash`, `spear_slam_empowered_base_splash`, `spear_slam_harvester_splash`, `spear_slam_empowered_harvester_splash`, `spear_slam_empowered_harvester_splash_xl`, `spear_slam_mario_impact`, `heaven_splitter_shock_splash`.

---

## 3. Tarea adicional — Descubrimiento de la explosión de energía (demonios Nightmare/Espectro y bloqueos de proyectiles)

Se encontraron **dos mejoras desbloqueables de la columna Lanzamiento (*Throw*)** en `dossier_spear_tree.decl` que corresponden exactamente a la explosión de energía al lanzar la lanza cargada contra demonios etéreos/espectro (*Nightmare / Wraith / Spectre*) o contra muros/bloqueos de proyectiles enemigos:

### A. **Ignición de ectoplasma** (*Ectoplasm Ignition*) — Demonios Espectro / Etéreos / Nightmare

- **Unlockable**: `questdefs/unlockable/weapons/spear/throw_break_wraith.decl` (costo: `175` Platino)
- **Perk**: `perk/slayer/spear/upgrade_throw_break_wraith`
- **Descripción oficial (ES)**: *"El lanzamiento saca a los enemigos del estado etéreo o espectro, provocando una explosión."*
- **Descripción oficial (EN)**: *"Throw will knock enemies out of ethereal or spectre state, causing an explosion."*
- **Proyectiles que reemplaza**:
  - `projectile/throwable/player/chain_spear_throw_wraith_break.decl`
  - `projectile/throwable/player/spear_throw_splinter_wraith_break.decl` (con *Astillas / Splinter*)
- **Decls de daño**:
  - Impacto directo: `damage/spear/throw_charged_level_2.decl` (`7000` daño, `damageName = "Spear throw break wraith direct"`)
  - Splash base del proyectil: `damage/spear/throw_charged_level_2_splash.decl` (`radius = 8`)
  - **Explosión de energía al romper estado Espectro/Etéreo**: **`damage/spear/spear_break_spectre_splash.decl`**
    - `radius = 30` metros, `radiusInner = 10` metros, `expansionSpeed = 100`
    - `maxDamage = 12000`, `minDamage = 8000` (`radiusOuterDamageStrength = 0.5`)
    - `declGoreBehavior = "gorebehavior/firearm/chain_spear_spectre_splash"`
    - `igniteVictimWithPlayerUpgrade = true`

### B. **Rompemuros** (*Wall Breaker*) — Proyectiles/barreras que bloquean munición (*Fence projectiles / Caco shields*)

- **Unlockable**: `questdefs/unlockable/weapons/spear/throw_break_projectiles.decl` (costo: `125` Platino)
- **Perk**: `perk/slayer/spear/upgrade_throw_break_walls`
- **Descripción oficial (ES)**: *"Los lanzamientos pueden atravesar y destruir los bloqueos de proyectiles enemigos."*
- **Descripción oficial (EN)**: *"Throw can penetrate and destroy enemy Fence projectiles."*
- **Proyectiles que reemplaza**:
  - `projectile/throwable/player/chain_spear_throw_wall_explode.decl` (`noGravity = true`, `speed = 70`)
  - `projectile/throwable/player/spear_throw_splinter_wall_explode.decl`
- **Decls de daño y explosión de energía**:
  - Impacto directo: `damage/spear/throw_charged_level_3.decl` (`7000` daño)
  - **Explosión eléctrica / energía del lanzamiento**: **`damage/spear/throw_charged_level_3_splash.decl`**
    - `radius = 15` metros, `maxDamage = 5000`
    - Aplica `idEntityModifier_AI_StatusEffect_Shock` (`10 s`, `+20%` daño recibido y tambaleo/stagger)
  - **Explosión al romper muro/bloqueo de proyectiles**: **`damage/spear/throw_wall_break_splash.decl`**
    - `radius = 20` metros
- **Detalle adicional en código/decl**:
  - En `ability_chainspearthrow/spear_throw.decl` figura `pierceCacoShields_hack` (perforación de escudos de Cacodemon).
  - La clase del proyectil en binario es `idProjectile_ChainSpear` (vtable RVA `0x03949958`, métodos propios en `0x020C61D0` / `0x020C6630` / `0x020C6690`).

### Estado actual (implementado)

Integrado en [GameplayBridge.cpp](../native/src/GameplayBridge.cpp):

1. **Lanzamiento sobrecargado (*Throw*)**: incluye `damage/spear/spear_break_spectre_splash` (`12000` daño base, 30 m) y `damage/spear/throw_wall_break_splash` (20 m) dentro de una ventana de ráfaga AoE de `400 ms`, potenciando el daño de `spear_break_spectre_splash` e incendiando con el fuego configurable de la lanza a todos los demonios sobrevivientes del área.
2. **Estocada sobrecargada (*Stab*)**: además de su daño potenciado y fuego de la lanza, al consumir la sobrecarga al 100% dispara nativamente vía `idMapInstanceLocal::RadiusDamage` (`0x00E2C980`) y búsqueda de decls (`0x01D1B780` + `0x004872F0`, `&decl->damageParms` en `+0xD98`) las dos explosiones desde la posición del objetivo:
   - **`damage/spear/throw_charged_level_3_splash`** (15 m, `5000` daño eléctrico + estado `idEntityModifier_AI_StatusEffect_Shock` de 10 s con `+20%` daño recibido y tambaleo).
   - **`damage/spear/spear_break_spectre_splash`** (30 m, onda expansiva `8000–12000` daño + ruptura de estado Espectro/Etéreo).
   - Los demonios sobrevivientes alcanzados por esas dos explosiones también reciben el fuego de Hellwalker de la lanza sin consumir ni reiniciar una segunda carga.

---

## 4. Indicador visual en la retícula central (azul puro incandescente) y detección nativa de DLC1

### A. Recoloración en vivo del `ColorComponent` de las barritas de la lanza

- La retícula `reticle_spear_pip_charge_bar3` (`ui_shared`) referencia los colores temáticos **`hud_slayer_spear_empowered_on`** (índice `28`) y **`hud_slayer_spear_empowered_off`** (índice `27`) dentro de `idUIColorManager` (`g_colorTable` @ `0x04A48DB8`, `g_colorNames` @ `0x04A65BB8`, en espacio **RGB lineal**).
- Dado que `ui_enableColorComponent` (`0x07A4CFA0`) está activo por defecto (`1`), el render de UI (`0x0058B910` / `0x00594D20`) lee la copia cacheada de cada nodo en `g_colorComponentPools` (`0x04A67E90`, stride `0xE0`, caché RGBA en `+0x88`) y solo la regenera (`0x005BF606` → `0x00704430`) cuando el nodo de UI tiene activo el bit sucio **`0x400`**.
- Al llegar al `100 %` del marcador (y al consumir la carga), [GameplayBridge.cpp](../native/src/GameplayBridge.cpp) actualiza `g_colorTable`, incrementa la generación (`0x04A48DA0`), ubica los `ColorComponent` activos con `colorIdx` de la lanza (26 nodos en partida) y replica de forma atómica y libre de bloqueos `MarkNodeDirty(nodeHandle, 0x400)` (`0x005AD740`) sobre `g_uiNodePools` (`0x04A48C78`) y `g_uiDirtyTree` (`0x07A4BB10`), cambiando instantáneamente las barritas a azul puro incandescente sin ganchos adicionales ni polling continuo.

### B. Bloqueo nativo en menú y verificación *one-shot* de propiedad del DLC1

- **En menú (`Extras -> Mods -> Hellwalker`):** las 4 declaraciones `hellwalker_spear_*.decl` usan el comando nativo del motor `idUICommand_IsDLC1Available` (`0x01D50180`) en `isEnabled`. Cuando el jugador no posee el DLC1, la sección **`LANZA DE CADENAS`** se mantiene visible pero en gris y sin posibilidad de interacción.
- **En tiempo de ejecución:** `GameplayBridge.cpp` replica la lectura de solo consulta de `idUICommand_IsDLC1Available` (`localUser @ 0x07AB49A0` → inventario `+0x2B8` vs. marcador DLC1 en `globalDecl @ 0x0A560040 + 0x5B8`) en modo estrictamente **one-shot**: apenas el perfil carga al arrancar el juego, resuelve el estado una única vez (`g_dlc1Verified = true`) y deja de consultar la memoria para el resto de la sesión.
