#include "RocolaUi.hpp"
#include "CustomAudioPlayer.hpp"
#include "DlcDetector.hpp"
#include "MusicController.hpp"
#include "MusicIpc.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace survival_shield {
namespace {

using Gdiplus::ARGB;
using Gdiplus::Color;
using Gdiplus::Font;
using Gdiplus::FontFamily;
using Gdiplus::Graphics;
using Gdiplus::GraphicsPath;
using Gdiplus::LinearGradientBrush;
using Gdiplus::PathGradientBrush;
using Gdiplus::Pen;
using Gdiplus::PointF;
using Gdiplus::REAL;
using Gdiplus::RectF;
using Gdiplus::SolidBrush;
using Gdiplus::StringFormat;

constexpr wchar_t kRocolaWindowClass[] = L"HellwalkerRocolaWindow";
constexpr int kMaxHitActions = 72;

struct HitRegion {
    RectF rect{};
    int actionId = 0;
    int param = 0;
};

enum ActionId {
    ActNone = 0,
    ActSelectTab,                 // param: 0 = Seleccion, 1 = Tu Musica
    ActFocusRow,                  // param: list row index
    ActToggleRowCheck,            // param: list row index
    ActToggleEnabled,
    ActToggleShuffle,
    ActToggleCombatOverride,
    ActAdjustHoldSec,             // param: signed delta
    ActOpenMusicFolder,
    ActRescanFolder,
    ActToggleOfficialSupercharge, // param: catalog index
    ActToggleOfficialCombat,      // param: catalog index
    ActPreviewOfficial,           // param: catalog index
    ActToggleCustomSupercharge,   // param: custom index
    ActToggleCustomCombat,        // param: custom index
    ActToggleCustomLoop,          // param: custom index
    ActAdjustStartSec,            // param: signed delta sec
    ActMarkStartHere,             // param: custom index
    ActResetStartZero,            // param: custom index
    ActAdjustLoopEndSec,          // param: signed delta sec
    ActMarkLoopEndHere,           // param: custom index
    ActResetLoopEndNatural,       // param: custom index
    ActPlayPauseCustom,           // param: custom index
    ActTestFromStart,             // param: custom index
    ActTestLoopSplice,            // param: custom index
    ActStopAllAudio,
    ActTimelineClick,             // param: custom index
    ActVolumeSlider,
    ActMinimizeWindow,
    ActCloseWindow,
};

// Declaration order guarantees fonts destroy BEFORE font families, BEFORE PrivateFontCollection.
struct RocolaFonts {
    Gdiplus::PrivateFontCollection collection;
    std::unique_ptr<FontFamily> monumentSerif;
    std::unique_ptr<FontFamily> titleSerif;
    std::unique_ptr<FontFamily> sans;

    std::unique_ptr<Font> headerTitle;
    std::unique_ptr<Font> tabFont;
    std::unique_ptr<Font> detailTitle;
    std::unique_ptr<Font> rowTitle;
    std::unique_ptr<Font> rowSub;
    std::unique_ptr<Font> body;
    std::unique_ptr<Font> smallBold;
    std::unique_ptr<Font> plateFont;
    std::unique_ptr<Font> bigTime;
    std::unique_ptr<Font> monumentSub;
    REAL builtScale = -1.0F;
    bool loadedCustomMonument = false;

    // Cached atmospheric stone+mist background surface (invalidated only on resize).
    std::unique_ptr<Gdiplus::Bitmap> bgCache;
    int bgW = 0;
    int bgH = 0;
};

void InitFonts(RocolaFonts& fonts, const std::filesystem::path& fontDir) {
    const std::filesystem::path cinzel = fontDir / L"Cinzel-Bold.ttf";
    if (!cinzel.empty() && std::filesystem::exists(cinzel) &&
        fonts.collection.AddFontFile(cinzel.wstring().c_str()) == Gdiplus::Ok) {
        FontFamily families[1]{};
        INT count = 0;
        fonts.collection.GetFamilies(1, families, &count);
        if (count >= 1) {
            wchar_t name[LF_FACESIZE]{};
            families[0].GetFamilyName(name, LF_FACESIZE);
            auto fam = std::make_unique<FontFamily>(name, &fonts.collection);
            if (fam->GetLastStatus() == Gdiplus::Ok) {
                fonts.monumentSerif = std::move(fam);
                fonts.loadedCustomMonument = true;
            }
        }
    }

    auto pal = std::make_unique<FontFamily>(L"Palatino Linotype");
    if (pal->GetLastStatus() == Gdiplus::Ok) {
        fonts.titleSerif = std::move(pal);
    } else {
        auto geo = std::make_unique<FontFamily>(L"Georgia");
        if (geo->GetLastStatus() == Gdiplus::Ok) {
            fonts.titleSerif = std::move(geo);
        } else {
            fonts.titleSerif = std::make_unique<FontFamily>(L"Times New Roman");
        }
    }

    if (fonts.monumentSerif == nullptr) {
        auto pal2 = std::make_unique<FontFamily>(L"Palatino Linotype");
        if (pal2->GetLastStatus() == Gdiplus::Ok) {
            fonts.monumentSerif = std::move(pal2);
        } else {
            fonts.monumentSerif = std::make_unique<FontFamily>(L"Georgia");
        }
    }

    auto segoe = std::make_unique<FontFamily>(L"Segoe UI");
    if (segoe->GetLastStatus() == Gdiplus::Ok) {
        fonts.sans = std::move(segoe);
    } else {
        fonts.sans = std::make_unique<FontFamily>(L"Arial");
    }
}

void EnsureScaledFonts(RocolaFonts& fonts, REAL s) {
    if (fonts.headerTitle != nullptr && std::abs(fonts.builtScale - s) < 0.01F) {
        return;
    }
    fonts.builtScale = s;
    fonts.headerTitle = std::make_unique<Font>(
        fonts.titleSerif.get(), 33.0F * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    fonts.tabFont = std::make_unique<Font>(
        fonts.titleSerif.get(), 20.0F * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    fonts.detailTitle = std::make_unique<Font>(
        fonts.titleSerif.get(), 30.0F * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    fonts.rowTitle = std::make_unique<Font>(
        fonts.titleSerif.get(), 19.0F * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    fonts.rowSub = std::make_unique<Font>(
        fonts.sans.get(), 13.0F * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    fonts.body = std::make_unique<Font>(
        fonts.sans.get(), 14.5F * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    fonts.smallBold = std::make_unique<Font>(
        fonts.sans.get(), 13.0F * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    fonts.plateFont = std::make_unique<Font>(
        fonts.monumentSerif.get(), 13.5F * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    fonts.bigTime = std::make_unique<Font>(
        fonts.monumentSerif.get(), 20.5F * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    fonts.monumentSub = std::make_unique<Font>(
        fonts.monumentSerif.get(), 12.5F * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
}

std::wstring FormatSecMmSs(double sec) {
    if (!std::isfinite(sec) || sec < 0.0) {
        sec = 0.0;
    }
    const int total = static_cast<int>(std::floor(sec + 0.001));
    const int mins = total / 60;
    const int secs = total % 60;
    wchar_t buf[24]{};
    swprintf_s(buf, L"%02d:%02d", mins, secs);
    return std::wstring(buf);
}

std::wstring CleanCustomDisplayName(const std::string& fileNameUtf8) {
    const std::wstring w = Utf8ToWide(fileNameUtf8);
    std::wstring raw = std::filesystem::path(w).stem().wstring();
    if (raw.empty()) {
        raw = w;
    }

    std::wstring out;
    out.reserve(raw.size() + 4);
    bool lastWasSpace = true;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        wchar_t ch = raw[i];
        if (ch == L'_') {
            ch = L' ';
        }
        if (ch == L' ') {
            if (!lastWasSpace) {
                out.push_back(L' ');
                lastWasSpace = true;
            }
        } else {
            out.push_back(ch);
            lastWasSpace = false;
        }
    }
    while (!out.empty() && out.back() == L' ') {
        out.pop_back();
    }

    // If lowercase only, capitalize each word cleanly so custom tracks blend into serif typography.
    bool hasUpper = false;
    for (wchar_t ch : out) {
        if (ch >= L'A' && ch <= L'Z') {
            hasUpper = true;
            break;
        }
    }
    if (!hasUpper) {
        bool capNext = true;
        for (wchar_t& ch : out) {
            if (ch == L' ' || ch == L'-') {
                capNext = true;
            } else if (capNext && ch >= L'a' && ch <= L'z') {
                ch = static_cast<wchar_t>(ch - (L'a' - L'A'));
                capNext = false;
            } else {
                capNext = false;
            }
        }
    }
    return out;
}

std::wstring ExtLabelUpper(const std::string& fileNameUtf8) {
    std::wstring ext = std::filesystem::path(Utf8ToWide(fileNameUtf8)).extension().wstring();
    if (!ext.empty() && ext[0] == L'.') {
        ext.erase(0, 1);
    }
    for (wchar_t& c : ext) {
        if (c >= L'a' && c <= L'z') {
            c = static_cast<wchar_t>(c - (L'a' - L'A'));
        }
    }
    return ext.empty() ? L"AUDIO" : ext;
}

bool ContainsIn(const std::vector<std::string>& v, std::string_view key) noexcept {
    for (const auto& s : v) {
        if (s == key) {
            return true;
        }
    }
    return false;
}

bool ResolveCurrentDlc1Owned(const MusicIpcState* ipc, bool dllFresh) noexcept {
    if (dllFresh && ipc != nullptr) {
        return ipc->dlc1Owned != 0U;
    }
    const DlcState st = LoadDlcState(DlcStatePath());
    return st.known && st.dlc1Owned;
}

struct ListRowItem {
    enum class Kind : std::uint8_t {
        Shuffle = 0,
        Official,
        Custom,
    };
    Kind kind = Kind::Shuffle;
    int catalogIndex = -1;
    int customIndex = -1;
};

struct RocolaUiState {
    int activeTab = 0; // 0 = Seleccion (Carga 100%), 1 = Tu Musica (Carpeta & Tiempos)
    int focusedRow = 0;
    float scrollOffsetPx = 0.0F;
    float maxScrollPx = 0.0F;
    int hoveredAction = ActNone;
    int hoveredParam = -1;
    bool dlc1Owned = false;
    bool gameRunning = false;
    RocolaConfig cfg{};
    std::filesystem::path musicDir;

    // Live audio telemetry for rendering
    bool customPlaying = false;
    bool customPaused = false;
    int activeCustomIndex = -1;
    double customCurSec = 0.0;
    double customDurationSec = 0.0;
    bool officialPreviewPlaying = false;
    std::uint32_t officialPreviewSwitch = 0U;

    // Last rendered geometry for pointer hit-testing / dragging
    std::vector<HitRegion> hits;
    RectF listClipRect{};
    RectF timelineRect{};
    int timelineCustomIdx = -1;
    double timelineDuration = 0.0;
    RectF volumeSliderRect{};
    bool draggingTimeline = false;
    bool draggingVolume = false;
};

std::vector<ListRowItem> BuildRowsForTab(const RocolaUiState& ui) {
    std::vector<ListRowItem> rows;
    if (ui.activeTab == 0) {
        ListRowItem shuf{};
        shuf.kind = ListRowItem::Kind::Shuffle;
        rows.push_back(shuf);
        for (int i = 0; i < static_cast<int>(ui.cfg.customTracks.size()); ++i) {
            ListRowItem r{};
            r.kind = ListRowItem::Kind::Custom;
            r.customIndex = i;
            rows.push_back(r);
        }
        const auto cat = GetMusicCatalog();
        for (int i = 0; i < static_cast<int>(cat.size()); ++i) {
            // Strict fail-closed DLC1 gate: never display Revelations tracks unless owned.
            if (cat[i].requiresDlc1 && !ui.dlc1Owned) {
                continue;
            }
            ListRowItem r{};
            r.kind = ListRowItem::Kind::Official;
            r.catalogIndex = i;
            rows.push_back(r);
        }
    } else {
        for (int i = 0; i < static_cast<int>(ui.cfg.customTracks.size()); ++i) {
            ListRowItem r{};
            r.kind = ListRowItem::Kind::Custom;
            r.customIndex = i;
            rows.push_back(r);
        }
    }
    return rows;
}

std::uint32_t FastHash32(std::uint32_t x) noexcept {
    x ^= x >> 16;
    x *= 0x7FEB352DU;
    x ^= x >> 15;
    x *= 0x846CA68BU;
    x ^= x >> 16;
    return x;
}

std::uint32_t HashString32(std::string_view s) noexcept {
    std::uint32_t h = 0x811C9DC5U;
    for (unsigned char c : s) {
        h ^= c;
        h *= 0x01000193U;
    }
    return h;
}

void EnsureBgTexture(RocolaFonts& fonts, int w, int h) {
    if (fonts.bgCache != nullptr && fonts.bgW == w && fonts.bgH == h) {
        return;
    }
    fonts.bgW = w;
    fonts.bgH = h;
    fonts.bgCache = std::make_unique<Gdiplus::Bitmap>(w, h, PixelFormat32bppPARGB);
    Graphics bg(fonts.bgCache.get());
    bg.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    const REAL rw = static_cast<REAL>(w);
    const REAL rh = static_cast<REAL>(h);

    LinearGradientBrush baseGrad(
        PointF(0.0F, 0.0F), PointF(rw, rh),
        Color(255, 5, 13, 14), Color(255, 7, 19, 20));
    bg.FillRectangle(&baseGrad, 0.0F, 0.0F, rw, rh);

    // Moody smoky atmospheric wisps matching Doom: The Dark Ages Ripatorium/Rocola screens
    Color surround[] = {Color(0, 5, 12, 13)};
    INT count = 1;
    struct MistPatch {
        float cx, cy, rx, ry;
        BYTE a, r, g, b;
    };
    const MistPatch patches[] = {
        {0.50F, 0.08F, 0.65F, 0.42F, 88, 22, 68, 66},
        {0.73F, 0.44F, 0.36F, 0.48F, 72, 24, 74, 70},
        {0.22F, 0.28F, 0.34F, 0.44F, 48, 28, 52, 54},
        {0.18F, 0.72F, 0.30F, 0.36F, 36, 18, 48, 46},
    };
    for (const auto& m : patches) {
        GraphicsPath p;
        const RectF mr((m.cx - m.rx) * rw, (m.cy - m.ry) * rh, m.rx * 2.0F * rw, m.ry * 2.0F * rh);
        p.AddEllipse(mr);
        PathGradientBrush pgb(&p);
        pgb.SetCenterColor(Color(m.a, m.r, m.g, m.b));
        pgb.SetSurroundColors(surround, &count);
        bg.FillEllipse(&pgb, mr);
    }

    // Subtle procedural stone-dust micro-grain and edge vignette via single LockBits pass
    Gdiplus::BitmapData bdata{};
    Gdiplus::Rect lockRc(0, 0, w, h);
    if (fonts.bgCache->LockBits(&lockRc, Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeWrite,
                                PixelFormat32bppPARGB, &bdata) == Gdiplus::Ok) {
        const auto* baseBytes = static_cast<const std::uint8_t*>(bdata.Scan0);
        auto* mutBytes = static_cast<std::uint8_t*>(bdata.Scan0);
        const float invW = (w > 0) ? (1.0F / static_cast<float>(w)) : 0.0F;
        const float invH = (h > 0) ? (1.0F / static_cast<float>(h)) : 0.0F;
        for (int y = 0; y < h; ++y) {
            const float ny = (static_cast<float>(y) * invH - 0.5F) * 2.0F;
            const float vy = ny * ny;
            const std::uint32_t rowSeed = FastHash32(static_cast<std::uint32_t>(y) * 747796405U + 2891336453U);
            const int strata = static_cast<int>((rowSeed & 7U)) - 3;
            auto* rowPx = reinterpret_cast<std::uint32_t*>(mutBytes + y * bdata.Stride);
            (void)baseBytes;
            for (int x = 0; x < w; ++x) {
                const float nx = (static_cast<float>(x) * invW - 0.5F) * 2.0F;
                const float vig = std::clamp(1.0F - 0.24F * (nx * nx + vy), 0.55F, 1.0F);
                const std::uint32_t hVal = FastHash32(
                    rowSeed ^ (static_cast<std::uint32_t>(x) * 277803737U));
                const int dither = static_cast<int>(hVal & 7U) - 3 + (strata / 2);

                const std::uint32_t px = rowPx[x];
                int b = static_cast<int>(static_cast<float>(px & 0xFFU) * vig) + dither;
                int gr = static_cast<int>(static_cast<float>((px >> 8) & 0xFFU) * vig) + dither;
                int r = static_cast<int>(static_cast<float>((px >> 16) & 0xFFU) * vig) + dither;
                b = std::clamp(b, 0, 255);
                gr = std::clamp(gr, 0, 255);
                r = std::clamp(r, 0, 255);
                rowPx[x] = 0xFF000000U | (static_cast<std::uint32_t>(r) << 16) |
                           (static_cast<std::uint32_t>(gr) << 8) | static_cast<std::uint32_t>(b);
            }
        }
        fonts.bgCache->UnlockBits(&bdata);
    }
}

void DrawObsidianTealBackground(Graphics& g, RocolaFonts& fonts, REAL w, REAL h, REAL s) {
    EnsureBgTexture(fonts, static_cast<int>(std::max(16.0F, w)),
                    static_cast<int>(std::max(16.0F, h)));
    if (fonts.bgCache != nullptr) {
        g.DrawImage(fonts.bgCache.get(), 0.0F, 0.0F, w, h);
    } else {
        g.Clear(Color(255, 6, 15, 16));
    }

    // Fine Gothic double hairline frame around screen perimeter
    Pen outerBorder(Color(150, 38, 78, 76), 1.4F);
    g.DrawRectangle(&outerBorder, 1.0F, 1.0F, w - 2.0F, h - 2.0F);

    const REAL pad = 12.0F * s;
    const REAL leg = 18.0F * s;
    Pen cornerPen(Color(175, 68, 128, 124), 1.3F);
    // Corner architectural notches
    g.DrawLine(&cornerPen, pad, pad, pad + leg, pad);
    g.DrawLine(&cornerPen, pad, pad, pad, pad + leg);
    g.DrawLine(&cornerPen, w - pad, pad, w - pad - leg, pad);
    g.DrawLine(&cornerPen, w - pad, pad, w - pad, pad + leg);
    g.DrawLine(&cornerPen, pad, h - pad, pad + leg, h - pad);
    g.DrawLine(&cornerPen, pad, h - pad, pad, h - pad - leg);
    g.DrawLine(&cornerPen, w - pad, h - pad, w - pad - leg, h - pad);
    g.DrawLine(&cornerPen, w - pad, h - pad, w - pad, h - pad - leg);
}

void DrawDiamondToggle(Graphics& g,
                       REAL cx,
                       REAL cy,
                       REAL rx,
                       REAL ry,
                       bool checked,
                       bool activeAmber,
                       bool disabled = false) {
    PointF pts[4] = {
        {cx, cy - ry},
        {cx + rx, cy},
        {cx, cy + ry},
        {cx - rx, cy},
    };
    if (disabled) {
        SolidBrush bg(Color(110, 10, 18, 20));
        g.FillPolygon(&bg, pts, 4);
        Pen rim(Color(95, 58, 74, 74), 1.1F);
        g.DrawPolygon(&rim, pts, 4);
        return;
    }

    if (checked && activeAmber) {
        SolidBrush halo(Color(55, 255, 148, 44));
        g.FillEllipse(&halo, cx - rx * 1.45F, cy - ry * 1.45F, rx * 2.9F, ry * 2.9F);

        LinearGradientBrush fill(
            PointF(cx, cy - ry), PointF(cx, cy + ry),
            Color(245, 255, 188, 88), Color(240, 214, 96, 28));
        g.FillPolygon(&fill, pts, 4);
        Pen rim(Color(255, 255, 224, 158), 1.4F);
        g.DrawPolygon(&rim, pts, 4);
        PointF inner[4] = {
            {cx, cy - ry * 0.44F},
            {cx + rx * 0.44F, cy},
            {cx, cy + ry * 0.44F},
            {cx - rx * 0.44F, cy},
        };
        SolidBrush core(Color(255, 255, 245, 214));
        g.FillPolygon(&core, inner, 4);
    } else if (checked) {
        SolidBrush halo(Color(45, 78, 224, 210));
        g.FillEllipse(&halo, cx - rx * 1.35F, cy - ry * 1.35F, rx * 2.7F, ry * 2.7F);

        LinearGradientBrush fill(
            PointF(cx, cy - ry), PointF(cx, cy + ry),
            Color(235, 96, 226, 212), Color(235, 38, 128, 122));
        g.FillPolygon(&fill, pts, 4);
        Pen rim(Color(255, 188, 250, 244), 1.3F);
        g.DrawPolygon(&rim, pts, 4);
        PointF inner[4] = {
            {cx, cy - ry * 0.42F},
            {cx + rx * 0.42F, cy},
            {cx, cy + ry * 0.42F},
            {cx - rx * 0.42F, cy},
        };
        SolidBrush core(Color(240, 232, 255, 252));
        g.FillPolygon(&core, inner, 4);
    } else {
        SolidBrush bg(Color(185, 6, 16, 18));
        g.FillPolygon(&bg, pts, 4);
        Pen rim(Color(185, 86, 122, 122), 1.2F);
        g.DrawPolygon(&rim, pts, 4);
    }
}

void DrawEmberFocusRow(Graphics& g, const RectF& rowRect, REAL s) {
    // Signature Ripatorium molten-ember fill tapering out smoothly toward the right divider
    LinearGradientBrush emberFill(
        PointF(rowRect.X, rowRect.Y), PointF(rowRect.GetRight(), rowRect.Y),
        Color(198, 146, 54, 14), Color(0, 74, 26, 8));
    g.FillRectangle(&emberFill, rowRect);

    // Subtle soft amber bloom behind the left edge
    GraphicsPath bloomPath;
    bloomPath.AddEllipse(rowRect.X - 30.0F * s, rowRect.Y - 18.0F * s,
                         rowRect.Width * 0.55F, rowRect.Height + 36.0F * s);
    PathGradientBrush bloom(&bloomPath);
    bloom.SetCenterColor(Color(65, 255, 128, 34));
    Color zero[] = {Color(0, 0, 0, 0)};
    INT cnt = 1;
    bloom.SetSurroundColors(zero, &cnt);
    g.FillRectangle(&bloom, rowRect);

    // Tapered glowing orange hairlines top, bottom, and left (fade to 0 on the right)
    LinearGradientBrush lineGrad(
        PointF(rowRect.X, rowRect.Y), PointF(rowRect.GetRight(), rowRect.Y),
        Color(245, 255, 168, 72), Color(0, 180, 72, 22));
    Pen edgePen(&lineGrad, std::max(1.3F, 1.7F * s));
    g.DrawLine(&edgePen, rowRect.X, rowRect.Y, rowRect.GetRight(), rowRect.Y);
    g.DrawLine(&edgePen, rowRect.X, rowRect.GetBottom(), rowRect.GetRight(), rowRect.GetBottom());

    Pen leftEdgePen(Color(248, 255, 174, 78), std::max(1.5F, 1.8F * s));
    g.DrawLine(&leftEdgePen, rowRect.X, rowRect.Y, rowRect.X, rowRect.GetBottom());

    // Signature pointed Gothic spearhead / diamond protruding at left center (exact Screenshot 2 look)
    const REAL midY = rowRect.Y + rowRect.Height * 0.5F;
    const REAL sx = rowRect.X;
    const REAL spearLen = 14.0F * s;
    const REAL spearHalfH = 12.0F * s;
    PointF spear[4] = {
        {sx - spearLen, midY},
        {sx + 1.5F * s, midY - spearHalfH},
        {sx + spearLen * 0.48F, midY},
        {sx + 1.5F * s, midY + spearHalfH},
    };
    SolidBrush spearGlow(Color(80, 255, 130, 32));
    g.FillEllipse(&spearGlow, sx - spearLen * 1.4F, midY - spearHalfH * 1.3F,
                  spearLen * 2.5F, spearHalfH * 2.6F);
    LinearGradientBrush spearFill(
        PointF(sx - spearLen, midY), PointF(sx + spearLen * 0.5F, midY),
        Color(255, 255, 206, 128), Color(255, 210, 88, 24));
    g.FillPolygon(&spearFill, spear, 4);
    Pen spearRim(Color(255, 255, 226, 168), 1.3F);
    g.DrawPolygon(&spearRim, spear, 4);
}

void DrawShuffleEmblem(Graphics& g, REAL cx, REAL cy, REAL radius, bool largeGlow) {
    if (largeGlow) {
        GraphicsPath haloPath;
        haloPath.AddEllipse(cx - radius * 1.42F, cy - radius * 1.42F,
                            radius * 2.84F, radius * 2.84F);
        PathGradientBrush halo(&haloPath);
        halo.SetCenterColor(Color(85, 132, 204, 198));
        Color surr[] = {Color(0, 8, 20, 22)};
        INT n = 1;
        halo.SetSurroundColors(surr, &n);
        g.FillEllipse(&halo, cx - radius * 1.42F, cy - radius * 1.42F,
                      radius * 2.84F, radius * 2.84F);
    }

    const REAL ringR = radius * 0.72F;
    const REAL penW = std::max(2.0F, radius * 0.145F);

    // Subtle soft atmospheric drop shadow
    const REAL shOff = largeGlow ? 4.0F : 1.5F;
    Pen shPen(Color(90, 0, 0, 0), penW);
    shPen.SetStartCap(Gdiplus::LineCapFlat);
    shPen.SetEndCap(Gdiplus::LineCapFlat);
    g.DrawArc(&shPen, cx - ringR + shOff, cy - ringR + shOff, ringR * 2.0F, ringR * 2.0F, 205.0F, 132.0F);
    g.DrawArc(&shPen, cx - ringR + shOff, cy - ringR + shOff, ringR * 2.0F, ringR * 2.0F, 25.0F, 132.0F);

    // 3D brushed silver metallic gradient (top bright slate -> lower muted steel)
    LinearGradientBrush silverGrad(
        PointF(cx, cy - radius), PointF(cx, cy + radius),
        largeGlow ? Color(245, 236, 240, 240) : Color(240, 255, 236, 212),
        largeGlow ? Color(235, 168, 178, 178) : Color(235, 224, 172, 118));
    Pen arcPen(&silverGrad, penW);
    arcPen.SetStartCap(Gdiplus::LineCapFlat);
    arcPen.SetEndCap(Gdiplus::LineCapFlat);

    g.DrawArc(&arcPen, cx - ringR, cy - ringR, ringR * 2.0F, ringR * 2.0F, 205.0F, 132.0F);
    g.DrawArc(&arcPen, cx - ringR, cy - ringR, ringR * 2.0F, ringR * 2.0F, 25.0F, 132.0F);

    auto drawArrowTip = [&](REAL angDeg, bool leftTip) {
        const double rad = angDeg * 3.14159265358979323846 / 180.0;
        const REAL ax = cx + ringR * static_cast<REAL>(std::cos(rad));
        const REAL ay = cy + ringR * static_cast<REAL>(std::sin(rad));
        const REAL sz = penW * 1.65F;
        if (leftTip) {
            PointF tri[3] = {
                {ax - sz * 1.15F, ay + sz * 0.15F},
                {ax + sz * 0.55F, ay - sz * 0.95F},
                {ax + sz * 0.65F, ay + sz * 0.95F},
            };
            g.FillPolygon(&silverGrad, tri, 3);
        } else {
            PointF tri[3] = {
                {ax + sz * 1.15F, ay - sz * 0.15F},
                {ax - sz * 0.55F, ay + sz * 0.95F},
                {ax - sz * 0.65F, ay - sz * 0.95F},
            };
            g.FillPolygon(&silverGrad, tri, 3);
        }
    };
    drawArrowTip(205.0F, true);
    drawArrowTip(25.0F, false);

    // Center beamed eighth-note crest
    Pen stemPen(&silverGrad, std::max(1.8F, radius * 0.085F));
    const REAL nr = radius * 0.145F;
    const REAL x1 = cx - radius * 0.22F;
    const REAL y1 = cy + radius * 0.20F;
    const REAL x2 = cx + radius * 0.20F;
    const REAL y2 = cy + radius * 0.14F;
    g.FillEllipse(&silverGrad, x1 - nr * 1.25F, y1 - nr * 0.9F, nr * 2.3F, nr * 1.75F);
    g.FillEllipse(&silverGrad, x2 - nr * 1.25F, y2 - nr * 0.9F, nr * 2.3F, nr * 1.75F);
    g.DrawLine(&stemPen, x1 + nr * 0.8F, y1, x1 + nr * 0.8F, cy - radius * 0.28F);
    g.DrawLine(&stemPen, x2 + nr * 0.8F, y2, x2 + nr * 0.8F, cy - radius * 0.34F);
    PointF beam[4] = {
        {x1 + nr * 0.6F, cy - radius * 0.30F},
        {x2 + nr * 1.0F, cy - radius * 0.36F},
        {x2 + nr * 1.0F, cy - radius * 0.21F},
        {x1 + nr * 0.6F, cy - radius * 0.15F},
    };
    g.FillPolygon(&silverGrad, beam, 4);
}

void DrawStoneCoverArtwork(Graphics& g,
                           const RectF& rect,
                           std::uint32_t accentArgb,
                           bool isCustom,
                           int indexSeed,
                           bool large) {
    const Color acc(accentArgb);
    const auto gState = g.Save();

    // Subtle battle-worn weathered tablet contour (tiny notched parchment edges)
    GraphicsPath cardPath;
    const REAL n = large ? 3.0F : 1.4F;
    PointF poly[12] = {
        {rect.X + n, rect.Y},
        {rect.X + rect.Width * 0.38F, rect.Y + n * 0.35F},
        {rect.GetRight() - n, rect.Y},
        {rect.GetRight(), rect.Y + n},
        {rect.GetRight() - n * 0.45F, rect.Y + rect.Height * 0.44F},
        {rect.GetRight(), rect.GetBottom() - n},
        {rect.GetRight() - n, rect.GetBottom()},
        {rect.X + rect.Width * 0.56F, rect.GetBottom() - n * 0.35F},
        {rect.X + n, rect.GetBottom()},
        {rect.X, rect.GetBottom() - n},
        {rect.X + n * 0.45F, rect.Y + rect.Height * 0.55F},
        {rect.X, rect.Y + n},
    };
    cardPath.AddPolygon(poly, 12);
    g.SetClip(&cardPath, Gdiplus::CombineModeIntersect);

    // Base dark atmospheric sky & abyss gradient
    LinearGradientBrush bg(
        PointF(rect.X, rect.Y), PointF(rect.X, rect.GetBottom()),
        Color(255,
              static_cast<BYTE>(18 + acc.GetR() / 4),
              static_cast<BYTE>(22 + acc.GetG() / 4),
              static_cast<BYTE>(24 + acc.GetB() / 4)),
        Color(255, 6, 9, 10));
    g.FillRectangle(&bg, rect);

    // Atmospheric radial moon/hell-portal glow
    const REAL cx = rect.X + rect.Width * 0.5F;
    const REAL cy = rect.Y + rect.Height * 0.46F;
    const REAL r = std::min(rect.Width, rect.Height) * 0.35F;

    GraphicsPath haloP;
    haloP.AddEllipse(rect.X - rect.Width * 0.08F, rect.Y + rect.Height * 0.02F,
                     rect.Width * 1.16F, rect.Height * 0.88F);
    PathGradientBrush rad(&haloP);
    rad.SetCenterColor(Color(large ? 180 : 145, acc.GetR(), acc.GetG(), acc.GetB()));
    Color edgeCol[] = {Color(0, 6, 8, 10)};
    INT cnt = 1;
    rad.SetSurroundColors(edgeCol, &cnt);
    g.FillRectangle(&rad, rect);

    // Silhouette obsidian terrain spires along the bottom third (like Ripatorium arena cards!)
    const REAL horizon = rect.Y + rect.Height * 0.72F;
    PointF crags[9] = {
        {rect.X, rect.GetBottom()},
        {rect.X, horizon + rect.Height * 0.08F},
        {rect.X + rect.Width * 0.18F, horizon - rect.Height * 0.04F},
        {rect.X + rect.Width * 0.34F, horizon + rect.Height * 0.05F},
        {cx, (indexSeed % 2 == 0) ? (horizon - rect.Height * 0.14F) : (horizon - rect.Height * 0.09F)},
        {rect.X + rect.Width * 0.67F, horizon + rect.Height * 0.04F},
        {rect.X + rect.Width * 0.83F, horizon - rect.Height * 0.06F},
        {rect.GetRight(), horizon + rect.Height * 0.07F},
        {rect.GetRight(), rect.GetBottom()},
    };
    SolidBrush cragBr(Color(235, 6, 10, 12));
    g.FillPolygon(&cragBr, crags, 9);

    if (isCustom) {
        // Dark metallic forge vinyl ring + teal/ember equalizer crest
        SolidBrush disc(Color(220, 8, 18, 20));
        g.FillEllipse(&disc, cx - r * 1.08F, cy - r * 1.08F, r * 2.16F, r * 2.16F);
        Pen ring1(Color(215, 76, 202, 188), large ? 2.6F : 1.3F);
        Pen ring2(Color(170, 232, 146, 62), large ? 1.8F : 1.0F);
        g.DrawEllipse(&ring1, cx - r * 1.04F, cy - r * 1.04F, r * 2.08F, r * 2.08F);
        g.DrawEllipse(&ring2, cx - r * 0.68F, cy - r * 0.68F, r * 1.36F, r * 1.36F);
        const int bars = 5;
        const REAL bw = r * 0.15F;
        const REAL gap = r * 0.08F;
        const REAL startX = cx - ((bars * bw) + ((bars - 1) * gap)) * 0.5F;
        const float heights[5] = {0.42F, 0.84F, 1.0F, 0.66F, 0.48F};
        for (int b = 0; b < bars; ++b) {
            const REAL bh = r * 0.72F * heights[(b + indexSeed) % 5];
            SolidBrush barBr(b == 2 ? Color(245, 245, 168, 72) : Color(235, 112, 224, 212));
            g.FillRectangle(&barBr, startX + b * (bw + gap), cy - bh * 0.5F, bw, bh);
        }
    } else {
        // Gothic Dark Ages runic shield seal + Slayer sigil
        Pen runePen(Color(205, acc.GetR(), acc.GetG(), acc.GetB()), large ? 2.5F : 1.3F);
        g.DrawEllipse(&runePen, cx - r * 0.88F, cy - r * 0.88F, r * 1.76F, r * 1.76F);
        PointF hex[4] = {
            {cx, cy - r * 1.05F},
            {cx + r * 0.84F, cy},
            {cx, cy + r * 1.05F},
            {cx - r * 0.84F, cy},
        };
        Pen diamondPen(Color(210, 212, 222, 216), large ? 1.9F : 1.1F);
        g.DrawPolygon(&diamondPen, hex, 4);
        Pen sigilPen(Color(235, 238, 224, 198), large ? 3.0F : 1.5F);
        g.DrawLine(&sigilPen, cx, cy - r * 0.68F, cx, cy + r * 0.68F);
        g.DrawLine(&sigilPen, cx - r * 0.34F, cy - r * 0.16F, cx + r * 0.34F, cy - r * 0.16F);
        if ((indexSeed % 2) == 0) {
            g.DrawLine(&sigilPen, cx - r * 0.26F, cy + r * 0.24F, cx, cy - r * 0.42F);
            g.DrawLine(&sigilPen, cx + r * 0.26F, cy + r * 0.24F, cx, cy - r * 0.42F);
        } else {
            SolidBrush sigilBr(Color(225, 238, 224, 198));
            g.FillEllipse(&sigilBr, cx - r * 0.16F, cy - r * 0.38F, r * 0.32F, r * 0.32F);
        }
    }

    // Dark aged edge vignette so card artwork merges organically into frame
    Pen vignettePen(Color(195, 8, 12, 14), large ? 6.0F : 3.0F);
    g.DrawPath(&vignettePen, &cardPath);

    g.Restore(gState);

    Pen frame(Color(220, 108, 118, 108), large ? 1.8F : 1.2F);
    g.DrawPath(&frame, &cardPath);
}

struct GothicPlateOptions {
    bool active = false;
    bool accentAmber = false;
    bool enabled = true;
    bool hasToggleDiamond = false;
    bool toggleChecked = false;
    bool useMonumentFont = false;
    REAL scale = 1.0F;
};

void DrawGothicPlate(Graphics& g,
                     RocolaUiState& ui,
                     const RocolaFonts& fonts,
                     const RectF& r,
                     const wchar_t* label,
                     int actionId,
                     int param,
                     const GothicPlateOptions& opt) {
    const REAL s = opt.scale;
    const bool hovered = opt.enabled && (ui.hoveredAction == actionId && ui.hoveredParam == param);

    // Beveled Gothic chamfered plate (45-deg notched obsidian-iron corners)
    const REAL ch = std::min(7.0F * s, std::min(r.Width, r.Height) * 0.22F);
    PointF poly[8] = {
        {r.X + ch, r.Y},
        {r.GetRight() - ch, r.Y},
        {r.GetRight(), r.Y + ch},
        {r.GetRight(), r.GetBottom() - ch},
        {r.GetRight() - ch, r.GetBottom()},
        {r.X + ch, r.GetBottom()},
        {r.X, r.GetBottom() - ch},
        {r.X, r.Y + ch},
    };
    GraphicsPath path;
    path.AddPolygon(poly, 8);

    Color topCol(215, 16, 26, 28);
    Color botCol(225, 8, 15, 16);
    Color borderCol(175, 62, 92, 90);
    Color specCol(130, 104, 142, 140);
    Color textCol(240, 212, 224, 222);

    if (!opt.enabled) {
        topCol = Color(130, 11, 17, 18);
        botCol = Color(130, 8, 12, 13);
        borderCol = Color(85, 48, 62, 62);
        specCol = Color(50, 72, 86, 86);
        textCol = Color(120, 124, 136, 136);
    } else if (opt.active && opt.accentAmber) {
        topCol = hovered ? Color(235, 142, 58, 18) : Color(220, 108, 42, 14);
        botCol = Color(235, 34, 16, 8);
        borderCol = Color(250, 236, 152, 62);
        specCol = Color(210, 255, 206, 132);
        textCol = Color(255, 255, 240, 216);
    } else if (opt.active) {
        topCol = hovered ? Color(225, 24, 82, 78) : Color(215, 16, 62, 60);
        botCol = Color(225, 8, 30, 32);
        borderCol = Color(235, 84, 198, 186);
        specCol = Color(180, 146, 244, 236);
        textCol = Color(255, 236, 255, 252);
    } else if (hovered) {
        topCol = Color(225, 26, 52, 54);
        botCol = Color(230, 12, 26, 28);
        borderCol = Color(225, 124, 182, 178);
        specCol = Color(175, 172, 224, 220);
        textCol = Color(255, 244, 250, 248);
    }

    LinearGradientBrush fill(PointF(r.X, r.Y), PointF(r.X, r.GetBottom()), topCol, botCol);
    g.FillPath(&fill, &path);

    Pen pen(borderCol, hovered ? 1.6F : 1.2F);
    g.DrawPath(&pen, &path);

    // Subtle upper metallic specular highlight hairline
    Pen specPen(specCol, 1.0F);
    g.DrawLine(&specPen, r.X + ch + 1.0F, r.Y + 1.2F, r.GetRight() - ch - 1.0F, r.Y + 1.2F);

    Font* fnt = opt.useMonumentFont ? fonts.plateFont.get() : fonts.smallBold.get();
    StringFormat fmt;
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    SolidBrush txtBr(textCol);

    if (opt.hasToggleDiamond) {
        const REAL dSize = 7.8F * s;
        const REAL dx = r.X + 18.0F * s;
        const REAL dy = r.Y + r.Height * 0.5F;
        DrawDiamondToggle(g, dx, dy, dSize, dSize, opt.toggleChecked, opt.accentAmber, !opt.enabled);
        fmt.SetAlignment(Gdiplus::StringAlignmentNear);
        g.DrawString(label, -1, fnt,
                     RectF(dx + 15.0F * s, r.Y, r.Width - (dx - r.X) - 20.0F * s, r.Height),
                     &fmt, &txtBr);
    } else {
        fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(label, -1, fnt, r, &fmt, &txtBr);
    }

    if (opt.enabled && ui.hits.size() < kMaxHitActions * 3U) {
        ui.hits.push_back(HitRegion{r, actionId, param});
    }
}

void DrawDiamondSlider(Graphics& g,
                       RocolaUiState& ui,
                       const RectF& slRect,
                       REAL frac,
                       int actionId,
                       REAL scale,
                       bool amber = false) {
    // Recessed iron groove
    SolidBrush trBg(Color(215, 7, 16, 18));
    g.FillRectangle(&trBg, slRect);

    const REAL clamped = std::clamp(frac, 0.0F, 1.0F);
    LinearGradientBrush trFill(
        PointF(slRect.X, slRect.Y), PointF(slRect.GetRight(), slRect.Y),
        amber ? Color(235, 224, 118, 42) : Color(235, 48, 148, 140),
        amber ? Color(245, 255, 198, 112) : Color(245, 116, 232, 220));
    g.FillRectangle(&trFill, RectF(slRect.X, slRect.Y + 1.0F,
                                   std::max(2.0F, slRect.Width * clamped), slRect.Height - 2.0F));

    Pen slPen(Color(200, 62, 108, 106), 1.2F);
    g.DrawRectangle(&slPen, slRect);

    // Subtle quarter notches
    Pen tickPen(Color(115, 146, 196, 194), 1.0F);
    for (int k = 1; k <= 3; ++k) {
        const REAL tx = slRect.X + slRect.Width * (k * 0.25F);
        g.DrawLine(&tickPen, tx, slRect.Y - 2.0F, tx, slRect.GetBottom() + 2.0F);
    }

    // Glowing diamond slider thumb
    const REAL kx = slRect.X + slRect.Width * clamped;
    const REAL ky = slRect.Y + slRect.Height * 0.5F;
    DrawDiamondToggle(g, kx, ky, 8.5F * scale, 10.5F * scale, true, amber, false);

    if (ui.hits.size() < kMaxHitActions * 3U) {
        ui.hits.push_back(HitRegion{
            RectF(slRect.X, slRect.Y - 10.0F * scale, slRect.Width, slRect.Height + 20.0F * scale),
            actionId, 0});
    }
}

void DrawKeyHint(Graphics& g,
                 const RocolaFonts& fonts,
                 REAL& x,
                 REAL cy,
                 REAL scale,
                 const wchar_t* keyText,
                 const wchar_t* labelText) {
    const REAL keyH = 24.0F * scale;
    const REAL padX = 9.0F * scale;
    StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);

    RectF kBounds{};
    g.MeasureString(keyText, -1, fonts.smallBold.get(), PointF(0, 0), &kBounds);
    const REAL keyW = std::max(keyH, kBounds.Width + padX * 1.4F);
    const RectF keyRect(x, cy - keyH * 0.5F, keyW, keyH);

    // Subtle beveled white/ivory keycap matching Screenshot 1 & 2 bottom bar
    const REAL cut = 3.0F * scale;
    PointF pts[8] = {
        {keyRect.X + cut, keyRect.Y},
        {keyRect.GetRight() - cut, keyRect.Y},
        {keyRect.GetRight(), keyRect.Y + cut},
        {keyRect.GetRight(), keyRect.GetBottom() - cut},
        {keyRect.GetRight() - cut, keyRect.GetBottom()},
        {keyRect.X + cut, keyRect.GetBottom()},
        {keyRect.X, keyRect.GetBottom() - cut},
        {keyRect.X, keyRect.Y + cut},
    };
    SolidBrush keyBg(Color(242, 232, 236, 235));
    g.FillPolygon(&keyBg, pts, 8);
    SolidBrush keyTxt(Color(255, 12, 22, 24));
    g.DrawString(keyText, -1, fonts.smallBold.get(), keyRect, &fmt, &keyTxt);

    x += keyW + 8.0F * scale;

    RectF lBounds{};
    g.MeasureString(labelText, -1, fonts.body.get(), PointF(0, 0), &lBounds);
    const RectF lblRect(x, cy - keyH * 0.65F, lBounds.Width + 6.0F * scale, keyH * 1.3F);
    StringFormat lfmt;
    lfmt.SetAlignment(Gdiplus::StringAlignmentNear);
    lfmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    SolidBrush lTxt(Color(232, 220, 232, 230));
    g.DrawString(labelText, -1, fonts.body.get(), lblRect, &lfmt, &lTxt);

    x += lBounds.Width + 24.0F * scale;
}

void DrawVerticalDivider(Graphics& g, REAL x, REAL topY, REAL botY, REAL scale) {
    LinearGradientBrush lineBrush(
        PointF(x, topY), PointF(x, botY),
        Color(220, 62, 134, 130), Color(220, 46, 104, 102));
    Pen p(&lineBrush, std::max(1.4F, 1.8F * scale));
    g.DrawLine(&p, x, topY + 12.0F * scale, x, botY - 12.0F * scale);

    auto drawStarCap = [&](REAL cy) {
        const REAL outer = 10.0F * scale;
        const REAL inner = 3.0F * scale;
        PointF star[8] = {
            {x, cy - outer}, {x + inner, cy - inner},
            {x + outer, cy}, {x + inner, cy + inner},
            {x, cy + outer}, {x - inner, cy + inner},
            {x - outer, cy}, {x - inner, cy - inner},
        };
        SolidBrush glow(Color(110, 95, 248, 236));
        g.FillEllipse(&glow, x - outer * 1.2F, cy - outer * 1.2F, outer * 2.4F, outer * 2.4F);
        SolidBrush starBr(Color(245, 168, 255, 246));
        g.FillPolygon(&starBr, star, 8);
    };
    drawStarCap(topY + 6.0F * scale);
    drawStarCap(botY - 6.0F * scale);
}

void DrawSerifTab(Graphics& g,
                  RocolaUiState& ui,
                  const RocolaFonts& fonts,
                  const RectF& rect,
                  REAL baselineY,
                  const wchar_t* label,
                  int tabIdx,
                  REAL s) {
    const bool active = (ui.activeTab == tabIdx);
    const bool hovered = (ui.hoveredAction == ActSelectTab && ui.hoveredParam == tabIdx);

    if (active) {
        GraphicsPath haloPath;
        haloPath.AddEllipse(rect.X, rect.Y + 4.0F * s, rect.Width, rect.Height + 12.0F * s);
        PathGradientBrush halo(&haloPath);
        halo.SetCenterColor(Color(65, 240, 132, 42));
        Color surr[] = {Color(0, 0, 0, 0)};
        INT cnt = 1;
        halo.SetSurroundColors(surr, &cnt);
        g.FillEllipse(&halo, rect.X, rect.Y + 4.0F * s, rect.Width, rect.Height + 12.0F * s);
    }

    StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    Color txtCol = active
                       ? Color(255, 245, 222, 178)
                       : (hovered ? Color(245, 226, 238, 236) : Color(205, 142, 172, 170));
    SolidBrush txtBr(txtCol);
    g.DrawString(label, -1, fonts.tabFont.get(), rect, &fmt, &txtBr);

    if (active) {
        LinearGradientBrush barGrad(
            PointF(rect.X, baselineY), PointF(rect.GetRight(), baselineY),
            Color(30, 220, 110, 32), Color(255, 255, 184, 88));
        // Symmetrical center peak amber underline
        const REAL midX = rect.X + rect.Width * 0.5F;
        LinearGradientBrush leftHalf(
            PointF(rect.X, baselineY), PointF(midX, baselineY),
            Color(15, 220, 110, 32), Color(255, 255, 184, 88));
        LinearGradientBrush rightHalf(
            PointF(midX, baselineY), PointF(rect.GetRight(), baselineY),
            Color(255, 255, 184, 88), Color(15, 220, 110, 32));
        Pen lPen(&leftHalf, 2.8F * s);
        Pen rPen(&rightHalf, 2.8F * s);
        g.DrawLine(&lPen, rect.X + 8.0F * s, baselineY, midX, baselineY);
        g.DrawLine(&rPen, midX, baselineY, rect.GetRight() - 8.0F * s, baselineY);
        DrawDiamondToggle(g, midX, baselineY, 5.5F * s, 5.5F * s, true, true, false);
    } else if (hovered) {
        Pen hPen(Color(150, 128, 198, 194), 1.6F * s);
        g.DrawLine(&hPen, rect.X + 18.0F * s, baselineY, rect.GetRight() - 18.0F * s, baselineY);
    }

    if (ui.hits.size() < kMaxHitActions * 3U) {
        ui.hits.push_back(HitRegion{rect, ActSelectTab, tabIdx});
    }
}

void RenderRocolaFrame(Graphics& g, RocolaUiState& ui, RocolaFonts& fonts, int width, int height) {
    ui.hits.clear();
    ui.timelineCustomIdx = -1;

    const REAL w = static_cast<REAL>(width);
    const REAL h = static_cast<REAL>(height);
    const REAL s = std::clamp(std::min(w / 1920.0F, h / 1080.0F), 0.55F, 2.0F);
    EnsureScaledFonts(fonts, s);

    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    DrawObsidianTealBackground(g, fonts, w, h, s);

    const REAL marginX = 58.0F * s;
    const REAL headerTopY = 24.0F * s;
    const REAL headerLineY = 88.0F * s;

    // 1) Header: Classic Palatino "Rocola" + Native Underline Serif Tabs + Minimize/Close Icons
    {
        StringFormat nearFmt;
        nearFmt.SetAlignment(Gdiplus::StringAlignmentNear);
        nearFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        SolidBrush shBr(Color(150, 0, 0, 0));
        SolidBrush titleBr(Color(246, 200, 218, 216));
        const RectF tRc(marginX, headerTopY + 4.0F * s, 260.0F * s, 50.0F * s);
        g.DrawString(L"Rocola", -1, fonts.headerTitle.get(),
                     RectF(tRc.X + 1.5F, tRc.Y + 2.0F, tRc.Width, tRc.Height), &nearFmt, &shBr);
        g.DrawString(L"Rocola", -1, fonts.headerTitle.get(), tRc, &nearFmt, &titleBr);

        // Full-width subtle slate horizon line beneath tabs
        LinearGradientBrush hGrad(
            PointF(marginX, headerLineY), PointF(w - marginX, headerLineY),
            Color(40, 48, 96, 94), Color(205, 68, 134, 130));
        Pen hLine(Color(185, 50, 96, 94), 1.3F * s);
        g.DrawLine(&hLine, marginX, headerLineY, w - marginX, headerLineY);

        // Etched Minimize (—) and Close (×) buttons at far right
        const REAL iconW = 38.0F * s;
        const REAL iconH = 34.0F * s;
        const REAL iconY = headerTopY + 12.0F * s;
        const REAL closeX = w - marginX - iconW;
        const REAL minX = closeX - 8.0F * s - iconW;

        GothicPlateOptions minOpt{};
        minOpt.scale = s;
        DrawGothicPlate(g, ui, fonts, RectF(minX, iconY, iconW, iconH),
                        L"\u2014", ActMinimizeWindow, 0, minOpt);

        GothicPlateOptions closeOpt{};
        closeOpt.scale = s;
        closeOpt.accentAmber = true;
        DrawGothicPlate(g, ui, fonts, RectF(closeX, iconY, iconW, iconH),
                        L"\u00D7", ActCloseWindow, 0, closeOpt);

        // Native DOOM underline serif tabs cleanly positioned to the left of window controls
        const REAL tab2W = 300.0F * s;
        const REAL tab1W = 290.0F * s;
        const REAL tabY = headerTopY + 8.0F * s;
        const REAL tabH = headerLineY - tabY;
        const REAL tab2X = minX - 28.0F * s - tab2W;
        const REAL tab1X = tab2X - 18.0F * s - tab1W;

        DrawSerifTab(g, ui, fonts, RectF(tab1X, tabY, tab1W, tabH), headerLineY,
                     L"Selecci\u00F3n (Carga 100%)", 0, s);
        DrawSerifTab(g, ui, fonts, RectF(tab2X, tabY, tab2W, tabH), headerLineY,
                     L"Tu M\u00FAsica (Tiempos y Loop)", 1, s);
    }

    // 2) Left Column: Tracklist
    const REAL divX = w * 0.468F;
    const REAL bodyTop = headerLineY + 26.0F * s;
    const REAL bodyBot = h - 98.0F * s;
    const REAL listX = marginX;
    const REAL listW = divX - marginX - 38.0F * s;
    const REAL listH = bodyBot - bodyTop;
    ui.listClipRect = RectF(listX, bodyTop, listW, listH);

    const std::vector<ListRowItem> rows = BuildRowsForTab(ui);
    if (ui.focusedRow >= static_cast<int>(rows.size())) {
        ui.focusedRow = std::max(0, static_cast<int>(rows.size()) - 1);
    }
    const REAL rowH = 82.0F * s;
    const REAL totalContentH = static_cast<REAL>(rows.size()) * rowH;
    ui.maxScrollPx = std::max(0.0F, totalContentH - listH);
    ui.scrollOffsetPx = std::clamp(ui.scrollOffsetPx, 0.0F, ui.maxScrollPx);

    const auto catalog = GetMusicCatalog();

    g.SetClip(ui.listClipRect);
    for (int rIdx = 0; rIdx < static_cast<int>(rows.size()); ++rIdx) {
        const REAL ry = bodyTop + rIdx * rowH - ui.scrollOffsetPx;
        if (ry + rowH < bodyTop || ry > bodyBot) {
            continue;
        }
        const auto& item = rows[rIdx];
        const bool isFocused = (rIdx == ui.focusedRow);
        const bool isHovered = (ui.hoveredAction == ActFocusRow && ui.hoveredParam == rIdx);

        bool checked = false;
        bool isPlayingNow = false;
        std::wstring titleText;
        std::wstring subText;
        std::uint32_t thumbAccent = 0xFF3E7B79U;

        if (item.kind == ListRowItem::Kind::Shuffle) {
            checked = ui.cfg.shuffleSupercharge;
            titleText = L"Modo aleatorio";
            int officialCount = 0;
            for (const auto& id : ui.cfg.selectedOfficialIds) {
                const MusicCatalogEntry* e = FindMusicCatalogById(id);
                if (e != nullptr && !(e->requiresDlc1 && !ui.dlc1Owned)) {
                    ++officialCount;
                }
            }
            const int customCount = static_cast<int>(std::count_if(
                ui.cfg.customTracks.begin(), ui.cfg.customTracks.end(),
                [](const CustomMusicTrack& t) { return t.enabledSupercharge; }));
            wchar_t sb[96]{};
            swprintf_s(sb, L"Carga 100%%  \u00B7  %d pistas elegidas", officialCount + customCount);
            subText = sb;
        } else if (item.kind == ListRowItem::Kind::Official) {
            const auto& entry = catalog[item.catalogIndex];
            checked = ContainsIn(ui.cfg.selectedOfficialIds, entry.id);
            isPlayingNow = ui.officialPreviewPlaying && (ui.officialPreviewSwitch == entry.switchId);
            titleText = entry.displayTitleEs;
            subText = L"de Finishing Move";
            if (ContainsIn(ui.cfg.combatOfficialIds, entry.id) && ui.cfg.combatOverrideEnabled) {
                subText += L"  \u00B7  100% + Combate";
            }
            thumbAccent = entry.accentArgb;
        } else {
            const auto& tr = ui.cfg.customTracks[item.customIndex];
            checked = tr.enabledSupercharge;
            isPlayingNow = ui.customPlaying && (ui.activeCustomIndex == item.customIndex);
            titleText = CleanCustomDisplayName(tr.fileNameUtf8);
            const std::wstring stStr = FormatSecMmSs(tr.startSec);
            const std::wstring endStr =
                (tr.loopEndSec > 0.5) ? FormatSecMmSs(tr.loopEndSec) : L"Final";
            const std::wstring restartStr =
                (tr.startSec > 0.01) ? stStr : L"00:01";
            wchar_t sb[160]{};
            if (tr.loopEnabled) {
                swprintf_s(sb, L"Tu m\u00FAsica (%s)  \u00B7  Inicio %s  \u00B7  Loop %s -> %s",
                           ExtLabelUpper(tr.fileNameUtf8).c_str(),
                           stStr.c_str(), endStr.c_str(), restartStr.c_str());
            } else {
                swprintf_s(sb, L"Tu m\u00FAsica (%s)  \u00B7  Inicio %s  \u00B7  Sin loop",
                           ExtLabelUpper(tr.fileNameUtf8).c_str(), stStr.c_str());
            }
            subText = sb;
            thumbAccent = 0xFF2FA89CU;
        }

        const RectF rowRect(listX + 20.0F * s, ry + 3.0F * s, listW - 26.0F * s, rowH - 8.0F * s);

        if (isFocused) {
            DrawEmberFocusRow(g, rowRect, s);
        } else if (isHovered) {
            LinearGradientBrush hoverGrad(
                PointF(rowRect.X, rowRect.Y), PointF(rowRect.GetRight(), rowRect.Y),
                Color(68, 28, 72, 74), Color(0, 14, 38, 40));
            g.FillRectangle(&hoverGrad, rowRect);
        }

        // Left selection diamond hitbox
        const REAL diaX = listX + 21.0F * s;
        const REAL diaY = ry + rowH * 0.5F;
        if (item.kind != ListRowItem::Kind::Shuffle || ui.cfg.shuffleSupercharge) {
            DrawDiamondToggle(g, diaX, diaY, 10.2F * s, 10.2F * s, checked, isFocused);
        } else {
            DrawDiamondToggle(g, diaX, diaY, 10.2F * s, 10.2F * s, false, isFocused);
        }
        if (ui.hits.size() < kMaxHitActions * 3U) {
            ui.hits.push_back(HitRegion{
                RectF(listX, ry + 6.0F * s, 44.0F * s, rowH - 12.0F * s),
                ActToggleRowCheck, rIdx});
        }

        // Thumbnail cover card
        const REAL thumbSz = 56.0F * s;
        const REAL thumbX = listX + 52.0F * s;
        const REAL thumbY = ry + (rowH - thumbSz) * 0.5F;
        const RectF thumbRect(thumbX, thumbY, thumbSz, thumbSz);
        if (item.kind == ListRowItem::Kind::Shuffle) {
            DrawShuffleEmblem(g, thumbX + thumbSz * 0.5F, thumbY + thumbSz * 0.5F,
                              thumbSz * 0.44F, false);
        } else {
            const int seed = (item.kind == ListRowItem::Kind::Official)
                                 ? item.catalogIndex
                                 : item.customIndex;
            DrawStoneCoverArtwork(g, thumbRect, thumbAccent,
                                  item.kind == ListRowItem::Kind::Custom, seed, false);
        }

        // Row text
        const REAL txtX = thumbX + thumbSz + 18.0F * s;
        const REAL txtW = (listX + listW) - txtX - 18.0F * s;
        StringFormat tfmt;
        tfmt.SetAlignment(Gdiplus::StringAlignmentNear);
        tfmt.SetLineAlignment(Gdiplus::StringAlignmentFar);
        tfmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        tfmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Color titleCol = isFocused
                             ? Color(255, 248, 243, 232)
                             : Color(235, 128, 174, 168);
        if (isPlayingNow) {
            titleCol = Color(255, 148, 246, 224);
        }
        SolidBrush tBr(titleCol);
        g.DrawString(titleText.c_str(), -1, fonts.rowTitle.get(),
                     RectF(txtX, ry + 5.0F * s, txtW, rowH * 0.49F), &tfmt, &tBr);

        StringFormat sfmt;
        sfmt.SetAlignment(Gdiplus::StringAlignmentNear);
        sfmt.SetLineAlignment(Gdiplus::StringAlignmentNear);
        sfmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sfmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        SolidBrush sBr(isFocused ? Color(220, 212, 216, 212) : Color(185, 128, 142, 142));
        g.DrawString(subText.c_str(), -1, fonts.rowSub.get(),
                     RectF(txtX, ry + rowH * 0.51F, txtW, rowH * 0.40F), &sfmt, &sBr);

        // Subtle fading bottom hairline (matching Screenshot 2 list rhythm)
        LinearGradientBrush sepGrad(
            PointF(thumbX, ry + rowH), PointF(listX + listW - 14.0F * s, ry + rowH),
            Color(95, 42, 82, 82), Color(10, 28, 56, 56));
        Pen sep(&sepGrad, 1.0F);
        g.DrawLine(&sep, thumbX, ry + rowH - 1.0F, listX + listW - 14.0F * s, ry + rowH - 1.0F);

        if (ui.hits.size() < kMaxHitActions * 3U) {
            ui.hits.push_back(HitRegion{
                RectF(listX + 44.0F * s, ry + 2.0F * s, listW - 56.0F * s, rowH - 4.0F * s),
                ActFocusRow, rIdx});
        }
    }
    g.ResetClip();

    // Subtle Gothic scrollbar if overflowing
    if (ui.maxScrollPx > 1.0F) {
        const REAL sbX = listX + listW - 8.0F * s;
        SolidBrush trackBr(Color(85, 16, 40, 42));
        g.FillRectangle(&trackBr, sbX, bodyTop, 4.0F * s, listH);
        const REAL thumbFrac = std::clamp(listH / totalContentH, 0.08F, 1.0F);
        const REAL thumbH = listH * thumbFrac;
        const REAL thumbY = bodyTop + (listH - thumbH) * (ui.scrollOffsetPx / ui.maxScrollPx);
        SolidBrush thumbBr(Color(200, 96, 174, 168));
        g.FillRectangle(&thumbBr, sbX, thumbY, 4.0F * s, thumbH);
    }

    if (ui.activeTab == 1 && ui.cfg.customTracks.empty()) {
        StringFormat cfmt;
        cfmt.SetAlignment(Gdiplus::StringAlignmentCenter);
        cfmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        SolidBrush infoBr(Color(220, 168, 206, 204));
        std::wstring msg =
            L"No hay canciones personalizadas todav\u00EDa.\n\n"
            L"Copi\u00E1 tus archivos .mp3, .wav, .flac o .m4a dentro de:\n" +
            ui.musicDir.wstring() +
            L"\n\nLuego toc\u00E1 Recargar Canciones.";
        g.DrawString(msg.c_str(), -1, fonts.body.get(), ui.listClipRect, &cfmt, &infoBr);
    }

    // 3) Center Divider
    DrawVerticalDivider(g, divX, bodyTop, bodyBot, s);

    // 4) Right Detail Panel
    const REAL rightX = divX + 46.0F * s;
    const REAL rightW = (w - marginX) - rightX;
    const REAL rightCenterX = rightX + rightW * 0.5F;

    if (rows.empty() || (ui.activeTab == 1 && ui.cfg.customTracks.empty())) {
        DrawShuffleEmblem(g, rightCenterX, bodyTop + 170.0F * s, 96.0F * s, true);
        StringFormat cfmt;
        cfmt.SetAlignment(Gdiplus::StringAlignmentCenter);
        cfmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        SolidBrush ttl(Color(246, 240, 244, 240));
        g.DrawString(L"Tu M\u00FAsica Personalizada", -1, fonts.detailTitle.get(),
                     RectF(rightX, bodyTop + 290.0F * s, rightW, 44.0F * s), &cfmt, &ttl);
        const REAL btnW = 240.0F * s;
        const REAL btnH = 44.0F * s;
        GothicPlateOptions openOpt{};
        openOpt.active = true;
        openOpt.accentAmber = true;
        openOpt.scale = s;
        GothicPlateOptions resOpt{};
        resOpt.scale = s;
        DrawGothicPlate(g, ui, fonts,
                        RectF(rightCenterX - btnW - 10.0F * s, bodyTop + 360.0F * s, btnW, btnH),
                        L"Abrir carpeta music\\", ActOpenMusicFolder, 0, openOpt);
        DrawGothicPlate(g, ui, fonts,
                        RectF(rightCenterX + 10.0F * s, bodyTop + 360.0F * s, btnW, btnH),
                        L"Recargar canciones", ActRescanFolder, 0, resOpt);
    } else {
        const auto& focused = rows[ui.focusedRow];

        if (focused.kind == ListRowItem::Kind::Shuffle) {
            DrawShuffleEmblem(g, rightCenterX, bodyTop + 148.0F * s, 104.0F * s, true);
            StringFormat cfmt;
            cfmt.SetAlignment(Gdiplus::StringAlignmentCenter);
            cfmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            SolidBrush ttl(Color(248, 244, 246, 240));
            g.DrawString(L"Modo aleatorio", -1, fonts.detailTitle.get(),
                         RectF(rightX, bodyTop + 262.0F * s, rightW, 44.0F * s), &cfmt, &ttl);

            const REAL cardX = rightX + 26.0F * s;
            const REAL cardW = rightW - 52.0F * s;
            REAL cy = bodyTop + 324.0F * s;
            const REAL rowBtnH = 42.0F * s;

            GothicPlateOptions enOpt{};
            enOpt.active = ui.cfg.musicEnabled;
            enOpt.accentAmber = true;
            enOpt.hasToggleDiamond = true;
            enOpt.toggleChecked = ui.cfg.musicEnabled;
            enOpt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(cardX, cy, cardW, rowBtnH),
                            ui.cfg.musicEnabled
                                ? L"M\u00FAsica Hellwalker: Activada"
                                : L"M\u00FAsica Hellwalker: Desactivada",
                            ActToggleEnabled, 0, enOpt);
            cy += rowBtnH + 12.0F * s;

            GothicPlateOptions shOpt{};
            shOpt.active = ui.cfg.shuffleSupercharge;
            shOpt.hasToggleDiamond = true;
            shOpt.toggleChecked = ui.cfg.shuffleSupercharge;
            shOpt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(cardX, cy, cardW * 0.49F, rowBtnH),
                            ui.cfg.shuffleSupercharge
                                ? L"Aleatorio al 100%"
                                : L"En orden al 100%",
                            ActToggleShuffle, 0, shOpt);

            GothicPlateOptions cbOpt{};
            cbOpt.active = ui.cfg.combatOverrideEnabled;
            cbOpt.hasToggleDiamond = true;
            cbOpt.toggleChecked = ui.cfg.combatOverrideEnabled;
            cbOpt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(cardX + cardW * 0.51F, cy, cardW * 0.49F, rowBtnH),
                            ui.cfg.combatOverrideEnabled
                                ? L"Tambi\u00E9n en Combate"
                                : L"Solo al llegar al 100%",
                            ActToggleCombatOverride, 0, cbOpt);
            cy += rowBtnH + 16.0F * s;

            // Hold duration row with recessed Cinzel readout
            {
                StringFormat nearFmt;
                nearFmt.SetAlignment(Gdiplus::StringAlignmentNear);
                nearFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                SolidBrush lbl(Color(225, 194, 218, 216));
                g.DrawString(L"Duraci\u00F3n al 100%:", -1, fonts.body.get(),
                             RectF(cardX, cy, 180.0F * s, 40.0F * s), &nearFmt, &lbl);

                GothicPlateOptions stepOpt{};
                stepOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(cardX + 190.0F * s, cy, 74.0F * s, 40.0F * s),
                                L"-5s", ActAdjustHoldSec, -5, stepOpt);

                const RectF valBox(cardX + 272.0F * s, cy, 94.0F * s, 40.0F * s);
                SolidBrush valBg(Color(195, 7, 15, 17));
                Pen valPen(Color(150, 52, 92, 90), 1.2F);
                g.FillRectangle(&valBg, valBox);
                g.DrawRectangle(&valPen, valBox);
                wchar_t valBuf[32]{};
                swprintf_s(valBuf, L"%d s", ui.cfg.superchargeHoldSec);
                g.DrawString(valBuf, -1, fonts.bigTime.get(), valBox, &cfmt, &ttl);

                DrawGothicPlate(g, ui, fonts, RectF(cardX + 374.0F * s, cy, 74.0F * s, 40.0F * s),
                                L"+5s", ActAdjustHoldSec, 5, stepOpt);
                cy += 54.0F * s;
            }

            // Custom volume grooved diamond slider
            {
                StringFormat nearFmt;
                nearFmt.SetAlignment(Gdiplus::StringAlignmentNear);
                nearFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                SolidBrush lbl(Color(225, 194, 218, 216));
                wchar_t vLbl[64]{};
                swprintf_s(vLbl, L"Volumen Tu M\u00FAsica (%d%%):", ui.cfg.customVolume);
                g.DrawString(vLbl, -1, fonts.body.get(),
                             RectF(cardX, cy, 240.0F * s, 32.0F * s), &nearFmt, &lbl);
                const RectF slRect(cardX + 250.0F * s, cy + 8.0F * s, cardW - 256.0F * s, 16.0F * s);
                ui.volumeSliderRect = slRect;
                DrawDiamondSlider(g, ui, slRect, ui.cfg.customVolume / 100.0F, ActVolumeSlider, s, false);
                cy += 50.0F * s;
            }

            GothicPlateOptions folderOpt{};
            folderOpt.active = true;
            folderOpt.accentAmber = true;
            folderOpt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(cardX, cy, cardW * 0.49F, rowBtnH),
                            L"Abrir carpeta music\\", ActOpenMusicFolder, 0, folderOpt);

            GothicPlateOptions scanOpt{};
            scanOpt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(cardX + cardW * 0.51F, cy, cardW * 0.49F, rowBtnH),
                            L"Recargar canciones", ActRescanFolder, 0, scanOpt);

        } else if (focused.kind == ListRowItem::Kind::Official) {
            const auto& entry = catalog[focused.catalogIndex];
            const REAL artSz = 240.0F * s;
            const RectF artRect(rightCenterX - artSz * 0.5F, bodyTop + 32.0F * s, artSz, artSz);

            // Subtle misty halo behind card art
            GraphicsPath artHaloP;
            artHaloP.AddEllipse(artRect.X - 38.0F * s, artRect.Y - 38.0F * s,
                                artSz + 76.0F * s, artSz + 76.0F * s);
            PathGradientBrush artHalo(&artHaloP);
            const Color accCol(entry.accentArgb);
            artHalo.SetCenterColor(Color(75, accCol.GetR(), accCol.GetG(), accCol.GetB()));
            Color zero[] = {Color(0, 0, 0, 0)};
            INT cnt = 1;
            artHalo.SetSurroundColors(zero, &cnt);
            g.FillEllipse(&artHalo, artRect.X - 38.0F * s, artRect.Y - 38.0F * s,
                          artSz + 76.0F * s, artSz + 76.0F * s);

            DrawStoneCoverArtwork(g, artRect, entry.accentArgb, false, focused.catalogIndex, true);

            StringFormat cfmt;
            cfmt.SetAlignment(Gdiplus::StringAlignmentCenter);
            cfmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            SolidBrush ttl(Color(248, 244, 246, 240));
            g.DrawString(entry.displayTitleEs, -1, fonts.detailTitle.get(),
                         RectF(rightX, artRect.GetBottom() + 24.0F * s, rightW, 42.0F * s), &cfmt, &ttl);

            SolidBrush sub(Color(210, 152, 196, 194));
            std::wstring info = L"de Finishing Move   \u00B7   ";
            info += entry.requiresDlc1 ? L"DLC1 Revelations" : L"Campa\u00F1a Base";
            g.DrawString(info.c_str(), -1, fonts.body.get(),
                         RectF(rightX, artRect.GetBottom() + 68.0F * s, rightW, 28.0F * s), &cfmt, &sub);

            SolidBrush noteBr(Color(180, 134, 154, 154));
            g.DrawString(L"Pista oficial del juego (sincronizaci\u00F3n nativa con Wwise integrada).",
                         -1, fonts.rowSub.get(),
                         RectF(rightX, artRect.GetBottom() + 98.0F * s, rightW, 26.0F * s), &cfmt, &noteBr);

            const bool selSup = ContainsIn(ui.cfg.selectedOfficialIds, entry.id);
            const bool selCmb = ContainsIn(ui.cfg.combatOfficialIds, entry.id);
            const bool isPrev = ui.officialPreviewPlaying && (ui.officialPreviewSwitch == entry.switchId);

            const REAL btnX = rightX + 36.0F * s;
            const REAL btnW = rightW - 72.0F * s;
            REAL by = artRect.GetBottom() + 148.0F * s;

            GothicPlateOptions supOpt{};
            supOpt.active = selSup;
            supOpt.accentAmber = true;
            supOpt.hasToggleDiamond = true;
            supOpt.toggleChecked = selSup;
            supOpt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(btnX, by, btnW * 0.49F, 46.0F * s),
                            L"Incluir al 100%", ActToggleOfficialSupercharge,
                            focused.catalogIndex, supOpt);

            GothicPlateOptions cmbOpt{};
            cmbOpt.active = selCmb;
            cmbOpt.hasToggleDiamond = true;
            cmbOpt.toggleChecked = selCmb;
            cmbOpt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(btnX + btnW * 0.51F, by, btnW * 0.49F, 46.0F * s),
                            L"Incluir en Combate", ActToggleOfficialCombat,
                            focused.catalogIndex, cmbOpt);
            by += 60.0F * s;

            const wchar_t* prevLabel = !ui.gameRunning
                                           ? L"Abr\u00ED el juego para previsualizar pistas oficiales"
                                           : (isPrev ? L"\u25A0  Detener escucha en el juego"
                                                     : L"\u25B6  Escuchar esta pista ahora");
            GothicPlateOptions prevOpt{};
            prevOpt.active = isPrev;
            prevOpt.accentAmber = true;
            prevOpt.enabled = ui.gameRunning;
            prevOpt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(btnX, by, btnW, 48.0F * s),
                            prevLabel, ActPreviewOfficial, focused.catalogIndex, prevOpt);

        } else {
            // Custom User Music Track Editor (Start Time + Loop + Engraved Waveform)
            const int cIdx = focused.customIndex;
            const auto& tr = ui.cfg.customTracks[cIdx];
            const bool isThisPlaying = ui.customPlaying && (ui.activeCustomIndex == cIdx);
            const double durSec = isThisPlaying && ui.customDurationSec > 0.5
                                      ? ui.customDurationSec
                                      : tr.cachedDurationSec;
            const double curPos = isThisPlaying ? ui.customCurSec : tr.startSec;

            // Top mini-header card
            const REAL thumbSz = 96.0F * s;
            const REAL pad = 26.0F * s;
            const REAL editX = rightX + pad;
            const REAL editW = rightW - pad * 2.0F;
            DrawStoneCoverArtwork(g, RectF(editX, bodyTop + 14.0F * s, thumbSz, thumbSz),
                                  0xFF2FA89CU, true, cIdx, true);

            StringFormat nearFmt;
            nearFmt.SetAlignment(Gdiplus::StringAlignmentNear);
            nearFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            nearFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
            nearFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            SolidBrush ttl(Color(248, 244, 246, 240));
            const std::wstring wName = CleanCustomDisplayName(tr.fileNameUtf8);
            g.DrawString(wName.c_str(), -1, fonts.detailTitle.get(),
                         RectF(editX + thumbSz + 20.0F * s, bodyTop + 16.0F * s,
                               editW - thumbSz - 20.0F * s, 44.0F * s),
                         &nearFmt, &ttl);

            wchar_t metaBuf[160]{};
            swprintf_s(metaBuf, L"Archivo: %s   \u00B7   Duraci\u00F3n: %s",
                       ExtLabelUpper(tr.fileNameUtf8).c_str(),
                       durSec > 0.5 ? FormatSecMmSs(durSec).c_str() : L"--:--");
            SolidBrush metaBr(Color(205, 148, 192, 188));
            g.DrawString(metaBuf, -1, fonts.body.get(),
                         RectF(editX + thumbSz + 20.0F * s, bodyTop + 62.0F * s,
                               editW - thumbSz - 20.0F * s, 28.0F * s),
                         &nearFmt, &metaBr);

            // Row of 3 diamond-toggled Gothic plates
            REAL cy = bodyTop + 128.0F * s;
            const REAL tW = (editW - 18.0F * s) / 3.0F;

            GothicPlateOptions t1Opt{};
            t1Opt.active = tr.enabledSupercharge;
            t1Opt.accentAmber = true;
            t1Opt.hasToggleDiamond = true;
            t1Opt.toggleChecked = tr.enabledSupercharge;
            t1Opt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(editX, cy, tW, 42.0F * s),
                            L"Carga 100%", ActToggleCustomSupercharge, cIdx, t1Opt);

            GothicPlateOptions t2Opt{};
            t2Opt.active = tr.enabledCombat;
            t2Opt.hasToggleDiamond = true;
            t2Opt.toggleChecked = tr.enabledCombat;
            t2Opt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(editX + tW + 9.0F * s, cy, tW, 42.0F * s),
                            L"Combate", ActToggleCustomCombat, cIdx, t2Opt);

            GothicPlateOptions t3Opt{};
            t3Opt.active = tr.loopEnabled;
            t3Opt.hasToggleDiamond = true;
            t3Opt.toggleChecked = tr.loopEnabled;
            t3Opt.scale = s;
            DrawGothicPlate(g, ui, fonts, RectF(editX + (tW + 9.0F * s) * 2.0F, cy, tW, 42.0F * s),
                            tr.loopEnabled ? L"Loop Activo" : L"Sin Loop",
                            ActToggleCustomLoop, cIdx, t3Opt);
            cy += 58.0F * s;

            // Engraved Waveform Timeline Scrubber Bar
            {
                const double timelineDur =
                    (durSec > 1.0) ? durSec : std::max(180.0, tr.loopEndSec + 10.0);
                const RectF tlRect(editX, cy + 26.0F * s, editW, 28.0F * s);
                ui.timelineRect = tlRect;
                ui.timelineCustomIdx = cIdx;
                ui.timelineDuration = timelineDur;

                wchar_t timeLbl[96]{};
                swprintf_s(timeLbl,
                           L"Posici\u00F3n: %s / %s   \u00B7   Hac\u00E9 clic en la barra para adelantar",
                           FormatSecMmSs(curPos).c_str(),
                           durSec > 0.5 ? FormatSecMmSs(durSec).c_str() : L"--:--");
                SolidBrush lblBr(Color(215, 178, 208, 206));
                g.DrawString(timeLbl, -1, fonts.rowSub.get(),
                             RectF(editX, cy - 6.0F * s, editW, 22.0F * s), &nearFmt, &lblBr);

                SolidBrush trackBg(Color(220, 7, 17, 19));
                g.FillRectangle(&trackBg, tlRect);

                const double loopRestart = ResolveCustomLoopRestartSec(tr.startSec, timelineDur);
                const double loopEndEff =
                    ResolveCustomLoopEndSec(tr.startSec, tr.loopEndSec, timelineDur);

                if (tr.loopEnabled && loopEndEff > loopRestart && timelineDur > 0.0) {
                    const REAL x0 = tlRect.X + tlRect.Width *
                                                   static_cast<REAL>(std::clamp(loopRestart / timelineDur, 0.0, 1.0));
                    const REAL x1 = tlRect.X + tlRect.Width *
                                                   static_cast<REAL>(std::clamp(loopEndEff / timelineDur, 0.0, 1.0));
                    SolidBrush zoneBr(Color(52, 54, 186, 174));
                    g.FillRectangle(&zoneBr, x0, tlRect.Y, std::max(2.0F, x1 - x0), tlRect.Height);
                }

                // 64 deterministic engraved waveform bars seeded from filename hash
                const std::uint32_t seedBase = HashString32(tr.fileNameUtf8);
                constexpr int kBars = 64;
                const REAL slotW = tlRect.Width / static_cast<REAL>(kBars);
                const REAL barW = std::max(2.0F, slotW * 0.58F);
                const double pFracPos = (timelineDur > 0.0) ? std::clamp(curPos / timelineDur, 0.0, 1.0) : 0.0;
                const double sFracLoop =
                    (timelineDur > 0.0) ? std::clamp(loopRestart / timelineDur, 0.0, 1.0) : 0.0;
                const double eFracLoop =
                    (timelineDur > 0.0) ? std::clamp(loopEndEff / timelineDur, 0.0, 1.0) : 1.0;

                for (int b = 0; b < kBars; ++b) {
                    const std::uint32_t hv = FastHash32(seedBase ^ (static_cast<std::uint32_t>(b) * 0x9E3779B1U));
                    const REAL normH = 0.22F + 0.72F * (static_cast<float>(hv & 255U) / 255.0F);
                    const REAL bh = (tlRect.Height - 6.0F * s) * normH;
                    const REAL bx = tlRect.X + b * slotW + (slotW - barW) * 0.5F;
                    const REAL by = tlRect.Y + (tlRect.Height - bh) * 0.5F;
                    const double bPos = (static_cast<double>(b) + 0.5) / static_cast<double>(kBars);

                    Color barCol(130, 42, 82, 82);
                    if (isThisPlaying && bPos <= pFracPos) {
                        barCol = Color(235, 242, 138, 52);
                    } else if (tr.loopEnabled && bPos >= sFracLoop && bPos <= eFracLoop) {
                        barCol = Color(205, 76, 206, 194);
                    }
                    SolidBrush bBr(barCol);
                    g.FillRectangle(&bBr, bx, by, barW, bh);
                }

                // Start marker diamond (Cyan)
                if (timelineDur > 0.0 && tr.startSec > 0.01) {
                    const REAL sx = tlRect.X + tlRect.Width *
                                                   static_cast<REAL>(std::clamp(tr.startSec / timelineDur, 0.0, 1.0));
                    Pen stPen(Color(245, 92, 245, 232), 2.0F * s);
                    g.DrawLine(&stPen, sx, tlRect.Y - 4.0F * s, sx, tlRect.GetBottom() + 4.0F * s);
                    DrawDiamondToggle(g, sx, tlRect.Y - 4.0F * s, 5.2F * s, 5.2F * s, true, false);
                }
                // Loop-end marker diamond (Amber-gold)
                if (timelineDur > 0.0 && tr.loopEnabled && tr.loopEndSec > tr.startSec + 0.5) {
                    const REAL ex = tlRect.X + tlRect.Width *
                                                   static_cast<REAL>(std::clamp(tr.loopEndSec / timelineDur, 0.0, 1.0));
                    Pen endPen(Color(245, 248, 178, 62), 2.0F * s);
                    g.DrawLine(&endPen, ex, tlRect.Y - 4.0F * s, ex, tlRect.GetBottom() + 4.0F * s);
                    DrawDiamondToggle(g, ex, tlRect.GetBottom() + 4.0F * s, 5.2F * s, 5.2F * s, true, true);
                }
                // Ivory playhead diamond pin
                if (timelineDur > 0.0) {
                    const REAL kx = tlRect.X + tlRect.Width * static_cast<REAL>(pFracPos);
                    Pen kPen(Color(255, 248, 250, 248), 2.0F * s);
                    g.DrawLine(&kPen, kx, tlRect.Y - 2.0F * s, kx, tlRect.GetBottom() + 2.0F * s);
                    PointF pin[4] = {
                        {kx, tlRect.Y + tlRect.Height * 0.5F - 6.5F * s},
                        {kx + 6.0F * s, tlRect.Y + tlRect.Height * 0.5F},
                        {kx, tlRect.Y + tlRect.Height * 0.5F + 6.5F * s},
                        {kx - 6.0F * s, tlRect.Y + tlRect.Height * 0.5F},
                    };
                    SolidBrush kBr(Color(255, 252, 252, 248));
                    g.FillPolygon(&kBr, pin, 4);
                }

                Pen tlRim(Color(200, 62, 118, 116), 1.3F);
                g.DrawRectangle(&tlRim, tlRect);
                if (ui.hits.size() < kMaxHitActions * 3U) {
                    ui.hits.push_back(HitRegion{
                        RectF(tlRect.X, tlRect.Y - 10.0F * s, tlRect.Width, tlRect.Height + 20.0F * s),
                        ActTimelineClick, cIdx});
                }
                cy += 72.0F * s;
            }

            // Recessed Start Time Config Gothic Card
            {
                LinearGradientBrush cardFill(
                    PointF(editX, cy), PointF(editX, cy + 86.0F * s),
                    Color(175, 11, 24, 26), Color(195, 7, 15, 16));
                Pen cardPen(Color(165, 48, 92, 90), 1.2F);
                const RectF box(editX, cy, editW, 86.0F * s);
                g.FillRectangle(&cardFill, box);
                g.DrawRectangle(&cardPen, box);

                SolidBrush hBr(Color(245, 114, 232, 220));
                g.DrawString(L"Punto de Inicio (cuando activ\u00E1s Carga 100% / Combate)",
                             -1, fonts.smallBold.get(),
                             RectF(editX + 14.0F * s, cy + 6.0F * s, editW - 28.0F * s, 22.0F * s),
                             &nearFmt, &hBr);

                const REAL ry = cy + 35.0F * s;
                const REAL bh = 38.0F * s;
                const REAL bx = editX + 12.0F * s;

                GothicPlateOptions stOpt{};
                stOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(bx, ry, 58.0F * s, bh),
                                L"-10s", ActAdjustStartSec, -10, stOpt);
                DrawGothicPlate(g, ui, fonts, RectF(bx + 64.0F * s, ry, 52.0F * s, bh),
                                L"-1s", ActAdjustStartSec, -1, stOpt);

                StringFormat cfmt;
                cfmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                cfmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                const RectF readoutBox(bx + 122.0F * s, ry, 92.0F * s, bh);
                SolidBrush rBg(Color(215, 6, 14, 16));
                Pen rPen(Color(150, 52, 92, 90), 1.1F);
                g.FillRectangle(&rBg, readoutBox);
                g.DrawRectangle(&rPen, readoutBox);
                SolidBrush valBr(Color(255, 250, 248, 242));
                const std::wstring sTxt = FormatSecMmSs(tr.startSec);
                g.DrawString(sTxt.c_str(), -1, fonts.bigTime.get(), readoutBox, &cfmt, &valBr);

                DrawGothicPlate(g, ui, fonts, RectF(bx + 220.0F * s, ry, 52.0F * s, bh),
                                L"+1s", ActAdjustStartSec, 1, stOpt);
                DrawGothicPlate(g, ui, fonts, RectF(bx + 278.0F * s, ry, 58.0F * s, bh),
                                L"+10s", ActAdjustStartSec, 10, stOpt);

                GothicPlateOptions markOpt{};
                markOpt.active = true;
                markOpt.accentAmber = true;
                markOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(bx + 350.0F * s, ry, 134.0F * s, bh),
                                L"Marcar aqu\u00ED", ActMarkStartHere, cIdx, markOpt);

                GothicPlateOptions zeroOpt{};
                zeroOpt.active = (tr.startSec < 0.01);
                zeroOpt.useMonumentFont = true;
                zeroOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(bx + 492.0F * s, ry, editW - 516.0F * s, bh),
                                L"00:00", ActResetStartZero, cIdx, zeroOpt);
                cy += 98.0F * s;
            }

            // Recessed Loop End Config Gothic Card
            {
                LinearGradientBrush cardFill(
                    PointF(editX, cy), PointF(editX, cy + 86.0F * s),
                    Color(175, 11, 24, 26), Color(195, 7, 15, 16));
                Pen cardPen(Color(165, 48, 92, 90), 1.2F);
                const RectF box(editX, cy, editW, 86.0F * s);
                g.FillRectangle(&cardFill, box);
                g.DrawRectangle(&cardPen, box);

                const double restartSec = ResolveCustomLoopRestartSec(tr.startSec, durSec);
                wchar_t lHdr[160]{};
                if (!tr.loopEnabled) {
                    swprintf_s(lHdr, L"Loop desactivado (suena hasta el final sin repetir)");
                } else if (tr.startSec > 0.01) {
                    swprintf_s(lHdr, L"Fin del Loop -> vuelve al inicio elegido (%s)",
                               FormatSecMmSs(restartSec).c_str());
                } else {
                    swprintf_s(lHdr, L"Fin del Loop -> sin inicio fijo, vuelve a %s (seg 1)",
                               FormatSecMmSs(restartSec).c_str());
                }
                SolidBrush hBr(Color(245, 248, 186, 82));
                g.DrawString(lHdr, -1, fonts.smallBold.get(),
                             RectF(editX + 14.0F * s, cy + 6.0F * s, editW - 28.0F * s, 22.0F * s),
                             &nearFmt, &hBr);

                const REAL ry = cy + 35.0F * s;
                const REAL bh = 38.0F * s;
                const REAL bx = editX + 12.0F * s;

                GothicPlateOptions leOpt{};
                leOpt.enabled = tr.loopEnabled;
                leOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(bx, ry, 58.0F * s, bh),
                                L"-10s", ActAdjustLoopEndSec, -10, leOpt);
                DrawGothicPlate(g, ui, fonts, RectF(bx + 64.0F * s, ry, 52.0F * s, bh),
                                L"-1s", ActAdjustLoopEndSec, -1, leOpt);

                StringFormat cfmt;
                cfmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                cfmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                const RectF readoutBox(bx + 122.0F * s, ry, 92.0F * s, bh);
                SolidBrush rBg(Color(215, 6, 14, 16));
                Pen rPen(Color(150, 52, 92, 90), 1.1F);
                g.FillRectangle(&rBg, readoutBox);
                g.DrawRectangle(&rPen, readoutBox);
                SolidBrush valBr(tr.loopEnabled ? Color(255, 250, 248, 242) : Color(140, 150, 162, 160));
                const std::wstring eTxt = (tr.loopEndSec > 0.5) ? FormatSecMmSs(tr.loopEndSec) : L"Final";
                g.DrawString(eTxt.c_str(), -1, fonts.bigTime.get(), readoutBox, &cfmt, &valBr);

                DrawGothicPlate(g, ui, fonts, RectF(bx + 220.0F * s, ry, 52.0F * s, bh),
                                L"+1s", ActAdjustLoopEndSec, 1, leOpt);
                DrawGothicPlate(g, ui, fonts, RectF(bx + 278.0F * s, ry, 58.0F * s, bh),
                                L"+10s", ActAdjustLoopEndSec, 10, leOpt);

                GothicPlateOptions markOpt{};
                markOpt.active = true;
                markOpt.accentAmber = true;
                markOpt.enabled = tr.loopEnabled;
                markOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(bx + 350.0F * s, ry, 134.0F * s, bh),
                                L"Marcar aqu\u00ED", ActMarkLoopEndHere, cIdx, markOpt);

                GothicPlateOptions finOpt{};
                finOpt.active = (tr.loopEndSec <= 0.5);
                finOpt.enabled = tr.loopEnabled;
                finOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(bx + 492.0F * s, ry, editW - 516.0F * s, bh),
                                L"Final", ActResetLoopEndNatural, cIdx, finOpt);
                cy += 100.0F * s;
            }

            // Transport & Test plates row
            {
                const REAL bw = (editW - 24.0F * s) / 4.0F;
                const REAL bh = 42.0F * s;
                const wchar_t* playLbl = isThisPlaying
                                             ? (ui.customPaused ? L"\u25B6  Reanudar" : L"||  Pausar")
                                             : L"\u25B6  Escuchar";

                GothicPlateOptions playOpt{};
                playOpt.active = (isThisPlaying && !ui.customPaused);
                playOpt.accentAmber = true;
                playOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(editX, cy, bw, bh),
                                playLbl, ActPlayPauseCustom, cIdx, playOpt);

                GothicPlateOptions baseTrOpt{};
                baseTrOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(editX + (bw + 8.0F * s) * 1.0F, cy, bw, bh),
                                L"\u21BB  Desde Inicio", ActTestFromStart, cIdx, baseTrOpt);

                GothicPlateOptions spliceOpt{};
                spliceOpt.enabled = tr.loopEnabled;
                spliceOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(editX + (bw + 8.0F * s) * 2.0F, cy, bw, bh),
                                L"\u21BB  Probar Loop (-3s)", ActTestLoopSplice, cIdx, spliceOpt);

                DrawGothicPlate(g, ui, fonts, RectF(editX + (bw + 8.0F * s) * 3.0F, cy, bw, bh),
                                L"\u25A0  Detener", ActStopAllAudio, 0, baseTrOpt);
                cy += 56.0F * s;
            }

            // Bottom diamond volume groove + folder plates
            {
                wchar_t vLbl[48]{};
                swprintf_s(vLbl, L"Volumen %d%%", ui.cfg.customVolume);
                SolidBrush lbl(Color(215, 182, 214, 212));
                g.DrawString(vLbl, -1, fonts.smallBold.get(),
                             RectF(editX, cy, 130.0F * s, 36.0F * s), &nearFmt, &lbl);
                const RectF slRect(editX + 136.0F * s, cy + 10.0F * s, editW - 436.0F * s, 16.0F * s);
                ui.volumeSliderRect = slRect;
                DrawDiamondSlider(g, ui, slRect, ui.cfg.customVolume / 100.0F, ActVolumeSlider, s, false);

                GothicPlateOptions fOpt{};
                fOpt.scale = s;
                DrawGothicPlate(g, ui, fonts, RectF(editX + editW - 286.0F * s, cy, 160.0F * s, 36.0F * s),
                                L"Carpeta music\\", ActOpenMusicFolder, 0, fOpt);
                DrawGothicPlate(g, ui, fonts, RectF(editX + editW - 118.0F * s, cy, 118.0F * s, 36.0F * s),
                                L"Recargar", ActRescanFolder, 0, fOpt);
            }
        }
    }

    // 5) Bottom Key Hint Bar
    {
        REAL hx = marginX + 12.0F * s;
        const REAL cy = h - 46.0F * s;
        DrawKeyHint(g, fonts, hx, cy, s, L"ESC", L"Volver");
        DrawKeyHint(g, fonts, hx, cy, s, L"Enter", L"Seleccionar");
        DrawKeyHint(g, fonts, hx, cy, s, L"Espacio", L"Escuchar / Pausar");
        DrawKeyHint(g, fonts, hx, cy, s, L"Tab", L"Pesta\u00F1a");
        DrawKeyHint(g, fonts, hx, cy, s, L"L", L"Loop");
        DrawKeyHint(g, fonts, hx, cy, s, L"F9", L"Rocola");
    }
}

void BlitBackbufferToDc(HDC dstDc, Gdiplus::Bitmap& bmp, int w, int h) {
    HDC memDc = CreateCompatibleDC(dstDc);
    if (memDc == nullptr) {
        return;
    }
    HBITMAP hBitmap = nullptr;
    bmp.GetHBITMAP(Color(0, 0, 0, 0), &hBitmap);
    if (hBitmap != nullptr) {
        HGDIOBJ oldObj = SelectObject(memDc, hBitmap);
        BitBlt(dstDc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
        SelectObject(memDc, oldObj);
        DeleteObject(hBitmap);
    }
    DeleteDC(memDc);
}

bool EnsurePngEncoderClsid(CLSID& outClsid) {
    UINT num = 0;
    UINT size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) {
        return false;
    }
    std::vector<BYTE> buf(size);
    auto* info = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, size, info) != Gdiplus::Ok) {
        return false;
    }
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(info[i].MimeType, L"image/png") == 0) {
            outClsid = info[i].Clsid;
            return true;
        }
    }
    return false;
}

HWND FindMainWindowForProcess(DWORD targetPid) noexcept {
    struct EnumCtx {
        DWORD pid = 0;
        HWND best = nullptr;
    } ctx{targetPid, nullptr};
    EnumWindows(
        [](HWND hwnd, LPARAM lparam) -> BOOL {
            auto* c = reinterpret_cast<EnumCtx*>(lparam);
            DWORD wpid = 0;
            GetWindowThreadProcessId(hwnd, &wpid);
            if (wpid == c->pid && IsWindowVisible(hwnd) && GetWindow(hwnd, GW_OWNER) == nullptr) {
                RECT rc{};
                GetWindowRect(hwnd, &rc);
                if ((rc.right - rc.left) > 200 && (rc.bottom - rc.top) > 150) {
                    c->best = hwnd;
                    return FALSE;
                }
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
    return ctx.best;
}

} // namespace

struct RocolaHost::Impl {
    std::filesystem::path binaryDir;
    std::filesystem::path fontDir;
    std::filesystem::path musicDir;
    HANDLE gameProcess = nullptr;
    RocolaConfigStore configStore;
    CustomAudioPlayer audioPlayer;

    HANDLE ipcMapping = nullptr;
    MusicIpcState* ipc = nullptr;
    std::uint64_t lastSeenOpenReqSeq = 0ULL;
    std::uint64_t lastSeenCustomPlaySeq = 0ULL;
    bool lastGameCustomActive = false;
    bool rocolaOwnedPlayback = false;
    std::uint64_t configSaveSeq = 0ULL;
    std::uint64_t previewSeq = 0ULL;

    HWND hwnd = nullptr;
    int winW = 1440;
    int winH = 810;
    bool visible = false;
    bool standaloneMode = false;
    bool classRegistered = false;
    bool backbufferDirty = true;
    bool lastDlcOwned = false;
    bool lastGameRunning = false;

    RocolaFonts fonts;
    RocolaUiState ui;
    std::unique_ptr<Gdiplus::Bitmap> backbuffer;
    std::unique_ptr<Gdiplus::Graphics> backGfx;

    void AttachOrCreateIpc() {
        if (ipc != nullptr) {
            return;
        }
        ipcMapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                        0, sizeof(MusicIpcState), kMusicIpcName);
        if (ipcMapping == nullptr) {
            return;
        }
        auto* view = static_cast<MusicIpcState*>(
            MapViewOfFile(ipcMapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(MusicIpcState)));
        if (view == nullptr) {
            CloseHandle(ipcMapping);
            ipcMapping = nullptr;
            return;
        }
        if (view->magic != kMusicIpcMagic || view->version != kMusicIpcVersion) {
            std::memset(view, 0, sizeof(MusicIpcState));
            view->magic = kMusicIpcMagic;
            view->version = kMusicIpcVersion;
        }
        ipc = view;
        lastSeenOpenReqSeq = ipc->rocolaOpenReqSeq;
        lastSeenCustomPlaySeq = ipc->customPlaySeq;
    }

    void ProbeDurationsOnce() {
        bool changed = false;
        for (auto& tr : ui.cfg.customTracks) {
            if (tr.cachedDurationSec > 0.5) {
                continue;
            }
            const auto full = musicDir / std::filesystem::path(Utf8ToWide(tr.fileNameUtf8));
            std::error_code ec;
            if (std::filesystem::exists(full, ec)) {
                const double dur = CustomAudioPlayer::ProbeDurationSec(full.wstring());
                if (dur > 0.5) {
                    tr.cachedDurationSec = dur;
                    changed = true;
                }
            }
        }
        if (changed) {
            PersistConfig();
        }
    }

    void PersistConfig() {
        configStore.Apply(ui.cfg, true);
        if (ipc != nullptr) {
            ipc->configReloadSeq = ++configSaveSeq;
        }
    }

    void StopPreviews() {
        if (rocolaOwnedPlayback) {
            audioPlayer.StopImmediate();
            rocolaOwnedPlayback = false;
        }
        lastGameCustomActive = false;
        ui.customPlaying = false;
        ui.customPaused = false;
        ui.activeCustomIndex = -1;
        ui.officialPreviewPlaying = false;
        ui.officialPreviewSwitch = 0U;
        if (ipc != nullptr) {
            ipc->previewOfficialActive = 0U;
            ipc->previewCustomActive = 0U;
        }
        backbufferDirty = true;
    }

    void StartCustomPreview(int customIdx, double seekSec) {
        if (customIdx < 0 || customIdx >= static_cast<int>(ui.cfg.customTracks.size())) {
            return;
        }
        const auto& tr = ui.cfg.customTracks[customIdx];
        const auto fullPath = musicDir / std::filesystem::path(Utf8ToWide(tr.fileNameUtf8));
        if (!std::filesystem::exists(fullPath)) {
            return;
        }
        if (ui.officialPreviewPlaying) {
            ui.officialPreviewPlaying = false;
            ui.officialPreviewSwitch = 0U;
            if (ipc != nullptr) {
                ipc->previewOfficialActive = 0U;
            }
        }
        const float vol = std::clamp(ui.cfg.customVolume / 100.0F, 0.0F, 1.0F);
        rocolaOwnedPlayback = true;
        lastGameCustomActive = false;
        ui.activeCustomIndex = customIdx;
        ui.customPlaying = true;
        ui.customPaused = false;
        ui.customCurSec = seekSec;
        if (ipc != nullptr) {
            ipc->previewCustomActive = 1U;
        }
        audioPlayer.Play(fullPath.wstring(), seekSec, tr.loopEnabled, tr.loopEndSec, vol, 120U);
        backbufferDirty = true;
    }

    void ToggleOfficialPreview(int catalogIdx) {
        const auto catalog = GetMusicCatalog();
        if (catalogIdx < 0 || catalogIdx >= static_cast<int>(catalog.size())) {
            return;
        }
        const auto& entry = catalog[catalogIdx];
        if (!ui.gameRunning || (entry.requiresDlc1 && !ui.dlc1Owned)) {
            return;
        }
        if (ui.officialPreviewPlaying && ui.officialPreviewSwitch == entry.switchId) {
            StopPreviews();
            RequestRepaint();
            return;
        }
        if (rocolaOwnedPlayback) {
            audioPlayer.StopImmediate();
            rocolaOwnedPlayback = false;
        }
        lastGameCustomActive = false;
        ui.customPlaying = false;
        ui.activeCustomIndex = -1;
        ui.officialPreviewPlaying = true;
        ui.officialPreviewSwitch = entry.switchId;
        if (ipc != nullptr) {
            ipc->previewCustomActive = 0U;
            ipc->previewOfficialSwitchId = entry.switchId;
            ipc->previewOfficialStateId = entry.peakStateId;
            ipc->previewOfficialActive = 1U;
            ipc->previewOfficialSeq = ++previewSeq;
        }
        backbufferDirty = true;
        RequestRepaint();
    }

    void ApplyLiveLoopIfPlaying(int customIdx) {
        if (rocolaOwnedPlayback && ui.customPlaying && ui.activeCustomIndex == customIdx &&
            customIdx >= 0 && customIdx < static_cast<int>(ui.cfg.customTracks.size())) {
            const auto& tr = ui.cfg.customTracks[customIdx];
            audioPlayer.UpdateLoopParams(tr.startSec, tr.loopEnabled, tr.loopEndSec);
        }
    }

    void RequestRepaint() {
        backbufferDirty = true;
        if (hwnd != nullptr && visible && !IsIconic(hwnd)) {
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void ExecuteAction(int actionId, int param, int mouseX = -1) {
        const std::vector<ListRowItem> rows = BuildRowsForTab(ui);
        switch (actionId) {
            case ActMinimizeWindow:
                if (hwnd != nullptr) {
                    ShowWindow(hwnd, SW_MINIMIZE);
                }
                return;

            case ActCloseWindow:
                if (standaloneMode || (hwnd != nullptr && GetPropW(hwnd, L"HellwalkerStandalone") != nullptr)) {
                    StopPreviews();
                    PersistConfig();
                    DestroyWindow(hwnd);
                } else {
                    if (hwnd != nullptr) {
                        ShowWindow(hwnd, SW_HIDE);
                    }
                    visible = false;
                    StopPreviews();
                    PersistConfig();
                    if (ipc != nullptr) {
                        ipc->rocolaVisible = 0U;
                    }
                    if (gameProcess != nullptr) {
                        if (HWND gw = FindMainWindowForProcess(GetProcessId(gameProcess))) {
                            SetForegroundWindow(gw);
                        }
                    }
                }
                return;

            case ActSelectTab:
                if (param == 0 || param == 1) {
                    ui.activeTab = param;
                    ui.focusedRow = 0;
                    ui.scrollOffsetPx = 0.0F;
                }
                break;

            case ActFocusRow:
                if (param >= 0 && param < static_cast<int>(rows.size())) {
                    ui.focusedRow = param;
                }
                break;

            case ActToggleRowCheck:
                if (param >= 0 && param < static_cast<int>(rows.size())) {
                    ui.focusedRow = param;
                    const auto& item = rows[param];
                    if (item.kind == ListRowItem::Kind::Shuffle) {
                        ui.cfg.shuffleSupercharge = !ui.cfg.shuffleSupercharge;
                        PersistConfig();
                    } else if (item.kind == ListRowItem::Kind::Official) {
                        ExecuteAction(ActToggleOfficialSupercharge, item.catalogIndex);
                    } else {
                        ExecuteAction(ActToggleCustomSupercharge, item.customIndex);
                    }
                }
                return;

            case ActToggleEnabled:
                ui.cfg.musicEnabled = !ui.cfg.musicEnabled;
                PersistConfig();
                break;

            case ActToggleShuffle:
                ui.cfg.shuffleSupercharge = !ui.cfg.shuffleSupercharge;
                PersistConfig();
                break;

            case ActToggleCombatOverride:
                ui.cfg.combatOverrideEnabled = !ui.cfg.combatOverrideEnabled;
                PersistConfig();
                break;

            case ActAdjustHoldSec:
                ui.cfg.superchargeHoldSec = std::clamp(ui.cfg.superchargeHoldSec + param, 5, 300);
                PersistConfig();
                break;

            case ActOpenMusicFolder:
                if (!musicDir.empty()) {
                    ShellExecuteW(nullptr, L"open", musicDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                }
                break;

            case ActRescanFolder:
                configStore.Apply(ui.cfg, true);
                configStore.ScanMusicFolder(musicDir);
                ui.cfg = configStore.Snapshot();
                ProbeDurationsOnce();
                PersistConfig();
                break;

            case ActToggleOfficialSupercharge: {
                const auto cat = GetMusicCatalog();
                if (param >= 0 && param < static_cast<int>(cat.size())) {
                    const auto& e = cat[param];
                    if (e.requiresDlc1 && !ui.dlc1Owned) {
                        break;
                    }
                    auto& vec = ui.cfg.selectedOfficialIds;
                    auto it = std::find(vec.begin(), vec.end(), e.id);
                    if (it != vec.end()) {
                        vec.erase(it);
                    } else {
                        vec.emplace_back(e.id);
                    }
                    PersistConfig();
                }
                break;
            }

            case ActToggleOfficialCombat: {
                const auto cat = GetMusicCatalog();
                if (param >= 0 && param < static_cast<int>(cat.size())) {
                    const auto& e = cat[param];
                    if (e.requiresDlc1 && !ui.dlc1Owned) {
                        break;
                    }
                    auto& vec = ui.cfg.combatOfficialIds;
                    auto it = std::find(vec.begin(), vec.end(), e.id);
                    if (it != vec.end()) {
                        vec.erase(it);
                    } else {
                        vec.emplace_back(e.id);
                    }
                    PersistConfig();
                }
                break;
            }

            case ActPreviewOfficial:
                ToggleOfficialPreview(param);
                break;

            case ActToggleCustomSupercharge:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size())) {
                    ui.cfg.customTracks[param].enabledSupercharge =
                        !ui.cfg.customTracks[param].enabledSupercharge;
                    PersistConfig();
                }
                break;

            case ActToggleCustomCombat:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size())) {
                    ui.cfg.customTracks[param].enabledCombat =
                        !ui.cfg.customTracks[param].enabledCombat;
                    PersistConfig();
                }
                break;

            case ActToggleCustomLoop:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size())) {
                    ui.cfg.customTracks[param].loopEnabled =
                        !ui.cfg.customTracks[param].loopEnabled;
                    ApplyLiveLoopIfPlaying(param);
                    PersistConfig();
                }
                break;

            case ActAdjustStartSec:
            case ActAdjustLoopEndSec: {
                if (ui.focusedRow >= 0 && ui.focusedRow < static_cast<int>(rows.size()) &&
                    rows[ui.focusedRow].kind == ListRowItem::Kind::Custom) {
                    const int cIdx = rows[ui.focusedRow].customIndex;
                    auto& tr = ui.cfg.customTracks[cIdx];
                    const double maxDur = (tr.cachedDurationSec > 1.0) ? tr.cachedDurationSec : 3600.0;
                    if (actionId == ActAdjustStartSec) {
                        tr.startSec = std::clamp(tr.startSec + static_cast<double>(param), 0.0,
                                                 std::max(0.0, maxDur - 1.0));
                        if (tr.loopEndSec > 0.1 && tr.loopEndSec < tr.startSec + 1.0) {
                            tr.loopEndSec = std::min(maxDur, tr.startSec + 1.0);
                        }
                    } else {
                        double base = (tr.loopEndSec > 0.1)
                                          ? tr.loopEndSec
                                          : (tr.cachedDurationSec > 1.0 ? tr.cachedDurationSec : 60.0);
                        tr.loopEndSec = std::clamp(base + static_cast<double>(param),
                                                   tr.startSec + 1.0, maxDur);
                    }
                    ApplyLiveLoopIfPlaying(cIdx);
                    PersistConfig();
                }
                break;
            }

            case ActMarkStartHere:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size())) {
                    auto& tr = ui.cfg.customTracks[param];
                    const double mark = (rocolaOwnedPlayback && ui.customPlaying && ui.activeCustomIndex == param)
                                            ? ui.customCurSec
                                            : tr.startSec;
                    tr.startSec = std::max(0.0, std::floor(mark * 10.0) / 10.0);
                    if (tr.loopEndSec > 0.1 && tr.loopEndSec < tr.startSec + 1.0) {
                        tr.loopEndSec = tr.startSec + 1.0;
                    }
                    ApplyLiveLoopIfPlaying(param);
                    PersistConfig();
                }
                break;

            case ActResetStartZero:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size())) {
                    ui.cfg.customTracks[param].startSec = 0.0;
                    ApplyLiveLoopIfPlaying(param);
                    PersistConfig();
                }
                break;

            case ActMarkLoopEndHere:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size())) {
                    auto& tr = ui.cfg.customTracks[param];
                    const double mark = (rocolaOwnedPlayback && ui.customPlaying && ui.activeCustomIndex == param)
                                            ? ui.customCurSec
                                            : std::max(tr.startSec + 2.0, tr.cachedDurationSec * 0.5);
                    tr.loopEndSec = std::max(tr.startSec + 1.0, std::floor(mark * 10.0) / 10.0);
                    tr.loopEnabled = true;
                    ApplyLiveLoopIfPlaying(param);
                    PersistConfig();
                }
                break;

            case ActResetLoopEndNatural:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size())) {
                    ui.cfg.customTracks[param].loopEndSec = 0.0;
                    ApplyLiveLoopIfPlaying(param);
                    PersistConfig();
                }
                break;

            case ActPlayPauseCustom:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size())) {
                    if (rocolaOwnedPlayback && ui.customPlaying && ui.activeCustomIndex == param) {
                        ui.customPaused = !ui.customPaused;
                        audioPlayer.SetPaused(ui.customPaused);
                    } else {
                        StartCustomPreview(param, ui.cfg.customTracks[param].startSec);
                    }
                }
                break;

            case ActTestFromStart:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size())) {
                    StartCustomPreview(param, ui.cfg.customTracks[param].startSec);
                }
                break;

            case ActTestLoopSplice:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size())) {
                    const auto& tr = ui.cfg.customTracks[param];
                    const double dur = (tr.cachedDurationSec > 1.0) ? tr.cachedDurationSec : 120.0;
                    const double endTarget = ResolveCustomLoopEndSec(tr.startSec, tr.loopEndSec, dur);
                    const double probeSec = std::max(0.0, endTarget - 3.0);
                    StartCustomPreview(param, probeSec);
                }
                break;

            case ActStopAllAudio:
                StopPreviews();
                break;

            case ActTimelineClick:
                if (param >= 0 && param < static_cast<int>(ui.cfg.customTracks.size()) &&
                    mouseX >= 0 && ui.timelineRect.Width > 1.0F && ui.timelineDuration > 0.5) {
                    const double frac = std::clamp(
                        static_cast<double>(mouseX - ui.timelineRect.X) / ui.timelineRect.Width,
                        0.0, 1.0);
                    const double targetSec = frac * ui.timelineDuration;
                    if (rocolaOwnedPlayback && ui.customPlaying && ui.activeCustomIndex == param) {
                        audioPlayer.Seek(targetSec);
                        ui.customCurSec = targetSec;
                    } else {
                        StartCustomPreview(param, targetSec);
                    }
                }
                break;

            case ActVolumeSlider:
                if (mouseX >= 0 && ui.volumeSliderRect.Width > 1.0F) {
                    const double frac = std::clamp(
                        static_cast<double>(mouseX - ui.volumeSliderRect.X) / ui.volumeSliderRect.Width,
                        0.0, 1.0);
                    ui.cfg.customVolume = std::clamp(static_cast<int>(std::lround(frac * 100.0)), 0, 100);
                    audioPlayer.SetVolume(ui.cfg.customVolume / 100.0F);
                    PersistConfig();
                }
                break;

            default:
                break;
        }
        RequestRepaint();
    }

    void EnsureBackbufferUpToDate() {
        if (backbuffer != nullptr &&
            backbuffer->GetWidth() == static_cast<UINT>(winW) &&
            backbuffer->GetHeight() == static_cast<UINT>(winH) &&
            !backbufferDirty) {
            return;
        }
        if (backbuffer == nullptr ||
            backbuffer->GetWidth() != static_cast<UINT>(winW) ||
            backbuffer->GetHeight() != static_cast<UINT>(winH)) {
            backbuffer = std::make_unique<Gdiplus::Bitmap>(winW, winH, PixelFormat32bppPARGB);
            backGfx = std::make_unique<Gdiplus::Graphics>(backbuffer.get());
        }
        RenderRocolaFrame(*backGfx, ui, fonts, winW, winH);
        backbufferDirty = false;
    }

    static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = static_cast<Impl*>(cs->lpCreateParams);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (self == nullptr) {
            return DefWindowProcW(h, msg, wp, lp);
        }
        switch (msg) {
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC paintDc = BeginPaint(h, &ps);
                self->EnsureBackbufferUpToDate();
                if (self->backbuffer != nullptr) {
                    BlitBackbufferToDc(paintDc, *self->backbuffer, self->winW, self->winH);
                }
                EndPaint(h, &ps);
                return 0;
            }
            case WM_SIZE: {
                if (wp != SIZE_MINIMIZED) {
                    const int nw = LOWORD(lp);
                    const int nh = HIWORD(lp);
                    if (nw > 64 && nh > 64 && (nw != self->winW || nh != self->winH)) {
                        self->winW = nw;
                        self->winH = nh;
                        self->RequestRepaint();
                    }
                }
                return 0;
            }
            case WM_ACTIVATE:
            case WM_ACTIVATEAPP: {
                const bool deactivated =
                    (msg == WM_ACTIVATE) ? (LOWORD(wp) == WA_INACTIVE) : (wp == FALSE);
                if (deactivated) {
                    if (self->ui.draggingVolume || self->ui.draggingTimeline) {
                        self->ui.draggingVolume = false;
                        self->ui.draggingTimeline = false;
                        ReleaseCapture();
                    }
                    // Explicitly guarantee non-topmost Z-order whenever another window takes focus (Alt+Tab).
                    SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                }
                return 0;
            }
            case WM_CLOSE:
                self->ExecuteAction(ActCloseWindow, 0);
                return 0;
            case WM_MOUSEWHEEL: {
                const int delta = GET_WHEEL_DELTA_WPARAM(wp);
                self->ui.scrollOffsetPx = std::clamp(
                    self->ui.scrollOffsetPx - (static_cast<float>(delta) / 120.0F) * 68.0F,
                    0.0F, self->ui.maxScrollPx);
                self->RequestRepaint();
                return 0;
            }
            case WM_MOUSEMOVE: {
                const int mx = static_cast<int>(static_cast<short>(LOWORD(lp)));
                const int my = static_cast<int>(static_cast<short>(HIWORD(lp)));
                if (self->ui.draggingVolume) {
                    self->ExecuteAction(ActVolumeSlider, 0, mx);
                    return 0;
                }
                if (self->ui.draggingTimeline && self->ui.timelineCustomIdx >= 0) {
                    self->ExecuteAction(ActTimelineClick, self->ui.timelineCustomIdx, mx);
                    return 0;
                }
                int newAct = ActNone;
                int newParam = -1;
                for (auto it = self->ui.hits.rbegin(); it != self->ui.hits.rend(); ++it) {
                    if (mx >= it->rect.X && mx <= it->rect.GetRight() &&
                        my >= it->rect.Y && my <= it->rect.GetBottom()) {
                        newAct = it->actionId;
                        newParam = it->param;
                        break;
                    }
                }
                if (newAct != self->ui.hoveredAction || newParam != self->ui.hoveredParam) {
                    self->ui.hoveredAction = newAct;
                    self->ui.hoveredParam = newParam;
                    self->RequestRepaint();
                }
                return 0;
            }
            case WM_LBUTTONDOWN: {
                const int mx = static_cast<int>(static_cast<short>(LOWORD(lp)));
                const int my = static_cast<int>(static_cast<short>(HIWORD(lp)));
                SetFocus(h);
                for (auto it = self->ui.hits.rbegin(); it != self->ui.hits.rend(); ++it) {
                    if (mx >= it->rect.X && mx <= it->rect.GetRight() &&
                        my >= it->rect.Y && my <= it->rect.GetBottom()) {
                        if (it->actionId == ActVolumeSlider) {
                            self->ui.draggingVolume = true;
                            SetCapture(h);
                        } else if (it->actionId == ActTimelineClick) {
                            self->ui.draggingTimeline = true;
                            SetCapture(h);
                        }
                        self->ExecuteAction(it->actionId, it->param, mx);
                        break;
                    }
                }
                return 0;
            }
            case WM_LBUTTONUP:
                if (self->ui.draggingVolume || self->ui.draggingTimeline) {
                    self->ui.draggingVolume = false;
                    self->ui.draggingTimeline = false;
                    ReleaseCapture();
                }
                return 0;
            case WM_KEYDOWN: {
                const std::vector<ListRowItem> rows = BuildRowsForTab(self->ui);
                if (wp == VK_ESCAPE || wp == VK_F9) {
                    self->ExecuteAction(ActCloseWindow, 0);
                    return 0;
                }
                if (wp == VK_TAB) {
                    self->ExecuteAction(ActSelectTab, self->ui.activeTab == 0 ? 1 : 0);
                    return 0;
                }
                if (wp == VK_UP && !rows.empty()) {
                    self->ui.focusedRow = (self->ui.focusedRow > 0) ? (self->ui.focusedRow - 1) : 0;
                    const REAL s = std::clamp(std::min(self->winW / 1920.0F, self->winH / 1080.0F), 0.55F, 2.0F);
                    const REAL rowH = 82.0F * s;
                    const REAL topNeeded = self->ui.focusedRow * rowH;
                    if (topNeeded < self->ui.scrollOffsetPx) {
                        self->ui.scrollOffsetPx = topNeeded;
                    }
                    self->RequestRepaint();
                    return 0;
                }
                if (wp == VK_DOWN && !rows.empty()) {
                    if (self->ui.focusedRow + 1 < static_cast<int>(rows.size())) {
                        ++self->ui.focusedRow;
                    }
                    const REAL s = std::clamp(std::min(self->winW / 1920.0F, self->winH / 1080.0F), 0.55F, 2.0F);
                    const REAL rowH = 82.0F * s;
                    const REAL botPos = (self->ui.focusedRow + 1) * rowH;
                    if (botPos - self->ui.scrollOffsetPx > self->ui.listClipRect.Height) {
                        self->ui.scrollOffsetPx = std::clamp(botPos - self->ui.listClipRect.Height,
                                                             0.0F, self->ui.maxScrollPx);
                    }
                    self->RequestRepaint();
                    return 0;
                }
                if (wp == VK_RETURN && !rows.empty()) {
                    self->ExecuteAction(ActToggleRowCheck, self->ui.focusedRow);
                    return 0;
                }
                if (wp == VK_SPACE && !rows.empty() && self->ui.focusedRow < static_cast<int>(rows.size())) {
                    const auto& item = rows[self->ui.focusedRow];
                    if (item.kind == ListRowItem::Kind::Custom) {
                        self->ExecuteAction(ActPlayPauseCustom, item.customIndex);
                    } else if (item.kind == ListRowItem::Kind::Official) {
                        self->ExecuteAction(ActPreviewOfficial, item.catalogIndex);
                    }
                    return 0;
                }
                if (wp == 'L' && !rows.empty() && self->ui.focusedRow < static_cast<int>(rows.size()) &&
                    rows[self->ui.focusedRow].kind == ListRowItem::Kind::Custom) {
                    self->ExecuteAction(ActToggleCustomLoop, rows[self->ui.focusedRow].customIndex);
                    return 0;
                }
                return 0;
            }
            case WM_DESTROY:
                self->visible = false;
                if (self->standaloneMode || GetPropW(h, L"HellwalkerStandalone") != nullptr) {
                    PostQuitMessage(0);
                }
                return 0;
            default:
                return DefWindowProcW(h, msg, wp, lp);
        }
    }

    bool EnsureWindowCreated() {
        if (hwnd != nullptr) {
            return true;
        }
        const int screenW = GetSystemMetrics(SM_CXSCREEN);
        const int screenH = GetSystemMetrics(SM_CYSCREEN);
        winW = standaloneMode ? std::min(screenW - 80, 1440) : screenW;
        winH = standaloneMode ? std::min(screenH - 80, 810) : screenH;
        const int posX = standaloneMode ? (screenW - winW) / 2 : 0;
        const int posY = standaloneMode ? (screenH - winH) / 2 : 0;

        HINSTANCE hInst = GetModuleHandleW(nullptr);
        if (!classRegistered) {
            WNDCLASSW wc{};
            wc.lpfnWndProc = WndProc;
            wc.hInstance = hInst;
            wc.lpszClassName = kRocolaWindowClass;
            wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
            RegisterClassW(&wc);
            classRegistered = true;
        }
        // Always register as an Alt+Tab-participating minimizable app window (never TOPMOST/TOOLWINDOW)
        const DWORD exStyle = WS_EX_APPWINDOW;
        const DWORD style = WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU;
        hwnd = CreateWindowExW(
            exStyle, kRocolaWindowClass, L"Hellwalker Rocola",
            style, posX, posY, winW, winH, nullptr, nullptr, hInst, this);
        return hwnd != nullptr;
    }
};

RocolaHost::RocolaHost() : impl_(new Impl()) {}

RocolaHost::~RocolaHost() {
    Shutdown();
    delete impl_;
    impl_ = nullptr;
}

bool RocolaHost::Initialize(const std::filesystem::path& binaryDir,
                            HANDLE gameProcess,
                            bool standalone) {
    if (impl_ == nullptr) {
        return false;
    }
    impl_->standaloneMode = standalone;
    impl_->binaryDir = binaryDir;
    impl_->fontDir = binaryDir / L"fonts";
    impl_->musicDir = ResolveMusicFolderPath(binaryDir);
    impl_->gameProcess = gameProcess;
    impl_->ui.musicDir = impl_->musicDir;
    impl_->configStore.SetPath(DefaultRocolaConfigPath());
    impl_->configStore.Load();
    impl_->configStore.ScanMusicFolder(impl_->musicDir);
    impl_->ui.cfg = impl_->configStore.Snapshot();
    InitFonts(impl_->fonts, impl_->fontDir);
    impl_->AttachOrCreateIpc();
    impl_->ui.dlc1Owned = ResolveCurrentDlc1Owned(impl_->ipc, false);
    impl_->lastDlcOwned = impl_->ui.dlc1Owned;
    impl_->ProbeDurationsOnce();
    return true;
}

void RocolaHost::Shutdown() {
    if (impl_ == nullptr) {
        return;
    }
    impl_->StopPreviews();
    impl_->audioPlayer.StopImmediate();
    if (impl_->hwnd != nullptr) {
        DestroyWindow(impl_->hwnd);
        impl_->hwnd = nullptr;
    }
    impl_->backGfx.reset();
    impl_->backbuffer.reset();
    if (impl_->ipc != nullptr) {
        impl_->ipc->rocolaVisible = 0U;
        impl_->ipc->previewOfficialActive = 0U;
        impl_->ipc->previewCustomActive = 0U;
        UnmapViewOfFile(impl_->ipc);
        impl_->ipc = nullptr;
    }
    if (impl_->ipcMapping != nullptr) {
        CloseHandle(impl_->ipcMapping);
        impl_->ipcMapping = nullptr;
    }
}

void RocolaHost::Open(bool forceForeground) {
    if (impl_ == nullptr) {
        return;
    }
    impl_->configStore.Load();
    impl_->configStore.ScanMusicFolder(impl_->musicDir);
    impl_->ui.cfg = impl_->configStore.Snapshot();
    impl_->ProbeDurationsOnce();
    if (!impl_->EnsureWindowCreated()) {
        return;
    }
    impl_->visible = true;
    if (impl_->ipc != nullptr) {
        impl_->ipc->rocolaVisible = 1U;
    }

    if (IsIconic(impl_->hwnd)) {
        ShowWindow(impl_->hwnd, SW_RESTORE);
    } else {
        ShowWindow(impl_->hwnd, SW_SHOWNORMAL);
    }

    if (forceForeground) {
        // Brief one-shot raise to break fullscreen game focus safely, immediately releasing TOPMOST
        // so Alt+Tab and Windows shell windows remain unobstructed afterward.
        SetWindowPos(impl_->hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        BringWindowToTop(impl_->hwnd);
        SetForegroundWindow(impl_->hwnd);
        SetFocus(impl_->hwnd);
        SetWindowPos(impl_->hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    } else {
        SetWindowPos(impl_->hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    impl_->backbufferDirty = true;
    InvalidateRect(impl_->hwnd, nullptr, FALSE);
    UpdateWindow(impl_->hwnd);
}

void RocolaHost::Close(bool returnFocusToGame) {
    if (impl_ == nullptr || !impl_->visible) {
        return;
    }
    impl_->StopPreviews();
    impl_->PersistConfig();
    impl_->visible = false;
    if (impl_->hwnd != nullptr) {
        ShowWindow(impl_->hwnd, SW_HIDE);
    }
    if (impl_->ipc != nullptr) {
        impl_->ipc->rocolaVisible = 0U;
    }
    if (returnFocusToGame && impl_->gameProcess != nullptr) {
        if (HWND gw = FindMainWindowForProcess(GetProcessId(impl_->gameProcess))) {
            SetForegroundWindow(gw);
        }
    }
}

void RocolaHost::Toggle() {
    if (IsOpen()) {
        Close(true);
    } else {
        Open(true);
    }
}

bool RocolaHost::IsOpen() const noexcept {
    return impl_ != nullptr && impl_->visible;
}

HWND RocolaHost::Hwnd() const noexcept {
    return impl_ != nullptr ? impl_->hwnd : nullptr;
}

void RocolaHost::Tick() {
    if (impl_ == nullptr) {
        return;
    }
    impl_->AttachOrCreateIpc();
    const ULONGLONG now = GetTickCount64();

    bool dllFresh = false;
    if (impl_->ipc != nullptr) {
        impl_->ipc->loaderHeartbeatMs = now;
        dllFresh = (impl_->ipc->dllHeartbeatMs > 0ULL && (now - impl_->ipc->dllHeartbeatMs) < 3000ULL);
        impl_->ui.gameRunning = dllFresh;
        impl_->ui.dlc1Owned = ResolveCurrentDlc1Owned(impl_->ipc, dllFresh);

        if (impl_->ipc->rocolaOpenReqSeq != impl_->lastSeenOpenReqSeq) {
            impl_->lastSeenOpenReqSeq = impl_->ipc->rocolaOpenReqSeq;
            Open(true);
        }
    } else {
        impl_->ui.gameRunning = false;
        impl_->ui.dlc1Owned = ResolveCurrentDlc1Owned(nullptr, false);
    }

    bool needTickRepaint = false;
    if (impl_->ui.dlc1Owned != impl_->lastDlcOwned || impl_->ui.gameRunning != impl_->lastGameRunning) {
        impl_->lastDlcOwned = impl_->ui.dlc1Owned;
        impl_->lastGameRunning = impl_->ui.gameRunning;
        const std::vector<ListRowItem> rows = BuildRowsForTab(impl_->ui);
        if (impl_->ui.focusedRow >= static_cast<int>(rows.size())) {
            impl_->ui.focusedRow = std::max(0, static_cast<int>(rows.size()) - 1);
        }
        needTickRepaint = true;
    }

    // Handle gameplay custom track playback ONLY when Rocola UI isn't previewing
    if (!impl_->rocolaOwnedPlayback && impl_->ipc != nullptr) {
        if (dllFresh && impl_->ipc->customActive != 0U) {
            if (!impl_->lastGameCustomActive || impl_->ipc->customPlaySeq != impl_->lastSeenCustomPlaySeq) {
                impl_->lastSeenCustomPlaySeq = impl_->ipc->customPlaySeq;
                impl_->lastGameCustomActive = true;
                std::wstring trackPath = Utf8ToWide(impl_->ipc->customFileUtf8);
                std::error_code ec;
                if (!trackPath.empty() && !std::filesystem::exists(trackPath, ec)) {
                    trackPath = (impl_->musicDir / std::filesystem::path(trackPath)).wstring();
                }
                const float vol = std::clamp(impl_->ui.cfg.customVolume / 100.0F, 0.0F, 1.0F);
                const std::uint32_t fade =
                    (impl_->ipc->customFadeMs > 0U) ? impl_->ipc->customFadeMs : 300U;
                impl_->audioPlayer.Play(trackPath,
                                        impl_->ipc->customStartSec,
                                        impl_->ipc->customLoopEnabled != 0U,
                                        impl_->ipc->customLoopEndSec,
                                        vol,
                                        fade);
            }
        } else if (impl_->lastGameCustomActive) {
            impl_->lastGameCustomActive = false;
            const std::uint32_t fade =
                (dllFresh && impl_->ipc->customFadeMs > 0U) ? impl_->ipc->customFadeMs : 700U;
            impl_->audioPlayer.FadeOutAndStop(fade);
        }
    }

    // Refresh progress scrubber ONLY while visible, un-minimized, and actively playing/changing
    if (impl_->visible && impl_->hwnd != nullptr && !IsIconic(impl_->hwnd)) {
        if (impl_->rocolaOwnedPlayback) {
            const CustomAudioStatus st = impl_->audioPlayer.GetStatus();
            const bool activeChanged =
                (st.playing != impl_->ui.customPlaying) ||
                (st.paused != impl_->ui.customPaused) ||
                (!st.paused && st.playing && std::abs(st.currentSec - impl_->ui.customCurSec) > 0.02);
            impl_->ui.customPlaying = st.playing;
            impl_->ui.customPaused = st.paused;
            impl_->ui.customCurSec = st.currentSec;
            impl_->ui.customDurationSec = st.durationSec;
            if (!st.playing && impl_->ui.activeCustomIndex >= 0) {
                impl_->StopPreviews();
                needTickRepaint = true;
            } else {
                if (st.playing && impl_->ui.activeCustomIndex >= 0 &&
                    impl_->ui.activeCustomIndex < static_cast<int>(impl_->ui.cfg.customTracks.size()) &&
                    st.durationSec > 0.5 &&
                    impl_->ui.cfg.customTracks[impl_->ui.activeCustomIndex].cachedDurationSec <= 0.5) {
                    impl_->ui.cfg.customTracks[impl_->ui.activeCustomIndex].cachedDurationSec = st.durationSec;
                    impl_->PersistConfig();
                    needTickRepaint = true;
                }
                if (activeChanged) {
                    needTickRepaint = true;
                }
            }
        }
        if (needTickRepaint) {
            impl_->RequestRepaint();
        }
    }
}

int RunRocolaStandalone(const std::filesystem::path& binaryDir) {
    SetProcessDPIAware();
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gsi, nullptr) != Gdiplus::Ok) {
        return 10;
    }

    int exitCode = 0;
    {
        RocolaHost host;
        if (!host.Initialize(binaryDir, nullptr, true)) {
            exitCode = 11;
        } else {
            host.Open(true);
            if (HWND hwnd = host.Hwnd()) {
                SetPropW(hwnd, L"HellwalkerStandalone", reinterpret_cast<HANDLE>(1));
                SetTimer(hwnd, 7, 33, nullptr);
                MSG msg{};
                while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                    if (msg.message == WM_TIMER && msg.hwnd == hwnd && msg.wParam == 7) {
                        host.Tick();
                    }
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
            }
        }
    }
    Gdiplus::GdiplusShutdown(token);
    return exitCode;
}

int RenderRocolaPreviewPngs(const std::filesystem::path& outDir,
                            const std::filesystem::path& fontDir) {
    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);

    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gsi, nullptr) != Gdiplus::Ok) {
        return 10;
    }

    int rc = 0;
    {
        CLSID pngClsid{};
        if (!EnsurePngEncoderClsid(pngClsid)) {
            rc = 11;
        } else {
            RocolaFonts fonts;
            InitFonts(fonts, fontDir);

            RocolaUiState ui{};
            ui.gameRunning = true;
            ui.musicDir = outDir / L"music";
            ui.cfg.musicEnabled = true;
            ui.cfg.shuffleSupercharge = true;
            ui.cfg.superchargeHoldSec = 30;
            ui.cfg.customVolume = 85;
            ui.cfg.combatOverrideEnabled = true;
            ui.cfg.selectedOfficialIds = {"m1_intro", "m3_holy_city", "bloodspill_jukebox"};
            ui.cfg.combatOfficialIds = {"m4_siege"};
            ui.cfg.customTracks = {
                {"The_Only_Thing_They_Fear_Is_You_Synth.mp3", true, true, 96.0, true, 224.0, 298.0},
                {"BFG_Division_Remix.flac", true, false, 0.0, true, 195.0, 240.0},
            };

            struct PreviewSpec {
                const wchar_t* file;
                int tab;
                int row;
                bool dlc1Owned;
                bool customPlaying;
                double curSec;
                float scrollPx;
            };
            const PreviewSpec specs[4] = {
                {L"rocola_shuffle.png", 0, 0, true, false, 0.0, 0.0F},
                {L"rocola_official.png", 0, 3, true, false, 0.0, 0.0F},
                {L"rocola_custom_editor.png", 1, 0, true, true, 142.0, 0.0F},
                {L"rocola_no_dlc1.png", 0, 22, false, false, 0.0, 9999.0F},
            };

            const auto catalog = GetMusicCatalog();
            for (const auto& sp : specs) {
                ui.activeTab = sp.tab;
                ui.focusedRow = sp.row;
                ui.dlc1Owned = sp.dlc1Owned;
                ui.customPlaying = sp.customPlaying;
                ui.activeCustomIndex = sp.customPlaying ? 0 : -1;
                ui.customCurSec = sp.curSec;
                ui.customDurationSec = 298.0;
                ui.scrollOffsetPx = sp.scrollPx;

                if (!sp.dlc1Owned) {
                    const auto rows = BuildRowsForTab(ui);
                    for (const auto& r : rows) {
                        if (r.kind == ListRowItem::Kind::Official &&
                            catalog[r.catalogIndex].requiresDlc1) {
                            rc = 13;
                        }
                    }
                }

                Gdiplus::Bitmap bmp(1920, 1080, PixelFormat32bppPARGB);
                Gdiplus::Graphics g(&bmp);
                RenderRocolaFrame(g, ui, fonts, 1920, 1080);
                const auto path = outDir / sp.file;
                if (bmp.Save(path.c_str(), &pngClsid, nullptr) != Gdiplus::Ok) {
                    rc = 12;
                }
            }
        }
    }
    Gdiplus::GdiplusShutdown(token);
    return rc;
}

} // namespace survival_shield
