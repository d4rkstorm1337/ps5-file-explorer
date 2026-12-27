// PS5 File Explorer - native file manager backed by the real filesystem.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "concepts/concepts.hpp"
#include "core/lang.hpp"
#include "core/tween.hpp"
#include "fs/explorer_fs.hpp"
#include "net/remote.hpp"
#include "ui/components/input_prompt.hpp"
#include "ui/glyphs.hpp"
#include "ui/motion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef __PROSPERO__
extern "C" void explorer_refresh_space();
extern "C" const char *explorer_space_status();
#endif

namespace hui::concepts
{
namespace
{
using gfx::Color;
using gfx::Rect;
namespace fsx = hui::fsx;

// ---- the visual language --------------------------------------------------
const Color kWhite = Color::rgb(0xffffff);
const Color kInk = Color::rgb(0xe8ecf3);
const Color kGraphite = Color::rgb(0x14171c);
const Color kPanel = Color::rgb(0x191d24);
const Color kAccent = Color::rgb(0x5aa9ff);
const Color kDanger = Color::rgb(0xff6f6f);
const Color kGreen = Color::rgb(0x63d68f);
const Color kWarn = Color::rgb(0xf0c463);
const Color kSystem = Color::rgb(0x5d6675);
const Color kClear = Color::rgb(0x000000, 0.0f);
constexpr float kMargin = 96.0f;
constexpr float kRight = 1824.0f;
constexpr float kRailX = kMargin;
constexpr float kRailW = 264.0f;
constexpr float kListX = 392.0f;
constexpr float kListW = 936.0f;
constexpr float kPreviewX = 1360.0f;
constexpr float kPreviewW = 464.0f;
constexpr float kHeaderY = 203.0f;
constexpr float kListTop = 220.0f;
constexpr float kRowH = 52.0f;
constexpr int kRows = 13;
constexpr float kListH = kRowH * static_cast<float>(kRows);
constexpr float kIconX = 36.0f;
constexpr float kNameX = 66.0f;
constexpr float kNameW = 440.0f;
constexpr float kKindX = 556.0f;
constexpr float kSizeX = 756.0f;
constexpr float kDateX = 912.0f;
constexpr float kCheckShift = 30.0f;
constexpr float kNameSize = 24.0f;
constexpr float kMonoSize = 20.0f;
constexpr float kRadius = 10.0f;
constexpr float kDialogRadius = 22.0f;
constexpr float kBarY = 912.0f;
constexpr float kMenuW = 300.0f;
constexpr float kMenuHead = 46.0f;
constexpr float kMenuItemH = 50.0f;
constexpr float kMenuPad = 10.0f;
constexpr float kPickRowH = 50.0f;
constexpr int kPickRows = 8;

const char *const kTechniquesFr[] = {
    "Listage POSIX réel avec dossiers en premier et quatre ordres de tri",
    "Copier, déplacer, renommer, nouveau dossier et supprimer avec progression et annulation",
    "Sélecteur de destination qui refuse les cibles impossibles (dans une source, même dossier)",
    "Clavier à l'écran pour renommer ou créer un dossier",
    "Sélection multiple, menu contextuel et confirmation avant suppression",
    "Jauge d'espace lue via le helper et aperçu de l'élément ciblé",
};
const char *const kTechniquesEn[] = {
    "Real POSIX file listing with folders first and four sort orders",
    "Copy, move, rename, new folder and delete with background progress and cancel",
    "Destination picker that refuses impossible targets (inside a source, same folder)",
    "On-screen keyboard prompt for rename and new folder",
    "Selection marks, context menu and confirmation before destructive actions",
    "Storage gauge read through the helper and a preview pane for the focused entry",
};

constexpr std::uint32_t kKindTints[fsx::kKinds] = {
    0x6fb2ff, 0x5fd6b0, 0xb9a2ff, 0xff9479, 0xe8c35c, 0x63d2f2, 0xb4bdca, 0xff9cc4, 0x9aa4b2};

Color tint_of(fsx::Kind kind)
{
    return Color::rgb(kKindTints[static_cast<int>(kind)]);
}
const char *label_of(fsx::Kind kind)
{
    switch (kind)
    {
    case fsx::Kind::folder:
        return lang::t("Dossier", "Folder");
    case fsx::Kind::image:
        return lang::t("Image", "Image");
    case fsx::Kind::music:
        return lang::t("Audio", "Audio");
    case fsx::Kind::video:
        return lang::t("Vidéo", "Video");
    case fsx::Kind::archive:
        return lang::t("Archive", "Archive");
    case fsx::Kind::save:
        return lang::t("Sauvegarde", "Save");
    case fsx::Kind::text:
        return lang::t("Texte", "Text");
    case fsx::Kind::app:
        return lang::t("Application", "Application");
    case fsx::Kind::other:
    default:
        return lang::t("Fichier", "File");
    }
}

enum class Sort : std::uint8_t
{
    name,
    size,
    date,
    kind,
};
constexpr int kSorts = 4;


const char *sort_hint(int sort)
{
    switch (sort)
    {
    case 0:
        return lang::t("Tri : Nom", "Sort: Name");
    case 1:
        return lang::t("Tri : Taille", "Sort: Size");
    case 2:
        return lang::t("Tri : Date", "Sort: Date");
    default:
        return lang::t("Tri : Type", "Sort: Type");
    }
}

const char *sort_word(int sort)
{
    switch (sort)
    {
    case 0:
        return lang::t("par nom", "by name");
    case 1:
        return lang::t("plus lourds d'abord", "largest first");
    case 2:
        return lang::t("plus récents d'abord", "newest first");
    default:
        return lang::t("par type", "by type");
    }
}

enum class Zone : std::uint8_t
{
    rail,
    list,
};

enum class Layer : std::uint8_t
{
    none,
    menu,
    picker,
    progress,
    prompt,
    confirm,
    details,
    network,
    about,
};
constexpr int kLayers = 9;

enum MenuItem : int
{
    kOpen,
    kCopy,
    kMove,
    kRename,
    kNewFolder,
    kDelete,
    kDetails,
    kNetwork,
    kLanguage,
    kAbout,
    kMenuItems,
};
const char *menu_label(int item)
{
    switch (item)
    {
    case kOpen:
        return lang::t("Ouvrir", "Open");
    case kCopy:
        return lang::t("Copier", "Copy");
    case kMove:
        return lang::t("Déplacer", "Move");
    case kRename:
        return lang::t("Renommer", "Rename");
    case kNewFolder:
        return lang::t("Nouveau dossier", "New folder");
    case kDelete:
        return lang::t("Supprimer", "Delete");
    case kDetails:
        return lang::t("Détails", "Details");
    case kNetwork:
        return lang::t("Réseaux", "Networks");
    case kLanguage:
        return lang::french() ? "Passer en anglais" : "Switch to French";
    case kAbout:
        return lang::t("À propos", "About");
    default:
        return "";
    }
}

enum class PromptKind : std::uint8_t
{
    rename,
    new_folder,
    network_field,
};

enum class NetworkMode : std::uint8_t
{
    list,
    form,
};

struct Target
{
    std::string path;
    std::string name;
    bool dir = false;
};

// ---- small helpers --------------------------------------------------------
void format_size(std::uint64_t bytes, char *out, std::size_t capacity)
{
    const char *const units[] = {lang::t("o", "B"), lang::t("Ko", "KB"), lang::t("Mo", "MB"),
                                 lang::t("Go", "GB"), lang::t("To", "TB")};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 999.5 && unit < 4)
    {
        value /= 1024.0;
        ++unit;
    }
    if (unit == 0)
        std::snprintf(out, capacity, "%d %s", static_cast<int>(bytes), units[0]);
    else if (unit == 1)
        std::snprintf(out, capacity, "%.0f %s", value, units[1]);
    else if (value < 9.995)
        std::snprintf(out, capacity, "%.2f %s", value, units[unit]);
    else if (value < 99.95)
        std::snprintf(out, capacity, "%.1f %s", value, units[unit]);
    else
        std::snprintf(out, capacity, "%.0f %s", value, units[unit]);
}

void format_bytes(std::uint64_t bytes, char *out, std::size_t capacity)
{
    char digits[32];
    const int count = std::snprintf(digits, sizeof(digits), "%llu",
                                    static_cast<unsigned long long>(bytes));
    std::string grouped;
    for (int i = 0; i < count; ++i)
    {
        if (i > 0 && (count - i) % 3 == 0)
            grouped += ' ';
        grouped += digits[i];
    }
    std::snprintf(out, capacity, lang::t("%s octets", "%s bytes"), grouped.c_str());
}

void format_date(std::int64_t mtime, char *out, std::size_t capacity)
{
    const std::time_t t = static_cast<std::time_t>(mtime);
    const struct tm *local = std::localtime(&t);
    if (local == nullptr)
    {
        std::snprintf(out, capacity, "—");
        return;
    }
    std::strftime(out, capacity, "%Y-%m-%d", local);
}

void format_datetime(std::int64_t mtime, char *out, std::size_t capacity)
{
    const std::time_t t = static_cast<std::time_t>(mtime);
    const struct tm *local = std::localtime(&t);
    if (local == nullptr)
    {
        std::snprintf(out, capacity, "—");
        return;
    }
    std::strftime(out, capacity, "%Y-%m-%d %H:%M", local);
}

int compare_names(const std::string &a, const std::string &b)
{
    const std::size_t count = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        char x = a[i];
        char y = b[i];
        if (x >= 'A' && x <= 'Z')
            x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z')
            y = static_cast<char>(y - 'A' + 'a');
        if (x != y)
            return x < y ? -1 : 1;
    }
    if (a.size() == b.size())
        return 0;
    return a.size() < b.size() ? -1 : 1;
}

// ---- icons, assembled from kit shapes -------------------------------------
void draw_icon(gfx::DrawList &list, fsx::Kind kind, float cx, float cy, float s)
{
    const Color tint = tint_of(kind);
    const Color wash = tint.with_alpha(0.16f);
    const float h = s * 0.5f;
    const float stroke = std::max(1.5f, s * 0.065f);
    const Rect page{cx - s * 0.36f, cy - h, s * 0.72f, s};
    switch (kind)
    {
    case fsx::Kind::folder:
    {
        const Color back = gfx::mix(tint, kGraphite, 0.38f);
        list.rounded_rect({cx - h, cy - s * 0.42f, s * 0.46f, s * 0.3f}, s * 0.09f, back);
        list.rounded_rect({cx - h, cy - s * 0.3f, s, s * 0.72f}, s * 0.1f, back);
        list.gradient_rect({cx - h, cy - s * 0.19f, s, s * 0.61f}, s * 0.1f, tint,
                           gfx::mix(tint, kGraphite, 0.2f));
        break;
    }
    case fsx::Kind::image:
    {
        const Rect frame{cx - h, cy - s * 0.4f, s, s * 0.8f};
        list.bordered_rect(frame, s * 0.1f, wash, stroke, tint);
        list.circle(cx + s * 0.2f, cy - s * 0.15f, s * 0.085f, tint);
        const float base = frame.y + frame.h - stroke - s * 0.05f;
        list.triangle({cx - s * 0.36f, base - s * 0.32f, s * 0.46f, s * 0.32f}, tint);
        list.triangle({cx - s * 0.02f, base - s * 0.2f, s * 0.36f, s * 0.2f},
                      tint.with_alpha(0.65f));
        break;
    }
    case fsx::Kind::music:
    {
        const float r = s * 0.13f;
        const float x1 = cx - s * 0.2f + r - stroke * 0.5f;
        const float x2 = cx + s * 0.24f + r - stroke * 0.5f;
        list.circle(cx - s * 0.2f, cy + s * 0.27f, r, tint);
        list.circle(cx + s * 0.24f, cy + s * 0.17f, r, tint);
        list.line(x1, cy + s * 0.27f, x1, cy - s * 0.28f, stroke, tint);
        list.line(x2, cy + s * 0.17f, x2, cy - s * 0.38f, stroke, tint);
        list.line(x1, cy - s * 0.28f, x2, cy - s * 0.38f, stroke * 1.9f, tint);
        break;
    }
    case fsx::Kind::video:
    {
        const Rect frame{cx - h, cy - s * 0.36f, s, s * 0.72f};
        list.bordered_rect(frame, s * 0.1f, wash, stroke, tint);
        for (int i = 0; i < 4; ++i)
        {
            const float x = frame.x + s * (0.15f + 0.2f * static_cast<float>(i));
            const float hole = s * 0.07f;
            list.rounded_rect({x, frame.y + stroke + s * 0.04f, s * 0.1f, hole}, 1, tint);
            list.rounded_rect({x, frame.y + frame.h - stroke - s * 0.04f - hole, s * 0.1f, hole}, 1,
                              tint);
        }
        list.triangle({cx - s * 0.1f, cy - s * 0.12f, s * 0.24f, s * 0.24f}, tint, 0.0f, 1.5708f);
        break;
    }
    case fsx::Kind::archive:
    {
        list.bordered_rect(page, s * 0.1f, wash, stroke, tint);
        for (int i = 0; i < 5; ++i)
        {
            const float x = cx - s * 0.08f + static_cast<float>(i % 2) * s * 0.08f;
            list.rounded_rect({x, page.y + stroke + s * 0.05f + static_cast<float>(i) * s * 0.1f,
                               s * 0.08f, s * 0.08f},
                              1, tint);
        }
        list.bordered_rect({cx - s * 0.1f, cy + s * 0.16f, s * 0.2f, s * 0.2f}, s * 0.05f, kClear,
                           stroke * 0.8f, tint);
        break;
    }
    case fsx::Kind::save:
    {
        const Rect card{cx - s * 0.4f, cy - s * 0.44f, s * 0.8f, s * 0.88f};
        list.bordered_rect(card, s * 0.1f, wash, stroke, tint);
        list.rounded_rect({cx - s * 0.2f, card.y + stroke, s * 0.4f, s * 0.24f}, s * 0.03f, tint);
        list.bordered_rect({cx - s * 0.24f, cy + s * 0.04f, s * 0.48f, s * 0.26f}, s * 0.04f, kClear,
                           stroke * 0.8f, tint);
        break;
    }
    case fsx::Kind::text:
    {
        list.bordered_rect(page, s * 0.1f, wash, stroke, tint);
        for (int i = 0; i < 4; ++i)
        {
            const float y = cy - s * 0.24f + static_cast<float>(i) * s * 0.16f;
            list.line(cx - s * 0.18f, y, cx + (i == 3 ? s * 0.02f : s * 0.18f), y, stroke * 0.8f,
                      tint);
        }
        break;
    }
    case fsx::Kind::app:
    {
        list.gradient_rect({cx - s * 0.42f, cy - s * 0.42f, s * 0.84f, s * 0.84f}, s * 0.24f, tint,
                           gfx::mix(tint, kGraphite, 0.32f));
        for (int i = 0; i < 4; ++i)
        {
            list.circle(cx + (i % 2 == 0 ? -1.0f : 1.0f) * s * 0.14f,
                        cy + (i < 2 ? -1.0f : 1.0f) * s * 0.14f, s * 0.075f,
                        kGraphite.with_alpha(0.82f));
        }
        break;
    }
    case fsx::Kind::other:
    {
        list.bordered_rect(page, s * 0.1f, wash, stroke, tint);
        list.line(cx - s * 0.18f, cy, cx + s * 0.18f, cy, stroke * 0.8f, tint);
        break;
    }
    }
}

void draw_drive(gfx::DrawList &list, bool removable, float cx, float cy, float s, Color tint)
{
    const float stroke = std::max(1.5f, s * 0.065f);
    if (removable)
    {
        list.rounded_rect({cx - s * 0.5f, cy - s * 0.13f, s * 0.24f, s * 0.26f}, s * 0.04f, tint);
        list.bordered_rect({cx - s * 0.3f, cy - s * 0.24f, s * 0.8f, s * 0.48f}, s * 0.1f,
                           tint.with_alpha(0.16f), stroke, tint);
        list.circle(cx + s * 0.3f, cy, s * 0.06f, tint);
        return;
    }
    list.bordered_rect({cx - s * 0.5f, cy - s * 0.32f, s, s * 0.64f}, s * 0.12f,
                       tint.with_alpha(0.16f), stroke, tint);
    list.line(cx - s * 0.3f, cy + s * 0.1f, cx + s * 0.06f, cy + s * 0.1f, stroke * 0.8f,
              tint.with_alpha(0.6f));
    list.circle(cx + s * 0.3f, cy + s * 0.1f, s * 0.06f, tint);
}

void draw_check(gfx::DrawList &list, float cx, float cy, float r, Color disc, Color ink)
{
    if (r < 0.5f)
        return;
    list.circle(cx, cy, r, disc);
    const float t = r * 0.24f;
    list.line(cx - r * 0.45f, cy + r * 0.04f, cx - r * 0.12f, cy + r * 0.38f, t, ink);
    list.line(cx - r * 0.12f, cy + r * 0.38f, cx + r * 0.46f, cy - r * 0.3f, t, ink);
}

void draw_chevron(gfx::DrawList &list, float cx, float cy, float s, Color color)
{
    list.line(cx - s * 0.3f, cy - s * 0.5f, cx + s * 0.3f, cy, 2.0f, color);
    list.line(cx + s * 0.3f, cy, cx - s * 0.3f, cy + s * 0.5f, 2.0f, color);
}

float fit_text(gfx::DrawList &list, const ui::FontRef &font, std::string_view value, float x,
               float baseline, float size, Color color, float max_width,
               gfx::Align align = gfx::Align::left)
{
    if (font.measure(value, size) <= max_width)
        return ui::text(list, font, value, x, baseline, size, color, align);
    return ui::text(list, font, font.font->fit(value, size, max_width), x, baseline, size, color,
                    align);
}

void glass_panel(gfx::DrawList &list, std::uint32_t glass, const Rect &r, float radius)
{
    list.shadow({r.x, r.y + 18, r.w, r.h}, radius, 46, Color::rgb(0x000000, 0.55f));
    list.glass(glass, r, radius, kWhite);
    list.rounded_rect(r, radius, kPanel.with_alpha(0.72f));
    list.bordered_rect(r, radius, kClear, 1.5f, kWhite.with_alpha(0.14f));
}

// ---- About cracktro (demoscene effects drawn with the 2D draw list) --------
constexpr float kPi = 3.14159265358979323846f;

Color hsv(float hue, float saturation, float value, float alpha = 1.0f)
{
    hue -= std::floor(hue);
    const float h = hue * 6.0f;
    const int sector = static_cast<int>(h) % 6;
    const float f = h - std::floor(h);
    const float p = value * (1.0f - saturation);
    const float q = value * (1.0f - f * saturation);
    const float t = value * (1.0f - (1.0f - f) * saturation);
    Color color;
    switch (sector)
    {
    case 0:
        color = {value, t, p, alpha};
        break;
    case 1:
        color = {q, value, p, alpha};
        break;
    case 2:
        color = {p, value, t, alpha};
        break;
    case 3:
        color = {p, q, value, alpha};
        break;
    case 4:
        color = {t, p, value, alpha};
        break;
    default:
        color = {value, p, q, alpha};
        break;
    }
    return color;
}

float hash01(std::uint32_t n)
{
    n = (n ^ 61u) ^ (n >> 16);
    n *= 9u;
    n ^= n >> 4;
    n *= 0x27d4eb2du;
    n ^= n >> 15;
    return static_cast<float>(n & 0xffffffu) / 16777216.0f;
}

float smooth01(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

void draw_about_stars(gfx::DrawList &list, float time, float speed, int count, float alpha)
{
    constexpr float cx = 960.0f;
    constexpr float cy = 500.0f;
    for (int i = 0; i < count; ++i)
    {
        const float sx = hash01(static_cast<std::uint32_t>(i) * 7u + 1u) * 2.0f - 1.0f;
        const float sy = hash01(static_cast<std::uint32_t>(i) * 7u + 2u) * 2.0f - 1.0f;
        const float z0 = 0.12f + hash01(static_cast<std::uint32_t>(i) * 7u + 3u) * 1.15f;
        float z = std::fmod(z0 - time * speed, 1.25f);
        if (z < 0.05f)
            z += 1.25f;
        const float scale = 520.0f / (z + 0.15f);
        const float x = cx + sx * scale;
        const float y = cy + sy * scale;
        const float pz = z + speed * 0.085f;
        const float pscale = 520.0f / (pz + 0.15f);
        const float px = cx + sx * pscale;
        const float py = cy + sy * pscale;
        const float depth = std::clamp((1.25f - z) / 1.25f, 0.0f, 1.0f);
        const float hue = 0.55f + 0.18f * hash01(static_cast<std::uint32_t>(i) * 7u + 4u);
        const Color tint = hsv(hue, 0.35f, 1.0f, alpha * (0.25f + 0.75f * depth));
        const float thickness = 1.0f + depth * 3.4f;
        list.line(px, py, x, y, thickness, tint);
        if (depth > 0.55f)
            list.circle(x, y, thickness * 0.9f, Color::rgb(0xffffff, alpha * depth * 0.8f));
    }
}

void draw_about_bobs(gfx::DrawList &list, float time)
{
    for (int i = 0; i < 24; ++i)
    {
        const int col = i % 6;
        const int row = i / 6;
        const float bx = 960.0f + (static_cast<float>(col) - 2.5f) * 205.0f +
                         std::sin(time * 1.35f + static_cast<float>(i) * 0.71f) * 62.0f;
        const float by = 485.0f + (static_cast<float>(row) - 1.5f) * 150.0f +
                         std::cos(time * 1.08f + static_cast<float>(i) * 0.53f) * 44.0f;
        const float depth = 0.5f + 0.5f * std::sin(time * 1.7f + static_cast<float>(i) * 0.44f);
        const float radius = 28.0f + depth * 24.0f;
        const float hue = static_cast<float>(i) / 24.0f + time * 0.09f;
        const Color main = hsv(hue, 0.78f, 0.98f);
        list.shadow({bx - radius * 1.35f, by - radius * 1.35f, radius * 2.7f, radius * 2.7f},
                    radius * 1.35f, 24.0f, main.with_alpha(0.22f));
        list.circle(bx, by, radius, hsv(hue + 0.02f, 0.92f, 0.32f));
        list.circle(bx - radius * 0.12f, by - radius * 0.12f, radius * 0.82f, main);
        list.circle(bx - radius * 0.32f, by - radius * 0.34f, radius * 0.32f,
                    Color::rgb(0xffffff, 0.55f));
        list.circle(bx - radius * 0.42f, by - radius * 0.44f, radius * 0.12f,
                    Color::rgb(0xffffff, 0.9f));
        list.ring(bx, by, radius * 1.08f, 2.0f, hsv(hue + 0.12f, 0.5f, 1.0f, 0.42f));
    }
}

void draw_about_shadebobs(gfx::DrawList &list, float time)
{
    for (int bob = 0; bob < 7; ++bob)
    {
        const float phase = static_cast<float>(bob) * 0.897f;
        for (int trail = 24; trail >= 0; --trail)
        {
            const float t = time - static_cast<float>(trail) * 0.027f;
            const float x = 960.0f +
                            std::sin(t * (0.8f + 0.07f * static_cast<float>(bob)) + phase) * 640.0f +
                            std::sin(t * 1.7f + phase * 1.3f) * 120.0f;
            const float y = 480.0f +
                            std::cos(t * (1.05f + 0.05f * static_cast<float>(bob)) + phase * 1.7f) *
                                250.0f +
                            std::sin(t * 0.6f + phase) * 70.0f;
            const float fade = 1.0f - static_cast<float>(trail) / 25.0f;
            const float radius = 18.0f + 46.0f * fade + 12.0f * std::sin(t * 3.0f + phase);
            const float hue = 0.58f + 0.31f * std::sin(t * 0.45f + phase) +
                              static_cast<float>(bob) * 0.043f;
            const Color tint = hsv(hue, 0.88f, 1.0f, 0.05f + 0.62f * fade * fade);
            list.circle(x, y, radius, tint);
            if (trail < 2)
                list.circle(x - radius * 0.28f, y - radius * 0.3f, radius * 0.35f,
                            Color::rgb(0xffffff, 0.42f));
        }
    }
}

void draw_about_rubber(gfx::DrawList &list, float time)
{
    struct Segment
    {
        float x1, y1, x2, y2;
        float thickness;
        float z;
        Color color;
    };
    std::vector<Segment> segments;
    segments.reserve(88);
    constexpr int kSegments = 88;
    const float twist = time * 1.55f;
    for (int i = 0; i < kSegments; ++i)
    {
        const float a1 = (static_cast<float>(i) / kSegments) * 2.0f * kPi + time * 0.85f;
        const float a2 = (static_cast<float>(i + 1) / kSegments) * 2.0f * kPi + time * 0.85f;
        const float wave1 =
            std::sin(a1 * 2.0f + time * 1.7f) * 72.0f + std::sin(a1 * 5.0f + twist) * 34.0f;
        const float wave2 =
            std::sin(a2 * 2.0f + time * 1.7f) * 72.0f + std::sin(a2 * 5.0f + twist) * 34.0f;
        const float z1 = std::sin(a1);
        const float z2 = std::sin(a2);
        const float p1 = 1.0f / (1.22f + 0.28f * z1);
        const float p2 = 1.0f / (1.22f + 0.28f * z2);
        const float x1 = 960.0f + std::cos(a1) * 310.0f * p1;
        const float x2 = 960.0f + std::cos(a2) * 310.0f * p2;
        const float y1 = 480.0f + (std::sin(a1) * 165.0f + wave1) * p1;
        const float y2 = 480.0f + (std::sin(a2) * 165.0f + wave2) * p2;
        const float rib = 0.62f + 0.38f * std::sin(a1 * 9.0f + twist * 1.4f);
        const float thickness = (42.0f + 22.0f * rib) * (p1 + p2) * 0.5f;
        const Color tint = hsv(static_cast<float>(i) / kSegments + time * 0.16f, 0.82f,
                               0.55f + 0.42f * (z1 * 0.5f + 0.5f), 0.96f);
        segments.push_back({x1, y1, x2, y2, thickness, z1, tint});
    }
    std::sort(segments.begin(), segments.end(),
              [](const Segment &a, const Segment &b) { return a.z < b.z; });
    for (const Segment &seg : segments)
    {
        list.line(seg.x1, seg.y1, seg.x2, seg.y2, seg.thickness + 10.0f,
                  Color::rgb(0x070912, 0.82f));
        list.line(seg.x1, seg.y1, seg.x2, seg.y2, seg.thickness, seg.color);
        const float dx = seg.x2 - seg.x1;
        const float dy = seg.y2 - seg.y1;
        const float len = std::max(0.001f, std::sqrt(dx * dx + dy * dy));
        const float nx = -dy / len;
        const float ny = dx / len;
        const float off = seg.thickness * 0.22f;
        list.line(seg.x1 - nx * off, seg.y1 - ny * off, seg.x2 - nx * off,
                  seg.y2 - ny * off, seg.thickness * 0.18f,
                  Color::rgb(0xffffff, 0.24f));
    }
}

void draw_about_kefrens(gfx::DrawList &list, float time)
{
    constexpr int kRows = 24;
    for (int i = 0; i < kRows; ++i)
    {
        const float u = static_cast<float>(i) / static_cast<float>(kRows - 1);
        const float y = 250.0f + static_cast<float>(i) * 17.5f;
        const float phase = time * 1.35f + static_cast<float>(i) * 0.23f;
        const float width = 260.0f + 640.0f * (0.5f + 0.5f * std::sin(phase));
        const float x = 960.0f + std::sin(time * 0.72f + static_cast<float>(i) * 0.31f) * 330.0f;
        const float hue = 0.015f + 0.10f * (0.5f + 0.5f * std::sin(phase * 0.8f)) + u * 0.09f;
        const Color left = hsv(hue, 0.86f, 1.0f, 0.95f);
        const Color right = hsv(hue + 0.11f, 0.95f, 0.82f, 0.72f);
        list.glow({x - width * 0.5f, y - 2.0f, width, 19.0f}, 5.0f, 13.0f,
                  hsv(hue + 0.04f, 0.9f, 1.0f, 0.2f));
        list.gradient_rect_h({x - width * 0.5f, y, width, 15.0f}, 4.0f, left, right);
        if ((i % 3) == 0)
        {
            const float width2 = 170.0f + 380.0f * (0.5f + 0.5f * std::cos(phase * 1.13f));
            const float x2 =
                960.0f - std::sin(time * 0.97f + static_cast<float>(i) * 0.27f) * 370.0f;
            list.gradient_rect_h({x2 - width2 * 0.5f, y + 4.0f, width2, 7.0f}, 3.0f,
                                 hsv(hue + 0.46f, 0.75f, 1.0f, 0.9f),
                                 hsv(hue + 0.58f, 0.9f, 0.8f, 0.35f));
        }
    }
}

struct WirePoint
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

WirePoint rotate_wire(WirePoint p, float rx, float ry)
{
    const float cx = std::cos(rx);
    const float sx = std::sin(rx);
    const float cy = std::cos(ry);
    const float sy = std::sin(ry);
    WirePoint q{p.x, p.y * cx - p.z * sx, p.y * sx + p.z * cx};
    return {q.x * cy + q.z * sy, q.y, -q.x * sy + q.z * cy};
}

bool project_wire(WirePoint p, float &sx, float &sy)
{
    const float denom = p.z + 4.6f;
    if (denom < 0.2f)
        return false;
    const float scale = 1180.0f / denom;
    sx = 960.0f + p.x * scale;
    sy = 475.0f + p.y * scale;
    return true;
}

void draw_about_wire(gfx::DrawList &list, float time)
{
    // A neon horizon grid gives the wireframe scene its classic road feel.
    const float horizon = 535.0f;
    list.gradient_rect({0, horizon - 12.0f, 1920.0f, 1.0f}, 0, Color::rgb(0xff3fc7, 0.55f),
                       Color::rgb(0xff3fc7, 0.05f));
    for (int i = 0; i < 9; ++i)
    {
        const float z = static_cast<float>(i) + std::fmod(time * 2.5f, 1.0f);
        const float y = horizon + 18.0f / (0.22f + z * 0.12f);
        if (y > 830.0f)
            continue;
        list.line(250.0f, y, 1670.0f, y, 1.6f, Color::rgb(0x27e6ff, 0.36f));
    }
    for (int i = -10; i <= 10; ++i)
    {
        const float x = 960.0f + static_cast<float>(i) * 118.0f;
        list.line(960.0f + static_cast<float>(i) * 16.0f, horizon, x, 830.0f, 1.4f,
                  Color::rgb(0x27e6ff, 0.24f));
    }

    static constexpr int kCubeEdges[12][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
        {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    static constexpr int kOctaEdges[12][2] = {
        {0, 1}, {0, 2}, {0, 3}, {0, 4}, {1, 2}, {2, 3},
        {3, 4}, {4, 1}, {5, 1}, {5, 2}, {5, 3}, {5, 4}};
    WirePoint cube[8];
    for (int i = 0; i < 8; ++i)
        cube[i] = {((i & 1) ? 1.0f : -1.0f) * 0.62f, ((i & 2) ? 1.0f : -1.0f) * 0.62f,
                   ((i & 4) ? 1.0f : -1.0f) * 0.62f};
    WirePoint octa[6] = {{1.25f, 0, 0}, {-1.25f, 0, 0}, {0, 1.25f, 0},
                         {0, -1.25f, 0}, {0, 0, 1.25f}, {0, 0, -1.25f}};

    const float rx1 = time * 0.62f;
    const float ry1 = time * 0.87f;
    const float rx2 = -time * 0.44f;
    const float ry2 = time * 0.55f;

    auto draw_shape = [&](WirePoint *points, const int (*edges)[2], int edge_count, float rx,
                          float ry, Color tint)
    {
        float px[8];
        float py[8];
        bool visible[8];
        for (int i = 0; i < 8; ++i)
        {
            WirePoint p{0, 0, 0};
            visible[i] = false;
            if (i < ((points == cube) ? 8 : 6))
            {
                p = rotate_wire(points[i], rx, ry);
                visible[i] = project_wire(p, px[i], py[i]);
            }
        }
        for (int e = 0; e < edge_count; ++e)
        {
            const int a = edges[e][0];
            const int b = edges[e][1];
            if (!visible[a] || !visible[b])
                continue;
            list.line(px[a], py[a], px[b], py[b], 8.0f, tint.with_alpha(0.16f));
            list.line(px[a], py[a], px[b], py[b], 2.4f, tint);
        }
        const int count = (points == cube) ? 8 : 6;
        for (int i = 0; i < count; ++i)
            if (visible[i])
                list.circle(px[i], py[i], 4.2f, Color::rgb(0xffffff, 0.9f));
    };
    draw_shape(octa, kOctaEdges, 12, rx2, ry2, hsv(0.78f + 0.1f * std::sin(time), 0.82f, 1.0f));
    draw_shape(cube, kCubeEdges, 12, rx1, ry1, hsv(0.52f, 0.86f, 1.0f));
}

struct AboutVec3
{
    float x, y, z;
};

AboutVec3 v3_add(AboutVec3 a, AboutVec3 b)
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
AboutVec3 v3_sub(AboutVec3 a, AboutVec3 b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
AboutVec3 v3_mul(AboutVec3 a, float s)
{
    return {a.x * s, a.y * s, a.z * s};
}
float v3_dot(AboutVec3 a, AboutVec3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
float v3_len(AboutVec3 a)
{
    return std::sqrt(v3_dot(a, a));
}
AboutVec3 v3_norm(AboutVec3 a)
{
    const float l = v3_len(a);
    return l > 0.00001f ? v3_mul(a, 1.0f / l) : AboutVec3{0, 1, 0};
}
float sdf_torus(AboutVec3 p, float major_radius, float tube_radius)
{
    const float q = std::sqrt(p.x * p.x + p.z * p.z) - major_radius;
    return std::sqrt(q * q + p.y * p.y) - tube_radius;
}

struct RayScene
{
    float cx, sx, cy, sy;
    AboutVec3 sphere;
    float sphere_radius;
};

float scene_sdf(AboutVec3 p, const RayScene &scene, int &material)
{
    const float py = p.y - 0.12f;
    const float qx = py * scene.cx - p.z * scene.sx;
    const float qy = py * scene.sx + p.z * scene.cx;
    const AboutVec3 pt{p.x * scene.cy + qy * scene.sy, qx, -p.x * scene.sy + qy * scene.cy};
    float d = sdf_torus(pt, 0.86f, 0.29f);
    material = 1;
    const AboutVec3 sp = v3_sub(p, scene.sphere);
    const float ds = std::sqrt(sp.x * sp.x + sp.y * sp.y + sp.z * sp.z) - scene.sphere_radius;
    if (ds < d)
    {
        d = ds;
        material = 2;
    }
    const float floor_d = p.y + 0.98f;
    if (floor_d < d)
    {
        d = floor_d;
        material = 3;
    }
    return d;
}

void draw_about_raymarch(gfx::DrawList &list, float time)
{
    constexpr int kCols = 64;
    constexpr int kRows = 36;
    const float cell_w = 1920.0f / static_cast<float>(kCols);
    const float cell_h = 1080.0f / static_cast<float>(kRows);
    const AboutVec3 origin{0.0f, 0.38f, -3.25f};
    const AboutVec3 light = v3_norm(AboutVec3{-0.55f, 0.82f, -0.45f});
    RayScene scene{};
    scene.cx = std::cos(time * 0.65f);
    scene.sx = std::sin(time * 0.65f);
    scene.cy = std::cos(time * 0.92f);
    scene.sy = std::sin(time * 0.92f);
    scene.sphere = {std::cos(time * 0.82f) * 1.52f, 0.28f + std::sin(time * 1.31f) * 0.36f,
                    std::sin(time * 0.82f) * 1.52f};
    scene.sphere_radius = 0.42f;
    for (int row = 0; row < kRows; ++row)
    {
        const float vy = 1.0f - 2.0f * (static_cast<float>(row) + 0.5f) / kRows;
        for (int col = 0; col < kCols; ++col)
        {
            const float vx = 2.0f * (static_cast<float>(col) + 0.5f) / kCols - 1.0f;
            const float px = vx * 1.62f;
            const AboutVec3 rd = v3_norm({px, vy, 1.55f});
            float distance = 0.0f;
            bool hit = false;
            int material = 0;
            for (int step = 0; step < 58; ++step)
            {
                const AboutVec3 p = v3_add(origin, v3_mul(rd, distance));
                int mat = 0;
                const float d = scene_sdf(p, scene, mat);
                if (d < 0.002f)
                {
                    hit = true;
                    material = mat;
                    break;
                }
                distance += d;
                if (distance > 9.0f)
                    break;
            }
            Color color = mix(Color::rgb(0x050711), Color::rgb(0x161a3d),
                              std::clamp(vy * 0.5f + 0.5f, 0.0f, 1.0f));
            if (hit)
            {
                const AboutVec3 p = v3_add(origin, v3_mul(rd, distance));
                const float eps = 0.012f;
                int ignored = 0;
                const float dx = scene_sdf({p.x + eps, p.y, p.z}, scene, ignored) -
                                 scene_sdf({p.x - eps, p.y, p.z}, scene, ignored);
                const float dy = scene_sdf({p.x, p.y + eps, p.z}, scene, ignored) -
                                 scene_sdf({p.x, p.y - eps, p.z}, scene, ignored);
                const float dz = scene_sdf({p.x, p.y, p.z + eps}, scene, ignored) -
                                 scene_sdf({p.x, p.y, p.z - eps}, scene, ignored);
                const AboutVec3 normal = v3_norm({dx, dy, dz});
                const float diffuse = std::max(0.0f, v3_dot(normal, light));
                const float rim = std::pow(1.0f - std::max(0.0f, std::abs(v3_dot(normal, rd))), 2.4f);
                Color base;
                if (material == 1)
                    base = hsv(0.53f + 0.1f * std::sin(time * 0.7f + p.y * 1.7f), 0.78f, 1.0f);
                else if (material == 2)
                    base = hsv(0.89f + 0.08f * std::sin(time * 0.8f + p.x), 0.72f, 1.0f);
                else
                {
                    const float checker =
                        (static_cast<int>(std::floor(p.x * 2.6f)) +
                         static_cast<int>(std::floor(p.z * 2.6f))) & 1;
                    base = checker ? Color::rgb(0x222b6e) : Color::rgb(0x0d1238);
                    base = mix(base, Color::rgb(0x33b8ff), 0.18f + 0.12f * std::sin(p.x * 8.0f));
                }
                const float shade = 0.14f + 0.86f * diffuse;
                color = {std::clamp(base.r * shade + rim * 0.35f, 0.0f, 1.0f),
                         std::clamp(base.g * shade + rim * 0.45f, 0.0f, 1.0f),
                         std::clamp(base.b * shade + rim * 0.7f, 0.0f, 1.0f), 1.0f};
                const float fog = std::clamp(distance / 9.0f, 0.0f, 0.55f);
                color = mix(color, Color::rgb(0x060814), fog);
            }
            list.rounded_rect({static_cast<float>(col) * cell_w, static_cast<float>(row) * cell_h,
                               cell_w + 0.6f, cell_h + 0.6f},
                              0.0f, color);
        }
    }
    // CRT scanline veil over the chunky SDF image.
    for (int row = 0; row < kRows; ++row)
        list.rounded_rect({0.0f, (static_cast<float>(row) + 0.78f) * cell_h, 1920.0f, 2.0f}, 0.0f,
                          Color::rgb(0x000000, 0.22f));
}

void draw_about_logo(gfx::DrawList &list, const ui::Fonts &fonts, float time)
{
    constexpr std::string_view kTitle = "DARK-EXPLORER";
    const float size = 54.0f;
    const float letter_width = fonts.pixel.measure(kTitle, size);
    float x = 960.0f - letter_width * 0.5f;
    const char *cursor = kTitle.data();
    for (std::size_t i = 0; i < kTitle.size(); ++i)
    {
        const std::string_view one(cursor + i, 1);
        const float width = fonts.pixel.measure(one, size);
        const float y = 102.0f + std::sin(time * 2.6f + static_cast<float>(i) * 0.48f) * 10.0f;
        const Color tint = hsv(0.54f + static_cast<float>(i) * 0.022f + time * 0.06f, 0.55f, 1.0f);
        ui::text(list, fonts.pixel, one, x + 4.0f, y + 5.0f, size, Color::rgb(0x160b2e, 0.9f));
        ui::text(list, fonts.pixel, one, x, y, size, tint);
        x += width;
    }
    ui::text(list, fonts.semibold, lang::t("À PROPOS · CRACKTRO", "ABOUT · CRACKTRO"), 960.0f,
             152.0f, 18.0f, Color::rgb(0x9ec5ff, 0.8f), gfx::Align::center, 4.0f);
}

void draw_about_scroller(gfx::DrawList &list, const ui::FontRef &font, float time,
                         float left_edge, float right_edge)
{
    constexpr std::string_view kMessage =
        "DARK-EXPLORER BY DARKSTORM ... PS5 FILE EXPLORER ... GREETINGS TO ALL DEMOSCENE LEGENDS "
        "... STARFIELD * BOBS * SHADEOBS * RUBBER * KEFTALES / KEFRENS BARS * WIREFRAME * "
        "RAYMARCHING / SIGNED DISTANCE FIELDS ... ";
    constexpr float kSize = 25.0f;
    float total = 0.0f;
    for (char c : kMessage)
    {
        const char one[2] = {c, '\0'};
        total += font.measure(std::string_view(one, 1), kSize);
    }
    total += 180.0f;
    if (total <= 1.0f)
        return;
    const float travel = std::fmod(time * 155.0f, total);
    for (int copy = 0; copy < 2; ++copy)
    {
        float x = right_edge - travel + static_cast<float>(copy) * total;
        for (char c : kMessage)
        {
            const char one[2] = {c, '\0'};
            const std::string_view glyph(one, 1);
            const float advance = font.measure(glyph, kSize);
            if (x + advance >= left_edge && x <= right_edge)
            {
                const float wave = std::sin(x * 0.0105f + time * 4.4f) * 20.0f;
                const float baseline = 995.0f + wave;
                const Color tint = hsv(time * 0.11f + x * 0.00055f, 0.72f, 1.0f,
                                       0.94f);
                ui::text(list, font, glyph, x + 3.0f, baseline + 4.0f, kSize,
                         Color::rgb(0x120a24, 0.85f));
                ui::text(list, font, glyph, x, baseline, kSize, tint);
            }
            x += advance;
        }
    }
}

// ---- the explorer ---------------------------------------------------------
class Explorer final : public app::Concept
{
  public:
    explicit Explorer(app::Context &context) : context_(context)
    {
        if (context_.settings.language.empty())
            i18n::current().select("fr");
        configure_prompt();
        refresh_info();
        refresh_places();
        for (std::size_t i = 0; i < places_.size(); ++i)
        {
            if (load_dir(places_[i].path, "", false))
            {
                place_ = static_cast<int>(i);
                break;
            }
        }
        if (cwd_.empty() && !places_.empty())
        {
            cwd_ = places_[0].path;
            refresh_space();
        }
        menu_pos_.snap(0.0f);
        pick_pos_.snap(0.0f);
        confirm_pos_.snap(0.0f);
        bar_.snap(0.0f);
        toast_.snap(0.0f);
        dim_.snap(0.0f);
        gauge_fx_.snap(0.0f);
    }

    const app::ConceptInfo &info() const override
    {
        return info_;
    }

    void enter() override
    {
        age_ = 0.0f;
        layer_ = Layer::none;
        zone_ = Zone::list;
        if (prompt_.is_open() || prompt_.visible())
            prompt_.dismiss();
        refresh_space();
    }

    void update(const InputFrame &input, float dt, app::Feedback &feedback) override
    {
        age_ += dt;
        clock_ += dt;
        if (layer_ == Layer::about)
            about_time_ += dt;
        switch (layer_)
        {
        case Layer::none:
            if (zone_ == Zone::rail)
                update_rail(input, feedback);
            else
                update_list(input, dt, feedback);
            break;
        case Layer::menu:
            update_menu(input, feedback);
            break;
        case Layer::picker:
            update_picker(input, feedback);
            break;
        case Layer::progress:
            update_progress(input, feedback);
            break;
        case Layer::prompt:
            update_prompt(input, feedback);
            break;
        case Layer::confirm:
            update_confirm(input, feedback);
            break;
        case Layer::details:
            update_details(input, feedback);
            break;
        case Layer::network:
            if (prompt_.is_open())
                update_prompt(input, feedback);
            else
                update_network(input, feedback);
            break;
        case Layer::about:
            update_about(input, feedback);
            break;
        }
        advance(dt);
    }

    void draw(app::Frame &frame) const override
    {
        frame.backdrop.mode = gfx::BackdropMode::gradient;
        frame.backdrop.colors[0] = Color::rgb(0x191d24);
        frame.backdrop.colors[1] = Color::rgb(0x0e1014);
        frame.backdrop.colors[2] = Color::rgb(0x21405f);
        frame.backdrop.params[0] = 0.78f;
        frame.backdrop.params[1] = 0.0f;
        frame.backdrop.params[2] = 0.45f;
        frame.backdrop.time = context_.settings.reduced_motion ? 0.0f : clock_;

        if (layer_ == Layer::about)
        {
            draw_about(frame.overlay);
            draw_hints(frame.overlay);
            return;
        }

        gfx::DrawList &list = frame.scene;
        const float back = dim_.value;
        list.push_transform(1.0f - 0.02f * back, 960, 540, 0, 0);
        draw_top(list);
        draw_rail(list);
        draw_list(list);
        draw_preview(list);
        draw_selection_bar(list);
        list.pop_transform();
        if (back > 0.01f)
            list.rounded_rect({0, 0, gfx::kVirtualWidth, gfx::kVirtualHeight}, 0,
                              Color::rgb(0x06080b, 0.5f * back));

        gfx::DrawList &overlay = frame.overlay;
        bool glass = prompt_.visible();
        for (int i = 1; i < kLayers; ++i)
            glass = glass || fx_[i].value > 0.01f;
        if (glass)
        {
            frame.glass = true;
            if (fx_[static_cast<int>(Layer::menu)].value > 0.01f)
                draw_menu(overlay, frame.glass_texture);
            if (fx_[static_cast<int>(Layer::picker)].value > 0.01f)
                draw_picker(overlay, frame.glass_texture);
            if (fx_[static_cast<int>(Layer::progress)].value > 0.01f)
                draw_progress(overlay, frame.glass_texture);
            if (fx_[static_cast<int>(Layer::confirm)].value > 0.01f)
                draw_confirm(overlay, frame.glass_texture);
            if (fx_[static_cast<int>(Layer::details)].value > 0.01f)
                draw_details(overlay, frame.glass_texture);
            if (fx_[static_cast<int>(Layer::network)].value > 0.01f)
                draw_network(overlay, frame.glass_texture);
        }
        if (prompt_.visible())
        {
            ui::Canvas canvas{overlay, context_.fonts, frame.glass_texture, clock_};
            prompt_.draw(canvas);
        }
        draw_toast(overlay);
        draw_hints(layer_ == Layer::none ? frame.scene : overlay);
    }

    std::span<const app::TourStep> tour() const override
    {
#ifdef __PROSPERO__
        return {};
#else
        return kTour;
#endif
    }

  private:
    // ---- setup ------------------------------------------------------------
    void configure_prompt()
    {
        prompt_.style.theme = ui::default_theme();
        prompt_.style.width = 1000.0f;
        prompt_.style.done_label = lang::t("Valider", "Confirm");
        prompt_.style.cancel_label = lang::t("Annuler", "Cancel");
        prompt_.style.max_length = 180;
        prompt_.style.auto_capital = false;
        prompt_.style.trim = true;
        prompt_.style.empty_error = lang::t("Saisissez un nom", "Enter a name");
        prompt_.keyboard.style.bindings = ui::KeyboardBindings::standard();
        prompt_.keyboard.style.space_label = lang::t("Espace", "Space");
        prompt_.keyboard.style.done_label = lang::t("Valider", "Confirm");
        prompt_.set_bounds({0.0f, 0.0f, gfx::kVirtualWidth, gfx::kVirtualHeight});
    }

    void refresh_info()
    {
        if (lang::french())
            info_ = app::ConceptInfo{"explorer", "Explorateur de fichiers",
                                     "Gestionnaire de fichiers natif : copier, déplacer, renommer, "
                                     "supprimer",
                                     "src/concepts/explorer.cpp", audio::SoundSet::paper,
                                     kAccent,
                                     std::span<const char *const>(kTechniquesFr,
                                                                  std::size(kTechniquesFr))};
        else
            info_ = app::ConceptInfo{"explorer", "File Explorer",
                                     "Native file manager: copy, move, rename, delete",
                                     "src/concepts/explorer.cpp", audio::SoundSet::paper,
                                     kAccent,
                                     std::span<const char *const>(kTechniquesEn,
                                                                  std::size(kTechniquesEn))};
    }

    void toggle_language(app::Feedback &feedback)
    {
        const std::string target = lang::toggle_target();
        context_.settings.language = target;
        i18n::current().select(target);
        context_.settings_changed = true;
        configure_prompt();
        refresh_info();
        refresh_places();
        show_toast(target == "en" ? "Language: English" : "Langue : Français", kGreen);
        feedback.play(audio::Cue::select);
    }

    void refresh_places()
    {
        std::string keep;
        if (place_ >= 0 && static_cast<std::size_t>(place_) < places_.size())
            keep = places_[static_cast<std::size_t>(place_)].path;
        std::vector<fsx::Place> fresh = fsx::discover_places();
        if (fresh.empty())
            fresh.push_back({"/", lang::t("Racine", "Root"), false, true});
        places_ = std::move(fresh);
        place_ = 0;
        for (std::size_t i = 0; i < places_.size(); ++i)
        {
            if (places_[i].path == keep)
            {
                place_ = static_cast<int>(i);
                break;
            }
        }
    }

    int place_of(const std::string &path) const
    {
        int best = -1;
        std::size_t best_len = 0;
        for (std::size_t i = 0; i < places_.size(); ++i)
        {
            if (fsx::is_inside(path, places_[i].path) && places_[i].path.size() >= best_len)
            {
                best = static_cast<int>(i);
                best_len = places_[i].path.size();
            }
        }
        return best;
    }

    int current_place() const
    {
        return place_of(cwd_);
    }

    void refresh_space()
    {
        const int here = current_place();
        const std::string root = here >= 0 ? places_[static_cast<std::size_t>(here)].path : cwd_;
        space_ = fsx::space_info(root.empty() ? "/" : root);
        space_timer_ = 0.75f;
    }

    // ---- filesystem navigation --------------------------------------------
    void remember_focus()
    {
        if (cwd_.empty())
            return;
        if (!entries_.empty())
            memory_[cwd_] = entries_[static_cast<std::size_t>(std::clamp(focus_, 0, static_cast<int>(entries_.size()) - 1))].name;
    }

    int find_entry(const std::string &name) const
    {
        for (std::size_t i = 0; i < entries_.size(); ++i)
        {
            if (entries_[i].name == name)
                return static_cast<int>(i);
        }
        return -1;
    }

    void sort_entries(const std::string &keep_name)
    {
        std::string wanted = keep_name;
        if (wanted.empty() && !entries_.empty())
            wanted = entries_[static_cast<std::size_t>(
                std::clamp(focus_, 0, static_cast<int>(entries_.size()) - 1))].name;
        std::sort(entries_.begin(), entries_.end(),
                  [this](const fsx::Entry &a, const fsx::Entry &b)
                  {
                      if (a.dir != b.dir)
                          return a.dir;
                      if (sort_ == Sort::size && a.size != b.size)
                          return a.size > b.size;
                      if (sort_ == Sort::date && a.mtime != b.mtime)
                          return a.mtime > b.mtime;
                      if (sort_ == Sort::kind && a.kind != b.kind)
                          return static_cast<int>(a.kind) < static_cast<int>(b.kind);
                      const int names = compare_names(a.name, b.name);
                      return names != 0 ? names < 0 : a.name < b.name;
                  });
        if (!wanted.empty())
        {
            const int found = find_entry(wanted);
            if (found >= 0)
            {
                focus_ = found;
                return;
            }
        }
        focus_ = entries_.empty()
                     ? 0
                     : std::clamp(focus_, 0, static_cast<int>(entries_.size()) - 1);
    }

    bool load_dir(const std::string &path, const std::string &preferred, bool remember)
    {
        const std::string target_path = fsx::normalize_path(path);
        const std::string wanted_name = preferred;
        std::vector<fsx::Entry> list;
        std::string error;
        if (!fsx::list_dir(target_path, list, error))
        {
            show_toast(error, kDanger);
            return false;
        }
        if (remember)
            remember_focus();
        cwd_ = target_path;
        entries_ = std::move(list);
        sort_entries("");
        std::string wanted = wanted_name;
        if (wanted.empty())
        {
            const auto known = memory_.find(cwd_);
            if (known != memory_.end())
                wanted = known->second;
        }
        focus_ = 0;
        if (!wanted.empty())
        {
            const int found = find_entry(wanted);
            if (found >= 0)
                focus_ = found;
        }
        highlight_y_.snap(static_cast<float>(focus_));
        reveal_focus();
        scroll_.position.snap(scroll_.position.target);
        stat_entry(cwd_, cwd_info_, error);
        refresh_space();
        return true;
    }

    void reload_current(const std::string &preferred = {})
    {
        const std::string cwd = cwd_;
        const int old_focus = focus_;
        std::vector<fsx::Entry> list;
        std::string error;
        if (!fsx::list_dir(cwd, list, error))
        {
            show_toast(error, kDanger);
            return;
        }
        entries_ = std::move(list);
        sort_entries("");
        focus_ = entries_.empty() ? 0 : std::clamp(old_focus, 0, static_cast<int>(entries_.size()) - 1);
        if (!preferred.empty())
        {
            const int found = find_entry(preferred);
            if (found >= 0)
                focus_ = found;
        }
        highlight_y_.snap(static_cast<float>(focus_));
        reveal_focus();
        scroll_.position.snap(scroll_.position.target);
        stat_entry(cwd_, cwd_info_, error);
        refresh_space();
    }

    void reveal_focus()
    {
        if (entries_.empty())
        {
            scroll_.position.target = 0.0f;
            return;
        }
        const float start = static_cast<float>(focus_) * kRowH;
        scroll_.reveal(start, start + kRowH, kListH, kRowH,
                       static_cast<float>(entries_.size()) * kRowH);
    }

    // ---- input: list ------------------------------------------------------
    void update_list(const InputFrame &input, float dt, app::Feedback &feedback)
    {
        const bool empty = entries_.empty();
#ifdef __PROSPERO__
        // On the console, drive the list from the D-pad action edges and our
        // own hold timer. This does not depend on the tracker's nav/repeat
        // flags and ignores the analog stick entirely.
        const bool press_up = input.is_pressed(Action::up);
        const bool press_down = input.is_pressed(Action::down);
        const bool held_up = input.is_held(Action::up);
        const bool held_down = input.is_held(Action::down);
        if (press_up || press_down)
        {
            step_focus(press_down ? 1 : -1, false, audio::Cue::focus, feedback);
            nav_repeat_left_ = 0.45f;
        }
        else if (held_up || held_down)
        {
            nav_repeat_left_ -= dt;
            if (nav_repeat_left_ <= 0.0f)
            {
                step_focus(held_down ? 1 : -1, true, audio::Cue::focus, feedback);
                nav_repeat_left_ = 0.12f;
            }
        }
        else
        {
            nav_repeat_left_ = 0.0f;
        }
        if (input.is_pressed(Action::left))
        {
            remember_focus();
            refresh_places();
            {
                const int here = current_place();
                if (here >= 0)
                    place_ = here;
                place_ = std::clamp(place_, 0,
                                    std::max(0, static_cast<int>(places_.size()) - 1));
            }
            zone_ = Zone::rail;
            feedback.play(audio::Cue::focus, 1.0f, ui::pan_for_x(kRailX + kRailW * 0.5f));
        }
        else if (input.is_pressed(Action::right))
        {
            refuse(feedback, 1.0f, 0.0f);
        }
#else
        (void)dt;
        (void)nav_repeat_left_;
        // Host tour and tests still provide Direction nav directly.
        if ((input.nav == Direction::up || input.nav == Direction::down) &&
            !input.nav_from_stick)
        {
            const bool fresh = input.nav != nav_latched_ || input.nav_repeat;
            if (fresh)
                step_focus(input.nav == Direction::down ? 1 : -1, input.nav_repeat,
                           audio::Cue::focus, feedback);
            nav_latched_ = input.nav;
        }
        else
        {
            nav_latched_ = Direction::none;
            if (input.nav == Direction::left && !input.nav_from_stick)
            {
                remember_focus();
                refresh_places();
                {
                    const int here = current_place();
                    if (here >= 0)
                        place_ = here;
                    place_ = std::clamp(place_, 0,
                                        std::max(0, static_cast<int>(places_.size()) - 1));
                }
                zone_ = Zone::rail;
                feedback.play(audio::Cue::focus, 1.0f, ui::pan_for_x(kRailX + kRailW * 0.5f));
            }
            else if (input.nav == Direction::right && !input.nav_from_stick)
            {
                if (!input.nav_repeat)
                    refuse(feedback, 1.0f, 0.0f);
            }
        }
#endif

        if (input.is_pressed(Action::confirm))
        {
            if (empty)
                refuse(feedback, 1.0f, 0.0f);
            else
                open_entry(entries_[static_cast<std::size_t>(focus_)], feedback);
        }
        else if (input.is_pressed(Action::back))
        {
            if (has_selection())
            {
                clear_selection(feedback);
            }
            else
            {
                go_up(feedback);
            }
        }
        else if (input.is_pressed(Action::menu))
        {
            open_menu(feedback);
        }
        else if (input.is_pressed(Action::west))
        {
            if (empty)
                refuse(feedback, 1.0f, 0.0f);
            else
                toggle_selected(feedback);
        }
        else if (input.is_pressed(Action::north))
        {
            cycle_sort(feedback);
        }
    }

    void step_focus(int delta, bool repeat, audio::Cue cue, app::Feedback &feedback)
    {
        const int count = static_cast<int>(entries_.size());
        if (count == 0)
        {
            if (!repeat)
                refuse(feedback, 0.0f, delta > 0 ? 1.0f : -1.0f);
            return;
        }
        const int next = std::clamp(focus_ + delta, 0, count - 1);
        if (next == focus_)
        {
            if (!repeat)
                refuse(feedback, 0.0f, delta > 0 ? 1.0f : -1.0f);
            return;
        }
        focus_ = next;
        feedback.play(cue, std::max(0.74f, 1.12f - 0.01f * static_cast<float>(next)),
                      ui::pan_for_x(kListX + kListW * 0.5f));
    }

    void refuse(app::Feedback &feedback, float dx, float dy)
    {
        feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
        feedback.rumble(0.25f, 0.05f);
        nudge_.trigger();
        nudge_x_ = dx;
        nudge_y_ = dy;
    }

    void deny(app::Feedback &feedback)
    {
        feedback.play(audio::Cue::invalid, 1.0f, 0.0f, 0.7f);
        feedback.rumble(0.25f, 0.05f);
        nudge_.trigger();
        nudge_x_ = 1.0f;
        nudge_y_ = 0.0f;
    }

    bool has_selection() const
    {
        for (const fsx::Entry &entry : entries_)
            if (entry.selected)
                return true;
        return false;
    }

    void clear_selection(app::Feedback &feedback)
    {
        for (fsx::Entry &entry : entries_)
            entry.selected = false;
        feedback.play(audio::Cue::undo);
    }

    void toggle_selected(app::Feedback &feedback)
    {
        fsx::Entry &row = entries_[static_cast<std::size_t>(focus_)];
        row.selected = !row.selected;
        int count = 0;
        for (const fsx::Entry &entry : entries_)
            count += entry.selected ? 1 : 0;
        feedback.play(audio::Cue::mark,
                      1.0f + 0.04f * static_cast<float>(std::min(count, 10)),
                      ui::pan_for_x(kListX + kIconX));
    }

    void cycle_sort(app::Feedback &feedback)
    {
        sort_ = static_cast<Sort>((static_cast<int>(sort_) + 1) % kSorts);
        const std::string keep = entries_.empty()
                                     ? std::string()
                                     : entries_[static_cast<std::size_t>(
                                           std::clamp(focus_, 0, static_cast<int>(entries_.size()) - 1))].name;
        sort_entries(keep);
        highlight_y_.snap(static_cast<float>(focus_));
        reveal_focus();
        scroll_.position.snap(scroll_.position.target);
        feedback.play(audio::Cue::tab, 1.0f + 0.05f * static_cast<float>(sort_),
                      ui::pan_for_x(kListX + 500.0f));
    }

    void open_entry(const fsx::Entry &entry, app::Feedback &feedback)
    {
        if (entry.dir)
        {
            if (load_dir(entry.path, "", true))
            {
                zone_ = Zone::list;
                feedback.play(audio::Cue::open, 1.04f, ui::pan_for_x(kListX + kListW * 0.5f));
            }
            return;
        }
        open_details(entry, feedback);
    }

    void go_up(app::Feedback &feedback)
    {
        if (cwd_.empty() || cwd_ == "/")
        {
            refuse(feedback, -1.0f, 0.0f);
            return;
        }
        const std::string parent = fsx::parent_path(cwd_);
        const int here = current_place();
        if (parent == cwd_ ||
            (here >= 0 && !fsx::is_inside(parent, places_[static_cast<std::size_t>(here)].path)))
        {
            refuse(feedback, -1.0f, 0.0f);
            return;
        }
        if (load_dir(parent, fsx::base_name(cwd_), true))
            feedback.play(audio::Cue::back, 1.0f, ui::pan_for_x(kListX + kListW * 0.5f));
    }

    // ---- input: places rail ----------------------------------------------
    void update_rail(const InputFrame &input, app::Feedback &feedback)
    {
        const int count = static_cast<int>(places_.size());
        switch (input.nav)
        {
        case Direction::up:
        case Direction::down:
        {
            const int next = place_ + (input.nav == Direction::down ? 1 : -1);
            if (next >= 0 && next < count)
            {
                place_ = next;
                feedback.play(audio::Cue::focus,
                              std::max(0.74f, 1.12f - 0.01f * static_cast<float>(next)),
                              ui::pan_for_x(kRailX + kRailW * 0.5f));
            }
            else if (!input.nav_repeat)
            {
                refuse(feedback, 0.0f, input.nav == Direction::down ? 1.0f : -1.0f);
            }
            break;
        }
        case Direction::right:
            zone_ = Zone::list;
            feedback.play(audio::Cue::focus, 1.0f, ui::pan_for_x(kListX + kListW * 0.5f));
            break;
        case Direction::left:
            if (!input.nav_repeat)
                refuse(feedback, -1.0f, 0.0f);
            break;
        case Direction::none:
            break;
        }

        if (input.is_pressed(Action::confirm))
        {
            if (place_ < 0 || place_ >= count)
                return;
            const std::string path = places_[static_cast<std::size_t>(place_)].path;
            if (load_dir(path, "", true))
            {
                zone_ = Zone::list;
                feedback.play(audio::Cue::open, 1.02f, ui::pan_for_x(kRailX + kRailW * 0.5f));
            }
        }
        else if (input.is_pressed(Action::back))
        {
            zone_ = Zone::list;
            feedback.play(audio::Cue::back);
        }
        else if (input.is_pressed(Action::north))
        {
            cycle_sort(feedback);
        }
        else if (input.is_pressed(Action::menu))
        {
            open_network(feedback);
        }
        else if (input.is_pressed(Action::west))
        {
            deny(feedback);
        }
    }

    // ---- targets ----------------------------------------------------------
    std::vector<Target> targets() const
    {
        std::vector<Target> out;
        for (const fsx::Entry &entry : entries_)
        {
            if (entry.selected)
                out.push_back({entry.path, entry.name, entry.dir});
        }
        if (out.empty() && !entries_.empty())
        {
            const fsx::Entry &entry =
                entries_[static_cast<std::size_t>(std::clamp(focus_, 0, static_cast<int>(entries_.size()) - 1))];
            out.push_back({entry.path, entry.name, entry.dir});
        }
        return out;
    }

    // ---- context menu -----------------------------------------------------
    Rect menu_rect() const
    {
        const float h = kMenuPad * 2 + kMenuHead + kMenuItemH * static_cast<float>(kMenuItems);
        const float y = std::clamp(menu_cy_ - kMenuPad - kMenuHead - kMenuItemH * 0.5f, 72.0f,
                                   968.0f - h);
        return {kListX + kListW - kMenuW - 8.0f, y, kMenuW, h};
    }

    bool menu_enabled(int item) const
    {
        if (item == kNetwork || item == kLanguage || item == kAbout)
            return true;
        if (menu_targets_.empty())
            return item == kNewFolder;
        if (menu_targets_.size() > 1)
            return !(item == kOpen || item == kRename || item == kDetails);
        if (item == kOpen)
            return menu_targets_[0].dir;
        return true;
    }

    void open_menu(app::Feedback &feedback)
    {
        menu_targets_ = targets();
        const bool single = menu_targets_.size() <= 1;
        if (menu_targets_.empty())
            menu_title_ = lang::t("Dossier vide", "Empty folder");
        else if (single)
            menu_title_ = menu_targets_[0].name;
        else
            menu_title_ = std::to_string(menu_targets_.size()) + lang::t(" éléments", " items");
        if (menu_targets_.empty())
            menu_item_ = kNewFolder;
        else if (single && menu_targets_[0].dir)
            menu_item_ = kOpen;
        else
            menu_item_ = kCopy;
        if (menu_targets_.empty() && entries_.empty())
            menu_cy_ = kListTop + kRowH * 0.5f;
        else
            menu_cy_ = kListTop + (static_cast<float>(focus_) + 0.5f) * kRowH - scroll_.offset();
        menu_pos_.snap(static_cast<float>(menu_item_));
        layer_ = Layer::menu;
        feedback.play(audio::Cue::modal_open, 1.0f, ui::pan_for_x(menu_rect().cx()));
    }

    void update_menu(const InputFrame &input, app::Feedback &feedback)
    {
        if (input.nav == Direction::up || input.nav == Direction::down)
        {
            const int next = menu_item_ + (input.nav == Direction::down ? 1 : -1);
            if (next >= 0 && next < kMenuItems)
            {
                menu_item_ = next;
                feedback.play(audio::Cue::focus, 1.06f - 0.02f * static_cast<float>(next),
                              ui::pan_for_x(menu_rect().cx()));
            }
            else if (!input.nav_repeat)
            {
                refuse(feedback, 0.0f, input.nav == Direction::down ? 1.0f : -1.0f);
            }
        }
        if (input.is_pressed(Action::confirm))
        {
            if (!menu_enabled(menu_item_))
            {
                deny(feedback);
                return;
            }
            switch (menu_item_)
            {
            case kOpen:
                if (!menu_targets_.empty() && menu_targets_[0].dir)
                {
                    layer_ = Layer::none;
                    if (load_dir(menu_targets_[0].path, "", true))
                        feedback.play(audio::Cue::select);
                }
                break;
            case kCopy:
            case kMove:
                if (!menu_targets_.empty())
                {
                    start_picker(menu_item_ == kMove, menu_targets_, feedback);
                    feedback.play(audio::Cue::select);
                }
                break;
            case kRename:
                if (!menu_targets_.empty())
                {
                    layer_ = Layer::none;
                    start_prompt(PromptKind::rename, menu_targets_[0].path,
                                 menu_targets_[0].name, feedback);
                    feedback.play(audio::Cue::select);
                }
                break;
            case kNewFolder:
                layer_ = Layer::none;
                start_prompt(PromptKind::new_folder, std::string(),
                             fsx::unique_destination(cwd_, lang::t("Nouveau dossier", "New folder"), true), feedback);
                feedback.play(audio::Cue::select);
                break;
            case kDelete:
                if (!menu_targets_.empty())
                {
                    open_confirm(menu_targets_, feedback);
                }
                break;
            case kDetails:
                if (!menu_targets_.empty())
                {
                    fsx::Entry entry;
                    std::string error;
                    if (fsx::stat_entry(menu_targets_[0].path, entry, error))
                        open_details(entry, feedback);
                }
                break;
            case kNetwork:
                layer_ = Layer::none;
                open_network(feedback);
                break;
            case kLanguage:
                layer_ = Layer::none;
                toggle_language(feedback);
                break;
            case kAbout:
                layer_ = Layer::about;
                about_time_ = 0.0f;
                feedback.play(audio::Cue::modal_open);
                break;
            default:
                break;
            }
        }
        else if (input.is_pressed(Action::back) || input.is_pressed(Action::menu))
        {
            layer_ = Layer::none;
            feedback.play(audio::Cue::modal_close);
        }
    }

    // ---- destination picker ----------------------------------------------
    bool load_picker_dir(const std::string &path, const std::string &preferred)
    {
        const std::string target_path = fsx::normalize_path(path);
        const std::string wanted_name = preferred;
        std::vector<fsx::Entry> list;
        std::string error;
        if (!fsx::list_dir(target_path, list, error))
        {
            show_toast(error, kDanger);
            return false;
        }
        pick_entries_.clear();
        for (fsx::Entry &entry : list)
        {
            if (entry.dir)
                pick_entries_.push_back(std::move(entry));
        }
        pick_dir_ = target_path;
        pick_focus_ = 0;
        if (!wanted_name.empty())
        {
            for (std::size_t i = 0; i < pick_entries_.size(); ++i)
            {
                if (pick_entries_[i].name == wanted_name)
                {
                    pick_focus_ = static_cast<int>(i);
                    break;
                }
            }
        }
        pick_pos_.snap(static_cast<float>(pick_focus_));
        reveal_pick();
        pick_scroll_.position.snap(pick_scroll_.position.target);
        update_pick_problem();
        return true;
    }

    void reveal_pick()
    {
        if (pick_entries_.empty())
        {
            pick_scroll_.position.target = 0.0f;
            return;
        }
        const float start = static_cast<float>(pick_focus_) * kPickRowH;
        pick_scroll_.reveal(start, start + kPickRowH, kPickRowH * static_cast<float>(kPickRows),
                            kPickRowH, kPickRowH * static_cast<float>(pick_entries_.size()));
    }

    void update_pick_problem()
    {
        std::vector<std::string> paths;
        for (const Target &target : pick_sources_)
            paths.push_back(target.path);
        pick_problem_ = fsx::destination_problem(paths, pick_move_, pick_dir_);
    }

    void start_picker(bool move, const std::vector<Target> &sources, app::Feedback &feedback)
    {
        pick_move_ = move;
        pick_sources_ = sources;
        if (sources.size() == 1)
            pick_what_ = sources[0].name;
        else
            pick_what_ = std::to_string(sources.size()) + lang::t(" éléments", " items");
        if (load_picker_dir(cwd_, ""))
        {
            layer_ = Layer::picker;
            feedback.play(audio::Cue::modal_open);
        }
    }

    void update_picker(const InputFrame &input, app::Feedback &feedback)
    {
        const int count = static_cast<int>(pick_entries_.size());
        if (input.nav == Direction::up || input.nav == Direction::down)
        {
            const int next = pick_focus_ + (input.nav == Direction::down ? 1 : -1);
            if (next >= 0 && next < count)
            {
                pick_focus_ = next;
                feedback.play(audio::Cue::focus,
                              std::max(0.74f, 1.12f - 0.01f * static_cast<float>(next)));
            }
            else if (!input.nav_repeat)
            {
                refuse(feedback, 0.0f, input.nav == Direction::down ? 1.0f : -1.0f);
            }
        }
        if (input.is_pressed(Action::north))
        {
            const std::string parent = fsx::parent_path(pick_dir_);
            if (parent == pick_dir_)
                refuse(feedback, 0.0f, -1.0f);
            else if (load_picker_dir(parent, fsx::base_name(pick_dir_)))
                feedback.play(audio::Cue::back);
        }
        else if (input.is_pressed(Action::confirm))
        {
            if (count == 0)
                refuse(feedback, 0.0f, 1.0f);
            else if (load_picker_dir(pick_entries_[static_cast<std::size_t>(pick_focus_)].path, ""))
                feedback.play(audio::Cue::open);
        }
        else if (input.is_pressed(Action::west))
        {
            update_pick_problem();
            if (!pick_problem_.empty())
            {
                deny(feedback);
                show_toast(pick_problem_, kWarn);
                return;
            }
            std::vector<std::string> paths;
            for (const Target &target : pick_sources_)
                paths.push_back(target.path);
            if (!job_.start(pick_move_ ? fsx::JobType::move : fsx::JobType::copy, paths, pick_dir_))
            {
                deny(feedback);
                return;
            }
            job_cancel_sent_ = false;
            job_prog_ = job_.snapshot();
            layer_ = Layer::progress;
            feedback.play(audio::Cue::select);
        }
        else if (input.is_pressed(Action::back))
        {
            layer_ = Layer::none;
            feedback.play(audio::Cue::modal_close);
        }
    }

    // ---- progress ---------------------------------------------------------
    void update_progress(const InputFrame &input, app::Feedback &feedback)
    {
        job_prog_ = job_.snapshot();
        if (job_prog_.done)
        {
            finish_job(feedback);
            return;
        }
        const bool cancel_pressed =
            input.is_pressed(Action::confirm) || input.is_pressed(Action::back) ||
            input.is_pressed(Action::menu);
        if (cancel_pressed && !job_cancel_sent_)
        {
            job_cancel_sent_ = true;
            job_.cancel();
            feedback.play(audio::Cue::back);
        }
    }

    void finish_job(app::Feedback &feedback)
    {
        const fsx::JobProgress progress = job_.snapshot();
        job_.reap();
        layer_ = Layer::none;
        job_cancel_sent_ = false;
        reload_current();
#ifdef __PROSPERO__
        explorer_refresh_space();
#endif
        char text[256];
        if (progress.cancelled)
        {
            if (progress.type == fsx::JobType::remove)
                show_toast(lang::t("Suppression interrompue.", "Deletion interrupted."), kWarn);
            else
                show_toast(lang::t("Opération annulée. Les éléments déjà traités sont conservés.", "Operation cancelled. Items already processed are kept."), kWarn);
            feedback.play(audio::Cue::back);
            return;
        }
        if (progress.failed)
        {
            const std::string message =
                progress.error.empty() ? lang::t("Opération impossible", "Operation failed") : lang::t("Échec : ", "Failed: ") + progress.error;
            show_toast(message, kDanger);
            feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.7f);
            return;
        }
        const std::string where = fsx::base_name(progress.destination);
        if (progress.type == fsx::JobType::copy)
        {
            std::snprintf(text, sizeof(text), lang::t("Copié vers « %s »", "Copied to “%s”"), where.c_str());
            show_toast(text, kGreen);
            feedback.play(audio::Cue::complete);
        }
        else if (progress.type == fsx::JobType::move)
        {
            std::snprintf(text, sizeof(text), lang::t("Déplacé vers « %s »", "Moved to “%s”"), where.c_str());
            show_toast(text, kGreen);
            feedback.play(audio::Cue::complete);
        }
        else
        {
            show_toast(lang::t("Suppression terminée", "Deletion complete"), kGreen);
            feedback.play(audio::Cue::erase, 0.95f);
        }
    }

    // ---- delete confirmation ---------------------------------------------
    void open_confirm(const std::vector<Target> &items, app::Feedback &feedback)
    {
        if (items.empty())
            return;
        confirm_targets_ = items;
        if (items.size() == 1)
        {
            confirm_title_ = items[0].dir ? lang::t("Supprimer ce dossier ?", "Delete this folder?") : lang::t("Supprimer ce fichier ?", "Delete this file?");
            confirm_name_ = items[0].name;
        }
        else
        {
            confirm_title_ = lang::t("Supprimer ", "Delete ") + std::to_string(items.size()) + lang::t(" éléments ?", " items?");
            confirm_name_ = items[0].name + lang::t(" et ", " and ") + std::to_string(items.size() - 1) +
                            (items.size() == 2 ? lang::t(" autre", " other") : lang::t(" autres", " others"));
        }
        confirm_body_ = lang::t("Cette action est définitive et ne peut pas être annulée.", "This action is permanent and cannot be undone.");
        confirm_choice_ = 0;
        confirm_pos_.snap(0.0f);
        layer_ = Layer::confirm;
        feedback.play(audio::Cue::modal_open);
    }

    void update_confirm(const InputFrame &input, app::Feedback &feedback)
    {
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            const int next = input.nav == Direction::right ? 1 : 0;
            if (next != confirm_choice_)
            {
                confirm_choice_ = next;
                feedback.play(audio::Cue::focus, 1.0f, next == 1 ? 0.12f : -0.12f);
            }
            else if (!input.nav_repeat)
            {
                refuse(feedback, next == 1 ? 1.0f : -1.0f, 0.0f);
            }
        }
        if (input.is_pressed(Action::confirm) && confirm_choice_ == 1)
        {
            std::vector<std::string> paths;
            for (const Target &target : confirm_targets_)
                paths.push_back(target.path);
            if (paths.empty())
            {
                layer_ = Layer::none;
                return;
            }
            if (!job_.start(fsx::JobType::remove, paths, "/"))
            {
                deny(feedback);
                layer_ = Layer::none;
                show_toast(lang::t("Suppression impossible", "Deletion failed"), kDanger);
                return;
            }
            job_cancel_sent_ = false;
            job_prog_ = job_.snapshot();
            layer_ = Layer::progress;
            feedback.play(audio::Cue::select);
        }
        else if (input.is_pressed(Action::confirm) || input.is_pressed(Action::back))
        {
            layer_ = Layer::none;
            feedback.play(audio::Cue::modal_close);
        }
    }

    // ---- details ----------------------------------------------------------
    void open_details(const fsx::Entry &entry, app::Feedback &feedback)
    {
        details_entry_ = entry;
        details_children_ = 0;
        if (entry.dir)
        {
            std::vector<fsx::Entry> list;
            std::string error;
            if (fsx::list_dir(entry.path, list, error))
                details_children_ = list.size();
        }
        layer_ = Layer::details;
        feedback.play(audio::Cue::modal_open);
    }

    void update_details(const InputFrame &input, app::Feedback &feedback)
    {
        if (input.is_pressed(Action::confirm) || input.is_pressed(Action::back))
        {
            layer_ = Layer::none;
            feedback.play(audio::Cue::modal_close);
        }
    }

    // ---- rename / new folder prompt --------------------------------------
    void start_prompt(PromptKind kind, const std::string &target_path, const std::string &initial,
                      app::Feedback &feedback)
    {
        prompt_kind_ = kind;
        prompt_target_ = target_path;
        prompt_return_ = Layer::none;
        prompt_.style.password = false;
        prompt_.style.allow_empty = false;
        prompt_.style.max_length = 180;
        prompt_.style.empty_error = lang::t("Saisissez un nom", "Enter a name");
        if (kind == PromptKind::rename)
        {
            prompt_.set_title(lang::t("Renommer", "Rename"));
            prompt_.field.set_placeholder(lang::t("Nouveau nom", "New name"));
        }
        else
        {
            prompt_.set_title(lang::t("Nouveau dossier", "New folder"));
            prompt_.field.set_placeholder(lang::t("Nom du dossier", "Folder name"));
        }
        prompt_.field.set_error("");
        prompt_.open(feedback, initial);
        layer_ = Layer::prompt;
    }

    void update_prompt(const InputFrame &input, app::Feedback &feedback)
    {
        if (!prompt_.is_open())
        {
            layer_ = Layer::none;
            return;
        }
        if (input.is_pressed(Action::page_prev))
        {
            prompt_.field.clear();
            feedback.play(audio::Cue::erase);
            return;
        }
        const ui::Event event = prompt_.handle(input, feedback);
        if (event == ui::Event::cancelled)
        {
            layer_ = prompt_return_;
            prompt_return_ = Layer::none;
            return;
        }
        if (event != ui::Event::activated)
            return;
        const std::string wanted = prompt_.text();
        if (prompt_kind_ == PromptKind::network_field)
        {
            if (!net_field_set(net_edit_field_, wanted))
            {
                prompt_.field.set_error(lang::t("Port invalide (1 à 65535)", "Invalid port (1–65535)"));
                prompt_.open(feedback, wanted);
                layer_ = prompt_return_;
                return;
            }
            layer_ = prompt_return_;
            prompt_return_ = Layer::none;
            feedback.play(audio::Cue::select);
            return;
        }
        std::string out;
        std::string error;
        char text[300];
        if (prompt_kind_ == PromptKind::rename)
        {
            if (wanted == fsx::base_name(prompt_target_))
            {
                layer_ = Layer::none;
                feedback.play(audio::Cue::modal_close);
                return;
            }
            if (!fsx::rename_entry(prompt_target_, wanted, out, error))
            {
                show_toast(error, kDanger);
                feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.7f);
                prompt_.open(feedback, wanted);
                layer_ = Layer::prompt;
                return;
            }
            layer_ = Layer::none;
            reload_current(fsx::base_name(out));
            std::snprintf(text, sizeof(text), lang::t("Renommé en « %s »", "Renamed to “%s”"), fsx::base_name(out).c_str());
            show_toast(text, kGreen);
            feedback.play(audio::Cue::complete);
        }
        else
        {
            if (!fsx::make_directory(cwd_, wanted, out, error))
            {
                show_toast(error, kDanger);
                feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.7f);
                prompt_.open(feedback, wanted);
                layer_ = Layer::prompt;
                return;
            }
            layer_ = Layer::none;
            reload_current(wanted);
            std::snprintf(text, sizeof(text), lang::t("Dossier « %s » créé", "Folder “%s” created"), wanted.c_str());
            show_toast(text, kGreen);
            feedback.play(audio::Cue::complete);
        }
    }

        // ---- About cracktro ---------------------------------------------------
    static constexpr float kAboutSceneTime = 4.2f;
    static constexpr int kAboutScenes = 7;

    void update_about(const InputFrame &input, app::Feedback &feedback)
    {
        if (input.is_pressed(Action::back) || input.is_pressed(Action::confirm) ||
            input.is_pressed(Action::menu))
        {
            layer_ = Layer::none;
            feedback.play(audio::Cue::modal_close);
            return;
        }
        const int scene = static_cast<int>(about_time_ / kAboutSceneTime) % kAboutScenes;
        if (input.is_pressed(Action::north) || input.is_pressed(Action::right))
        {
            about_time_ = static_cast<float>((scene + 1) % kAboutScenes) * kAboutSceneTime + 0.05f;
            feedback.play(audio::Cue::tab, 1.0f, 0.2f);
        }
        else if (input.is_pressed(Action::left))
        {
            about_time_ = static_cast<float>((scene + kAboutScenes - 1) % kAboutScenes) *
                              kAboutSceneTime + 0.05f;
            feedback.play(audio::Cue::tab, 1.0f, -0.2f);
        }
    }

    void draw_about(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float local = std::fmod(about_time_, kAboutSceneTime);
        const int scene = static_cast<int>(about_time_ / kAboutSceneTime) % kAboutScenes;
        const float fade = smooth01(local / 0.35f) * smooth01((kAboutSceneTime - local) / 0.35f);

        list.gradient_rect({0.0f, 0.0f, gfx::kVirtualWidth, gfx::kVirtualHeight}, 0.0f,
                           Color::rgb(0x04050d), Color::rgb(0x0e0a26));
        if (scene != 6)
        {
            draw_about_stars(list, about_time_, scene == 0 ? 0.78f : 0.11f,
                             scene == 0 ? 260 : 120, scene == 0 ? fade : 0.42f);
        }
        list.push_opacity(fade);
        switch (scene)
        {
        case 1:
            draw_about_bobs(list, local);
            break;
        case 2:
            draw_about_shadebobs(list, local);
            break;
        case 3:
            draw_about_rubber(list, local);
            break;
        case 4:
            draw_about_kefrens(list, local);
            break;
        case 5:
            draw_about_wire(list, local);
            break;
        case 6:
            draw_about_raymarch(list, local);
            break;
        default:
            break;
        }
        list.pop_opacity();

        static constexpr const char *kSceneNames[kAboutScenes] = {
            "STARFIELD", "BOBS", "SHADEOBS", "RUBBER",
            "KEFTALES / KEFRENS BARS", "WIREFRAME", "RAYMARCHING / SDF"};
        const std::string scene_name = kSceneNames[std::clamp(scene, 0, kAboutScenes - 1)];
        const float label_w = fonts.semibold.measure(scene_name, 22.0f, 2.5f) + 62.0f;
        list.rounded_rect({64.0f, 190.0f, label_w, 52.0f}, 12.0f, Color::rgb(0x080a18, 0.72f));
        list.bordered_rect({64.0f, 190.0f, label_w, 52.0f}, 12.0f, kClear, 1.5f,
                           kAccent.with_alpha(0.55f));
        list.rounded_rect({82.0f, 206.0f, 5.0f, 20.0f}, 2.5f, kAccent);
        ui::text(list, fonts.semibold, scene_name, 100.0f, 225.0f, 22.0f, kInk, gfx::Align::left,
                 2.5f);

        char counter[32];
        std::snprintf(counter, sizeof(counter), "%02d / %02d", scene + 1, kAboutScenes);
        ui::text(list, fonts.mono, counter, 1856.0f, 224.0f, 20.0f, kInk.with_alpha(0.75f),
                 gfx::Align::right);
        for (int i = 0; i < kAboutScenes; ++i)
        {
            const Rect tick{1604.0f + static_cast<float>(i) * 34.0f, 236.0f, 26.0f, 4.0f};
            list.rounded_rect(tick, 2.0f,
                              i == scene ? kAccent : kWhite.with_alpha(0.18f));
        }

        draw_about_logo(list, fonts, about_time_);

        list.gradient_rect({0.0f, 900.0f, gfx::kVirtualWidth, 180.0f}, 0.0f,
                           Color::rgb(0x04050d, 0.0f), Color::rgb(0x04050d, 0.78f));
        const ui::Hint about_hints[] = {
            {ui::Button::triangle, lang::t("Effet suivant", "Next effect")},
            {ui::Button::back, lang::t("Retour", "Back")}};
        const float edge = kRight - ui::measure_hints(fonts, about_hints, 2) - 26.0f;
        list.push_clip({48.0f, 892.0f, edge - 48.0f, 174.0f});
        draw_about_scroller(list, fonts.pixel, about_time_, 48.0f, edge);
        list.pop_clip();
    }

    // ---- network connections (FTP / Samba) --------------------------------
    int net_item_count() const
    {
        return 2 + static_cast<int>(remote::configs().size());
    }

    int net_field_count() const
    {
        return 6;
    }

    const char *net_field_label(int index) const
    {
        const bool ftp = net_draft_.protocol == remote::Protocol::ftp;
        switch (index)
        {
        case 0:
            return lang::t("Nom", "Name");
        case 1:
            return lang::t("Adresse IP du PC", "PC IP address");
        case 2:
            return ftp ? "Port" : lang::t("Partage", "Share");
        case 3:
            return lang::t("Utilisateur", "Username");
        case 4:
            return lang::t("Mot de passe", "Password");
        case 5:
            return ftp ? lang::t("Répertoire initial", "Initial folder") : lang::t("Domaine", "Domain");
        default:
            return "";
        }
    }

    const char *net_field_hint(int index) const
    {
        const bool ftp = net_draft_.protocol == remote::Protocol::ftp;
        switch (index)
        {
        case 0:
            return lang::t("ex. PC de salon", "e.g. Living room PC");
        case 1:
            return lang::t("ex. 192.168.1.10", "e.g. 192.168.1.10");
        case 2:
            return ftp ? "21" : lang::t("ex. Users", "e.g. Users");
        case 3:
            return ftp ? "anonymous" : lang::t("nom du compte Windows", "Windows account name");
        case 4:
            return lang::t("optionnel", "optional");
        case 5:
            return ftp ? "/" : lang::t("optionnel", "optional");
        default:
            return "";
        }
    }

    std::string net_field_value(int index) const
    {
        const bool ftp = net_draft_.protocol == remote::Protocol::ftp;
        switch (index)
        {
        case 0:
            return net_draft_.name;
        case 1:
            return net_draft_.host;
        case 2:
            return ftp ? std::to_string(net_draft_.port > 0 ? net_draft_.port : 21)
                       : net_draft_.share;
        case 3:
            return net_draft_.user;
        case 4:
            return net_draft_.password;
        case 5:
            return ftp ? net_draft_.path : net_draft_.domain;
        default:
            return {};
        }
    }

    bool net_field_set(int index, const std::string &value)
    {
        const bool ftp = net_draft_.protocol == remote::Protocol::ftp;
        switch (index)
        {
        case 0:
            net_draft_.name = value;
            return true;
        case 1:
            net_draft_.host = value;
            return true;
        case 2:
            if (!ftp)
            {
                net_draft_.share = value;
                return true;
            }
            if (value.empty())
            {
                net_draft_.port = 21;
                return true;
            }
            {
                int port = 0;
                for (char c : value)
                {
                    if (c < '0' || c > '9')
                        return false;
                    port = port * 10 + (c - '0');
                    if (port > 65535)
                        return false;
                }
                if (port < 1)
                    return false;
                net_draft_.port = port;
            }
            return true;
        case 3:
            net_draft_.user = value;
            return true;
        case 4:
            net_draft_.password = value;
            return true;
        case 5:
            if (ftp)
                net_draft_.path = value.empty() ? "/" : value;
            else
                net_draft_.domain = value;
            return true;
        default:
            return false;
        }
    }

    void open_network(app::Feedback &feedback)
    {
        remote::reload();
        net_mode_ = NetworkMode::list;
        net_focus_ = 0;
        layer_ = Layer::network;
        feedback.play(audio::Cue::modal_open);
    }

    void open_network_form(remote::Protocol protocol, const remote::Config *existing,
                           app::Feedback &feedback)
    {
        if (existing != nullptr)
            net_draft_ = *existing;
        else
        {
            net_draft_ = {};
            net_draft_.protocol = protocol;
            net_draft_.port = remote::default_port(protocol);
            net_draft_.path = "/";
        }
        net_mode_ = NetworkMode::form;
        net_form_focus_ = 0;
        feedback.play(audio::Cue::select);
    }

    void start_network_field(int index, app::Feedback &feedback)
    {
        net_edit_field_ = index;
        prompt_.style.password = index == 4;
        prompt_.style.allow_empty = true;
        prompt_.style.max_length = 180;
        prompt_.style.empty_error = lang::t("Champ requis", "Required field");
        prompt_.field.set_error("");
        const std::string protocol =
            net_draft_.protocol == remote::Protocol::ftp ? "FTP" : "SMB";
        prompt_.set_title(lang::t("Connexion ", "Connection ") + protocol + " — " + net_field_label(index));
        prompt_.field.set_placeholder(net_field_hint(index));
        prompt_kind_ = PromptKind::network_field;
        prompt_return_ = Layer::network;
        prompt_.open(feedback, net_field_value(index));
    }

    void save_network(app::Feedback &feedback)
    {
        std::string error;
        if (!remote::add_config(net_draft_, error))
        {
            show_toast(error, kDanger);
            feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.7f);
            return;
        }
        refresh_places();
        const std::string root = remote::root_uri(net_draft_);
        for (std::size_t i = 0; i < places_.size(); ++i)
        {
            if (places_[i].path == root)
            {
                place_ = static_cast<int>(i);
                break;
            }
        }
        if (load_dir(root, "", true))
        {
            layer_ = Layer::none;
            zone_ = Zone::list;
            show_toast(lang::t("Connecté à « ", "Connected to “") + net_draft_.name + lang::t(" »", "”"), kGreen);
            feedback.play(audio::Cue::complete);
            return;
        }
        net_mode_ = NetworkMode::list;
        layer_ = Layer::network;
        const auto &saved = remote::configs();
        for (std::size_t i = 0; i < saved.size(); ++i)
            if (saved[i].id == net_draft_.id)
                net_focus_ = static_cast<int>(i) + 2;
    }

    void update_network(const InputFrame &input, app::Feedback &feedback)
    {
        if (net_mode_ == NetworkMode::list)
        {
            const int count = net_item_count();
            if (input.nav == Direction::up || input.nav == Direction::down)
            {
                const int next = net_focus_ + (input.nav == Direction::down ? 1 : -1);
                if (next >= 0 && next < count)
                {
                    net_focus_ = next;
                    feedback.play(audio::Cue::focus,
                                  std::max(0.74f, 1.12f - 0.01f * static_cast<float>(next)),
                                  ui::pan_for_x(960.0f));
                }
                else if (!input.nav_repeat)
                {
                    refuse(feedback, 0.0f, input.nav == Direction::down ? 1.0f : -1.0f);
                }
            }
            if (input.is_pressed(Action::confirm))
            {
                if (net_focus_ == 0)
                    open_network_form(remote::Protocol::ftp, nullptr, feedback);
                else if (net_focus_ == 1)
                    open_network_form(remote::Protocol::smb, nullptr, feedback);
                else
                {
                    const auto &saved = remote::configs();
                    const int index = net_focus_ - 2;
                    if (index >= 0 && index < static_cast<int>(saved.size()))
                    {
                        remote::Config config = saved[static_cast<std::size_t>(index)];
                        if (load_dir(remote::root_uri(config), "", true))
                        {
                            layer_ = Layer::none;
                            zone_ = Zone::list;
                            feedback.play(audio::Cue::open);
                        }
                        else
                        {
                            feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.7f);
                        }
                    }
                }
            }
            else if (input.is_pressed(Action::north))
            {
                const auto &saved = remote::configs();
                const int index = net_focus_ - 2;
                if (index >= 0 && index < static_cast<int>(saved.size()))
                {
                    remote::Config config = saved[static_cast<std::size_t>(index)];
                    const remote::Protocol protocol = config.protocol;
                    open_network_form(protocol, &config, feedback);
                }
                else
                    deny(feedback);
            }
            else if (input.is_pressed(Action::west))
            {
                const auto &saved = remote::configs();
                const int index = net_focus_ - 2;
                if (index >= 0 && index < static_cast<int>(saved.size()))
                {
                    const std::string id = saved[static_cast<std::size_t>(index)].id;
                    std::string error;
                    if (remote::remove_config(id, error))
                    {
                        refresh_places();
                        const int max_focus = std::max(0, net_item_count() - 1);
                        net_focus_ = std::min(net_focus_, max_focus);
                        show_toast(lang::t("Connexion supprimée", "Connection deleted"), kGreen);
                        feedback.play(audio::Cue::erase, 0.95f);
                    }
                    else
                    {
                        show_toast(error, kDanger);
                        deny(feedback);
                    }
                }
                else
                    deny(feedback);
            }
            else if (input.is_pressed(Action::back) || input.is_pressed(Action::menu))
            {
                layer_ = Layer::none;
                feedback.play(audio::Cue::modal_close);
            }
        }
        else
        {
            const int count = net_field_count();
            if (input.nav == Direction::up || input.nav == Direction::down)
            {
                const int next = net_form_focus_ + (input.nav == Direction::down ? 1 : -1);
                if (next >= 0 && next < count)
                {
                    net_form_focus_ = next;
                    feedback.play(audio::Cue::focus,
                                  std::max(0.74f, 1.12f - 0.01f * static_cast<float>(next)),
                                  ui::pan_for_x(960.0f));
                }
                else if (!input.nav_repeat)
                {
                    refuse(feedback, 0.0f, input.nav == Direction::down ? 1.0f : -1.0f);
                }
            }
            if (input.is_pressed(Action::confirm))
            {
                start_network_field(net_form_focus_, feedback);
            }
            else if (input.is_pressed(Action::west))
            {
                save_network(feedback);
            }
            else if (input.is_pressed(Action::back))
            {
                net_mode_ = NetworkMode::list;
                feedback.play(audio::Cue::modal_close);
            }
            else if (input.is_pressed(Action::menu))
            {
                deny(feedback);
            }
        }
    }

    void draw_network(gfx::DrawList &list, std::uint32_t glass) const
    {
        const ui::Fonts &fonts = context_.fonts;
        if (net_mode_ == NetworkMode::form)
        {
            const bool ftp = net_draft_.protocol == remote::Protocol::ftp;
            const Rect panel{460, 140, 1000, 700};
            push_layer(list, Layer::network, panel);
            glass_panel(list, glass, panel, kDialogRadius);
            const float x = panel.x + 40;
            const float w = panel.w - 80;
            const std::string heading =
                (net_draft_.id.empty() ? lang::t("NOUVELLE CONNEXION ", "NEW CONNECTION ") : lang::t("MODIFIER LA CONNEXION ", "EDIT CONNECTION ")) +
                (ftp ? std::string("FTP") : std::string("SMB"));
            ui::text(list, fonts.semibold, heading, x, panel.y + 56, 15, kAccent,
                     gfx::Align::left, 3.0f);
            fit_text(list, fonts.regular,
                     lang::t("Adresse IP numérique du PC (ex. 192.168.1.10), pas de nom de domaine.", "Numeric PC IP address (e.g. 192.168.1.10), no hostname."),
                     x, panel.y + 94, 20, kInk.with_alpha(0.62f), w);
            list.rounded_rect({panel.x + 24, panel.y + 118, panel.w - 48, 1}, 0,
                              kWhite.with_alpha(0.1f));
            for (int i = 0; i < net_field_count(); ++i)
            {
                const float y = panel.y + 140 + static_cast<float>(i) * 76.0f;
                const float cy = y + 35.0f;
                const bool focused = i == net_form_focus_;
                ui::text(list, focused ? fonts.semibold : fonts.regular, net_field_label(i), x,
                         cy + 7.0f, 21,
                         kInk.with_alpha(focused ? 1.0f : 0.62f), gfx::Align::left);
                const Rect box{x + 290, y + 10, w - 290, 50};
                if (focused)
                {
                    Rect ring = box;
                    ring.x += layer_nudge(Layer::network, true);
                    ring.y += layer_nudge(Layer::network, false);
                    list.glow(ring, kRadius + 2, 12, kAccent.with_alpha(0.16f));
                    list.bordered_rect(ring, kRadius + 2, kAccent.with_alpha(0.14f), 2,
                                       kAccent);
                }
                else
                {
                    list.rounded_rect(box, kRadius + 2, kWhite.with_alpha(0.04f));
                    list.bordered_rect(box, kRadius + 2, kClear, 1.5f,
                                       kWhite.with_alpha(0.1f));
                }
                const std::string value = net_field_value(i);
                const bool empty = value.empty();
                std::string shown = empty ? std::string(net_field_hint(i))
                                          : (i == 4 ? std::string("••••••••") : value);
                const Color ink = empty ? kInk.with_alpha(0.34f)
                                        : kInk.with_alpha(focused ? 1.0f : 0.86f);
                fit_text(list, empty ? fonts.regular : fonts.mono, shown, box.x + 18,
                         box.cy() + 7.5f, 22, ink, box.w - 36);
            }
            fit_text(list, fonts.regular,
                     lang::t("Square enregistre et se connecte · Confirmer modifie le champ.", "Square saves and connects · Confirm edits the field."),
                     x, panel.y + panel.h - 34, 19, kInk.with_alpha(0.45f), w);
            pop_layer(list);
            return;
        }
        const Rect panel{460, 170, 1000, 580};
        push_layer(list, Layer::network, panel);
        glass_panel(list, glass, panel, kDialogRadius);
        const float x = panel.x + 40;
        const float w = panel.w - 80;
        ui::text(list, fonts.semibold, lang::t("CONNEXIONS RÉSEAU", "NETWORK CONNECTIONS"), x, panel.y + 56, 15, kAccent,
                 gfx::Align::left, 3.0f);
        fit_text(list, fonts.regular,
                 lang::t("FTP et partages Samba (SMB2) — copiez des fichiers entre la PS5 et votre PC.", "FTP and Samba shares (SMB2) — copy files between the PS5 and your PC."),
                 x, panel.y + 94, 21, kInk.with_alpha(0.65f), w);
        list.rounded_rect({panel.x + 24, panel.y + 124, panel.w - 48, 1}, 0,
                          kWhite.with_alpha(0.1f));
        const auto &saved = remote::configs();
        const int total = 2 + static_cast<int>(saved.size());
        constexpr int kNetRows = 6;
        const int first =
            std::clamp(net_focus_ - (kNetRows - 1), 0, std::max(0, total - kNetRows));
        const float row_h = 64.0f;
        const float top = panel.y + 140;
        for (int r = 0; r < kNetRows; ++r)
        {
            const int i = first + r;
            if (i >= total)
                break;
            const float y = top + static_cast<float>(r) * row_h;
            const bool focused = i == net_focus_;
            const Rect row{panel.x + 24, y + 2, panel.w - 48, row_h - 6};
            if (focused)
            {
                Rect ring = row;
                ring.x += layer_nudge(Layer::network, true);
                ring.y += layer_nudge(Layer::network, false);
                list.glow(ring, kRadius + 2, 12, kAccent.with_alpha(0.14f));
                list.bordered_rect(ring, kRadius + 2, kAccent.with_alpha(0.12f), 2, kAccent);
            }
            else
            {
                list.rounded_rect(row, kRadius + 2, kWhite.with_alpha(0.03f));
            }
            const float cy = row.cy();
            const Color tint = focused ? kAccent : kInk.with_alpha(0.7f);
            if (i < 2)
                draw_icon(list, fsx::Kind::folder, panel.x + 62, cy, 30);
            else
                draw_drive(list, false, panel.x + 62, cy, 30, tint);
            std::string title;
            std::string detail;
            if (i == 0)
            {
                title = lang::t("Nouvelle connexion FTP", "New FTP connection");
                detail = lang::t("Serveur FTP sur votre PC (port 21)", "FTP server on your PC (port 21)");
            }
            else if (i == 1)
            {
                title = lang::t("Nouvelle connexion SMB", "New SMB connection");
                detail = lang::t("Partage Windows / Samba (SMB2)", "Windows / Samba share (SMB2)");
            }
            else
            {
                const remote::Config &config = saved[static_cast<std::size_t>(i - 2)];
                title = config.name.empty() ? config.host : config.name;
                if (config.protocol == remote::Protocol::ftp)
                    detail = "ftp://" + (config.user.empty() ? std::string()
                                                              : config.user + "@") +
                             config.host;
                else
                    detail = "smb://" + config.host + "/" + config.share;
            }
            fit_text(list, focused ? fonts.semibold : fonts.regular, title, panel.x + 98,
                     cy - 2.0f, 24, kInk.with_alpha(focused ? 1.0f : 0.86f), w - 60);
            fit_text(list, fonts.regular, detail, panel.x + 98, cy + 23.0f, 18,
                     kInk.with_alpha(0.5f), w - 60);
        }
        fit_text(list, fonts.regular, lang::t("Les connexions sont enregistrées sur la PS5.", "Connections are saved on the PS5."),
                 x, panel.y + panel.h - 30, 18, kInk.with_alpha(0.4f), w);
        pop_layer(list);
    }

// ---- animation --------------------------------------------------------
    float arrow_x(Sort sort) const
    {
        const ui::FontRef &font = context_.fonts.semibold;
        switch (sort)
        {
        case Sort::name:
            return kListX + kNameX + font.measure(lang::t("NOM", "NAME"), 15, 3.0f) + 14;
        case Sort::kind:
            return kListX + kKindX + font.measure("TYPE", 15, 3.0f) + 14;
        case Sort::size:
            return kListX + kSizeX - font.measure(lang::t("TAILLE", "SIZE"), 15, 3.0f) - 16;
        case Sort::date:
            return kListX + kDateX - font.measure("DATE", 15, 3.0f) - 16;
        }
        return kListX;
    }

    void show_toast(std::string text, Color color)
    {
        toast_text_ = std::move(text);
        toast_color_ = color;
        toast_left_ = 3.6f;
    }

    float in(int index) const
    {
        return tween::stagger(age_, index, 0.05f, 0.45f);
    }

    float breath() const
    {
        return context_.settings.reduced_motion ? 0.5f : ui::breathe(clock_);
    }

    void advance(float dt)
    {
        const bool calm = context_.settings.reduced_motion;
        highlight_y_.target = static_cast<float>(focus_);
        highlight_y_.update(dt, calm ? 40.0f : 18.0f);
        reveal_focus();
        scroll_.update(dt, calm ? 40.0f : 15.0f);
        nudge_.update(dt, 9.0f);

        for (int i = 1; i < kLayers; ++i)
        {
            fx_[i].target = static_cast<int>(layer_) == i ? 1.0f : 0.0f;
            fx_[i].update(dt, calm ? 40.0f : 16.0f);
        }
        dim_.target = layer_ == Layer::none ? 0.0f : (layer_ == Layer::menu ? 0.5f : 1.0f);
        dim_.update(dt, calm ? 40.0f : 13.0f);
        menu_pos_.target = static_cast<float>(menu_item_);
        menu_pos_.update(dt, 24.0f);
        pick_pos_.target = static_cast<float>(pick_focus_);
        pick_pos_.update(dt, 22.0f);
        if (!pick_entries_.empty())
            reveal_pick();
        pick_scroll_.update(dt, 15.0f);
        confirm_pos_.target = static_cast<float>(confirm_choice_);
        confirm_pos_.update(dt, 22.0f);

        int count = 0;
        std::uint64_t bytes = 0;
        for (const fsx::Entry &entry : entries_)
        {
            if (!entry.selected)
                continue;
            ++count;
            if (!entry.dir)
                bytes += entry.size;
        }
        if (count > 0)
        {
            bar_count_ = count;
            bar_bytes_ = bytes;
        }
        bar_.target = count > 0 ? 1.0f : 0.0f;
        bar_.update(dt, calm ? 40.0f : 14.0f);

        if (toast_left_ > 0.0f)
            toast_left_ -= dt;
        toast_.target = toast_left_ > 0.0f ? 1.0f : 0.0f;
        toast_.update(dt, calm ? 40.0f : 13.0f);

        const float target_used =
            space_.ok && space_.total > 0
                ? static_cast<float>(static_cast<double>(space_.total - space_.free) /
                                     static_cast<double>(space_.total))
                : 0.0f;
        gauge_fx_.target = target_used;
        gauge_fx_.update(dt, 5.0f);
        space_timer_ -= dt;
        if (space_timer_ <= 0.0f)
            refresh_space();
        arrow_x_.target = arrow_x(sort_);
        arrow_x_.update(dt, calm ? 40.0f : 16.0f);
        prompt_.update(dt);
    }

    // ---- drawing: screen --------------------------------------------------
    void draw_top(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        char text[160];
        const float enter = in(0);
        list.push_opacity(enter);
        list.push_transform(1.0f, 0, 0, 0, -12.0f * (1.0f - enter));

        std::vector<std::string> segments;
        const int here = current_place();
        if (here >= 0 && fsx::is_inside(cwd_, places_[static_cast<std::size_t>(here)].path))
        {
            segments.push_back(places_[static_cast<std::size_t>(here)].name);
            const std::string base = places_[static_cast<std::size_t>(here)].path;
            std::string rest = cwd_.substr(std::min(base.size(), cwd_.size()));
            std::size_t at = 0;
            while (at < rest.size())
            {
                while (at < rest.size() && rest[at] == '/')
                    ++at;
                const std::size_t end = rest.find('/', at);
                if (end > at)
                    segments.push_back(rest.substr(at, end - at));
                at = end == std::string::npos ? rest.size() : end;
            }
        }
        else
        {
            segments.push_back("/");
            const std::string &path = cwd_;
            std::size_t at = 0;
            while (at < path.size())
            {
                while (at < path.size() && path[at] == '/')
                    ++at;
                const std::size_t end = path.find('/', at);
                if (end > at)
                    segments.push_back(path.substr(at, end - at));
                at = end == std::string::npos ? path.size() : end;
            }
        }
        if (segments.size() > 5)
        {
            std::vector<std::string> short_path;
            short_path.push_back(segments.front());
            short_path.push_back("…");
            for (std::size_t i = segments.size() - 3; i < segments.size(); ++i)
                short_path.push_back(segments[i]);
            segments = std::move(short_path);
        }
        float x = kMargin;
        for (std::size_t i = 0; i < segments.size(); ++i)
        {
            if (i > 0)
                draw_chevron(list, x + 20, 97, 14, kInk.with_alpha(0.35f));
            const float left = i == 0 ? x : x + 40;
            const bool last = i + 1 == segments.size();
            const float width = fit_text(list, last ? fonts.semibold : fonts.regular, segments[i],
                                         left, 108, last ? 30.0f : 28.0f,
                                         kInk.with_alpha(last ? 1.0f : 0.7f), 300.0f);
            x = left + width;
            if (x > kRight - 140.0f)
                break;
        }

        std::snprintf(text, sizeof(text), "%d %s · %s",
                      static_cast<int>(entries_.size()),
                      entries_.size() == 1 ? lang::t("élément", "item") : lang::t("éléments", "items"),
                      sort_word(static_cast<int>(sort_)));
        ui::text(list, fonts.regular, text, kMargin, 144, 20, kInk.with_alpha(0.5f));
        list.pop_transform();
        list.pop_opacity();

        draw_gauge(list);
        list.rounded_rect({kMargin, 164, kRight - kMargin, 1}, 0, kWhite.with_alpha(0.09f * enter));
    }

    void draw_gauge(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const int here = current_place();
        const std::string label = here >= 0 ? places_[static_cast<std::size_t>(here)].name : lang::t("Disque", "Disk");
        char text[96];
        char size[32];
        const float enter = in(1);
        list.push_opacity(enter);
        const std::string heading = fonts.semibold.font->fit(ui::upper(label), 15, 220.0f);
        ui::text(list, fonts.semibold, heading, kPreviewX, 98, 15, kInk.with_alpha(0.55f),
                 gfx::Align::left, 1.5f);
        if (space_.ok)
        {
            format_size(space_.free, size, sizeof(size));
            std::snprintf(text, sizeof(text), lang::t("%s libres", "%s free"), size);
            ui::text(list, fonts.mono, text, kRight, 98, kMonoSize, kInk.with_alpha(0.9f),
                     gfx::Align::right);
        }
        else
        {
            ui::text(list, fonts.mono, lang::t("Espace inconnu", "Unknown space"), kRight, 98, kMonoSize,
                     kInk.with_alpha(0.55f), gfx::Align::right);
        }
        const Rect bar{kPreviewX, 116, kPreviewW, 10};
        list.rounded_rect(bar, 5, kWhite.with_alpha(0.08f));
        const float used = tween::clamp01(gauge_fx_.value);
        if (space_.ok && used > 0.001f)
        {
            const Rect part{bar.x, bar.y, std::max(6.0f, bar.w * used * enter), bar.h};
            list.glow(part, 3, 10, kAccent.with_alpha(0.35f));
            list.rounded_rect(part, 3, kAccent.with_alpha(0.9f));
        }
        list.circle(kPreviewX + 6, 144, 5, kAccent);
        if (space_.ok)
        {
            format_size(space_.total - space_.free, size, sizeof(size));
            char total[32];
            format_size(space_.total, total, sizeof(total));
            std::snprintf(text, sizeof(text), lang::t("Utilisé %s · %d%% sur %s", "Used %s · %d%% of %s"), size,
                          static_cast<int>(tween::clamp01(gauge_fx_.value) * 100.0f + 0.5f), total);
        }
        else
        {
#ifdef __PROSPERO__
            const char *status = explorer_space_status();
            std::snprintf(text, sizeof(text), "%s", status != nullptr && status[0] != '\0'
                                                       ? status
                                                       : lang::t("Espace indisponible", "Space unavailable"));
#else
            std::snprintf(text, sizeof(text), "%s", lang::t("Espace indisponible", "Space unavailable"));
#endif
        }
        fit_text(list, fonts.regular, text, kPreviewX + 20, 151, 19, kInk.with_alpha(0.65f),
                 kPreviewW - 20.0f, gfx::Align::left);
        list.pop_opacity();
    }

    void draw_rail(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const int count = static_cast<int>(places_.size());
        const float enter = in(2);
        list.push_opacity(enter);
        list.push_transform(1.0f, 0, 0, -18.0f * (1.0f - enter), 0);
        ui::text(list, fonts.semibold, lang::t("EMPLACEMENTS", "PLACES"), kRailX + 14, kHeaderY, 15,
                 kInk.with_alpha(0.5f), gfx::Align::left, 3.0f);

        const float active = zone_ == Zone::rail && layer_ == Layer::none ? 1.0f : 0.0f;
        const int here = current_place();
        for (int i = 0; i < count && i < kRows; ++i)
        {
            const Rect r{kRailX, kListTop + static_cast<float>(i) * kRowH, kRailW, kRowH};
            const fsx::Place &place = places_[static_cast<std::size_t>(i)];
            const bool focused = zone_ == Zone::rail && layer_ == Layer::none && i == place_;
            const bool current = i == here;
            const float cy = r.cy();
            if (focused)
            {
                Rect ring = r.inset(3);
                ring.x += ui::shake(nudge_.value, clock_, 10.0f) * nudge_x_;
                ring.y += ui::shake(nudge_.value, clock_, 6.0f) * nudge_y_;
                list.glow(ring, kRadius, 12, kAccent.with_alpha(0.16f + 0.08f * breath()));
                list.bordered_rect(ring, kRadius, kAccent.with_alpha(0.16f), 2, kAccent);
            }
            else if (current)
            {
                list.rounded_rect({r.x + 3, cy - 11, 3, 22}, 1.5f,
                                  kAccent.with_alpha(active > 0.5f ? 1.0f : 0.45f));
            }
            const Color tint = current || focused ? kAccent : kInk.with_alpha(0.6f);
            if (place.drive)
                draw_drive(list, place.removable, r.x + 34, cy, 26, tint);
            else
                draw_icon(list, fsx::Kind::folder, r.x + 34, cy, 26);
            fit_text(list, current || focused ? fonts.semibold : fonts.regular, place.name,
                     r.x + 62, cy + kNameSize * 0.35f, kNameSize,
                     kInk.with_alpha(current || focused ? 1.0f : 0.72f), kRailW - 72);
        }
        list.pop_transform();
        list.pop_opacity();
        list.rounded_rect({kListX - 16, kListTop - 36, 1, kListH + 36}, 0,
                          kWhite.with_alpha(0.07f * enter));
    }

    void draw_list(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float enter = in(2);
        list.push_opacity(enter);
        const auto caption = [&](const char *label, float x, gfx::Align align, Sort sort)
        {
            const bool sorted = sort_ == sort;
            ui::text(list, fonts.semibold, label, kListX + x, kHeaderY, 15,
                     sorted ? kAccent : kInk.with_alpha(0.5f), align, 3.0f);
        };
        caption(lang::t("NOM", "NAME"), kNameX, gfx::Align::left, Sort::name);
        caption("TYPE", kKindX, gfx::Align::left, Sort::kind);
        caption(lang::t("TAILLE", "SIZE"), kSizeX, gfx::Align::right, Sort::size);
        caption("DATE", kDateX, gfx::Align::right, Sort::date);
        const bool descending = sort_ == Sort::size || sort_ == Sort::date;
        list.triangle({arrow_x_.value - 5, kHeaderY - 13, 10, 10}, kAccent, 0.0f,
                      descending ? 3.1415927f : 0.0f);
        list.rounded_rect({kListX, kListTop - 1, kListW, 1}, 0, kWhite.with_alpha(0.09f));
        list.pop_opacity();

        list.push_clip({kListX - 10, kListTop, kListW + 20, kListH});
        if (entries_.empty())
        {
            const float cx = kListX + kListW * 0.5f;
            const float appear = in(4);
            list.push_opacity(appear);
            list.ring(cx, kListTop + 236, 84, 1.5f, kWhite.with_alpha(0.08f));
            list.push_opacity(0.55f);
            draw_icon(list, fsx::Kind::folder, cx, kListTop + 236, 76);
            list.pop_opacity();
            ui::text(list, fonts.semibold, lang::t("Ce dossier est vide", "This folder is empty"), cx, kListTop + 380, 28, kInk,
                     gfx::Align::center);
            ui::text(list, fonts.regular, lang::t("Options pour créer un dossier ici.", "Press Options to create a folder here."), cx,
                     kListTop + 420, 22, kInk.with_alpha(0.55f), gfx::Align::center);
            list.pop_opacity();
        }
        else
        {
            const float scroll = scroll_.offset();
            const int focus = std::clamp(focus_, 0, static_cast<int>(entries_.size()) - 1);
            Rect ring{kListX, kListTop + highlight_y_.value * kRowH - scroll, kListW, kRowH};
            if (zone_ == Zone::list && layer_ == Layer::none)
            {
                ring.x += ui::shake(nudge_.value, clock_, 10.0f) * nudge_x_;
                ring.y += ui::shake(nudge_.value, clock_, 6.0f) * nudge_y_;
            }
            ring = ring.inset(3);
            list.shadow({ring.x, ring.y + 6, ring.w, ring.h}, kRadius, 18,
                        Color::rgb(0x000000, 0.35f));
            list.glow(ring, kRadius, 12, kAccent.with_alpha(0.14f + 0.08f * breath()));
            list.bordered_rect(ring, kRadius,
                               gfx::mix(kWhite.with_alpha(0.05f), kAccent.with_alpha(0.17f), 1.0f),
                               2, kAccent);

            for (std::size_t i = 0; i < entries_.size(); ++i)
            {
                const fsx::Entry &row = entries_[i];
                const float y = kListTop + static_cast<float>(i) * kRowH - scroll;
                if (y > kListTop + kListH || y + kRowH < kListTop)
                    continue;
                const float cy = y + kRowH * 0.5f;
                const bool focused = static_cast<int>(i) == focus;
                const float shift = row.selected ? kCheckShift : 0.0f;
                const Rect body{kListX + 3, y + 3, kListW - 6, kRowH - 6};
                if (row.selected)
                    list.rounded_rect(body, kRadius, kAccent.with_alpha(0.11f));
                if (!focused)
                    list.rounded_rect({kListX + 14, y + kRowH - 0.5f, kListW - 28, 1}, 0,
                                      kWhite.with_alpha(0.045f));
                if (row.selected)
                    draw_check(list, kListX + 24, cy, 11.0f, kAccent, kGraphite);
                draw_icon(list, row.kind, kListX + kIconX + shift, cy, 30);
                const float strength = focused ? 1.0f : 0.86f;
                fit_text(list, fonts.regular, row.name, kListX + kNameX + shift,
                         cy + kNameSize * 0.35f, kNameSize,
                         gfx::mix(kInk, kAccent, row.selected ? 0.35f : 0.0f)
                             .with_alpha(strength),
                         kNameW - shift - 12.0f);
                ui::text(list, fonts.regular, label_of(row.kind), kListX + kKindX, cy + 7, 20,
                         kInk.with_alpha(0.5f * strength));
                char value[48];
                if (row.dir)
                    std::snprintf(value, sizeof(value), "—");
                else
                    format_size(row.size, value, sizeof(value));
                ui::text(list, fonts.mono, value, kListX + kSizeX, cy + 7, kMonoSize,
                         kInk.with_alpha((row.dir ? 0.35f : 0.86f) * strength),
                         gfx::Align::right);
                format_date(row.mtime, value, sizeof(value));
                ui::text(list, fonts.mono, value, kListX + kDateX, cy + 7, kMonoSize,
                         kInk.with_alpha(0.62f * strength), gfx::Align::right);
            }
        }
        list.pop_clip();

        const float content = static_cast<float>(entries_.size()) * kRowH;
        if (content > kListH)
        {
            const Rect track{kListX + kListW + 6, kListTop + 4, 3, kListH - 8};
            const float size = std::max(40.0f, track.h * kListH / content);
            const float at = scroll_.offset() / (content - kListH);
            list.rounded_rect(track, 1.5f, kWhite.with_alpha(0.07f * enter));
            list.rounded_rect({track.x, track.y + (track.h - size) * tween::clamp01(at), 3, size},
                              1.5f, kInk.with_alpha(0.4f * enter));
        }
    }

    void draw_art(gfx::DrawList &list, const fsx::Entry &entry, const Rect &r) const
    {
        const Color tint = tint_of(entry.kind);
        list.gradient_rect(r, 14, tint.with_alpha(0.12f), tint.with_alpha(0.03f));
        draw_icon(list, entry.kind, r.cx(), r.cy(), std::min(120.0f, r.h * 0.5f));
        list.bordered_rect(r, 14, kClear, 1.5f, kWhite.with_alpha(0.12f));
    }

    void draw_preview_item(gfx::DrawList &list, const fsx::Entry &entry, float alpha) const
    {
        if (alpha <= 0.01f)
            return;
        const ui::Fonts &fonts = context_.fonts;
        const float x = kPreviewX;
        char value[96];
        list.push_opacity(alpha);
        const Rect art{x, kListTop - 36, kPreviewW, 261};
        draw_art(list, entry, art);
        ui::text(list, fonts.semibold, ui::upper(label_of(entry.kind)), x, 488, 15,
                 tint_of(entry.kind), gfx::Align::left, 3.0f);
        const float after =
            ui::paragraph(list, fonts.semibold, entry.name, x, 528, 28, kPreviewW, 36, kInk, 2);
        float y = after - 20.0f;
        const float w = kPreviewW;
        const auto fact = [&](const char *label, const std::string &text, const ui::FontRef &font)
        {
            ui::text(list, fonts.regular, label, x, y + 30, 20, kInk.with_alpha(0.5f));
            fit_text(list, font, text, x + w, y + 30, kMonoSize, kInk.with_alpha(0.92f), w - 120,
                     gfx::Align::right);
            list.rounded_rect({x, y + 45.5f, w, 1}, 0, kWhite.with_alpha(0.07f));
            y += 46.0f;
        };
        if (entry.dir)
        {
            fact("Type", lang::t("Dossier", "Folder"), fonts.mono);
        }
        else
        {
            format_size(entry.size, value, sizeof(value));
            fact(lang::t("Taille", "Size"), value, fonts.mono);
        }
        format_datetime(entry.mtime, value, sizeof(value));
        fact(lang::t("Modifié", "Modified"), value, fonts.mono);
        fact(lang::t("Dans", "In"), parent_display(entry.path), fonts.regular);
        list.pop_opacity();
    }

    std::string parent_display(const std::string &path) const
    {
        const std::string parent = fsx::parent_path(path);
        const int place = place_of(parent);
        if (place >= 0)
        {
            std::string rest = parent.substr(std::min(places_[static_cast<std::size_t>(place)].path.size(),
                                                      parent.size()));
            return rest.empty() ? places_[static_cast<std::size_t>(place)].name
                                : places_[static_cast<std::size_t>(place)].name + " / " + rest;
        }
        return parent;
    }

    void draw_preview(gfx::DrawList &list) const
    {
        const float enter = in(4);
        list.rounded_rect({kPreviewX - 16, kListTop - 36, 1, kListH + 36}, 0,
                          kWhite.with_alpha(0.07f * enter));
        list.push_opacity(enter);
        if (!entries_.empty())
        {
            const int focus = std::clamp(focus_, 0, static_cast<int>(entries_.size()) - 1);
            draw_preview_item(list, entries_[static_cast<std::size_t>(focus)], 1.0f);
        }
        else
        {
            fsx::Entry folder = cwd_info_;
            folder.kind = fsx::Kind::folder;
            folder.dir = true;
            draw_preview_item(list, folder, 1.0f);
        }
        list.pop_opacity();
    }

    void draw_selection_bar(gfx::DrawList &list) const
    {
        const float t = bar_.value;
        if (t <= 0.01f)
            return;
        const ui::Fonts &fonts = context_.fonts;
        char text[64];
        char size[32];
        const Rect bar{kListX, kBarY + 90.0f * (1.0f - t), kListW, 60};
        list.push_opacity(tween::clamp01(t * 1.5f));
        list.shadow({bar.x, bar.y + 10, bar.w, bar.h}, 16, 26, Color::rgb(0x000000, 0.5f));
        list.rounded_rect(bar, 16, Color::rgb(0x202a38));
        list.bordered_rect(bar, 16, kClear, 1.5f, kAccent.with_alpha(0.55f));
        draw_check(list, bar.x + 34, bar.cy(), 13, kAccent, kGraphite);
        if (lang::french())
            std::snprintf(text, sizeof(text), "%d sélectionné%s", bar_count_,
                          bar_count_ > 1 ? "s" : "");
        else
            std::snprintf(text, sizeof(text), "%d selected", bar_count_);
        float x = bar.x + 60;
        x += ui::text(list, fonts.semibold, text, x, bar.cy() + 9, 24, kInk);
        if (bar_bytes_ > 0)
        {
            list.rounded_rect({x + 16, bar.cy() - 11, 1, 22}, 0, kWhite.with_alpha(0.2f));
            format_size(bar_bytes_, size, sizeof(size));
            ui::text(list, fonts.mono, size, x + 34, bar.cy() + 8, 22, kInk.with_alpha(0.9f));
        }
        ui::HintLayout layout;
        layout.size = 32;
        layout.text_size = 22;
        layout.cy = bar.cy();
        layout.item_gap = 30;
        const ui::Hint hints[] = {{ui::Button::options, lang::t("Actions", "Actions")},
                                  {ui::Button::back, lang::t("Effacer", "Clear")}};
        ui::draw_hints(list, fonts, ui::GlyphStyle::dark(context_.settings.swap_confirm), hints, 2,
                       bar.x + bar.w - 24, true, layout);
        list.pop_opacity();
    }

    // ---- drawing: overlays ------------------------------------------------
    void push_layer(gfx::DrawList &list, Layer layer, const Rect &panel) const
    {
        const float t = fx_[static_cast<int>(layer)].value;
        const bool calm = context_.settings.reduced_motion;
        list.push_opacity(tween::clamp01(t * 1.5f));
        list.push_transform(calm ? 1.0f : 0.95f + 0.05f * t, panel.cx(), panel.cy(), 0,
                            calm ? 0.0f : 16.0f * (1.0f - t));
    }

    static void pop_layer(gfx::DrawList &list)
    {
        list.pop_transform();
        list.pop_opacity();
    }

    float layer_nudge(Layer layer, bool horizontal) const
    {
        if (layer_ != layer)
            return 0.0f;
        return ui::shake(nudge_.value, clock_, horizontal ? 10.0f : 6.0f) *
               (horizontal ? nudge_x_ : nudge_y_);
    }

    void draw_menu(gfx::DrawList &list, std::uint32_t glass) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const Rect panel = menu_rect();
        const float t = fx_[static_cast<int>(Layer::menu)].value;
        const bool calm = context_.settings.reduced_motion;
        const float tip_y = std::clamp(menu_cy_, panel.y + 26, panel.y + panel.h - 26);
        list.push_opacity(tween::clamp01(t * 1.6f));
        list.push_transform(calm ? 1.0f : 0.9f + 0.1f * t, panel.x - 10, tip_y, 0, 0);
        glass_panel(list, glass, panel, 16);
        list.triangle({panel.x - 16, tip_y - 11, 22, 22}, Color::rgb(0x1e232b), 0.0f, -1.5708f);
        list.rounded_rect({panel.x - 1, tip_y - 10, 3, 20}, 0, Color::rgb(0x1e232b));
        list.line(panel.x - 15, tip_y, panel.x, tip_y - 10.5f, 1.5f, kWhite.with_alpha(0.16f));
        list.line(panel.x - 15, tip_y, panel.x, tip_y + 10.5f, 1.5f, kWhite.with_alpha(0.16f));

        const bool blocked = !menu_enabled(menu_item_);
        if (blocked)
        {
            const char *why = lang::t("Un élément à la fois", "One item at a time");
            if (menu_targets_.size() == 1 && menu_item_ == kOpen)
                why = lang::t("Dossier uniquement", "Folders only");
            ui::text(list, fonts.regular, why, panel.x + 20, panel.y + kMenuPad + 28, 20, kWarn);
        }
        else
        {
            fit_text(list, fonts.regular, menu_title_, panel.x + 20, panel.y + kMenuPad + 28, 20,
                     kInk.with_alpha(0.55f), kMenuW - 40);
        }
        list.rounded_rect({panel.x + 12, panel.y + kMenuPad + kMenuHead - 6, panel.w - 24, 1}, 0,
                          kWhite.with_alpha(0.1f));

        const float top = panel.y + kMenuPad + kMenuHead;
        Rect ring{panel.x + 8, top + menu_pos_.value * kMenuItemH + 2, panel.w - 16,
                  kMenuItemH - 4};
        ring.x += layer_nudge(Layer::menu, true);
        ring.y += layer_nudge(Layer::menu, false);
        list.rounded_rect(ring, kRadius, blocked ? kWhite.with_alpha(0.1f) : kAccent);
        for (int i = 0; i < kMenuItems; ++i)
        {
            const float cy = top + (static_cast<float>(i) + 0.5f) * kMenuItemH;
            const bool focused = i == menu_item_;
            const bool enabled = menu_enabled(i);
            Color ink = i == kDelete ? kDanger : kInk;
            if (focused && enabled)
                ink = Color::rgb(0x0b1220);
            ui::text(list, focused ? fonts.semibold : fonts.regular, menu_label(i), panel.x + 24,
                     cy + 24 * 0.35f, 23, ink.with_alpha(enabled ? 1.0f : 0.32f));
        }
        list.pop_transform();
        list.pop_opacity();
    }

    void draw_picker(gfx::DrawList &list, std::uint32_t glass) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float view = kPickRowH * static_cast<float>(kPickRows);
        const Rect panel{560, 200, 800, 650};
        char text[128];
        char size[32];
        push_layer(list, Layer::picker, panel);
        glass_panel(list, glass, panel, kDialogRadius);
        ui::text(list, fonts.semibold, pick_move_ ? lang::t("DÉPLACER VERS", "MOVE TO") : lang::t("COPIER VERS", "COPY TO"), panel.x + 40,
                 panel.y + 54, 15, kAccent, gfx::Align::left, 3.0f);
        fit_text(list, fonts.semibold, pick_what_, panel.x + 40, panel.y + 94, 26, kInk, 520);
        if (pick_sources_.size() > 1)
            ui::text(list, fonts.mono, std::to_string(pick_sources_.size()) + lang::t(" éléments", " items"),
                     panel.x + panel.w - 40, panel.y + 94, kMonoSize, kInk.with_alpha(0.6f),
                     gfx::Align::right);
        fit_text(list, fonts.regular, pick_dir_, panel.x + 40, panel.y + 132, 21,
                 kInk.with_alpha(0.6f), panel.w - 80);
        const float top = panel.y + 154;
        list.rounded_rect({panel.x + 24, top - 1, panel.w - 48, 1}, 0, kWhite.with_alpha(0.1f));
        list.rounded_rect({panel.x + 24, top + view, panel.w - 48, 1}, 0, kWhite.with_alpha(0.1f));

        list.push_clip({panel.x + 16, top, panel.w - 32, view});
        if (pick_entries_.empty())
        {
            ui::text(list, fonts.regular, lang::t("Aucun sous-dossier", "No subfolders"), panel.x + panel.w * 0.5f,
                     top + view * 0.5f, 24, kInk.with_alpha(0.5f), gfx::Align::center);
        }
        else
        {
            const float scroll = pick_scroll_.offset();
            Rect ring{panel.x + 24, top + pick_pos_.value * kPickRowH - scroll + 2, panel.w - 48,
                      kPickRowH - 4};
            ring.x += layer_nudge(Layer::picker, true);
            ring.y += layer_nudge(Layer::picker, false);
            list.bordered_rect(ring, kRadius, kAccent.with_alpha(0.16f), 2, kAccent);
            for (std::size_t i = 0; i < pick_entries_.size(); ++i)
            {
                const float y = top + static_cast<float>(i) * kPickRowH - scroll;
                if (y > top + view || y + kPickRowH < top)
                    continue;
                const float cy = y + kPickRowH * 0.5f;
                const bool focused = static_cast<int>(i) == pick_focus_;
                draw_icon(list, fsx::Kind::folder, panel.x + 54, cy, 26);
                fit_text(list, focused ? fonts.semibold : fonts.regular, pick_entries_[i].name,
                         panel.x + 80, cy + 24 * 0.35f, 24, kInk, panel.w - 160);
            }
        }
        list.pop_clip();
        const float content = kPickRowH * static_cast<float>(pick_entries_.size());
        if (content > view)
        {
            const Rect track{panel.x + panel.w - 14, top + 4, 3, view - 8};
            const float size = std::max(40.0f, track.h * view / content);
            const float at = tween::clamp01(pick_scroll_.offset() / (content - view));
            list.rounded_rect(track, 1.5f, kWhite.with_alpha(0.07f));
            list.rounded_rect({track.x, track.y + (track.h - size) * at, 3, size}, 1.5f,
                              kInk.with_alpha(0.4f));
        }
        const float foot = top + view + 46.0f;
        if (!pick_problem_.empty())
        {
            fit_text(list, fonts.regular, pick_problem_, panel.x + 40, foot, 21, kWarn,
                     panel.w - 80);
        }
        else
        {
            const fsx::SpaceInfo info = fsx::space_info(pick_dir_);
            ui::text(list, fonts.regular, lang::t("Espace libre", "Free space"), panel.x + 40, foot, 21,
                     kInk.with_alpha(0.55f));
            if (info.ok)
            {
                format_size(info.free, size, sizeof(size));
                std::snprintf(text, sizeof(text), "%s", size);
            }
            else
            {
                std::snprintf(text, sizeof(text), "—");
            }
            ui::text(list, fonts.mono, text, panel.x + panel.w - 40, foot, kMonoSize,
                     kInk.with_alpha(0.9f), gfx::Align::right);
        }
        pop_layer(list);
    }

    void draw_progress(gfx::DrawList &list, std::uint32_t glass) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const Rect panel{540, 350, 840, 364};
        char text[160];
        char size[48];
        push_layer(list, Layer::progress, panel);
        glass_panel(list, glass, panel, kDialogRadius);
        const float x = panel.x + 44;
        const float w = panel.w - 88;
        const fsx::JobProgress &p = job_prog_;
        fit_text(list, fonts.semibold, p.title.empty() ? lang::t("Opération en cours", "Operation in progress") : p.title, x,
                 panel.y + 66, 30, kInk, w);
        if (p.type == fsx::JobType::remove)
        {
            ui::text(list, fonts.regular, lang::t("Suppression définitive", "Permanent deletion"), x, panel.y + 100, 22,
                     kDanger.with_alpha(0.85f));
        }
        else
        {
            fit_text(list, fonts.regular, lang::t("vers ", "to ") + p.destination, x, panel.y + 100, 22,
                     kInk.with_alpha(0.55f), w);
        }
        if (!p.current.empty())
            fit_text(list, fonts.regular, p.current, x, panel.y + 134, 21,
                     kInk.with_alpha(0.72f), w);

        float progress = 0.0f;
        if (p.bytes_total > 0)
            progress = static_cast<float>(static_cast<double>(p.bytes_done) /
                                          static_cast<double>(p.bytes_total));
        else if (p.items_total > 0)
            progress = static_cast<float>(static_cast<double>(p.items_done) /
                                          static_cast<double>(p.items_total));
        progress = tween::clamp01(progress);

        const Rect bar{x, panel.y + 168, w, 12};
        list.rounded_rect(bar, 6, kWhite.with_alpha(0.1f));
        const Rect fill{bar.x, bar.y, std::max(12.0f, bar.w * progress), bar.h};
        list.glow(fill, 6, 10, kAccent.with_alpha(0.3f));
        list.gradient_rect_h(fill, 6, Color::rgb(0x3b86e8), kAccent);
        if (!context_.settings.reduced_motion && fill.w > 60.0f)
        {
            const float sheen = fill.x + std::fmod(clock_ * 420.0f, fill.w + 120.0f) - 60.0f;
            list.push_clip(fill);
            list.gradient_rect_h({sheen, fill.y, 60, fill.h}, 0, kWhite.with_alpha(0.0f),
                                 kWhite.with_alpha(0.4f));
            list.pop_clip();
        }

        if (p.bytes_total > 0)
        {
            format_size(p.bytes_done, size, sizeof(size));
            char total[32];
            format_size(p.bytes_total, total, sizeof(total));
            std::snprintf(text, sizeof(text), "%s / %s", size, total);
        }
        else
        {
            std::snprintf(text, sizeof(text), lang::t("%llu / %llu éléments", "%llu / %llu items"),
                          static_cast<unsigned long long>(p.items_done),
                          static_cast<unsigned long long>(p.items_total));
        }
        ui::text(list, fonts.mono, text, x, panel.y + 212, kMonoSize, kInk.with_alpha(0.8f));
        std::snprintf(text, sizeof(text), "%d%%",
                      static_cast<int>(progress * 100.0f + 0.001f));
        ui::text(list, fonts.mono, text, bar.cx(), panel.y + 212, kMonoSize, kAccent,
                 gfx::Align::center);
        std::snprintf(text, sizeof(text), "%llu / %llu",
                      static_cast<unsigned long long>(p.items_done),
                      static_cast<unsigned long long>(p.items_total));
        ui::text(list, fonts.mono, text, x + w, panel.y + 212, kMonoSize, kInk.with_alpha(0.7f),
                 gfx::Align::right);

        const Rect cancel{panel.cx() - 110, panel.y + 260, 220, 56};
        list.glow(cancel, kRadius + 4, 12, kAccent.with_alpha(0.14f + 0.08f * breath()));
        list.bordered_rect(cancel, kRadius + 4, kAccent.with_alpha(0.16f), 2, kAccent);
        ui::text(list, fonts.semibold, job_cancel_sent_ ? lang::t("Annulation...", "Cancelling...") : lang::t("Annuler", "Cancel"), cancel.cx(),
                 cancel.cy() + 9, 24, kInk, gfx::Align::center);
        pop_layer(list);
    }

    void draw_confirm(gfx::DrawList &list, std::uint32_t glass) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const Rect panel{580, 390, 760, 300};
        push_layer(list, Layer::confirm, panel);
        glass_panel(list, glass, panel, kDialogRadius);
        const float cx = panel.x + 78;
        const float cy = panel.y + 100;
        list.circle(cx, cy, 34, kDanger.with_alpha(0.14f));
        list.bordered_rect({cx - 12, cy - 9, 24, 26}, 4, kClear, 2.5f, kDanger);
        list.line(cx - 17, cy - 13, cx + 17, cy - 13, 2.5f, kDanger);
        list.line(cx - 5, cy - 18, cx + 5, cy - 18, 2.5f, kDanger);
        list.line(cx - 4, cy - 2, cx - 4, cy + 10, 2.0f, kDanger);
        list.line(cx + 4, cy - 2, cx + 4, cy + 10, 2.0f, kDanger);

        const float x = panel.x + 132;
        const float w = panel.w - 132 - 44;
        ui::text(list, fonts.semibold, confirm_title_, x, panel.y + 74, 30, kInk);
        fit_text(list, fonts.regular, confirm_name_, x, panel.y + 114, 24, kInk.with_alpha(0.9f),
                 w);
        fit_text(list, fonts.regular, confirm_body_, x, panel.y + 150, 22, kInk.with_alpha(0.55f),
                 w);

        const float bw = (panel.w - 88 - 20) * 0.5f;
        const Rect left{panel.x + 44, panel.y + 196, bw, 60};
        const Rect right{left.x + bw + 20, left.y, bw, 60};
        const float at = confirm_pos_.value;
        Rect ring{left.x + (right.x - left.x) * at, left.y, bw, 60};
        ring.x += layer_nudge(Layer::confirm, true);
        const Color hot = gfx::mix(kAccent, kDanger, tween::clamp01(at));
        list.bordered_rect(left, kRadius + 4, kWhite.with_alpha(0.05f), 1.5f,
                           kWhite.with_alpha(0.16f));
        list.bordered_rect(right, kRadius + 4, kWhite.with_alpha(0.05f), 1.5f,
                           kWhite.with_alpha(0.16f));
        list.glow(ring, kRadius + 4, 14, hot.with_alpha(0.3f));
        list.rounded_rect(ring, kRadius + 4, hot);
        const Color dark = Color::rgb(0x0b1220);
        ui::text(list, fonts.semibold, lang::t("Annuler", "Cancel"), left.cx(), left.cy() + 9, 26,
                 confirm_choice_ == 0 ? dark : kInk, gfx::Align::center);
        ui::text(list, fonts.semibold, lang::t("Supprimer", "Delete"), right.cx(), right.cy() + 9, 26,
                 confirm_choice_ == 1 ? dark : kDanger, gfx::Align::center);
        pop_layer(list);
    }

    void draw_details(gfx::DrawList &list, std::uint32_t glass) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const Rect panel{400, 296, 1120, 488};
        push_layer(list, Layer::details, panel);
        glass_panel(list, glass, panel, kDialogRadius);
        const fsx::Entry &entry = details_entry_;
        draw_art(list, entry, {panel.x + 44, panel.y + 44, 480, 270});
        const float x = panel.x + 568;
        const float w = panel.w - 568 - 44;
        ui::text(list, fonts.semibold, ui::upper(label_of(entry.kind)), x, panel.y + 66, 15,
                 tint_of(entry.kind), gfx::Align::left, 3.0f);
        float y = ui::paragraph(list, fonts.semibold, entry.name, x, panel.y + 110, 30, w, 38,
                                kInk, 2);
        y -= 18.0f;
        char value[96];
        const auto fact = [&](const char *label, const std::string &text, const ui::FontRef &font)
        {
            ui::text(list, fonts.regular, label, x, y + 30, 20, kInk.with_alpha(0.5f));
            fit_text(list, font, text, x + w, y + 30, kMonoSize, kInk.with_alpha(0.92f), w - 130,
                     gfx::Align::right);
            list.rounded_rect({x, y + 45.5f, w, 1}, 0, kWhite.with_alpha(0.07f));
            y += 46.0f;
        };
        fact("Type", label_of(entry.kind), fonts.regular);
        if (entry.dir)
        {
            fact(lang::t("Contient", "Contains"), std::to_string(details_children_) + lang::t(" élément", " item") +
                                 (details_children_ == 1 ? "" : "s"),
                 fonts.mono);
        }
        else
        {
            format_size(entry.size, value, sizeof(value));
            fact(lang::t("Taille", "Size"), value, fonts.mono);
            format_bytes(entry.size, value, sizeof(value));
            fact(lang::t("Exactement", "Exact size"), value, fonts.mono);
        }
        format_datetime(entry.mtime, value, sizeof(value));
        fact(lang::t("Modifié", "Modified"), value, fonts.mono);
        fact(lang::t("Emplacement", "Location"), parent_display(entry.path), fonts.regular);
        fit_text(list, fonts.regular, entry.path, x, panel.y + panel.h - 44, 19,
                 kInk.with_alpha(0.45f), w);
        pop_layer(list);
    }

    void draw_toast(gfx::DrawList &list) const
    {
        const float t = toast_.value;
        if (t <= 0.01f)
            return;
        const ui::Fonts &fonts = context_.fonts;
        const float w = std::min(660.0f, fonts.regular.measure(toast_text_, 24)) + 76.0f;
        const Rect pill{kMargin, 986 + 60.0f * (1.0f - t), w, 48};
        list.push_opacity(tween::clamp01(t * 1.5f));
        list.shadow({pill.x, pill.y + 8, pill.w, pill.h}, 24, 24, Color::rgb(0x000000, 0.5f));
        list.rounded_rect(pill, 24, Color::rgb(0x222a36));
        list.bordered_rect(pill, 24, kClear, 1.5f, toast_color_.with_alpha(0.6f));
        list.circle(pill.x + 28, pill.cy(), 6, toast_color_);
        fit_text(list, fonts.regular, toast_text_, pill.x + 48, pill.cy() + 8.5f, 24, kInk, 660);
        list.pop_opacity();
    }

    // Sine-wave credit scroller in the free bottom-left space, entering from
    // just left of the leftmost controller hint (the X of lang::t("Ouvrir", "Open")).
    void draw_ticker(gfx::DrawList &list, float right_edge) const
    {
        constexpr std::string_view kText = "dark-explorer by darkstorm , hey idiot-squad where are you ? :)";
        const ui::FontRef &font = context_.fonts.mono;
        constexpr float kSize = 23.0f;
        constexpr float kTracking = 0.9f;
        const float left_edge = kMargin;
        const float room = right_edge - left_edge;
        if (room < 140.0f)
            return;
        float text_width = 0.0f;
        for (char c : kText)
        {
            const char one[2] = {c, '\0'};
            text_width += font.measure(one, kSize) + kTracking;
        }
        const float cycle = text_width + 150.0f;
        const float travel = std::fmod(clock_ * 78.0f, cycle);
        const Color purple = Color::rgb(0xb76cff);
        list.push_clip({left_edge, 958.0f, room, 96.0f});
        list.push_opacity(in(8));
        for (int copy = -1; copy <= 1; ++copy)
        {
            float x = right_edge - travel + static_cast<float>(copy) * cycle;
            if (x > right_edge || x + text_width < left_edge)
                continue;
            for (char c : kText)
            {
                const char one[2] = {c, '\0'};
                const float advance = font.measure(one, kSize) + kTracking;
                if (x + advance >= left_edge && x <= right_edge)
                {
                    const float phase = x * 0.022f + clock_ * 3.1f;
                    const float wave = std::sin(phase);
                    const float baseline = 1016.0f + wave * 8.0f;
                    const float tint = 0.5f + 0.5f * std::sin(x * 0.014f - clock_ * 2.2f);
                    ui::text(list, font, std::string_view(one, 1), x, baseline, kSize,
                             gfx::mix(kAccent, purple, tint).with_alpha(0.9f),
                             gfx::Align::left, kTracking);
                }
                x += advance;
            }
        }
        list.pop_opacity();
        list.pop_clip();
    }

    void draw_hints(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const ui::GlyphStyle style = ui::GlyphStyle::dark(context_.settings.swap_confirm);
        if (prompt_.is_open())
        {
            const ui::Hint hints[] = {{ui::Button::confirm, lang::t("Valider", "Confirm")},
                                       {ui::Button::square, lang::t("Effacer", "Clear")},
                                       {ui::Button::triangle, lang::t("Espace", "Space")},
                                       {ui::Button::l1, lang::t("Tout effacer", "Clear all")},
                                       {ui::Button::back, lang::t("Annuler", "Cancel")}};
            ui::draw_hints(list, fonts, style, hints, 5, kRight, true);
            return;
        }
        switch (layer_)
        {
        case Layer::none:
        {
            list.push_opacity(in(8) * (1.0f - tween::clamp01(dim_.value * 2.0f)));
            if (zone_ == Zone::rail)
            {
                const ui::Hint hints[] = {{ui::Button::confirm, lang::t("Ouvrir", "Open")},
                                          {ui::Button::options, lang::t("Réseaux", "Networks")},
                                          {ui::Button::back, lang::t("Retour", "Back")}};
                ui::draw_hints(list, fonts, style, hints, 3, kRight, true);
                draw_ticker(list, kRight - ui::measure_hints(fonts, hints, 3) - 26.0f);
            }
            else if (entries_.empty())
            {
                const ui::Hint hints[] = {{ui::Button::options, lang::t("Nouveau dossier", "New folder")},
                                          {ui::Button::back, lang::t("Parent", "Parent")},
                                          {ui::Button::dpad, lang::t("Lieux", "Places")}};
                ui::draw_hints(list, fonts, style, hints, 3, kRight, true);
                draw_ticker(list, kRight - ui::measure_hints(fonts, hints, 3) - 26.0f);
            }
            else
            {
                const bool marking = bar_.target > 0.5f;
                const ui::Hint hints[] = {
                    {ui::Button::confirm, lang::t("Ouvrir", "Open")},
                    {ui::Button::back, marking ? lang::t("Effacer", "Clear") : lang::t("Parent", "Parent")},
                    {ui::Button::square, lang::t("Sélection", "Select")},
                    {ui::Button::triangle, sort_hint(static_cast<int>(sort_))},
                    {ui::Button::options, "Menu"},
                };
                ui::draw_hints(list, fonts, style, hints, 5, kRight, true);
                draw_ticker(list, kRight - ui::measure_hints(fonts, hints, 5) - 26.0f);
            }
            list.pop_opacity();
            break;
        }
        case Layer::menu:
        case Layer::confirm:
        {
            const ui::Hint hints[] = {{ui::Button::confirm, lang::t("Choisir", "Choose")},
                                      {ui::Button::back, lang::t("Annuler", "Cancel")}};
            ui::draw_hints(list, fonts, style, hints, 2, kRight, true);
            break;
        }
        case Layer::details:
        {
            const ui::Hint hints[] = {{ui::Button::back, lang::t("Fermer", "Close")}};
            ui::draw_hints(list, fonts, style, hints, 1, kRight, true);
            break;
        }
        case Layer::picker:
        {
            const ui::Hint hints[] = {{ui::Button::confirm, lang::t("Entrer", "Enter")},
                                      {ui::Button::triangle, lang::t("Parent", "Parent")},
                                      {ui::Button::square, lang::t("Choisir ici", "Choose here")},
                                      {ui::Button::back, lang::t("Annuler", "Cancel")}};
            ui::draw_hints(list, fonts, style, hints, 4, kRight, true);
            break;
        }
        case Layer::progress:
        {
            const ui::Hint hints[] = {{ui::Button::back, lang::t("Annuler", "Cancel")}};
            ui::draw_hints(list, fonts, style, hints, 1, kRight, true);
            break;
        }
        case Layer::network:
        {
            if (net_mode_ == NetworkMode::form)
            {
                const ui::Hint hints[] = {{ui::Button::confirm, lang::t("Modifier", "Edit")},
                                           {ui::Button::square, lang::t("Enregistrer", "Save")},
                                           {ui::Button::back, lang::t("Annuler", "Cancel")}};
                ui::draw_hints(list, fonts, style, hints, 3, kRight, true);
            }
            else
            {
                const ui::Hint hints[] = {{ui::Button::confirm, lang::t("Choisir", "Choose")},
                                           {ui::Button::triangle, lang::t("Modifier", "Edit")},
                                           {ui::Button::square, lang::t("Supprimer", "Delete")},
                                           {ui::Button::back, lang::t("Fermer", "Close")}};
                ui::draw_hints(list, fonts, style, hints, 4, kRight, true);
            }
            break;
        }
        case Layer::about:
        {
            const ui::Hint hints[] = {{ui::Button::triangle, lang::t("Effet suivant", "Next effect")},
                                      {ui::Button::back, lang::t("Retour", "Back")}};
            ui::draw_hints(list, fonts, style, hints, 2, kRight, true);
            break;
        }
        case Layer::prompt:
        {
            const ui::Hint hints[] = {{ui::Button::confirm, lang::t("Valider", "Confirm")},
                                      {ui::Button::square, lang::t("Effacer", "Clear")},
                                      {ui::Button::triangle, lang::t("Espace", "Space")},
                                      {ui::Button::l1, lang::t("Tout effacer", "Clear all")},
                                      {ui::Button::back, lang::t("Annuler", "Cancel")}};
            ui::draw_hints(list, fonts, style, hints, 5, kRight, true);
            break;
        }
        }
    }

    // ---- state ------------------------------------------------------------
    app::Context &context_;
    app::ConceptInfo info_{};
    std::vector<fsx::Place> places_;
    int place_ = 0;
    std::string cwd_;
    fsx::Entry cwd_info_;
    std::vector<fsx::Entry> entries_;
    int focus_ = 0;
    Sort sort_ = Sort::name;
    Zone zone_ = Zone::list;
    std::unordered_map<std::string, std::string> memory_;
    fsx::SpaceInfo space_;
    float space_timer_ = 0.0f;

    float age_ = 0.0f;
    float clock_ = 0.0f;
    tween::Spring highlight_y_;
    Direction nav_latched_ = Direction::none;
    float nav_repeat_left_ = 0.0f;
    ui::Scroller scroll_;
    tween::Spring gauge_fx_;
    tween::Spring arrow_x_;
    ui::Pulse nudge_;
    float nudge_x_ = 0.0f;
    float nudge_y_ = 0.0f;

    Layer layer_ = Layer::none;
    float about_time_ = 0.0f;
    tween::Spring fx_[kLayers];
    tween::Spring dim_;

    std::vector<Target> menu_targets_;
    int menu_item_ = kOpen;
    float menu_cy_ = 0.0f;
    std::string menu_title_;
    tween::Spring menu_pos_;

    bool pick_move_ = false;
    std::vector<Target> pick_sources_;
    std::vector<fsx::Entry> pick_entries_;
    int pick_focus_ = 0;
    std::string pick_dir_;
    std::string pick_what_;
    std::string pick_problem_;
    tween::Spring pick_pos_;
    ui::Scroller pick_scroll_;

    std::vector<Target> confirm_targets_;
    std::string confirm_title_;
    std::string confirm_name_;
    std::string confirm_body_;
    int confirm_choice_ = 0;
    tween::Spring confirm_pos_;

    fsx::Entry details_entry_;
    std::size_t details_children_ = 0;

    ui::InputPrompt prompt_;
    PromptKind prompt_kind_ = PromptKind::rename;
    std::string prompt_target_;
    Layer prompt_return_ = Layer::none;
    NetworkMode net_mode_ = NetworkMode::list;
    int net_focus_ = 0;
    int net_form_focus_ = 0;
    int net_edit_field_ = 0;
    remote::Config net_draft_;

    fsx::Job job_;
    fsx::JobProgress job_prog_;
    bool job_cancel_sent_ = false;

    int bar_count_ = 0;
    std::uint64_t bar_bytes_ = 0;
    tween::Spring bar_;

    std::string toast_text_;
    Color toast_color_ = kAccent;
    float toast_left_ = 0.0f;
    tween::Spring toast_;

    // Scripted tour, used only by host snapshots and host tests.
    static constexpr app::TourStep kTour[] = {
        {0.6f, 0, Direction::none, "files"},
        {0.15f, action_bit(Action::confirm), Direction::none, nullptr},
        {0.45f, 0, Direction::none, "folder"},
        {0.15f, action_bit(Action::back), Direction::none, nullptr},
        {0.2f, action_bit(Action::menu), Direction::none, nullptr},
        {0.45f, 0, Direction::none, "menu"},
        {0.15f, action_bit(Action::back), Direction::none, nullptr},
        {0.15f, 0, Direction::down},
        {0.15f, action_bit(Action::west), Direction::none, nullptr},
        {0.15f, 0, Direction::down},
        {0.15f, action_bit(Action::west), Direction::none, nullptr},
        {0.4f, 0, Direction::none, "selection"},
        {0.15f, action_bit(Action::menu), Direction::none, nullptr},
        {0.4f, 0, Direction::none, "menu_multi"},
        {0.15f, action_bit(Action::back), Direction::none, nullptr},
        {0.15f, action_bit(Action::back), Direction::none, nullptr},
        {0.15f, action_bit(Action::menu), Direction::none, nullptr},
        {0.2f, 0, Direction::down},
        {0.2f, 0, Direction::down},
        {0.2f, 0, Direction::down},
        {0.15f, action_bit(Action::confirm), Direction::none, nullptr},
        {0.45f, 0, Direction::none, "prompt"},
        {0.15f, action_bit(Action::back), Direction::none, nullptr},
        {0.25f, action_bit(Action::menu), Direction::none, nullptr},
        {0.2f, 0, Direction::down},
        {0.15f, action_bit(Action::confirm), Direction::none, nullptr},
        {0.45f, 0, Direction::none, "picker"},
        {0.15f, action_bit(Action::back), Direction::none, nullptr},
        {0.25f, action_bit(Action::menu), Direction::none, nullptr},
        {0.2f, 0, Direction::down},
        {0.2f, 0, Direction::down},
        {0.2f, 0, Direction::down},
        {0.2f, 0, Direction::down},
        {0.2f, 0, Direction::down},
        {0.15f, action_bit(Action::confirm), Direction::none, nullptr},
        {0.45f, 0, Direction::none, "confirm"},
        {0.15f, action_bit(Action::back), Direction::none, nullptr},
        {0.2f, 0, Direction::down},
        {0.2f, 0, Direction::down},
        {0.2f, 0, Direction::down},
        {0.2f, 0, Direction::down},
        {0.15f, action_bit(Action::confirm), Direction::none, nullptr},
        {0.45f, 0, Direction::none, "details"},
        {0.15f, action_bit(Action::back), Direction::none, nullptr},
        {0.15f, 0, Direction::left},
        {0.45f, 0, Direction::none, "places"},
        {0.15f, 0, Direction::right},
    };
};

} // namespace

std::unique_ptr<app::Concept> make_explorer(app::Context &context)
{
    return std::make_unique<Explorer>(context);
}

} // namespace hui::concepts
