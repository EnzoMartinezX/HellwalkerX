#include "SettingsStore.hpp"
#include "SurvivalShieldCore.hpp"
#include "BurnEngine.hpp"
#include "DlcDetector.hpp"
#include "ModLibrary.hpp"
#include "DeclReader.hpp"
#include "ModsMenu.hpp"
#include "MusicController.hpp"
#include "PurgaMode.hpp"

#include <Windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool condition, const char* description) {
    if (!condition) {
        std::cerr << "FAIL: " << description << '\n';
        ++g_failures;
    }
}

class ScopedLocalAppDataOverride {
public:
    explicit ScopedLocalAppDataOverride(const std::filesystem::path& path) {
        const DWORD needed = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
        if (needed > 0) {
            std::vector<wchar_t> previous(needed);
            const DWORD written = GetEnvironmentVariableW(
                L"LOCALAPPDATA", previous.data(), static_cast<DWORD>(previous.size()));
            if (written > 0 && written < previous.size()) {
                previousValue_.assign(previous.data(), written);
                hadPreviousValue_ = true;
            }
        }
        changed_ = SetEnvironmentVariableW(L"LOCALAPPDATA", path.c_str()) != FALSE;
    }

    ~ScopedLocalAppDataOverride() { Restore(); }

    void Restore() noexcept {
        if (!changed_) {
            return;
        }
        SetEnvironmentVariableW(L"LOCALAPPDATA",
                                hadPreviousValue_ ? previousValue_.c_str() : nullptr);
        changed_ = false;
    }

    bool Changed() const noexcept { return changed_; }

private:
    std::wstring previousValue_;
    bool hadPreviousValue_ = false;
    bool changed_ = false;
};

struct EntityState {
    bool enemy = true;
    bool alive = true;
    survival_shield::Vec3 center{};
};

class MockCombatWorld final : public survival_shield::ICombatWorld {
public:
    bool IsEnemy(survival_shield::EntityKey entity) const override {
        const auto found = entities.find(entity);
        return found != entities.end() && found->second.enemy;
    }

    bool IsAlive(survival_shield::EntityKey entity) const override {
        const auto found = entities.find(entity);
        return found != entities.end() && found->second.alive;
    }

    survival_shield::Vec3 Center(survival_shield::EntityKey entity) const override {
        const auto found = entities.find(entity);
        return found == entities.end() ? survival_shield::Vec3{} : found->second.center;
    }

    std::vector<survival_shield::EnemyCandidate> QueryEnemies(
        const survival_shield::Vec3&, float) const override {
        return candidates;
    }

    bool HasLineOfSight(const survival_shield::Vec3&,
                        const survival_shield::Vec3& end) const override {
        for (const auto& [entity, state] : entities) {
            if (state.center.x == end.x && state.center.y == end.y && state.center.z == end.z) {
                return !blockedLineOfSight.contains(entity);
            }
        }
        return false;
    }

    void ApplyOrRefreshBurn(survival_shield::EntityKey target,
                            survival_shield::EntityKey,
                            std::uint64_t) override {
        burned.push_back(target);
    }

    std::unordered_map<survival_shield::EntityKey, EntityState,
                       survival_shield::EntityKeyHash> entities;
    std::vector<survival_shield::EnemyCandidate> candidates;
    std::unordered_set<survival_shield::EntityKey,
                       survival_shield::EntityKeyHash> blockedLineOfSight;
    std::vector<survival_shield::EntityKey> burned;
};

bool Contains(const std::vector<survival_shield::EntityKey>& values,
              survival_shield::EntityKey target) {
    return std::find(values.begin(), values.end(), target) != values.end();
}

void TestScoreRules() {
    using namespace survival_shield;

    ModConfig config{};
    config.targetScore = 500;
    config.pctFodder = 50;
    config.pctHeavy = 50;
    config.pctSuperheavy = 50;
    SurvivalShieldCore core(config);

    Check(!core.RecordDemonKill({{1, 1}, false, true, DemonCategory::Fodder}),
          "uncredited kill does not score");
    Check(!core.RecordDemonKill({{2, 1}, true, false, DemonCategory::Fodder}),
          "non-demon kill does not score");
    Check(!core.RecordDemonKill({{3, 1}, true, true, DemonCategory::Other}),
          "uncategorized demon does not score");

    Check(core.RecordDemonKill({{4, 1}, true, true, DemonCategory::Fodder}),
          "credited fodder kill is accepted");
    Check(core.ScorePoints() == 50, "fodder percentage scales its base score");
    Check(!core.RecordDemonKill({{4, 1}, true, true, DemonCategory::Fodder}),
          "same victim generation is counted only once");
    Check(core.RecordDemonKill({{4, 2}, true, true, DemonCategory::Fodder}),
          "reused entity id with a new spawn generation can score");
    Check(core.RecordDemonKill({{5, 1}, true, true, DemonCategory::Heavy}),
          "heavy kill is accepted");
    Check(core.RecordDemonKill({{6, 1}, true, true, DemonCategory::Superheavy}),
          "superheavy kill is accepted");
    Check(core.ScorePoints() == 750, "category totals retain their configured scaling");
    Check(core.GetScoreSnapshot().supercharged,
          "snapshot becomes ready once centipoints reach the threshold");

    config = core.GetConfig();
    config.enabled = false;
    config.targetScore = 550;
    config.poweredDashDamage = 825;
    config.pctFodder = 130;
    core.SetConfig(config);
    const ModConfig normalized = core.GetConfig();
    Check(!normalized.enabled, "enabled option can be disabled");
    Check(normalized.targetScore == 600, "target score is rounded to 100-point steps");
    Check(normalized.poweredDashDamage == 850, "dash damage is rounded to 50-point steps");
    Check(normalized.pctFodder == 100, "score percentage is clamped to 100 percent");
    Check(!core.IsSupercharged(), "disabled mod cannot remain supercharged");
}

void TestSurvivalBurnPropagation() {
    using namespace survival_shield;

    ModConfig cfg{};
    cfg.targetScore = 100;
    cfg.pctFodder = 100;
    SurvivalShieldCore core(cfg);
    Check(core.RecordDemonKill({{10, 1}, true, true, DemonCategory::Fodder}),
          "threshold setup kill is counted");

    const EntityKey primary{100, 1};
    const EntityKey forward{101, 1};
    const EntityKey side{102, 1};
    const EntityKey blocked{103, 1};
    const EntityKey dead{104, 1};
    const EntityKey behind{105, 1};

    MockCombatWorld world;
    world.entities.emplace(primary, EntityState{true, true, {0.0F, 0.0F, 0.0F}});
    world.entities.emplace(forward, EntityState{true, true, {0.0F, 3.0F, 0.0F}});
    world.entities.emplace(side, EntityState{true, true, {4.0F, 1.0F, 0.0F}});
    world.entities.emplace(blocked, EntityState{true, true, {0.0F, 2.0F, 0.0F}});
    world.entities.emplace(dead, EntityState{true, false, {0.0F, 1.0F, 0.0F}});
    world.entities.emplace(behind, EntityState{true, true, {0.0F, -2.0F, 0.0F}});
    world.blockedLineOfSight.insert(blocked);
    world.candidates = {{primary, {0.0F, 0.0F, 0.0F}},
                        {forward, {0.0F, 3.0F, 0.0F}},
                        {side, {4.0F, 1.0F, 0.0F}},
                        {blocked, {0.0F, 2.0F, 0.0F}},
                        {dead, {0.0F, 1.0F, 0.0F}},
                        {behind, {0.0F, -2.0F, 0.0F}}};

    const bool applied = core.OnShieldDashImpact(
        world, primary, {200, 1}, {0.0F, 0.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 1);
    Check(applied, "powered dash impact is accepted while the primary survives");
    Check(world.burned.size() == 2, "Burn reaches only surviving enemies in the clear cone");
    Check(Contains(world.burned, primary), "surviving primary receives Burn");
    Check(Contains(world.burned, forward), "eligible forward enemy receives propagated Burn");
    Check(!Contains(world.burned, side), "enemy outside the cone is not burned");
    Check(!Contains(world.burned, blocked), "enemy behind blocked line of sight is not burned");
    Check(!Contains(world.burned, dead), "dead enemy is not burned");
    Check(!Contains(world.burned, behind), "enemy behind the impact is not burned");

    world.entities.at(primary).alive = false;
    const std::size_t burnedBeforeDeadPrimary = world.burned.size();
    Check(!core.OnShieldDashImpact(
              world, primary, {200, 1}, {0.0F, 0.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 2),
          "dash does not propagate Burn when the primary died to the impact");
    Check(world.burned.size() == burnedBeforeDeadPrimary,
          "dead primary adds no Burn applications");

    SurvivalShieldCore uncharged;
    world.entities.at(primary).alive = true;
    Check(!uncharged.OnShieldDashImpact(
              world, primary, {200, 1}, {0.0F, 0.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 3),
          "uncharged shield cannot start the powered Burn chain");
}

void TestSettingsStore() {
    using namespace survival_shield;

    const auto tempRoot = std::filesystem::temp_directory_path() /
                          (L"HellwalkerSettingsTest-" +
                           std::to_wstring(GetCurrentProcessId()) + L"-" +
                           std::to_wstring(GetTickCount64()));
    std::error_code error;
    std::filesystem::create_directories(tempRoot, error);
    Check(!error, "temporary settings directory is created");
    if (error) {
        return;
    }

    ScopedLocalAppDataOverride localAppData(tempRoot);
    Check(localAppData.Changed(), "settings test redirects LOCALAPPDATA");
    if (!localAppData.Changed()) {
        std::filesystem::remove(tempRoot, error);
        return;
    }

    SettingsStore store;
    const auto filePath = store.FilePath();
    std::filesystem::create_directories(filePath.parent_path(), error);
    Check(!error, "settings file directory is created");
    if (error) {
        return;
    }

    {
        std::ofstream file(filePath, std::ios::binary | std::ios::trunc);
        file << "{\n"
             << "  \"bEnableSurvivalShieldMod\": false-junk,\n"
             << "  \"iTargetSurvivalScore\": 950tail,\n"
             << "  \"iHellwalkerPoweredDashDamage\": 1800,\n"
             << "  \"iHellwalkerPctFodder\": 0,\n"
             << "  \"note\": \"\\\"iHellwalkerPctHeavy\\\": 0\"\n"
             << "}\n";
        Check(static_cast<bool>(file), "malformed-value fixture is written");
    }

    const ModConfig parsed = store.LoadOrDefault();
    Check(parsed.enabled, "invalid boolean token leaves the default intact");
    Check(parsed.targetScore == 300, "integer prefix with trailing junk is rejected (default 300)");
    Check(parsed.poweredDashDamage == 1800, "valid powered dash setting is loaded");
    Check(parsed.pctFodder == 0, "valid zero percentage is loaded");
    Check(parsed.pctHeavy == 10, "text nested in another field cannot override a setting (default 10)");
    Check(parsed.parryPct == 10, "default parryPct is 10 percent");
    Check(parsed.spearEnabled, "default spearEnabled is true");
    Check(parsed.spearFirePct == 25, "default spearFirePct is 25 percent");
    Check(parsed.spearParryPct == 10, "default spearParryPct is 10 percent");
    Check(parsed.spearDodgePct == 10, "default spearDodgePct is 10 percent");

    ModConfig toSave{};
    toSave.enabled = false;
    toSave.targetScore = 257;
    toSave.poweredDashDamage = 879;
    toSave.pctFodder = 33;
    toSave.pctHeavy = 66;
    toSave.pctSuperheavy = 140;
    toSave.parryPct = 23;
    toSave.spearEnabled = false;
    toSave.spearFirePct = 42;
    toSave.spearParryPct = 18;
    toSave.spearDodgePct = 37;
    Check(store.Save(toSave), "normalized settings are saved");
    ModConfig roundTrip = store.LoadOrDefault();
    Check(!roundTrip.enabled, "saved enabled state round-trips");
    Check(roundTrip.targetScore == 300, "saved target uses the normalized 100-point step");
    Check(roundTrip.poweredDashDamage == 900, "saved dash damage uses the normalized 50-point step");
    Check(roundTrip.pctFodder == 33 && roundTrip.pctHeavy == 66 && roundTrip.pctSuperheavy == 100,
          "saved category percentages round-trip with clamping");
    Check(roundTrip.parryPct == 20, "saved parryPct normalizes to 10-percent steps (23 -> 20)");
    Check(!roundTrip.spearEnabled, "saved spearEnabled state round-trips");
    Check(roundTrip.spearFirePct == 40, "saved spearFirePct normalizes to 5-percent steps (42 -> 40)");
    Check(roundTrip.spearParryPct == 20, "saved spearParryPct normalizes to 5-percent steps (18 -> 20)");
    Check(roundTrip.spearDodgePct == 35, "saved spearDodgePct normalizes to 5-percent steps (37 -> 35)");

    toSave.spearParryPct = 145;
    toSave.spearDodgePct = -15;
    Check(store.Save(toSave) && store.LoadOrDefault().spearParryPct == 100 &&
              store.LoadOrDefault().spearDodgePct == 0,
          "spear parry/dodge percentages clamp to [0..100]");
    Check(SurvivalShieldCore::SpearChargePointsFor(10000, 10) == 1000.0,
          "10 percent of 10000 target grants 1000 points per spear parry/dodge");
    Check(SurvivalShieldCore::SpearChargePointsFor(5000, 25) == 1250.0,
          "25 percent of 5000 target grants 1250 points");
    Check(SurvivalShieldCore::SpearChargePointsFor(10000, 0) == 0.0,
          "0 percent disables spear parry/dodge score contribution");

    toSave.spearFirePct = 120;
    Check(store.Save(toSave) && store.LoadOrDefault().spearFirePct == 80,
          "spearFirePct clamps to max 80 percent");
    toSave.spearFirePct = -10;
    Check(store.Save(toSave) && store.LoadOrDefault().spearFirePct == 0,
          "spearFirePct clamps to min 0 percent");
    Check(SurvivalShieldCore::SpearFireTickPctFor(0) == 0.0,
          "spear fire 0% disables fire ticks");
    Check(SurvivalShieldCore::SpearFireTickPctFor(40) == 0.05,
          "spear fire 40% total equals 5% per tick across 8 ticks");

    toSave.parryPct = 75;
    Check(store.Save(toSave) && store.LoadOrDefault().parryPct == 50,
          "parryPct clamps to max 50 percent");
    toSave.parryPct = -5;
    Check(store.Save(toSave) && store.LoadOrDefault().parryPct == 0,
          "parryPct clamps to min 0 percent");

    Check(SurvivalShieldCore::ParryPointsFor(100, 10) == 10.0,
          "parry 10% of 100 target is 10 points");
    Check(SurvivalShieldCore::ParryPointsFor(1800, 50) == 900.0,
          "parry 50% of 1800 target is 900 points");
    Check(SurvivalShieldCore::ParryPointsFor(2000, 0) == 0.0,
          "parry 0% disables parry credit");

    Check(BurnEngine::kTickDamagePct == 0.03,
          "burn tick deals 3% of max HP per tick");
    Check(BurnEngine::kMaxTicks == 8,
          "burn window runs 8 ticks (24% total over 4s)");
    {
        std::vector<char> dummyAi(BurnEngine::kHealthFieldOffset + sizeof(float), 0);
        float hp = 1000.0F;
        std::memcpy(dummyAi.data() + BurnEngine::kHealthFieldOffset, &hp, sizeof(hp));
        BurnEngine burnTest;
        burnTest.StartOrRefresh(dummyAi.data(), 1000.0F, 0.0);
        Check(burnTest.ActiveCount() == 0,
              "zero burn tick percentage does not start a burn");
        burnTest.StartOrRefresh(dummyAi.data(), 1000.0F,
                                SurvivalShieldCore::SpearFireTickPctFor(40));
        Check(burnTest.ActiveCount() == 1,
              "positive spear burn tick percentage starts a burn");
        burnTest.StopAll();
    }

    Check(SurvivalShieldCore::SuperchargedBashDamageFor(2000, 1000.0F, DemonCategory::Fodder) == 2000.0F,
          "fodder bash respects configured floor");
    Check(SurvivalShieldCore::SuperchargedBashDamageFor(2000, 12000.0F, DemonCategory::Heavy) == 4200.0F,
          "heavy bash deals 35% at default 2000 slider");
    Check(SurvivalShieldCore::SuperchargedBashDamageFor(2000, 25000.0F, DemonCategory::Superheavy) == 5500.0F,
          "superheavy bash deals 22% at default 2000 slider");
    Check(SurvivalShieldCore::SuperchargedBashDamageFor(2000, 130000.0F, DemonCategory::Superheavy) == 15600.0F,
          "boss bash deals 12% at default 2000 slider");
    Check(SurvivalShieldCore::SuperchargedBashDamageFor(1000, 12000.0F, DemonCategory::Heavy) == 2100.0F,
          "slider 1000 halves heavy bash scaling");
    Check(SurvivalShieldCore::SuperchargedBashDamageFor(5000, 12000.0F, DemonCategory::Heavy) == 9000.0F,
          "slider 5000 caps heavy bash scaling at 75%");
    Check(SurvivalShieldCore::SuperchargedBashDamageFor(5000, 130000.0F, DemonCategory::Superheavy) == 39000.0F,
          "boss bash deals 30% (12% * 2.5x, capped at 35%) at max 5000 slider");
    Check(SurvivalShieldCore::SuperchargedBashDamageFor(1800, 0.0F, DemonCategory::Other) == 1800.0F,
          "unreadable max health falls back to configured slider damage");

    std::filesystem::remove(filePath, error);
    std::filesystem::remove(filePath.parent_path(), error);
    std::filesystem::remove(filePath.parent_path().parent_path(), error);
    localAppData.Restore();
    std::filesystem::remove(tempRoot, error);
}

void TestModLibrary() {
    using namespace survival_shield;

    // --- ParseManifest: formato real de darkagesmod.txt ---
    const std::string manifest =
        "modinfo = {\n"
        "    name = \"Hellwalker Intro Skip\"\n"
        "    game = \"Doom The Dark Ages\"\n"
        "    author = \"Enzo\"\n"
        "    description = \"Skips the startup screens\"\n"
        "    version = \"1.0\"\n"
        "    loadPriority = 2\n"
        "    requiredVersion = 1\n"
        "}\n";
    const ModLibraryEntry parsed = ModLibrary::ParseManifest(manifest, "HellwalkerIntroSkip");
    Check(parsed.name == "Hellwalker Intro Skip", "manifest name is parsed");
    Check(parsed.author == "Enzo", "manifest author is parsed");
    Check(parsed.version == "1.0", "manifest version is parsed");
    Check(parsed.loadPriority == 2, "manifest loadPriority is parsed");
    Check(parsed.requiredVersion == 1, "manifest requiredVersion is parsed");

    // --- Manifest mínimo: sin modinfo el nombre cae a la carpeta ---
    const ModLibraryEntry minimal = ModLibrary::ParseManifest("{\n}\n", "SoloCarpeta");
    Check(minimal.name == "SoloCarpeta", "missing name falls back to the folder name");
    Check(minimal.loadPriority == 0, "missing loadPriority stays zero");

    // --- Diagnóstico: manifest roto se registra, no revienta el escaneo ---
    const ModLibraryEntry broken =
        ModLibrary::ParseManifest("modinfo = {\n    loadPriority = \"alto\"\n}\n", "Roto");
    Check(broken.error.find("loadPriority") != std::string::npos,
          "non-numeric loadPriority is reported in the diagnostic field");
    Check(broken.loadPriority == 0, "non-numeric loadPriority falls back to zero");
    const ModLibraryEntry vacio =
        ModLibrary::ParseManifest("// solo comentarios\n", "Vacio");
    Check(vacio.error.find("sin campos") != std::string::npos,
          "manifest without modinfo fields is flagged");
    Check(vacio.name == "Vacio", "flagged manifest still resolves a usable name");

    // --- Escaneo + registro persistente ---
    const auto tempRoot = std::filesystem::temp_directory_path() /
                          (L"HellwalkerModLibTest-" +
                           std::to_wstring(GetCurrentProcessId()) + L"-" +
                           std::to_wstring(GetTickCount64()));
    std::error_code error;
    std::filesystem::create_directories(tempRoot, error);
    Check(!error, "temporary mod library directory is created");
    if (error) {
        return;
    }

    const auto writeText = [](const std::filesystem::path& path, const std::string& text) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << text;
    };

    const std::string modA =
        "modinfo = {\n"
        "    name = \"Mod A\"\n"
        "    author = \" Tester \"\n"
        "    version = \"0.1\"\n"
        "    loadPriority = 5\n"
        "}\n";
    writeText(tempRoot / L"mods" / L"ModA" / L"darkagesmod.txt", modA);
    writeText(tempRoot / L"mods" / L"ModA" / L"decls" / L"uiwidget" / L"a.decl", "{}\n");
    writeText(tempRoot / L"mods" / L"ModA" / L"decls" / L"uiwidget" / L"sub" / L"b.decl", "{}\n");
    writeText(tempRoot / L"mods" / L"ModB.off" / L"darkagesmod.txt",
              "modinfo = {\n    name = \"Mod B\"\n}\n");
    // Carpeta sin manifest: no es un mod para la biblioteca.
    writeText(tempRoot / L"mods" / L"NotAMod" / L"readme.txt", "hola\n");

    ModLibrary library;
    const auto registryPath = tempRoot / L"registry" / L"modlibrary.json";
    Check(library.Scan(tempRoot / L"mods", registryPath), "first scan persists the registry");

    const auto& entries = library.Entries();
    Check(entries.size() == 2, "scan registers exactly the folders with a manifest");
    Check(!entries.empty() && entries[0].folder == "ModA",
          "higher loadPriority sorts first");
    Check(!entries.empty() && entries[0].declFiles == 2,
          "decl file count recurses into decls/");
    Check(!entries.empty() && entries[0].declTypes.size() == 1 &&
              entries[0].declTypes.at("uiwidget") == 2,
          "decl type inventory groups files by first-level folder");
    Check(entries[0].error.empty(), "valid manifest carries no diagnostic");
    Check(!entries.empty() && entries[0].enabled, "folder without .off suffix is enabled");
    const auto entryB = std::find_if(entries.begin(), entries.end(), [](const ModLibraryEntry& e) {
        return e.folder == "ModB.off";
    });
    Check(entryB != entries.end() && !entryB->enabled, ".off folder is registered as disabled");
    Check(entryB != entries.end() && entryB->present, ".off folder is still present on disk");
    Check(entryB != entries.end() && !entryB->firstSeen.empty(),
          "firstSeen timestamp is recorded");

    // --- Manifest roto: queda registrado con diagnóstico, sin caer ---
    writeText(tempRoot / L"mods" / L"ModC" / L"darkagesmod.txt",
              "modinfo = {\n    name = \"Mod C\"\n    loadPriority = alto\n}\n");
    ModLibrary withBroken;
    Check(withBroken.Scan(tempRoot / L"mods", registryPath),
          "scan survives a broken manifest");
    const auto entryC = std::find_if(withBroken.Entries().begin(),
                                     withBroken.Entries().end(),
                                     [](const ModLibraryEntry& e) { return e.folder == "ModC"; });
    Check(entryC != withBroken.Entries().end() && entryC->name == "Mod C",
          "broken manifest keeps the mod registered");
    Check(entryC != withBroken.Entries().end() &&
              entryC->error.find("loadPriority") != std::string::npos,
          "broken field is reported in the diagnostic");

    // --- Renombrar ModC -> ModC.off reutiliza su entrada (sin duplicados .off) ---
    std::filesystem::rename(tempRoot / L"mods" / L"ModC", tempRoot / L"mods" / L"ModC.off", error);
    Check(!error, "renaming ModC to ModC.off succeeds");
    ModLibrary afterDisable;
    Check(afterDisable.Scan(tempRoot / L"mods", registryPath),
          "scan after .off rename persists the registry");
    Check(afterDisable.Entries().size() == 3,
          ".off rename updates existing entry instead of creating a duplicate");
    const auto entryCOff = std::find_if(afterDisable.Entries().begin(),
                                        afterDisable.Entries().end(),
                                        [](const ModLibraryEntry& e) { return e.folder == "ModC.off"; });
    Check(entryCOff != afterDisable.Entries().end() && !entryCOff->enabled && entryCOff->present,
          "renamed .off mod is marked disabled and present");

    // --- Rescan tras borrar ModA: sigue en la biblioteca como dado de baja ---
    std::filesystem::remove_all(tempRoot / L"mods" / L"ModA", error);
    ModLibrary rescanned;
    Check(rescanned.Scan(tempRoot / L"mods", registryPath), "second scan persists the registry");
    const auto& kept = rescanned.Entries();
    Check(kept.size() == 3, "removed mod is retained by the library");
    const auto keptA = std::find_if(kept.begin(), kept.end(), [](const ModLibraryEntry& e) {
        return e.folder == "ModA";
    });
    Check(keptA != kept.end() && !keptA->present, "removed mod is marked as not present");
    Check(keptA != kept.end() && keptA->name == "Mod A", "removed mod keeps its manifest data");

    // --- El JSON del registro se puede releer con las mismas entradas ---
    std::string registryJson;
    {
        std::ifstream registryFile(registryPath, std::ios::binary);
        registryJson.assign((std::istreambuf_iterator<char>(registryFile)),
                            std::istreambuf_iterator<char>());
    }
    Check(registryJson.find("\"folder\": \"ModB.off\"") != std::string::npos,
          "registry JSON contains the disabled mod");
    ModLibrary reloaded;
    Check(reloaded.Scan(tempRoot / L"mods" / L"nonexistent", registryPath),
          "registry re-scan tolerates a missing mods directory");
    bool reloadedSeesModB = false;
    for (const auto& entry : reloaded.Entries()) {
        if (entry.folder == "ModB.off" && entry.name == "Mod B" && !entry.enabled) {
            reloadedSeesModB = true;
        }
    }
    Check(reloadedSeesModB, "registry round-trips through modlibrary.json");

    std::filesystem::remove_all(tempRoot, error);
}

void TestDeclReader() {
    using namespace survival_shield;

    // Formato real de un uiwidget de pantalla de arranque.
    const std::string declText =
        "{\n"
        "\tinherit = \"ui/base/menu_screen\";\n"
        "\tedit = {\n"
        "\t\tclass = \"idUIWidget_Menu_Fixed_Time_Start_Screen\";\n"
        "\t\tmodel = {\n"
        "\t\t\tclassName = \"idUIWidgetModel_Menu_Fixed_Time_Start_Screen\";\n"
        "\t\t\tobject = {\n"
        "\t\t\t\tduration = 1;\n"
        "\t\t\t\t// comentario ignorado\n"
        "\t\t\t\tgeneralLaunchTargetScreen = \"start\";\n"
        "\t\t\t}\n"
        "\t\t}\n"
        "\t\tchildWidgets = {\n"
        "\t\t\tnum = 1;\n"
        "\t\t\titem[0] = {\n"
        "\t\t\t\tmodelBindings = { \"icon\" = \"displayMedia\"; }\n"
        "\t\t\t}\n"
        "\t\t}\n"
        "\t}\n"
        "}\n";
    DeclInfo parsed;
    Check(DeclReader::ParseText(declText, &parsed), "well-formed decl parses");
    Check(parsed.inherit == "ui/base/menu_screen", "root inherit is captured");
    Check(parsed.className == "idUIWidget_Menu_Fixed_Time_Start_Screen",
          "edit.class is captured");
    bool hasDuration = false;
    for (const auto& prop : parsed.props) {
        if (prop == "edit.model.object.duration") {
            hasDuration = true;
        }
    }
    Check(hasDuration, "nested property path under edit is flattened");
    Check(parsed.props.size() >= 6, "all scalar properties are listed");

    DeclInfo garbage;
    Check(!DeclReader::ParseText("esto no es un decl", &garbage),
          "text without a root block is rejected");

    // --- Decl "plana" (sin llaves raíz), formato real de entityDef syncmelee ---
    const std::string flatDecl =
        "inherit = \"entityDef/syncmelee/base\";\n"
        "expandInheritance = true;\n"
        "systemVars = {\n"
        "\tentityType = \"idSyncEntity\";\n"
        "}\n"
        "edit = {\n"
        "\tsyncAnim = \"animweb/syncmelee/playervsai/tyrant/null/null\";\n"
        "\tparticipants = {\n"
        "\t\tnum = 10;\n"
        "\t\titem[0] = {\n"
        "\t\t\tattachJointName = \"attach00\";\n"
        "\t\t}\n"
        "\t}\n"
        "}\n";
    DeclInfo flat;
    Check(DeclReader::ParseText(flatDecl, &flat), "flat decl without root braces parses");
    Check(flat.inherit == "entityDef/syncmelee/base", "flat decl inherit is captured");
    bool hasSyncAnim = false;
    for (const auto& prop : flat.props) {
        if (prop == "edit.syncAnim") {
            hasSyncAnim = true;
        }
    }
    Check(hasSyncAnim, "flat decl edit properties are flattened");
}

void TestModLibraryDeclFichas() {
    using namespace survival_shield;

    const auto tempRoot = std::filesystem::temp_directory_path() /
                          (L"HellwalkerDeclFichasTest-" +
                           std::to_wstring(GetCurrentProcessId()) + L"-" +
                           std::to_wstring(GetTickCount64()));
    std::error_code error;
    std::filesystem::create_directories(tempRoot, error);
    if (error) {
        return;
    }

    const auto writeText = [](const std::filesystem::path& path, const std::string& text) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << text;
    };

    const std::string bethesdaDecl =
        "{\n"
        "\tinherit = \"ui/base/menu_screen\";\n"
        "\tedit = {\n"
        "\t\tclass = \"idUIWidget_Menu_Fixed_Time_Start_Screen\";\n"
        "\t\tmodel = { className = \"X\"; object = { duration = 1; } }\n"
        "\t}\n"
        "}\n";

    // Dos mods activos que tocan el MISMO decl: solape.
    writeText(tempRoot / L"mods" / L"ModA" / L"darkagesmod.txt",
              "modinfo = {\n    name = \"Mod A\"\n    loadPriority = 2\n}\n");
    writeText(tempRoot / L"mods" / L"ModA" / L"decls" / L"uiwidget" / L"shared.decl",
              bethesdaDecl);
    writeText(tempRoot / L"mods" / L"ModB" / L"darkagesmod.txt",
              "modinfo = {\n    name = \"Mod B\"\n    loadPriority = 1\n}\n");
    writeText(tempRoot / L"mods" / L"ModB" / L"decls" / L"uiwidget" / L"shared.decl",
              bethesdaDecl);
    // Y un decl propio de ModB sin solape.
    writeText(tempRoot / L"mods" / L"ModB" / L"decls" / L"setting" / L"own.decl",
              "{ edit = { propertyName = \"ownProp\"; } }\n");

    ModLibrary library;
    const auto registryPath = tempRoot / L"modlibrary.json";
    Check(library.Scan(tempRoot / L"mods", registryPath), "decl ficha scan persists");

    const auto& conflicts = library.Conflicts();
    Check(conflicts.size() == 1, "exactly one decl overlap is detected");
    if (!conflicts.empty()) {
        Check(conflicts[0].decl == "uiwidget/shared",
              "overlap key is decl type plus path without extension");
        // Orden por prioridad: ModA (2) antes que ModB (1).
        Check(conflicts[0].mods.size() == 2 && conflicts[0].mods[0] == "ModA" &&
                  conflicts[0].mods[1] == "ModB",
              "overlap lists mods ordered by load priority");
        // Ambos tocan edit.model.object.duration en el mismo decl.
        const auto sharedDuration = std::find(conflicts[0].props.begin(),
                                              conflicts[0].props.end(),
                                              "edit.model.object.duration");
        Check(sharedDuration != conflicts[0].props.end(),
              "property intersection reports the shared edited path");
    }

    const auto entryB = std::find_if(library.Entries().begin(), library.Entries().end(),
                                     [](const ModLibraryEntry& e) { return e.folder == "ModB"; });
    Check(entryB != library.Entries().end() && entryB->decls.size() == 2,
          "mod fichas include every decl file");
    const auto own = std::find_if(entryB->decls.begin(), entryB->decls.end(),
                                  [](const DeclInfo& d) { return d.type == "setting"; });
    Check(own != entryB->decls.end() && own->name == "own" &&
              own->className.empty(),
          "setting decl ficha has no class and its path has no extension");
    bool hasDuration = false;
    for (const auto& decl : entryB->decls) {
        for (const auto& prop : decl.props) {
            if (prop == "edit.model.object.duration") {
                hasDuration = true;
            }
        }
    }
    Check(hasDuration, "ficha props survive the scan round-trip");

    // El JSON del registro trae decls y conflictos legibles.
    std::ifstream registryFile(registryPath, std::ios::binary);
    const std::string registryJson((std::istreambuf_iterator<char>(registryFile)),
                                   std::istreambuf_iterator<char>());
    registryFile.close();
    Check(registryJson.find("\"decls\": [") != std::string::npos &&
              registryJson.find("\"conflicts\": [") != std::string::npos,
          "registry JSON contains decl fichas and conflicts sections");

    // Re-lectura del registro: desaparecido ModA, el solape se poda.
    std::filesystem::remove_all(tempRoot / L"mods" / L"ModA", error);
    ModLibrary rescanned;
    rescanned.Scan(tempRoot / L"mods", registryPath);
    Check(rescanned.Conflicts().empty(),
          "overlap is dropped once only one side remains");

    std::filesystem::remove_all(tempRoot, error);
}

void TestModsMenu() {
    using namespace survival_shield;

    // --- menuId: regla compartida con generate_mods_menu.ps1 (sin prefijo;
    // el prefijo game/modslist_ lo agregan el generador y el bridge) ---
    Check(MenuIdForFolder("HellwalkerIntroSkip") == "hellwalkerintroskip",
          "folder name sanitizes to lowercase id");
    Check(MenuIdForFolder("Mod  B--2") == "mod_b_2",
          "separators collapse and borders trim");
    Check(MenuIdForFolder("...") == "mod",
          "empty after sanitize falls back to mod");
    Check(MenuIdForFolder("ModB.off") == "modb",
          "disabled suffix is stripped so the row id is toggle-stable");
    Check(MenuIdForFolder("ModB.DISABLED") == "modb",
          "disabled suffix strip is case-insensitive");

    // --- registro de filas (menuId -> carpeta + estado) ---
    std::map<std::string, std::pair<std::string, bool>> rows;
    rows["modb"] = {"ModB", true};
    ModsMenuSetRows(rows);
    std::string folder;
    bool enabledNow = false;
    Check(ModsMenuLookupRow(L"modb", &folder, &enabledNow) && folder == "ModB" &&
              enabledNow,
          "row registry resolves menuId to folder and state");
    bool missed = ModsMenuLookupRow(L"modslist_unknown", nullptr, nullptr);
    Check(!missed, "unknown menuId does not resolve");

    // --- estado deseado persistente ---
    const auto tempRoot = std::filesystem::temp_directory_path() /
                          (L"HellwalkerModsMenuTest-" +
                           std::to_wstring(GetCurrentProcessId()) + L"-" +
                           std::to_wstring(GetTickCount64()));
    std::error_code error;
    std::filesystem::create_directories(tempRoot, error);
    if (error) {
        return;
    }
    const auto statePath = tempRoot / L"mods_menu_state.json";

    bool out = true;
    ModsMenuGetDesired("ModB", false, &out);
    Check(!out, "without a stored desired state the scan fallback applies");
    Check(ModsMenuSetDesired("ModB", false, statePath), "desired state persists to disk");
    ModsMenuGetDesired("ModB", true, &out);
    Check(!out, "stored desired state overrides the fallback");
    ModsMenuGetDesired("ModC", true, &out);
    Check(out, "unrelated folder keeps its fallback");

    const auto loaded = ModsMenuLoadDesired(statePath);
    Check(loaded.size() == 1 && loaded.count("ModB") == 1 && !loaded.at("ModB"),
          "state file round-trips");

    Check(ModsMenuSetDesired("ModB.off", false, statePath),
          "setting with .off suffix normalizes to base key");
    Check(ModsMenuLookupRow(L"modb", nullptr, nullptr) &&
              (ModsMenuGetDesired("ModB", true, &out), !out),
          "lookup by base folder sees state written with .off suffix");

    const auto preloadedPath = tempRoot / L"mods_menu_state_init.json";
    {
        std::ofstream file(preloadedPath, std::ios::binary | std::ios::trunc);
        file << "{\n  \"ModX.off\": false,\n  \"ModY\": true\n}\n";
    }
    ModsMenuInitializeDesired(preloadedPath);
    ModsMenuGetDesired("ModX", true, &out);
    Check(!out, "initialized desired state preserves false entry");
    ModsMenuGetDesired("ModY", false, &out);
    Check(out, "initialized desired state preserves true entry");
    Check(ModsMenuSetDesired("ModZ", false, preloadedPath),
          "adding new entry persists alongside initialized entries");
    const auto reloadedInit = ModsMenuLoadDesired(preloadedPath);
    Check(reloadedInit.count("ModX") == 1 && !reloadedInit.at("ModX") &&
              reloadedInit.count("ModY") == 1 && reloadedInit.at("ModY") &&
              reloadedInit.count("ModZ") == 1 && !reloadedInit.at("ModZ"),
          "initialized entries survive saving a new toggle");

    std::filesystem::remove_all(tempRoot, error);
}

void TestDlcDetector() {
    using namespace survival_shield;

    const auto tempRoot = std::filesystem::temp_directory_path() /
                          (L"HellwalkerDlcTest-" +
                           std::to_wstring(GetCurrentProcessId()) + L"-" +
                           std::to_wstring(GetTickCount64()));
    std::error_code error;
    std::filesystem::create_directories(tempRoot, error);
    Check(!error, "temporary DLC test directory is created");
    if (error) {
        return;
    }

    Check(!DetectDlc1FilesOnDisk(tempRoot), "game directory without base/game/dlc reports no DLC1 files");

    const auto dlcMapDir = tempRoot / L"base" / L"game" / L"dlc" / L"m15_hub";
    std::filesystem::create_directories(dlcMapDir, error);
    Check(!DetectDlc1FilesOnDisk(tempRoot), "empty base/game/dlc subfolder does not count as DLC1 installed");

    {
        std::ofstream f(dlcMapDir / L"m15_hub.resources", std::ios::binary | std::ios::trunc);
        f << "stub";
    }
    Check(DetectDlc1FilesOnDisk(tempRoot), "presence of m15_hub.resources detects DLC1 files on disk");

    // Persistence round-trip
    const auto stateFile = tempRoot / L"dlc_state.json";
    DlcState saved{};
    saved.known = true;
    saved.dlc1Owned = false;
    saved.hadDlc1Files = true;
    saved.source = "engine_entitlement";
    Check(SaveDlcState(stateFile, saved), "dlc_state.json saves atomically");
    const DlcState loaded = LoadDlcState(stateFile);
    Check(loaded.known && !loaded.dlc1Owned && loaded.hadDlc1Files &&
              loaded.source == "engine_entitlement",
          "dlc_state.json round-trips NOT_OWNED state with disk flag");

    saved.dlc1Owned = true;
    saved.source = "live_dlc1_map";
    Check(SaveDlcState(stateFile, saved), "dlc_state.json updates cleanly");
    const DlcState reloaded = LoadDlcState(stateFile);
    Check(reloaded.known && reloaded.dlc1Owned && reloaded.source == "live_dlc1_map",
          "dlc_state.json round-trips OWNED state");

    // Resolution truth table
    Check(ResolveDlc1Availability(true, true, false, false),
          "verified engine ownership enables DLC1 even without disk flag");
    Check(!ResolveDlc1Availability(true, false, true, false),
          "verified engine non-ownership disables DLC1 even if files exist on disk");
    Check(ResolveDlc1Availability(false, false, true, false),
          "unverified engine falls back to disk presence (true)");
    Check(!ResolveDlc1Availability(false, false, false, false),
          "unverified engine falls back to disk presence (false)");
    Check(ResolveDlc1Availability(true, false, false, true),
          "actively playing a DLC1 map always enables DLC1 features");

    std::filesystem::remove_all(tempRoot, error);
}

void TestPurgaMode() {
    using namespace survival_shield;

    // 1) Slot key normalization
    Check(NormalizePurgaSlotKey("  save_slot_0 \n") == "SAVE_SLOT_0",
          "slot key trims whitespace and uppercases");
    Check(NormalizePurgaSlotKey("").empty(), "empty slot key stays empty");

    // 2) Entity name normalization
    Check(NormalizePurgaEntityName("ai/heavy/leader/battleknight_1") ==
              "ai/heavy/leader/battleknight",
          "strips numeric instance suffix");
    Check(NormalizePurgaEntityName("ai/heavy/leader/pinky_rider_tier1_2") ==
              "ai/heavy/leader/pinky_rider_tier1",
          "preserves tier1 suffix while stripping _2 instance number");
    Check(NormalizePurgaEntityName("entityDef/ai/behemoth/vagary_boss_3.decl") ==
              "ai/behemoth/vagary_boss",
          "normalizes decl prefix and extension");

    // 3) Purga boss/champion/leader classification: INCLUSIONS
    const char* shouldClone[] = {
        "ai/fodder/champion/soldier_shield_tier1_1",
        "ai/fodder/soldier/soldier_shield_chaingun_champion_2",
        "ai/heavy/champion/arachnotron_chaingun_1",
        "ai/heavy/champion/arachnotron_armored_1",
        "ai/heavy/champion/mancubus_mortar_1",
        "ai/heavy/champion/mancubus_fire_1",
        "ai/heavy/champion/pinky_rider_tier2_1",
        "ai/superheavy/champion/tyrant_1",
        "ai/heavy/leader/acolyte_1",
        "ai/heavy/leader/battleknight_1",
        "ai/heavy/leader/mancubus_fire_1",
        "ai/heavy/leader/pinky_rider_tier1_1",
        "ai/heavy/leader/pinky_rider_tier2_1",
        "ai/heavy/leader/revenant_blood_1",
        "ai/superheavy/leader/agaddon_hunter_1",
        "ai/superheavy/leader/agaddon_hunter_boss_1",
        "ai/superheavy/leader/komodo_1",
        "ai/superheavy/leader/komodo_boss_1",
        "ai/superheavy/leader/tyrant_1",
        "ai/behemoth/vagary_boss_1",
        "ai3_ai_behemoth_vagary_boss_1",
        "ai3_ai_heavy_champion_mancubus_fire_1",
        "ai3_ai_heavy_leader_battleknight_1",
        "ai3_ai_superheavy_leader_komodo_boss_1",
    };
    for (const char* name : shouldClone) {
        Check(ShouldClonePurgaBoss(name, false), name);
    }

    // Dynamically empowered regular demons should also clone
    Check(ShouldClonePurgaBoss("ai/heavy/cyberdemon_1", true),
          "dynamically empowered heavy demon clones");
    Check(!ShouldClonePurgaBoss("ai/heavy/cyberdemon_1", false),
          "non-empowered regular heavy demon does not clone");
    Check(!ShouldClonePurgaBoss("ai/fodder/imp_1", false),
          "regular fodder demon does not clone");

    // 4) STRICT EXCLUSIONS: scripted story bosses, Titans, mounts, clones, turrets, hazards
    const char* mustExclude[] = {
        "ai/boss/kreed_maykr_1",
        "ai/boss/kreed_maykr_phase_two_1",
        "ai/boss/prince_ahzrak_1",
        "ai/boss/prince_ahzrak_phase_two_1",
        "ai/boss/prince_enhanced_1",
        "ai/boss/prince_winged_1",
        "ai/boss/prince_winged_final_phase_1",
        "ai/boss/witch_1",
        "ai/boss/cthulhu_mecha_1",
        "ai/boss/cthulhu_mecha/cthulhu_mecha_clone_1",
        "ai/titan/serf_1",
        "ai/titan/serf_tier1_tutorial_1",
        "ai/titan/cacodemon_giant_dragon_1",
        "ai/titan/lostsoul_giant_1",
        "ai/default_titan_1",
        "ai/heavy/leader/pinky_rider_mount_1",
        "ai/heavy/acolyte/acolyte_clone_1",
        "ai/superheavy/turret/tyrant_1",
        "ai/behemoth/turret/vagary_1",
        "ai/ambient/buffpod_1",
        "ai/superheavy/tyrant/power_stomp_spike_target_leader_1",
        "ai/superheavy/tyrant/stomp_spike_clip_leader_1",
        "ai/superheavy/agaddon_hunter/shield_large_1",
        "ai3_ai_boss_witch_1",
        "ai3_ai_boss_prince_ahzrak_1",
        "ai3_ai_titan_serf_1",
    };
    for (const char* name : mustExclude) {
        Check(!ShouldClonePurgaBoss(name, false), name);
        Check(!ShouldClonePurgaBoss(name, true), name);
    }

    // 5) PurgaSlotStore persistence + pending new-game binding
    const auto tempRoot = std::filesystem::temp_directory_path() /
                          (L"HellwalkerPurgaTest-" +
                           std::to_wstring(GetCurrentProcessId()) + L"-" +
                           std::to_wstring(GetTickCount64()));
    std::error_code error;
    std::filesystem::create_directories(tempRoot, error);
    Check(!error, "temp purga store dir created");
    const auto storePath = (tempRoot / L"purga_slots.json").wstring();

    {
        PurgaSlotStore store(storePath);
        Check(!store.IsSlotPurga("SAVE_SLOT_0"), "unknown slot defaults to non-Purga");
        Check(store.SetSlotPurga("save_slot_1", true), "setting slot 1 Purga succeeds");
        Check(store.IsSlotPurga("SAVE_SLOT_1"), "slot 1 reads back as Purga");
        Check(!store.IsSlotPurga("SAVE_SLOT_0"), "slot 0 stays untouched");

        store.SetPendingNewGamePurga(true);
        Check(store.HasPendingNewGamePurga(), "pending Purga flag active");
        bool applied = false;
        Check(store.ConsumePendingIfApplicable("save_slot_2", &applied) && applied,
              "pending Purga binds cleanly to slot 2");
        Check(!store.HasPendingNewGamePurga(), "pending flag clears after consumption");
        Check(store.IsSlotPurga("SAVE_SLOT_2"), "slot 2 is now Purga");
    }

    {
        PurgaSlotStore reloaded(storePath);
        Check(reloaded.Load(), "purga_slots.json reloads cleanly from disk");
        Check(!reloaded.IsSlotPurga("SAVE_SLOT_0"), "reloaded slot 0 is non-Purga");
        Check(reloaded.IsSlotPurga("SAVE_SLOT_1"), "reloaded slot 1 is Purga");
        Check(reloaded.IsSlotPurga("SAVE_SLOT_2"), "reloaded slot 2 is Purga");

        // Overwriting slot 1 with a normal difficulty disables Purga for slot 1 only
        reloaded.SetPendingNewGamePurga(false);
        bool applied = true;
        Check(reloaded.ConsumePendingIfApplicable("SAVE_SLOT_1", &applied) && !applied,
              "pending non-Purga clears slot 1");
        Check(!reloaded.IsSlotPurga("SAVE_SLOT_1"), "slot 1 cleared to non-Purga");
        Check(reloaded.IsSlotPurga("SAVE_SLOT_2"), "slot 2 still Purga");
        Check(reloaded.GetSlotTier("SAVE_SLOT_2") == PurgaTier::Purga,
              "legacy boolean true loads as PurgaTier::Purga");

        // Juicio Final tier persistence + pending binding
        reloaded.SetPendingNewGameTier(PurgaTier::JuicioFinal);
        Check(reloaded.HasPendingNewGamePurga(), "pending Juicio Final marks pending Purga active");
        PurgaTier appliedTier = PurgaTier::None;
        Check(reloaded.ConsumePendingTierIfApplicable("GAME-AUTOSAVE5", &appliedTier) &&
                  appliedTier == PurgaTier::JuicioFinal,
              "pending Juicio Final binds to slot");
        Check(reloaded.IsSlotPurga("GAME-AUTOSAVE5") &&
                  reloaded.GetSlotTier("GAME-AUTOSAVE5") == PurgaTier::JuicioFinal,
              "Juicio Final slot acts as active Purga tier");
    }

    {
        PurgaSlotStore reloaded2(storePath);
        Check(reloaded2.Load(), "purga_slots.json reloads Juicio Final tier cleanly");
        Check(reloaded2.GetSlotTier("SAVE_SLOT_2") == PurgaTier::Purga,
              "Purga tier survives reload");
        Check(reloaded2.GetSlotTier("GAME-AUTOSAVE5") == PurgaTier::JuicioFinal,
              "Juicio Final tier survives reload");
    }

    // 6) PurgaRewardStore (Base Campaign completion + debugUnlockAll)
    {
        const auto rewardPath = (tempRoot / L"purga_rewards.json").wstring();
        PurgaRewardStore rewards(rewardPath);
        Check(!rewards.Load() && std::filesystem::exists(rewardPath),
              "missing purga_rewards.json writes default locked file");
        Check(!rewards.IsHellwalkerUnlocked() && !rewards.IsHellwalkerGoldUnlocked(),
              "both reward skins start locked");

        // DLC1 and standard difficulties must never unlock rewards
        Check(!rewards.OnBaseCampaignCompleted(PurgaTier::None, "game/sp/m14_hell_boss/m14_hell_boss"),
              "non-Purga campaign completion unlocks nothing");
        Check(!rewards.OnBaseCampaignCompleted(PurgaTier::JuicioFinal, "game/dlc/m22_master_arenas/m22_master_arenas"),
              "DLC1 campaign completion unlocks nothing");
        Check(!rewards.IsHellwalkerUnlocked() && !rewards.IsHellwalkerGoldUnlocked(),
              "skins stay locked after non-qualifying completions");

        // Completing Base Campaign on Purga unlocks Hellwalker ONLY
        Check(rewards.OnBaseCampaignCompleted(PurgaTier::Purga, "game/sp/m14_hell_boss/m14_hell_boss"),
              "Base Campaign Purga completion triggers unlock");
        Check(rewards.IsHellwalkerUnlocked() && !rewards.IsHellwalkerGoldUnlocked(),
              "Purga unlocks Hellwalker only (not Hellwalker Dorado)");

        // Completing Base Campaign on Juicio Final unlocks BOTH
        Check(rewards.OnBaseCampaignCompleted(PurgaTier::JuicioFinal, "game/sp/m14_hell_boss/m14_hell_boss"),
              "Base Campaign Juicio Final completion triggers gold unlock");
        Check(rewards.IsHellwalkerUnlocked() && rewards.IsHellwalkerGoldUnlocked(),
              "Juicio Final unlocks both Hellwalker and Hellwalker Dorado");

        PurgaRewardStore reloadedRewards(rewardPath);
        Check(reloadedRewards.Load() &&
                  reloadedRewards.IsHellwalkerUnlocked() &&
                  reloadedRewards.IsHellwalkerGoldUnlocked(),
              "reward unlocks persist to purga_rewards.json");

        // debugUnlockAll test override
        const auto debugPath = (tempRoot / L"purga_rewards_debug.json").wstring();
        {
            std::ofstream f(debugPath);
            f << "{\n  \"purgaCompleted\": false,\n  \"juicioFinalCompleted\": false,\n  \"debugUnlockAll\": true\n}\n";
        }
        PurgaRewardStore dbg(debugPath);
        Check(dbg.Load() && dbg.IsHellwalkerUnlocked() && dbg.IsHellwalkerGoldUnlocked(),
              "debugUnlockAll unlocks both skins immediately without campaign saves");
    }

    std::filesystem::remove_all(tempRoot, error);
}

void TestPurgaTwinLeaders() {
    using namespace survival_shield;

    // 1) Demonic Essence perk name matching (Base + DLC1 Health / Armor / Ammo)
    Check(IsDemonicEssencePerkName("perk/slayer/essence/health/max_health_tier_1"),
          "matches Base health essence perk");
    Check(IsDemonicEssencePerkName("perk/slayer/essence/armor/max_armor_tier_2"),
          "matches Base armor essence perk");
    Check(IsDemonicEssencePerkName("perk/slayer/essence/ammo/shells_tier_1"),
          "matches Base ammo essence perk");
    Check(IsDemonicEssencePerkName(L"PERK\\SLAYER\\ESSENCE\\DLC\\MAX_HEALTH_PLUS_25"),
          "matches DLC1 essence perk case-insensitively with backslashes");
    Check(!IsDemonicEssencePerkName("perk/slayer/shield/saw_upgrade"),
          "non-essence shield perk is ignored");
    Check(!IsDemonicEssencePerkName("perk/slayer/weapon/shotgun_burn"),
          "non-essence weapon perk is ignored");

    // 2) Execute Twin #1 (orig) then Execute Twin #2 (twin):
    {
        PurgaTwinCoordinator coord;
        int origObj = 1, twinObj = 2, perkCompObj = 3, perkDeclObj = 4;
        void* origAi = &origObj;
        void* twinAi = &twinObj;
        void* perkComp = &perkCompObj;
        void* perkDecl = &perkDeclObj;
        bool origAlive = true;
        bool twinAlive = true;
        auto isAlive = [&](void* p) { return p == origAi ? origAlive : (p == twinAi ? twinAlive : false); };

        coord.RegisterPair(origAi, twinAi, "ai4_ai_heavy_leader_battleknight_1");
        Check(coord.ActivePairCount() == 1U, "pair registered");

        void* sib = nullptr;
        Check(coord.OnKillAllInEncounter(origAi, 1.0F, 2.0F, 3.0F, 7, 1000ULL, isAlive, &sib) ==
                  PurgaTwinDecision::Suppress && sib == twinAi,
              "1st twin ae_killAllAIInCurrentEncounter suppressed while 2nd twin lives");
        Check(coord.OnRaiseUserFlag(origAi, "leader_dead", 1005ULL, isAlive, &sib) ==
                  PurgaTwinDecision::Suppress && sib == twinAi,
              "1st twin ae_encounter_RaiseUserFlag deferred while 2nd twin lives");
        Check(coord.OnAddEssencePerk(perkComp, perkDecl, 1, 0, 1, 0,
                                     "perk/slayer/essence/health/tier1",
                                     1010ULL, isAlive, &sib) == PurgaTwinDecision::Suppress &&
                  sib == twinAi,
              "1st twin Demonic Essence deferred while 2nd twin lives");

        origAlive = false;
        const auto r1 = coord.OnAiDead(origAi, isAlive);
        Check(!r1.replayKillAll && r1.replayUserFlags.empty() && !r1.replayEssence,
              "death of 1st twin replays nothing while 2nd twin lives");

        Check(coord.OnKillAllInEncounter(twinAi, 1.0F, 2.0F, 3.0F, 7, 9000ULL, isAlive, &sib) ==
                  PurgaTwinDecision::Allow && sib == origAi,
              "2nd twin ae_killAllAIInCurrentEncounter allowed after 1st twin died");
        Check(coord.OnRaiseUserFlag(twinAi, "leader_dead", 9005ULL, isAlive, &sib) ==
                  PurgaTwinDecision::Allow,
              "2nd twin ae_encounter_RaiseUserFlag allowed");
        Check(coord.OnAddEssencePerk(perkComp, perkDecl, 1, 0, 1, 0,
                                     "perk/slayer/essence/health/tier1",
                                     9010ULL, isAlive) == PurgaTwinDecision::Allow,
              "2nd twin Demonic Essence granted ONCE");
        Check(coord.OnAddEssencePerk(perkComp, perkDecl, 1, 0, 1, 0,
                                     "perk/slayer/essence/health/tier1",
                                     9020ULL, isAlive) == PurgaTwinDecision::Suppress,
              "duplicate Demonic Essence strictly blocked");

        twinAlive = false;
        const auto r2 = coord.OnAiDead(twinAi, isAlive);
        Check(!r2.replayKillAll && r2.replayUserFlags.empty() && !r2.replayEssence,
              "OnAiDead(twin2) does not duplicate already-executed KillAll/Flags/Essence");
        Check(coord.ActivePairCount() == 0U, "no active pairs remain");
    }

    // 3) Root anim-logic event logicLibrary:ai/leader_events:giveEssence (0x51A607D3)
    {
        Check(IsLeaderGiveEssenceEvent(kLeaderGiveEssenceEventId,
                                       "idDeclLogicLibrary:ai/leader_events"),
              "matches canonical ai/leader_events giveEssence event");
        Check(IsLeaderGiveEssenceEvent(kLeaderGiveEssenceEventId, "AI\\LEADER_EVENTS"),
              "matches case-insensitive backslash leader_events decl");
        Check(IsLeaderGiveEssenceEvent(kLeaderGiveEssenceEventId, ""),
              "matches giveEssence when declName omitted");
        Check(!IsLeaderGiveEssenceEvent(0x12345678U, "ai/leader_events"),
              "rejects unrelated eventId");
        Check(!IsLeaderGiveEssenceEvent(kLeaderGiveEssenceEventId, "ai/other_events"),
              "rejects unrelated logic library decl");

        PurgaTwinCoordinator coord;
        int origObj = 41, twinObj = 42, logicSysObj = 43, declObj = 44, perkCompObj = 45, perkDeclObj = 46;
        void* origAi = &origObj;
        void* twinAi = &twinObj;
        bool origAlive = true;
        bool twinAlive = true;
        auto isAlive = [&](void* p) { return p == origAi ? origAlive : (p == twinAi ? twinAlive : false); };

        coord.RegisterPair(origAi, twinAi, "ai/heavy/leader/baron");
        void* sib = nullptr;
        Check(coord.OnLeaderGiveEssence(&logicSysObj, origAi, &declObj, kLeaderGiveEssenceEventId,
                                        1000ULL, isAlive, &sib) == PurgaTwinDecision::Suppress &&
                  sib == twinAi,
              "1st twin giveEssence suppressed while 2nd twin lives");
        origAlive = false;
        const auto r1 = coord.OnAiDead(origAi, isAlive);
        Check(!r1.replayGiveEssence && !r1.replayEssence,
              "1st twin death replays no giveEssence while 2nd twin lives");

        Check(coord.OnLeaderGiveEssence(&logicSysObj, twinAi, &declObj, kLeaderGiveEssenceEventId,
                                        8000ULL, isAlive, &sib) == PurgaTwinDecision::Allow &&
                  sib == origAi,
              "2nd twin giveEssence allowed ONCE after 1st twin died");
        Check(coord.OnAddEssencePerk(&perkCompObj, &perkDeclObj, 1, 0, 0, 0,
                                     "perk/slayer/essence/ammo_shells_capacity_1",
                                     8005ULL, isAlive) == PurgaTwinDecision::Allow,
              "2nd twin AddPerk inside giveEssence allowed ONCE");
        Check(coord.OnLeaderGiveEssence(&logicSysObj, twinAi, &declObj, kLeaderGiveEssenceEventId,
                                        8010ULL, isAlive) == PurgaTwinDecision::Suppress,
              "duplicate giveEssence on same twin pair strictly blocked");
        twinAlive = false;
        const auto r2 = coord.OnAiDead(twinAi, isAlive);
        Check(!r2.replayGiveEssence && !r2.replayEssence,
              "OnAiDead(twin2) does not replay already-executed giveEssence");

        // Twin #1 shot to death -> Twin #2 heart-ripped -> immediate single grant
        PurgaTwinCoordinator coord2;
        bool o2 = true, t2 = true;
        auto isAlive2 = [&](void* p) { return p == origAi ? o2 : (p == twinAi ? t2 : false); };
        coord2.RegisterPair(origAi, twinAi, "ai/heavy/leader/mancubus_fire");
        o2 = false;
        coord2.OnAiDead(origAi, isAlive2);
        Check(coord2.OnLeaderGiveEssence(&logicSysObj, twinAi, &declObj, kLeaderGiveEssenceEventId,
                                         5000ULL, isAlive2) == PurgaTwinDecision::Allow,
              "2nd twin giveEssence allowed when 1st twin was shot to death");
        Check(coord2.OnAddEssencePerk(&perkCompObj, &perkDeclObj, 1, 0, 0, 0,
                                      "perk/slayer/essence/armor_1",
                                      5005ULL, isAlive2) == PurgaTwinDecision::Allow,
              "2nd twin AddPerk allowed immediately after 1st twin shot-death");

        // Twin #1 heart-ripped (suppressed) -> Twin #2 shot to death -> replays giveEssence ONCE
        PurgaTwinCoordinator coord3;
        bool o3 = true, t3 = true;
        auto isAlive3 = [&](void* p) { return p == origAi ? o3 : (p == twinAi ? t3 : false); };
        coord3.RegisterPair(origAi, twinAi, "ai/superheavy/leader/komodo");
        Check(coord3.OnLeaderGiveEssence(&logicSysObj, origAi, &declObj, kLeaderGiveEssenceEventId,
                                         1000ULL, isAlive3) == PurgaTwinDecision::Suppress,
              "1st twin giveEssence stashed");
        o3 = false;
        coord3.OnAiDead(origAi, isAlive3);
        t3 = false;
        const auto r3 = coord3.OnAiDead(twinAi, isAlive3);
        Check(r3.replayGiveEssence && r3.giveEssence.valid &&
                  r3.giveEssence.logicSystem == &logicSysObj &&
                  r3.giveEssence.decl == &declObj &&
                  r3.giveEssence.eventId == kLeaderGiveEssenceEventId &&
                  !r3.replayEssence,
              "shooting 2nd twin replays stashed giveEssence ONCE");
        const auto r3Dup = coord3.OnAiDead(twinAi, isAlive3);
        Check(!r3Dup.replayGiveEssence, "second OnAiDead does not double-replay giveEssence");
    }

    // 4) Delayed Purga twin spawn readiness policy
    {
        Check(EvaluatePurgaDelayedSpawn({500ULL, 5.0F, true, false}) ==
                  PurgaDelayedSpawnAction::Wait,
              "waits before min delay even if Twin #1 moved");
        Check(EvaluatePurgaDelayedSpawn({1600ULL, 0.8F, true, false}) ==
                  PurgaDelayedSpawnAction::Wait,
              "waits after 1.5s while Twin #1 is still standing on spawner (< 2.2m)");
        Check(EvaluatePurgaDelayedSpawn({1500ULL, 2.2F, true, false}) ==
                  PurgaDelayedSpawnAction::SpawnAtPrimary,
              "spawns at primary spawner once >= 1.5s elapsed and Twin #1 cleared >= 2.2m");
        Check(EvaluatePurgaDelayedSpawn({2500ULL, 0.1F, true, true}) ==
                  PurgaDelayedSpawnAction::Wait,
              "waits before 3.5s pinned combat fallback even if damaged");
        Check(EvaluatePurgaDelayedSpawn({3500ULL, 0.1F, true, true}) ==
                  PurgaDelayedSpawnAction::SpawnPreferAlternate,
              "uses alternate-preferred fallback at >= 3.5s when Twin #1 is pinned under fire");
        Check(EvaluatePurgaDelayedSpawn({200ULL, 0.0F, false, true}) ==
                  PurgaDelayedSpawnAction::SpawnAtPrimary,
              "spawns immediately if Twin #1 dies early");
        Check(EvaluatePurgaDelayedSpawn({kPurgaTwinMaxWaitMs, 0.0F, true, false}) ==
                  PurgaDelayedSpawnAction::DropExpired,
              "drops cleanly if safety max-wait cap expires without combat or movement");
    }

    // 5) Morale Shield sync, Morale Captain death deferral + Twin #2 promotion,
    //    and universal CentralLogicDispatch giveEssence gating by handle
    {
        PurgaTwinCoordinator coord;
        int origObj = 51, twinObj = 52, encObj = 53, otherEncObj = 54;
        void* origAi = &origObj;
        void* twinAi = &twinObj;
        void* encMgr = &encObj;
        bool origAlive = true;
        bool twinAlive = true;
        auto isAlive = [&](void* p) { return p == origAi ? origAlive : (p == twinAi ? twinAlive : false); };

        constexpr std::uint32_t kOrigHandle = 0x10001234U;
        constexpr std::uint32_t kTwinHandle = 0x20005678U;
        coord.RegisterPair(origAi, twinAi, "ai/heavy/leader/pinky_rider_tier2",
                           encMgr, true, kOrigHandle, kTwinHandle);

        // BreakMoraleShield queries all living twins for encMgr
        const auto twins = coord.GetTwinsForEncounter(encMgr, isAlive);
        Check(twins.size() == 2U, "BreakMoraleShield finds both living twins in encMgr");
        Check(coord.GetTwinsForEncounter(&otherEncObj, isAlive).empty(),
              "unrelated encMgr returns no twins");

        // Twin #1 executes giveEssence via CentralLogicDispatch -> suppressed
        void* sib = nullptr;
        Check(coord.OnLeaderGiveEssenceByHandle(0x90001234U, 2000ULL, isAlive, &sib) ==
                  PurgaTwinDecision::Suppress && sib == twinAi,
              "CentralLogicDispatch suppresses 1st twin giveEssence (spawnId masked)");

        // Regular non-twin demon death while BOTH Morale Champion twins live MUST return NoAction!
        int regularSoldier = 777;
        const auto mReg = coord.OnEncounterAIKill(encMgr, &regularSoldier, isAlive, false);
        Check(mReg.action == PurgaMoraleKillAction::NoAction && mReg.survivingTwin == nullptr,
              "Notice_AIKill returns NoAction on regular non-twin demon kill (never resets morale)");

        // Twin #1 dies in Notice_AIKill -> keep encounter alive & promote Twin #2
        origAlive = false;
        const auto m1 = coord.OnEncounterAIKill(encMgr, origAi, isAlive, true);
        Check(m1.action == PurgaMoraleKillAction::SuppressCaptainDeathAndPromote &&
                  m1.survivingTwin == twinAi,
              "Notice_AIKill suppresses moraleCaptainDead on 1st twin and promotes Twin #2");

        // Regular demon death while ONLY Twin #2 lives MUST STILL return NoAction!
        const auto mReg2 = coord.OnEncounterAIKill(encMgr, &regularSoldier, isAlive, false);
        Check(mReg2.action == PurgaMoraleKillAction::NoAction && mReg2.survivingTwin == nullptr,
              "Notice_AIKill returns NoAction on regular demon kill while Twin #2 lives");

        // Unresolved killedAi (nullptr) when vanilla raised captainDeadFlagWasSet -> still protects Twin #2
        const auto mUnres = coord.OnEncounterAIKill(encMgr, nullptr, isAlive, true);
        Check(mUnres.action == PurgaMoraleKillAction::SuppressCaptainDeathAndPromote &&
                  mUnres.survivingTwin == twinAi,
              "Notice_AIKill fallback promotes Twin #2 if killedAi unresolved but captainDead was set");

        // Twin #2 executes giveEssence -> allowed ONCE
        Check(coord.OnLeaderGiveEssenceByHandle(kTwinHandle, 12000ULL, isAlive, &sib) ==
                  PurgaTwinDecision::Allow && sib == origAi,
              "CentralLogicDispatch allows last twin giveEssence ONCE");
        Check(coord.OnLeaderGiveEssenceByHandle(kTwinHandle, 12050ULL, isAlive) ==
                  PurgaTwinDecision::Suppress,
              "CentralLogicDispatch blocks duplicate giveEssence on same pair");

        // Twin #2 dies in Notice_AIKill -> allow clean encounter completion
        twinAlive = false;
        const auto m2 = coord.OnEncounterAIKill(encMgr, twinAi, isAlive, true);
        Check(m2.action == PurgaMoraleKillAction::AllowFinalCaptainDeath &&
                  m2.survivingTwin == nullptr,
              "Notice_AIKill allows final moraleCaptainDead once last twin dies");

        // Fallback test: giveEssence sent by sync_entity (unknown handle)
        PurgaTwinCoordinator coordFallback;
        bool o2 = true, t2 = true;
        auto isAlive2 = [&](void* p) { return p == origAi ? o2 : (p == twinAi ? t2 : false); };
        coordFallback.RegisterPair(origAi, twinAi, "ai/heavy/leader/battleknight",
                                   encMgr, false, kOrigHandle, kTwinHandle);
        Check(coordFallback.OnLeaderGiveEssenceByHandle(0x00009999U, 1000ULL, isAlive2) ==
                  PurgaTwinDecision::Suppress,
              "sync_entity giveEssence suppressed while both twins alive");
        o2 = false;
        Check(coordFallback.OnLeaderGiveEssenceByHandle(0x00009999U, 1500ULL, isAlive2) ==
                  PurgaTwinDecision::Suppress,
              "sync_entity giveEssence still suppressed inside 1st twin death window");
        Check(coordFallback.OnLeaderGiveEssenceByHandle(0x00009999U, 8000ULL, isAlive2) ==
                  PurgaTwinDecision::Allow,
              "sync_entity giveEssence allowed once 2nd (last) twin executes");
    }
}

void TestPurgaExtraWaves() {
    using namespace survival_shield;

    // 1) Eligibility classifier: regular combat demons YES, bosses/minibosses/NPCs/ambient NO
    const char* eligible[] = {
        "ai/fodder/imp_1",
        "ai/fodder/zombie_tier_1_2",
        "ai/fodder/soldier_hell_1",
        "ai/fodder/soldier_shield_tier1_1",
        "ai/heavy/hellknight_1",
        "ai/heavy/impstalker_2",
        "ai/heavy/mancubus_fire_1",
        "ai/heavy/arachnotron_1",
        "ai/heavy/revenant_blood_1",
        "ai/heavy/pinky_rider_tier1_1",
        "ai/heavy/cacodemon_1",
        "ai/heavy/whiplash_1",
        "ai/heavy/battleknight_1",
        "ai5_ai_heavy_revenant_blood_1",
    };
    for (const char* def : eligible) {
        Check(IsEligibleForPurgaExtraWave(def, false, false), def);
        Check(!IsEligibleForPurgaExtraWave(def, true, false), "empowered spawn excluded from extra wave");
        Check(!IsEligibleForPurgaExtraWave(def, false, true), "morale champion excluded from extra wave");
    }

    const char* excluded[] = {
        "ai/heavy/leader/pinky_rider_tier2_1",
        "ai/heavy/leader/battleknight_1",
        "ai/heavy/champion/mancubus_fire_1",
        "ai/behemoth/vagary_boss_1",
        "ai/superheavy/tyrant_1",
        "ai/superheavy/agaddon_hunter_1",
        "ai/superheavy/komodo_1",
        "ai/superheavy/baron_1",
        "ai/boss/prince_ahzrak_1",
        "ai/boss/witch_1",
        "ai/boss/kreed_maykr_1",
        "ai/titan/serf_1",
        "ai/npc/villager_running_1",
        "ai/npc/sentinel_soldier_1",
        "ai/ambient/tentacle_1",
        "ai/ambient/super_tentacle_1",
        "ai/superheavy/turret/tyrant_1",
        "ai/ambient/buff_pod_1",
        "prop/barrel_explosive_1",
    };
    for (const char* def : excluded) {
        Check(!IsEligibleForPurgaExtraWave(def, false, false), def);
    }

    // 2) Heavy vs fodder prioritization helper
    Check(IsPurgaExtraWaveHeavyDemon("ai/heavy/hellknight_1"), "hell knight is heavy");
    Check(IsPurgaExtraWaveHeavyDemon("ai/heavy/arachnotron_1"), "arachnotron is heavy");
    Check(!IsPurgaExtraWaveHeavyDemon("ai/fodder/imp_1"), "imp is fodder");
    Check(!IsPurgaExtraWaveHeavyDemon("ai/fodder/zombie_tier_1"), "zombie is fodder");

    // 3) Trigger predicate on WaitAIRemaining
    Check(ShouldTriggerPurgaExtraWaveOnKill(false, true, 1, 0),
          "triggers when last entity in wait (cur=1, target=0) dies");
    Check(ShouldTriggerPurgaExtraWaveOnKill(false, true, 3, 2),
          "triggers when cur=3 drops to target=2");
    Check(!ShouldTriggerPurgaExtraWaveOnKill(false, true, 4, 2),
          "does not trigger early when cur=4 > target+1");
    Check(!ShouldTriggerPurgaExtraWaveOnKill(false, false, 1, 0),
          "does not trigger when dying AI is not in this WaitAIRemaining list");
    Check(!ShouldTriggerPurgaExtraWaveOnKill(true, true, 1, 0),
          "strictly triggers at most ONCE per encounter");

    // 3b) MatchesPurgaWaitFilter + WaitKillCount trigger predicate (m4_s4_barracks_left_lower_a style)
    Check(MatchesPurgaWaitFilter(kEncounterSpawnAnyBit, "fodder", 0x08ULL, "FODDER"),
          "MatchesPurgaWaitFilter matches ANY bit + case-insensitive group label");
    Check(!MatchesPurgaWaitFilter(kEncounterSpawnAnyBit, "fodder", 0x08ULL, "heavy"),
          "MatchesPurgaWaitFilter rejects mismatched group label");
    Check(MatchesPurgaWaitFilter(0x0CULL, "", 0x04ULL, "assault"),
          "MatchesPurgaWaitFilter matches explicit mask with empty wait label");
    Check(!MatchesPurgaWaitFilter(0x0CULL, "", 0x20ULL, "assault"),
          "MatchesPurgaWaitFilter rejects non-matching explicit mask");
    Check(!ShouldTriggerPurgaExtraWaveOnKillCount(false, true, 0, 0),
          "WaitKillCount target=0 never triggers (designer no-op)");
    Check(!ShouldTriggerPurgaExtraWaveOnKillCount(false, true, 3, 5),
          "WaitKillCount cur=3/5 does not trigger early");
    Check(ShouldTriggerPurgaExtraWaveOnKillCount(false, true, 4, 5),
          "WaitKillCount cur=4/5 triggers on completing 5th kill");
    Check(!ShouldTriggerPurgaExtraWaveOnKillCount(false, true, 5, 5),
          "WaitKillCount cur=5/5 (already satisfied) does not re-trigger");
    Check(!ShouldTriggerPurgaExtraWaveOnKillCount(false, false, 4, 5),
          "WaitKillCount ignores non-matching kills");
    Check(!ShouldTriggerPurgaExtraWaveOnKillCount(true, true, 4, 5),
          "WaitKillCount respects once-per-encounter guard");

    // 4) Planner: non-boss wave (m4_s6_plaza_vista style: heavy + fodder escorts)
    int spw1 = 1, spw2 = 2, spw3 = 3, spw4 = 4;
    {
        std::vector<PurgaWaveTemplateMeta> tmpls = {
            {0x04ULL, "formation_1", &spw1, false}, // Imp
            {0x04ULL, "formation_1", &spw1, false}, // Imp
            {0x08ULL, "ledge", &spw2, false},       // Hell Soldier
            {0x10ULL, "heavy", &spw3, true},        // Revenant (matches wait "heavy")
            {0x20ULL, "heavy", &spw4, true},        // Hell Knight (matches wait "heavy")
        };
        const auto plan = PlanPurgaExtraWave(tmpls, kEncounterSpawnAnyBit, "HEAVY");
        Check(plan.immediateIndices.size() == 2U,
              "picks 2 immediate anchor heavies on distinct spawners (case-insensitive label)");
        Check(plan.staggeredIndices.size() == 3U && plan.TotalCount() == 5U,
              "includes wave escorts in staggered queue for authentic full tanda");
    }

    // 5) Planner: boss-only wait ("champion" / "Leader") -> ZERO regular templates match -> empty plan
    {
        std::vector<PurgaWaveTemplateMeta> tmpls = {
            {0x04ULL, "fodder", &spw1, false},
            {0x10ULL, "heavy", &spw2, true},
        };
        const auto plan = PlanPurgaExtraWave(tmpls, kEncounterSpawnAnyBit, "champion");
        Check(plan.Empty(),
              "boss-only waitAIRemaining(0, 'champion') produces empty plan (never spawns 4 minibosses)");
    }

    // 6) Planner: huge 25-demon phalanx capped cleanly to kPurgaExtraWaveMaxTotal (8)
    //    and immediate anchors never duplicate the same spawner
    {
        std::vector<PurgaWaveTemplateMeta> tmpls;
        for (int i = 0; i < 20; ++i) {
            tmpls.push_back({0x08ULL, "fodder", &spw1, false});
        }
        tmpls.push_back({0x10ULL, "fodder", &spw1, true}); // heavy on spw1
        tmpls.push_back({0x20ULL, "fodder", &spw1, true}); // heavy ALSO on spw1
        tmpls.push_back({0x40ULL, "fodder", &spw2, true}); // heavy on distinct spw2
        const auto plan = PlanPurgaExtraWave(tmpls, kEncounterSpawnAnyBit, "fodder");
        Check(plan.TotalCount() == kPurgaExtraWaveMaxTotal,
              "huge wave is capped at kPurgaExtraWaveMaxTotal (8) to avoid PC saturation");
        Check(plan.immediateIndices.size() == 2U, "2 immediate anchors selected");
        Check(tmpls[plan.immediateIndices[0]].targetSpawner !=
                  tmpls[plan.immediateIndices[1]].targetSpawner,
              "immediate anchors strictly use distinct spawners to prevent frame-0 overlap");
    }
}

void TestMusicRocolaAndAntiFlicker() {
    using namespace survival_shield;

    // 0) Purga coordinator: non-twin encounters NEVER emit AllowFinalCaptainDeath
    {
        PurgaTwinCoordinator coord;
        int unrelatedEnc = 1, mob = 2, champion = 3, twin = 4;
        const auto mres = coord.OnEncounterAIKill(
            &unrelatedEnc, &mob, [](void*) { return true; }, true);
        Check(mres.action == PurgaMoraleKillAction::NoAction,
              "non-twin encounter never logs/acts as Morale Champion twin");
        coord.RegisterPair(&champion, &twin, "ai/heavy/champion/mancubus", &unrelatedEnc, true);
        Check(coord.IsTrackedTwin(&champion) && coord.IsTrackedTwin(&twin),
              "IsTrackedTwin matches registered twins");
        Check(!coord.IsTrackedTwin(&mob), "IsTrackedTwin rejects untracked AI");
    }

    // 1) Official 28-track catalog
    const auto cat = GetMusicCatalog();
    Check(cat.size() == 28U, "catalog contains all 28 official tracks");
    std::size_t baseCount = 0U;
    std::size_t dlc1Count = 0U;
    for (const auto& entry : cat) {
        Check(entry.id != nullptr && entry.displayTitleEs != nullptr &&
                  entry.displayTitleEs[0] != L'\0' && entry.switchId != 0U,
              "catalog entry has non-empty id, Spanish title, and Wwise ID");
        if (entry.requiresDlc1) {
            ++dlc1Count;
        } else {
            ++baseCount;
        }
    }
    Check(baseCount == 20U && dlc1Count == 8U, "20 base tracks + 8 DLC1 tracks");

    // 2) Exact loop boundary rules:
    //    - Set startSec (>0) -> loops back to startSec
    //    - Unset startSec (0) -> loops back to second 1 (1.0s)
    Check(ResolveCustomLoopRestartSec(96.0, 300.0) == 96.0,
          "loop jumps back to player startSec (e.g. 1:36 = 96s)");
    Check(ResolveCustomLoopRestartSec(0.0, 300.0) == 1.0,
          "when player did NOT set startSec, loop jumps back to second 1 (1.0s)");
    Check(ResolveCustomLoopRestartSec(0.0, 0.8) == 0.0,
          "tiny <1.5s sample clamps safely to 0.0");
    Check(ResolveCustomLoopEndSec(96.0, 224.0, 300.0) == 224.0,
          "custom loopEndSec honored when valid");
    Check(ResolveCustomLoopEndSec(96.0, 0.0, 300.0) == 300.0,
          "unset loopEndSec defaults to track duration");

    // 3) RocolaConfigStore JSON persistence + folder scanning
    {
        wchar_t tempDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tempDir);
        const std::filesystem::path testRoot =
            std::filesystem::path(tempDir) / L"ss_rocola_test_sandbox";
        std::error_code ec;
        std::filesystem::remove_all(testRoot, ec);
        std::filesystem::create_directories(testRoot / L"music", ec);

        {
            std::ofstream f1(testRoot / L"music" / L"Epic Remix (Live).mp3", std::ios::binary);
            f1 << "fake";
            std::ofstream f2(testRoot / L"music" / L"Notes.txt", std::ios::binary);
            f2 << "ignore me";
        }

        const std::wstring jsonPath = (testRoot / L"music_rocola.json").wstring();
        RocolaConfigStore store(jsonPath);
        store.ScanMusicFolder(testRoot / L"music");
        auto snap = store.Snapshot();
        Check(snap.customTracks.size() == 1U &&
                  snap.customTracks[0].fileNameUtf8 == "Epic Remix (Live).mp3",
              "ScanMusicFolder finds supported audio and ignores .txt");

        snap.musicEnabled = true;
        snap.shuffleSupercharge = false;
        snap.superchargeHoldSec = 45;
        snap.customVolume = 65;
        snap.combatOverrideEnabled = true;
        snap.selectedOfficialIds = {"m1_intro", "m16_upper_hell"};
        snap.combatOfficialIds = {"m4_siege"};
        snap.customTracks[0].startSec = 96.0;
        snap.customTracks[0].loopEnabled = true;
        snap.customTracks[0].loopEndSec = 224.0;
        snap.customTracks[0].enabledCombat = true;
        store.Apply(snap, true);

        RocolaConfigStore reloaded(jsonPath);
        Check(reloaded.Load(), "RocolaConfigStore reloads saved JSON");
        const auto r = reloaded.Snapshot();
        Check(r.musicEnabled && !r.shuffleSupercharge && r.superchargeHoldSec == 45 &&
                  r.customVolume == 65 && r.combatOverrideEnabled,
              "scalar Rocola settings round-trip");
        Check(r.selectedOfficialIds.size() == 2U && r.combatOfficialIds.size() == 1U,
              "official selection vectors round-trip");
        Check(r.customTracks.size() == 1U && r.customTracks[0].startSec == 96.0 &&
                  r.customTracks[0].loopEndSec == 224.0 && r.customTracks[0].enabledCombat,
              "custom track startSec & loopEndSec round-trip");

        const auto plNoDlc = reloaded.BuildSuperchargePlaylist(false, testRoot / L"music");
        Check(plNoDlc.size() == 2U, "DLC1 official excluded when unowned; Base + custom kept");
        const auto plDlc = reloaded.BuildSuperchargePlaylist(true, testRoot / L"music");
        Check(plDlc.size() == 3U, "DLC1 official included when owned");

        std::filesystem::remove_all(testRoot, ec);
    }

    // 4) 3.5s heavy -> pre_combat anti-flicker hysteresis
    {
        MusicController mc;
        mc.OnGameSetSwitch(wwise_music::kSwitchM4Siege);
        Check(mc.OnGameSetState(wwise_music::kStateMainHeavy, 1000ULL, true).callOriginal,
              "initial main_heavy forwards to Wwise");
        const auto flick = mc.OnGameSetState(wwise_music::kStateMainPreCombat, 2000ULL, true);
        Check(!flick.callOriginal && flick.transition == MusicTransition::SuppressedPreCombatFlicker,
              "brief pre_combat drop during active encounter is suppressed");
        const auto resume = mc.OnGameSetState(wwise_music::kStateMainHeavy, 2600ULL, true);
        Check(!resume.callOriginal && resume.transition == MusicTransition::SuppressedRedundantCombatState,
              "returning to identical main_heavy after flicker does not restart stem");

        // Sustained pre_combat >= 3500ms settles cleanly
        mc.OnGameSetState(wwise_music::kStateMainPreCombat, 5000ULL, true);
        Check(mc.PollDeferredPreCombat(7000ULL, true).transition == MusicTransition::None,
              "pre_combat below 3.5s waits");
        const auto settled = mc.PollDeferredPreCombat(8600ULL, true);
        Check(settled.emitState && settled.targetState == wwise_music::kStateMainPreCombat &&
                  settled.transition == MusicTransition::CommitDeferredPreCombat,
              "pre_combat commits cleanly after 3.5s");

        // Real drop to main_ambient always goes through immediately
        mc.OnGameSetState(wwise_music::kStateMainHeavy, 9000ULL, true);
        mc.OnGameSetState(wwise_music::kStateMainPreCombat, 9500ULL, true);
        const auto amb = mc.OnGameSetState(wwise_music::kStateMainAmbient, 9700ULL, false);
        Check(amb.callOriginal, "main_ambient forwards immediately without delay");
    }

    // 5) Custom track Supercharge lifecycle + Wwise silent ducking + Yield + Death
    {
        MusicController mc;
        mc.SetBoostHoldMs(30000ULL);
        mc.OnGameSetSwitch(wwise_music::kSwitchM4Siege);
        mc.OnGameSetState(wwise_music::kStateMainHeavy, 1000ULL, true);

        MusicPlaylistChoice custom{};
        custom.isCustom = true;
        custom.idOrFileUtf8 = "custom_boss.mp3";
        custom.startSec = 96.0;
        custom.loopEnabled = true;
        custom.loopEndSec = 210.0;
        const std::vector<MusicPlaylistChoice> pl = {custom};

        const auto on = mc.Sync(true, 2000ULL, pl);
        Check(on.transition == MusicTransition::BoostOn && on.useCustomAudio &&
                  on.emitState && on.targetState == wwise_music::kStateSilent &&
                  on.customTrack.startSec == 96.0 && on.customTrack.loopEndSec == 210.0,
              "custom track boost ducks Wwise with silent and starts custom audio at startSec");
        Check(mc.IsCustomBoostActive(), "IsCustomBoostActive true while custom track plays");

        // Normal state updates suppressed while custom plays
        const auto sup = mc.OnGameSetState(wwise_music::kStateMainAmbient, 5000ULL, false);
        Check(!sup.callOriginal && sup.transition == MusicTransition::SuppressedGameState,
              "vanilla ambient suppressed while custom hold timer active");

        // Protected boss/cutscene yields immediately and stops custom audio
        const auto yieldAct = mc.OnGameSetState(wwise_music::kStateBossPhase1, 6000ULL, true);
        Check(yieldAct.transition == MusicTransition::YieldToProtected &&
                  yieldAct.stopCustomAudio && yieldAct.callOriginal &&
                  !mc.IsCustomBoostActive(),
              "custom boost yields immediately to boss/cutscene and stops custom audio");

        // Death / reload resets cleanly
        mc.OnGameSetState(wwise_music::kStateMainHeavy, 7000ULL, true);
        mc.Sync(true, 8000ULL, pl);
        const auto deadAct = mc.OnDeathOrReload();
        Check(deadAct.transition == MusicTransition::DeathOrReloadStop &&
                  deadAct.stopCustomAudio && !deadAct.emitState,
              "death/reload stops custom audio without re-emitting stale combat state");
    }

    // 6) Fail-closed DLC1 state & BuildSuperchargePlaylist/BuildCombatPlaylist gating
    {
        const auto cat = survival_shield::GetMusicCatalog();
        int baseCount = 0;
        int dlc1Count = 0;
        std::string firstDlc1Id;
        std::string firstBaseId;
        for (const auto& entry : cat) {
            if (entry.requiresDlc1) {
                ++dlc1Count;
                if (firstDlc1Id.empty()) {
                    firstDlc1Id = entry.id;
                }
            } else {
                ++baseCount;
                if (firstBaseId.empty()) {
                    firstBaseId = entry.id;
                }
            }
        }
        Check(baseCount == 20 && dlc1Count == 8 && !firstDlc1Id.empty() && !firstBaseId.empty(),
              "music catalog splits cleanly into 20 base tracks and 8 DLC1 Revelations tracks");

        const auto tempRoot =
            std::filesystem::temp_directory_path() / L"survival_shield_dlc_music_test";
        std::filesystem::remove_all(tempRoot);
        std::filesystem::create_directories(tempRoot);
        {
            ScopedLocalAppDataOverride env(tempRoot);
            if (env.Changed()) {
                const auto missingState = survival_shield::LoadDlcState(survival_shield::DlcStatePath());
                Check(!missingState.known && !missingState.dlc1Owned,
                      "missing dlc_state.json fails closed (dlc1Owned == false)");

                survival_shield::DlcState owned{};
                owned.known = true;
                owned.dlc1Owned = true;
                owned.source = "test";
                Check(survival_shield::SaveDlcState(survival_shield::DlcStatePath(), owned),
                      "SaveDlcState persists owned flag");
                const auto loadedOwned = survival_shield::LoadDlcState(survival_shield::DlcStatePath());
                Check(loadedOwned.known && loadedOwned.dlc1Owned,
                      "LoadDlcState restores owned DLC1 flag");
            }
        }
        std::filesystem::remove_all(tempRoot);

        survival_shield::RocolaConfigStore store;
        store.SetPath(std::filesystem::temp_directory_path() / L"rocola_dlc_gate_nonexistent.json");
        survival_shield::RocolaConfig cfg = store.Snapshot();
        cfg.shuffleSupercharge = false;
        cfg.combatOverrideEnabled = true;
        cfg.selectedOfficialIds = {firstBaseId, firstDlc1Id};
        cfg.combatOfficialIds = {firstDlc1Id};
        store.Apply(cfg, false);

        const auto supNoDlc = store.BuildSuperchargePlaylist(false, {});
        const auto cmbNoDlc = store.BuildCombatPlaylist(false, {});
        Check(supNoDlc.size() == 1 && supNoDlc[0].idOrFileUtf8 == firstBaseId,
              "BuildSuperchargePlaylist hides DLC1 tracks when dlc1Owned is false");
        Check(cmbNoDlc.empty(),
              "BuildCombatPlaylist hides DLC1 tracks when dlc1Owned is false");

        const auto supWithDlc = store.BuildSuperchargePlaylist(true, {});
        const auto cmbWithDlc = store.BuildCombatPlaylist(true, {});
        Check(supWithDlc.size() == 2 && cmbWithDlc.size() == 1 &&
                  cmbWithDlc[0].idOrFileUtf8 == firstDlc1Id,
              "DLC1 playlists include DLC1 tracks when dlc1Owned is true");
    }
}

} // namespace

int main() {
    TestScoreRules();
    TestSurvivalBurnPropagation();
    TestSettingsStore();
    TestModLibrary();
    TestDeclReader();
    TestModLibraryDeclFichas();
    TestModsMenu();
    TestDlcDetector();
    TestPurgaMode();
    TestPurgaTwinLeaders();
    TestPurgaExtraWaves();
    TestMusicRocolaAndAntiFlicker();

    if (g_failures != 0) {
        std::cerr << g_failures << " SurvivalShield check(s) failed.\n";
        return 1;
    }
    std::cout << "All SurvivalShield core/settings checks passed.\n";
    return 0;
}
