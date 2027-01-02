#include "browser_chrome.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "downloads_card_overlay.h"
#include "include/base/cef_bind.h"
#include "include/base/cef_callback.h"
#include "include/cef_image.h"
#include "include/cef_task.h"
#include "include/cef_values.h"
#include "include/views/cef_box_layout.h"
#include "include/views/cef_browser_view.h"
#include "include/views/cef_button_delegate.h"
#include "include/views/cef_label_button.h"
#include "include/views/cef_panel.h"
#include "include/views/cef_scroll_view.h"
#include "include/views/cef_textfield.h"
#include "include/views/cef_textfield_delegate.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "row_raster.h"
#include "textfield_text.h"

// allow: SIZE_OK — the CEF delegate callbacks must share one composition owner.
namespace island {
namespace {

constexpr int kReturnKeyCode = 0x0D;
constexpr int kEscapeKeyCode = 0x1B;
constexpr int kBackspaceKeyCode = 0x08;
// The site chip is inset from the address plate and rounded inside it.
constexpr int kSiteChipInsetDip = 3;
// Spacing inside the address field, one rule for every look (DESIGN.md §5): kAddressEdgeDip from
// the plate's edge to the first and the last glyph, kAddressGapDip from the location glyph to what
// follows it and from the site chip to the text. The text gap is the textfield's ring gap (2) plus
// Chromium's own textfield padding (10), which cannot be narrowed.
constexpr int kAddressEdgeDip = 8;
constexpr int kAddressGapDip = 12;
constexpr int kAddressGlyphDip = 16;
// A button cell at the end of the field: its glyph and kAddressCellPadDip on each side.
constexpr int kAddressCellPadDip = 6;
constexpr int kAddressCellDip = kAddressGlyphDip + 2 * kAddressCellPadDip;
constexpr int kSiteChipRadiusDip = 6;
constexpr int kArrowUpKeyCode = 0x26;
constexpr int kArrowDownKeyCode = 0x28;

// Flex weights run on a 0..100 budget: the first pane gets the ratio's share,
// clamped so neither pane can fully collapse while the split is attached.
int SplitFlexForRatio(double ratio) {
    const double clamped =
        std::clamp(ratio, BrowserChrome::SplitRatioMin(), BrowserChrome::SplitRatioMax());
    return std::clamp(static_cast<int>(std::lround(clamped * 100.0)), 1, 99);
}

// Advances to the byte offset just past the UTF-8 code point starting at
// |byte_index|; continuation bytes never start a new character, so truncation
// and character counts never split a sequence.
std::size_t AdvanceUtf8Character(const std::string& text, std::size_t byte_index) {
    ++byte_index;
    while (byte_index < text.size() &&
           (static_cast<unsigned char>(text[byte_index]) & 0xC0) == 0x80) {
        ++byte_index;
    }
    return byte_index;
}

// Every rail control (icon button, address pill, tab row, space chip, footer
// button) shares this height so the column reads on one rhythm: 32 DIP.
int ControlHeight(const ChromeTokens& tokens) { return tokens.control_height_dip; }

// Outline thickness of a hairline-defined surface (address pill, active tab,
// active space chip). CEF views have no border or corner-radius API, so an
// outlined control is a panel painted with the hairline color that insets its
// single child by this many DIP.
constexpr int kHairlineDip = 1;
// Native paints focus as a 2 DIP accent ring; the row inset is that ring.
constexpr int kNativeFocusRingDip = 2;
// Room around a strip icon for its keyboard focus ring (2 DIP ring plus a pixel of air).
constexpr int kStripFocusInsetDip = 4;
// Room around the expanded "+ New tab" row for its keyboard focus ring. The row is a
// CefLabelButton, whose ring is drawn just outside its bounds, so the row sits in a wrapper that
// keeps this inset on every side; the row itself keeps the tab rows' height. The ring is drawn
// about 4 DIP outside the row, so a 2 DIP inset drew only the top and bottom edges (no ring pixels
// at the left or right sides in the capture); the row uses the strip icons' 4 DIP inset.
constexpr int kNewTabFocusInsetDip = kStripFocusInsetDip;

// Gap between the address plate's edge and the textfield, on all four sides and in every look.
// Chromium draws its 2 DIP textfield ring around the field, plate-colored (see
// TextfieldFocusRingColor), and it would cover whatever it touches: the accent outline, which then
// looks thin in the middle and thick at the ends.
constexpr int kAddressFieldRingGapDip = kNativeFocusRingDip;

CefBoxLayoutSettings AddressHolderLayoutSettings() {
    CefBoxLayoutSettings holder_settings;
    holder_settings.horizontal = static_cast<int>(true);
    // The field fills the holder's full height, so its edges line up with the controls beside it.
    holder_settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    holder_settings.inside_border_insets =
        CefInsets(kAddressFieldRingGapDip, kAddressFieldRingGapDip, kAddressFieldRingGapDip,
                  kAddressFieldRingGapDip);
    return holder_settings;
}

int DividerHeight(const ChromeTokens& tokens) {
    return tokens.spacing_1_dip / tokens.spacing_1_dip;
}

DipRect ToDipRect(const CefRect& bounds) {
    return {.x = bounds.x, .y = bounds.y, .width = bounds.width, .height = bounds.height};
}

void SelectAllWhenFocused(CefRefPtr<CefTextfield> textfield) {
    CEF_REQUIRE_UI_THREAD();
    if (textfield != nullptr && textfield->HasFocus()) {
        // Reversed puts the caret at the start, so a long address shows its beginning instead of
        // being cut off at the left.
        textfield->SelectAll(true);
    }
}

// A horizontal run of controls with no inside border: the rail owns the gutter, so
// rows of controls never add their own padding.
CefBoxLayoutSettings HorizontalLayout(const ChromeTokens& tokens) {
    CefBoxLayoutSettings settings;
    settings.horizontal = static_cast<int>(true);
    settings.between_child_spacing = tokens.spacing_1_dip / 2;
    settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    return settings;
}

// The navigation row: back/forward start to the right of the traffic lights when the frameless
// window puts them over the left sidebar.
CefBoxLayoutSettings NavigationRowLayout(const ChromeTokens& tokens) {
    CefBoxLayoutSettings settings = HorizontalLayout(tokens);
    if (tokens.look != LookPreset::kNative && tokens.titlebar_band_dip > 0 &&
        tokens.sidebar_side == SidebarSide::kLeft) {
        settings.inside_border_insets = CefInsets(0, BrowserChrome::NavigationLeadDip(), 0, 0);
    }
    return settings;
}

// A hairline-outlined control: the panel paints the outline color and insets its
// children by kHairlineDip, so a child painted with the surface color reads as a
// bordered field.
CefBoxLayoutSettings OutlinedLayout(int outline_dip) {
    CefBoxLayoutSettings settings;
    settings.horizontal = static_cast<int>(true);
    settings.between_child_spacing = 0;
    settings.inside_border_insets = CefInsets(outline_dip, outline_dip, outline_dip, outline_dip);
    return settings;
}

CefBoxLayoutSettings ToolbarRowLayout(const ChromeTokens& tokens, int leading_inset) {
    CefBoxLayoutSettings settings;
    settings.horizontal = static_cast<int>(true);
    settings.between_child_spacing = tokens.spacing_2_dip;
    settings.inside_border_insets = CefInsets(0, leading_inset, 0, tokens.spacing_3_dip);
    settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    return settings;
}

// The browser_content panel holds the single CefBrowserView with the card insets of
// BrowserChrome::ContentInsets: the sidebar-colored canvas shows through the gap and the page
// reads as a raised card. No spacing between the panel and the view beyond the insets.
CefBoxLayoutSettings FloatingCanvasLayout(const BrowserChrome::CardInsets& insets) {
    CefBoxLayoutSettings settings;
    settings.horizontal = static_cast<int>(true);
    settings.between_child_spacing = 0;
    settings.inside_border_insets = CefInsets(insets.top, insets.left, insets.bottom, insets.right);
    return settings;
}

// The rail uses a dedicated layout: a top inset (RailTopInsetDip), the shared
// between-section step (RailSectionSpacingDip), and the density-owned side and bottom
// insets so the whole column sits on one gutter.
CefBoxLayoutSettings RailLayout(const ChromeTokens& tokens) {
    CefBoxLayoutSettings settings;
    settings.horizontal = static_cast<int>(false);
    settings.between_child_spacing = BrowserChrome::RailSectionSpacingDip();
    const int top = tokens.look == LookPreset::kNative && tokens.titlebar_band_dip > 0
                        ? tokens.titlebar_band_dip
                        : BrowserChrome::RailTopInsetDip(tokens);
    settings.inside_border_insets = CefInsets(
        top, tokens.sidebar_padding_dip, tokens.sidebar_padding_dip, tokens.sidebar_padding_dip);
    return settings;
}

// The icon rail starts below the traffic lights when the window is frameless.
int CollapsedRailTopInset(const ChromeTokens& tokens) {
    return tokens.titlebar_band_dip > 0 ? tokens.titlebar_band_dip
                                        : BrowserChrome::RailTopInsetDip();
}

// Collection regions (tab strip, space switcher) are empty until Phase 3 wires
// entries; zero inside borders keep an empty collection from injecting phantom
// padding into the rail rhythm. Entry separation stays on spacing_2.
CefBoxLayoutSettings CollectionLayout(const ChromeTokens& tokens) {
    const int zero_dip = tokens.spacing_1_dip - tokens.spacing_1_dip;
    CefBoxLayoutSettings settings;
    settings.horizontal = static_cast<int>(false);
    settings.between_child_spacing = tokens.spacing_2_dip;
    settings.inside_border_horizontal_spacing = zero_dip;
    settings.inside_border_vertical_spacing = zero_dip;
    return settings;
}

// The tab list packs rows 2 DIP apart so the selected row reads as one outlined
// row in a calm column (Arc's rhythm).
CefBoxLayoutSettings TabListLayout(const ChromeTokens& tokens) {
    CefBoxLayoutSettings settings = CollectionLayout(tokens);
    settings.between_child_spacing = tokens.row_gap_dip;
    return settings;
}

// The collapsed icon rail stacks centered square buttons; the rail owns the vertical
// gutter, the buttons own the horizontal one.
CefBoxLayoutSettings CollapsedColumnLayout(int spacing) {
    CefBoxLayoutSettings settings;
    settings.horizontal = static_cast<int>(false);
    settings.between_child_spacing = spacing;
    settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    return settings;
}

// A transparent-looking wrapper (rail colored by its delegate) that centers a child.
CefBoxLayoutSettings CenteredLayout() {
    CefBoxLayoutSettings settings;
    settings.horizontal = static_cast<int>(false);
    settings.main_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    return settings;
}

// Multiplies a premultiplied BGRA bitmap by |alpha| (0..1): the dimmed look of a sleeping tab.
void DimPremultipliedBgra(std::vector<std::uint8_t>& pixels, double alpha) {
    for (std::uint8_t& channel : pixels) {
        channel = static_cast<std::uint8_t>(static_cast<double>(channel) * alpha + 0.5);
    }
}

// A copy of |source| with every premultiplied BGRA pixel passed through |edit|; the original when
// the image has no bitmap representation to copy.
template <typename Edit>
CefRefPtr<CefImage> EditedImage(const CefRefPtr<CefImage>& source, Edit edit) {
    if (source == nullptr) {
        return source;
    }
    CefRefPtr<CefImage> edited = CefImage::CreateImage();
    bool copied = false;
    for (const float scale : {1.0F, 2.0F}) {
        if (!source->HasRepresentation(scale)) {
            continue;
        }
        int width = 0;
        int height = 0;
        const CefRefPtr<CefBinaryValue> data = source->GetAsBitmap(
            scale, CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, width, height);
        if (data == nullptr || data->GetSize() == 0) {
            continue;
        }
        std::vector<std::uint8_t> pixels(data->GetSize());
        data->GetData(pixels.data(), pixels.size(), 0);
        edit(pixels);
        copied = edited->AddBitmap(scale, width, height, CEF_COLOR_TYPE_BGRA_8888,
                                   CEF_ALPHA_TYPE_PREMULTIPLIED, pixels.data(), pixels.size()) ||
                 copied;
    }
    return copied ? edited : source;
}

// A reduced-alpha copy of |source| (the icon of a sleeping tab).
CefRefPtr<CefImage> DimmedImage(const CefRefPtr<CefImage>& source, double alpha) {
    return EditedImage(source, [alpha](std::vector<std::uint8_t>& pixels) {
        DimPremultipliedBgra(pixels, alpha);
    });
}

constexpr double kSleepingIconAlpha = 0.42;
// Narrower than a favicon cell, so the title keeps its room.
constexpr int kTabSoundButtonDip = 22;
constexpr int kSoundBadgeDip = 14;
constexpr int kSoundBadgeOverhangDip = 0;
constexpr double kSleepingTitleMix = 0.55;

// The title color of a sleeping row: faded toward the row fill.
ArgbColor SleepingTitleColor(ArgbColor title, ArgbColor fill) {
    return MixColor(title, fill, kSleepingTitleMix);
}

// The round dot a collapsed-rail space button shows: 16 DIP at 1x and 2x.
CefRefPtr<CefImage> MakeSpaceDotImage(ArgbColor fill, ArgbColor ring, bool active) {
    constexpr int kDotCanvasDip = 16;
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    for (const int scale : {1, 2}) {
        const SpaceDotBitmap bitmap = RenderSpaceDot(fill, ring, active, kDotCanvasDip, scale);
        image->AddBitmap(static_cast<float>(scale), bitmap.size_px, bitmap.size_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

constexpr int kIndicatorDip = 20;
constexpr int kShieldGlyphDip = 14;
constexpr int kAgentDotDip = 8;
// The "needs you" dot on the Agent entry's icon.
constexpr int kAgentBadgeDip = 6;
// The Agent entry's status dot, centered in a square cell beside its provider/task label.
constexpr int kAgentStatusDotDip = 6;
constexpr int kAgentStatusCellDip = 10;
constexpr int kAgentKeycapRadiusDip = 4;
constexpr int kAgentKeycapHeightDip = 18;

// Even-odd point-in-polygon test for the shield outline.
bool InsidePolygon(double x, double y, const std::vector<std::pair<double, double>>& polygon) {
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const auto& [xi, yi] = polygon[i];
        const auto& [xj, yj] = polygon[j];
        if (((yi > y) != (yj > y)) && (x < (xj - xi) * (y - yi) / (yj - yi) + xi)) {
            inside = !inside;
        }
    }
    return inside;
}

// A filled shield glyph in `color`, drawn in software because the icon set has none.
CefRefPtr<CefImage> MakeShieldImage(ArgbColor color) {
    const std::vector<std::pair<double, double>> outline = {{7.0, 0.8},   {12.6, 2.8}, {12.6, 7.0},
                                                            {10.8, 10.2}, {7.0, 13.2}, {3.2, 10.2},
                                                            {1.4, 7.0},   {1.4, 2.8}};
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    for (const int scale : {1, 2}) {
        RasterBitmap bitmap = NewRasterBitmap(kShieldGlyphDip, kShieldGlyphDip, scale);
        constexpr int kSamples = 4;
        for (int py = 0; py < bitmap.height_px; ++py) {
            for (int px = 0; px < bitmap.width_px; ++px) {
                int hits = 0;
                for (int sy = 0; sy < kSamples; ++sy) {
                    for (int sx = 0; sx < kSamples; ++sx) {
                        const double x = (px + (sx + 0.5) / kSamples) / scale;
                        const double y = (py + (sy + 0.5) / kSamples) / scale;
                        hits += InsidePolygon(x, y, outline) ? 1 : 0;
                    }
                }
                const double coverage = static_cast<double>(hits) / (kSamples * kSamples);
                const std::size_t at = (static_cast<std::size_t>(py) * bitmap.width_px + px) * 4;
                const auto channel = [&](std::uint32_t shift) {
                    return static_cast<std::uint8_t>(((color.argb >> shift) & 0xFFU) * coverage +
                                                     0.5);
                };
                bitmap.bgra[at] = channel(0);
                bitmap.bgra[at + 1] = channel(8);
                bitmap.bgra[at + 2] = channel(16);
                bitmap.bgra[at + 3] = static_cast<std::uint8_t>(255.0 * coverage + 0.5);
            }
        }
        image->AddBitmap(static_cast<float>(scale), bitmap.width_px, bitmap.height_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

// The agent dot: a filled circle (`kAgentDotDip` wide) in `color`.
CefRefPtr<CefImage> MakeAgentDotImage(ArgbColor color) {
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    for (const int scale : {1, 2}) {
        RasterBitmap bitmap = NewRasterBitmap(kAgentDotDip, kAgentDotDip, scale);
        FillRoundedRect(bitmap, 0, 0, kAgentDotDip, kAgentDotDip,
                        {kAgentDotDip / 2, kAgentDotDip / 2, kAgentDotDip / 2, kAgentDotDip / 2},
                        color);
        image->AddBitmap(static_cast<float>(scale), bitmap.width_px, bitmap.height_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

// Pixels of a CefImage at `scale`, premultiplied BGRA.
struct ImagePixels {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> data;
};

ImagePixels PixelsAt(const CefRefPtr<CefImage>& image, int scale) {
    ImagePixels pixels;
    if (image == nullptr) {
        return pixels;
    }
    int width = 0;
    int height = 0;
    CefRefPtr<CefBinaryValue> binary =
        image->GetAsBitmap(static_cast<float>(scale), CEF_COLOR_TYPE_BGRA_8888,
                           CEF_ALPHA_TYPE_PREMULTIPLIED, width, height);
    if (binary == nullptr || width <= 0 || height <= 0 ||
        binary->GetSize() != static_cast<std::size_t>(width) * height * 4) {
        return pixels;
    }
    pixels.width = width;
    pixels.height = height;
    pixels.data.resize(binary->GetSize());
    binary->GetData(pixels.data.data(), pixels.data.size(), 0);
    return pixels;
}

// `base` with a `kAgentBadgeDip` dot of `color` at its top-right corner (the "needs you" mark).
CefRefPtr<CefImage> BuildBadgedImage(const CefRefPtr<CefImage>& base, ArgbColor color) {
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    for (const int scale : {1, 2}) {
        const ImagePixels pixels = PixelsAt(base, scale);
        if (pixels.width <= 0) {
            continue;
        }
        RasterBitmap bitmap = NewRasterBitmap(pixels.width / scale, pixels.height / scale, scale);
        CompositePremultiplied(bitmap, pixels.data.data(), pixels.width, pixels.height, 0, 0);
        FillRoundedRect(
            bitmap, bitmap.width_px / scale - kAgentBadgeDip, 0, kAgentBadgeDip, kAgentBadgeDip,
            {kAgentBadgeDip / 2, kAgentBadgeDip / 2, kAgentBadgeDip / 2, kAgentBadgeDip / 2},
            color);
        image->AddBitmap(static_cast<float>(scale), bitmap.width_px, bitmap.height_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

// The Agent entry's status dot: a `kAgentStatusDotDip` circle centered in a square cell.
CefRefPtr<CefImage> BuildStatusDotImage(ArgbColor color) {
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    for (const int scale : {1, 2}) {
        RasterBitmap bitmap = NewRasterBitmap(kAgentStatusCellDip, kAgentStatusCellDip, scale);
        const int inset = (kAgentStatusCellDip - kAgentStatusDotDip) / 2;
        FillRoundedRect(bitmap, inset, inset, kAgentStatusDotDip, kAgentStatusDotDip,
                        {kAgentStatusDotDip / 2, kAgentStatusDotDip / 2, kAgentStatusDotDip / 2,
                         kAgentStatusDotDip / 2},
                        color);
        image->AddBitmap(static_cast<float>(scale), bitmap.width_px, bitmap.height_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

// One edge button's image: an optional rounded fill (the row's selected/hover state), an
// optional light plate under a page favicon (so dark favicons stay visible on a dark sidebar),
// and the glyph, all rendered into a w x h DIP bitmap at 1x and 2x.
struct RowImageSpec {
    int width_dip = 32;
    int height_dip = 32;
    CornerRadii radii;
    std::optional<ArgbColor> fill;
    std::optional<ArgbColor> plate;
    CefRefPtr<CefImage> glyph;
};

constexpr int kFaviconPlateDip = 22;
// The width of the image a tab row's favicon cell holds; other list rows match it so their labels
// start at the tab titles' x.
constexpr int kFaviconCanvasDip = kFaviconPlateDip + 2;
constexpr int kNativeSegmentRadiusDip = 6;
constexpr int kFaviconPlateRadiusDip = 6;
constexpr int kRowFillRadiusDip = 8;
// Arc and Graphite: the global favorites are a row of tiles that share the sidebar's width.
constexpr int kFavoriteTileHeightDip = 44;
constexpr int kFavoriteTileRadiusDip = 10;
constexpr int kPatchPollMs = 150;
// After the bounded burst the poll ticks once a second: CEF reports no scroll events, so a
// scrolled tab list is followed within a second without waking on every pointer move.
constexpr int kPatchIdlePollMs = 1000;

CefRefPtr<CefImage> BuildRowImage(const RowImageSpec& spec) {
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    for (const int scale : {1, 2}) {
        RasterBitmap bitmap = NewRasterBitmap(spec.width_dip, spec.height_dip, scale);
        if (spec.fill.has_value()) {
            FillRoundedRect(bitmap, 0, 0, spec.width_dip, spec.height_dip, spec.radii, *spec.fill);
        }
        if (spec.plate.has_value()) {
            const int size = kFaviconPlateDip;
            FillRoundedRect(bitmap, (spec.width_dip - size) / 2, (spec.height_dip - size) / 2, size,
                            size,
                            {kFaviconPlateRadiusDip, kFaviconPlateRadiusDip, kFaviconPlateRadiusDip,
                             kFaviconPlateRadiusDip},
                            *spec.plate);
        }
        const ImagePixels glyph = PixelsAt(spec.glyph, scale);
        if (glyph.width > 0) {
            CompositePremultiplied(bitmap, glyph.data.data(), glyph.width, glyph.height,
                                   (bitmap.width_px - glyph.width) / 2,
                                   (bitmap.height_px - glyph.height) / 2);
        }
        image->AddBitmap(static_cast<float>(scale), bitmap.width_px, bitmap.height_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

// |base| (a favicon canvas) with |glyph| on a disc of |disc| over its bottom right corner: the
// rail's sound mark. The canvas grows so the disc can hang over the favicon's edge.
CefRefPtr<CefImage> BadgedImage(const CefRefPtr<CefImage>& base, const CefRefPtr<CefImage>& glyph,
                                ArgbColor disc) {
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    constexpr int kSizeDip = kFaviconCanvasDip + 2 * kSoundBadgeOverhangDip;
    for (const int scale : {1, 2}) {
        const ImagePixels under = PixelsAt(base, scale);
        const ImagePixels over = PixelsAt(glyph, scale);
        if (under.width <= 0 || over.width <= 0) {
            return base;
        }
        RasterBitmap bitmap = NewRasterBitmap(kSizeDip, kSizeDip, scale);
        CompositePremultiplied(bitmap, under.data.data(), under.width, under.height,
                               (bitmap.width_px - under.width) / 2,
                               (bitmap.height_px - under.height) / 2);
        constexpr int kAt = kSizeDip - kSoundBadgeDip;
        FillRoundedRect(bitmap, kAt, kAt, kSoundBadgeDip, kSoundBadgeDip,
                        {kSoundBadgeDip / 2, kSoundBadgeDip / 2, kSoundBadgeDip / 2,
                         kSoundBadgeDip / 2},
                        disc);
        CompositePremultiplied(bitmap, over.data.data(), over.width, over.height,
                               kAt * scale + (kSoundBadgeDip * scale - over.width) / 2,
                               kAt * scale + (kSoundBadgeDip * scale - over.height) / 2);
        image->AddBitmap(static_cast<float>(scale), bitmap.width_px, bitmap.height_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

void SetAllStateImages(const CefRefPtr<CefLabelButton>& button, const CefRefPtr<CefImage>& image) {
    for (const cef_button_state_t state : {CEF_BUTTON_STATE_NORMAL, CEF_BUTTON_STATE_HOVERED,
                                           CEF_BUTTON_STATE_PRESSED, CEF_BUTTON_STATE_DISABLED}) {
        button->SetImage(state, image);
    }
}

// The favicon on its small rounded plate (page favicons only; the globe fallback stays bare), so
// dark favicons such as GitHub's stay visible on a dark sidebar.
CefRefPtr<CefImage> BuildFaviconImage(const CefRefPtr<CefImage>& glyph, bool on_plate,
                                      ArgbColor plate) {
    // The bare globe sits on the same canvas size as a plated favicon so every title lines up.
    return BuildRowImage({.width_dip = kFaviconCanvasDip,
                          .height_dip = kFaviconCanvasDip,
                          .radii = {},
                          .fill = std::nullopt,
                          .plate = on_plate ? std::optional<ArgbColor>(plate) : std::nullopt,
                          .glyph = glyph});
}

// The "+" of the expanded New tab row. The row sits kNewTabFocusInsetDip inside the list, so the
// glyph leads its canvas and the rest of the canvas pads the label out to the tab titles' x.
CefRefPtr<CefImage> BuildNewTabImage(const CefRefPtr<CefImage>& plus) {
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    for (const int scale : {1, 2}) {
        const ImagePixels glyph = PixelsAt(plus, scale);
        if (glyph.width <= 0) {
            continue;
        }
        RasterBitmap bitmap =
            NewRasterBitmap(kFaviconCanvasDip - kNewTabFocusInsetDip, glyph.height / scale, scale);
        CompositePremultiplied(bitmap, glyph.data.data(), glyph.width, glyph.height, 0, 0);
        image->AddBitmap(static_cast<float>(scale), bitmap.width_px, bitmap.height_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

// A group header's chevron, centered in the favicon column: right when folded, down when open.
CefRefPtr<CefImage> BuildChevronImage(const CefRefPtr<CefImage>& right, bool folded) {
    constexpr int kHeightDip = 16;
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    for (const int scale : {1, 2}) {
        ImagePixels glyph = PixelsAt(right, scale);
        if (glyph.width <= 0) {
            continue;
        }
        if (!folded) {
            glyph.data = RotateClockwise(glyph.data, glyph.width, glyph.height);
            std::swap(glyph.width, glyph.height);
        }
        RasterBitmap bitmap = NewRasterBitmap(kFaviconCanvasDip, kHeightDip, scale);
        CompositePremultiplied(bitmap, glyph.data.data(), glyph.width, glyph.height,
                               (bitmap.width_px - glyph.width) / 2,
                               (bitmap.height_px - glyph.height) / 2);
        image->AddBitmap(static_cast<float>(scale), bitmap.width_px, bitmap.height_px,
                         CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED, bitmap.bgra.data(),
                         bitmap.bgra.size());
    }
    return image;
}

std::string AddressErrorMessage(const std::optional<AddressError>& error) {
    if (!error.has_value()) {
        return "";
    }

    switch (*error) {
        case AddressError::kNotAbsolute:
            return "Enter an absolute http or https address.";
        case AddressError::kUnsupportedScheme:
            return "Only http and https addresses are supported.";
        case AddressError::kCredentialsNotAllowed:
            return "Addresses cannot include credentials.";
        case AddressError::kInvalidCharacter:
            return "Address contains an invalid character.";
        case AddressError::kInvalidHost:
            return "Enter an allowed address host.";
        case AddressError::kInvalidPort:
            return "Enter a valid address port.";
        case AddressError::kTooManyAddresses:
            return "Paste up to 30 addresses at a time.";
    }
    return "";
}

}  // namespace

AddressPlateStyle BrowserChrome::AddressPlateStyleFor(const ChromeTokens& tokens) {
    if (tokens.look == LookPreset::kNative) {
        return {.fill = tokens.fill,
                .outside = tokens.surface_secondary,
                .outline_dip = kNativeFocusRingDip,
                .radius_dip = NativeAddressRadiusDip()};
    }
    return {.fill = tokens.well,
            .outside = tokens.canvas,
            .outline_dip = kHairlineDip,
            .radius_dip = kRowFillRadiusDip};
}

ArgbColor BrowserChrome::AddressOutlineColor(const ChromeTokens& tokens, bool focused) {
    if (tokens.look == LookPreset::kNative) {
        // The ring is the row's inset: plate-colored while idle, the accent while focused.
        return focused ? tokens.accent : AddressPlateStyleFor(tokens).fill;
    }
    return focused ? tokens.accent : tokens.border;
}

namespace {

// The plate fill is "light" when its green channel is past mid-grey (Native light #E8E8ED,
// dark #3A3A3D).
bool IsLightFill(const ArgbColor& fill) { return ((fill.argb >> 8) & 0xFFU) >= 0x80U; }

}  // namespace

// Every look shows one focus ring on the address pill (the outer one, AddressOutlineColor). The
// textfield inside it gets its own two-DIP ring from Chromium, so while the field is focused that
// ring is painted in the plate fill and vanishes into the plate (Arc and Graphite were missed
// until 0.8.0, which showed an inner blue ring inside the outer one).
ArgbColor BrowserChrome::TextfieldFocusRingColor(const ChromeTokens& tokens, bool address_focused) {
    if (address_focused) {
        // Chromium paints the textfield's inner ring with CEF_ColorFocusableBorderFocused, after
        // clamping it to a minimum contrast against CEF_ColorWindowBackground (see
        // TextfieldFocusRingBackdrop). The plate fill makes that ring vanish into the plate.
        return AddressPlateStyleFor(tokens).fill;
    }
    // Every other keyboard focus ring (sidebar icons, rows, footer and status buttons) is the
    // neutral text_secondary ring, never the accent (DESIGN.md §8). Only the address field keeps
    // the accent ring.
    return tokens.text_secondary;
}

ArgbColor BrowserChrome::TextfieldFocusRingBackdrop(const ChromeTokens& tokens,
                                                    bool address_focused) {
    if (address_focused) {
        // The opposite extreme keeps the plate-colored ring clear of the minimum-contrast clamp.
        return {.argb = IsLightFill(AddressPlateStyleFor(tokens).fill) ? 0xFF000000U : 0xFFFFFFFFU};
    }
    return tokens.canvas;
}

ArgbColor BrowserChrome::TextfieldOutlineColor(const ChromeTokens& tokens, bool address_focused) {
    if (address_focused) {
        return AddressPlateStyleFor(tokens).fill;
    }
    return tokens.border;
}

ArgbColor BrowserChrome::NewTabRowFill(const ChromeTokens& tokens, bool hovered) {
    return TabRowFill(tokens, /*active=*/false, /*pinned=*/false, hovered,
                      /*behind_favorite=*/false)
        .value_or(tokens.canvas);
}

std::optional<CornerPatch> BrowserChrome::NewTabCornerPatch(const DipRect& bounds, bool hovered) {
    if (!hovered || bounds.width <= 0 || bounds.height <= 0) {
        return std::nullopt;
    }
    return CornerPatch{
        .x = bounds.x, .y = bounds.y, .width = bounds.width, .height = bounds.height,
        .radius = kRowFillRadiusDip};
}

BrowserChrome::SpaceSegmentClick BrowserChrome::SpaceSegmentClickFor(bool is_active_space) {
    return is_active_space ? SpaceSegmentClick::kOpenMenu : SpaceSegmentClick::kSelectSpace;
}

std::optional<CornerPatch> BrowserChrome::AddressCornerPatch(const ChromeTokens& tokens,
                                                             const DipRect& bounds,
                                                             bool sidebar_expanded) {
    if (bounds.width <= 0 || bounds.height <= 0 ||
        (tokens.look != LookPreset::kNative && !sidebar_expanded)) {
        return std::nullopt;
    }
    const AddressPlateStyle style = AddressPlateStyleFor(tokens);
    // Only Native names an `outside` colour (its toolbar around the address field); the other
    // looks leave it empty so a theme reset repaints the patches in the current canvas.
    return CornerPatch{.x = bounds.x,
                       .y = bounds.y,
                       .width = bounds.width,
                       .height = bounds.height,
                       .radius = style.radius_dip,
                       .outside = tokens.look == LookPreset::kNative ? style.outside : ArgbColor{}};
}

std::optional<CornerPatch> BrowserChrome::AddressRingCornerPatch(const ChromeTokens& tokens,
                                                                 const DipRect& plate,
                                                                 bool focused) {
    if (plate.width <= 0 || plate.height <= 0) {
        return std::nullopt;
    }
    const AddressPlateStyle style = AddressPlateStyleFor(tokens);
    return CornerPatch{.x = plate.x,
                       .y = plate.y,
                       .width = plate.width,
                       .height = plate.height,
                       .radius = style.radius_dip - style.outline_dip,
                       .outside = AddressOutlineColor(tokens, focused)};
}

std::string BrowserChrome::FontListForTokens(const ChromeTokens& tokens, int size_px,
                                             ChromeFontWeight weight) {
    std::string family = tokens.ui_font_family;
    if (family == "system") {
#if defined(__APPLE__)
        family = ".AppleSystemUIFont, Helvetica Neue";
#elif defined(_WIN32)
        family = WindowsSystemFontFamilies();
#else
        family = "sans-serif";
#endif
    } else if (family != "Geist") {
        family += ", Geist";
    }
    std::string style;
    switch (weight) {
        case ChromeFontWeight::kRegular:
            break;
        case ChromeFontWeight::kMedium:
            style = "Medium ";
            break;
        case ChromeFontWeight::kSemiBold:
            style = "Semi-Bold ";
            break;
        case ChromeFontWeight::kBold:
            style = "Bold ";
            break;
    }
    return family + ", " + style + std::to_string(size_px) + "px";
}

namespace {

struct LayoutColumns {
    DipRect rail;
    DipRect content;
    DipRect agent;
};

LayoutColumns ComputeColumns(DipRect root, const ChromeTokens& tokens, bool sidebar_expanded,
                             bool agent_panel_open, bool show_sidebar = true) {
    const int rail_width =
        show_sidebar ? std::min(sidebar_expanded ? tokens.rail_width_dip : kCollapsedRailWidthDip,
                                root.width)
                     : 0;
    const int panel_width =
        agent_panel_open
            ? std::clamp(root.width - rail_width - BrowserChrome::MinimumBrowserContentWidthDip(),
                         0, BrowserChrome::AgentPanelWidthDip())
            : 0;
    const int content_width = std::max(0, root.width - rail_width - panel_width);
    LayoutColumns columns;
    if (tokens.sidebar_side == SidebarSide::kRight) {
        // The agent panel takes the opposite edge from the sidebar.
        columns.agent = {.x = root.x, .y = root.y, .width = panel_width, .height = root.height};
        columns.content = {
            .x = root.x + panel_width, .y = root.y, .width = content_width, .height = root.height};
        columns.rail = {.x = root.x + root.width - rail_width,
                        .y = root.y,
                        .width = rail_width,
                        .height = root.height};
    } else {
        columns.rail = {.x = root.x, .y = root.y, .width = rail_width, .height = root.height};
        columns.content = {
            .x = root.x + rail_width, .y = root.y, .width = content_width, .height = root.height};
        columns.agent = {.x = columns.content.x + content_width,
                         .y = root.y,
                         .width = panel_width,
                         .height = root.height};
    }
    return columns;
}

// A card whose left edge sits under the frameless window's traffic lights must start below them.
int TopInsetFor(const ChromeTokens& tokens, int card_x, int base_inset) {
    if (tokens.titlebar_band_dip > 0 && card_x < BrowserChrome::TrafficLightClearDip()) {
        return std::max(base_inset, tokens.titlebar_band_dip);
    }
    return base_inset;
}

}  // namespace

ChromeGeometrySnapshot BrowserChrome::LayoutForBounds(DipRect root_bounds,
                                                      const ChromeTokens& tokens,
                                                      bool sidebar_expanded, bool agent_panel_open,
                                                      bool show_toolbar, bool show_sidebar,
                                                      bool full_agent) {
    LayoutColumns columns =
        ComputeColumns(root_bounds, tokens, sidebar_expanded, agent_panel_open, show_sidebar);
    if (agent_panel_open && full_agent) {
        columns.agent.x = std::min(columns.agent.x, columns.content.x);
        columns.agent.width += columns.content.width;
        return {.root_bounds = root_bounds,
                .rail_bounds = columns.rail,
                .agent_panel_bounds = columns.agent};
    }
    DipRect toolbar_bounds;
    int toolbar_leading_inset = 0;
    if (show_toolbar && tokens.look == LookPreset::kNative) {
        const int toolbar = std::min(NativeToolbarHeightDip(), columns.content.height);
        const int toolbar_x = tokens.sidebar_side == SidebarSide::kRight
                                  ? root_bounds.x
                                  : columns.rail.x + columns.rail.width;
        toolbar_bounds = {.x = toolbar_x,
                          .y = root_bounds.y,
                          .width = std::max(0, root_bounds.width - columns.rail.width),
                          .height = toolbar};
        toolbar_leading_inset = tokens.spacing_3_dip;
        if (tokens.titlebar_band_dip > 0) {
            toolbar_leading_inset = std::max(
                toolbar_leading_inset, TrafficLightClearDip() - (toolbar_bounds.x - root_bounds.x));
        }
        columns.content.y += toolbar;
        columns.content.height -= toolbar;
        if (columns.agent.width > 0) {
            columns.agent.y += toolbar;
            columns.agent.height = std::max(0, columns.agent.height - toolbar);
        }
    }
    const CardInsets insets =
        ContentInsets(root_bounds, tokens, sidebar_expanded, agent_panel_open, show_sidebar);
    // The insets shrink the content region and are clamped so the card never inverts on very
    // narrow windows.
    const int left = std::min(insets.left, columns.content.width / 2);
    const int right = std::min(insets.right, columns.content.width / 2);
    const int top = std::min(insets.top, columns.content.height / 2);
    const int bottom = std::min(insets.bottom, columns.content.height / 2);
    const DipRect browser_view_bounds = {
        .x = columns.content.x + left,
        .y = columns.content.y + top,
        .width = std::max(0, columns.content.width - left - right),
        .height = std::max(0, columns.content.height - top - bottom),
    };
    return {
        .root_bounds = root_bounds,
        .rail_bounds = columns.rail,
        .toolbar_bounds = toolbar_bounds,
        .toolbar_leading_inset_dip = toolbar_leading_inset,
        .browser_content_bounds = columns.content,
        .browser_view_bounds = browser_view_bounds,
        .agent_panel_bounds = columns.agent,
    };
}

BrowserChrome::CardInsets BrowserChrome::ContentInsets(DipRect root_bounds,
                                                       const ChromeTokens& tokens,
                                                       bool sidebar_expanded,
                                                       bool agent_panel_open, bool show_sidebar) {
    if (tokens.look == LookPreset::kNative) {
        return {};
    }
    const LayoutColumns columns =
        ComputeColumns(root_bounds, tokens, sidebar_expanded, agent_panel_open, show_sidebar);
    const int inset = tokens.card_inset_dip;
    CardInsets insets{.left = inset,
                      .top = TopInsetFor(tokens, columns.content.x - root_bounds.x, inset),
                      .right = inset,
                      .bottom = inset};
    // Flush with the sidebar: the sidebar is the card's neighbor on that side.
    if (!show_sidebar) {
        return insets;
    }
    if (tokens.sidebar_side == SidebarSide::kRight) {
        insets.right = 0;
    } else {
        insets.left = 0;
    }
    return insets;
}

BrowserChrome::CardInsets BrowserChrome::AgentPanelInsets(DipRect root_bounds,
                                                          const ChromeTokens& tokens,
                                                          bool sidebar_expanded, bool full_agent,
                                                          bool show_sidebar) {
    if (tokens.look == LookPreset::kNative) {
        return {};
    }
    LayoutColumns columns =
        ComputeColumns(root_bounds, tokens, sidebar_expanded, true, show_sidebar);
    if (full_agent) columns.agent.x = std::min(columns.agent.x, columns.content.x);
    const int inset = tokens.card_inset_dip;
    // The panel keeps an inset on the window edge only; the page card's own inset separates the
    // two.
    CardInsets insets{.left = 0,
                      .top = TopInsetFor(tokens, columns.agent.x - root_bounds.x, inset),
                      .right = 0,
                      .bottom = inset};
    if (tokens.sidebar_side == SidebarSide::kRight) {
        insets.left = inset;
    } else {
        insets.right = inset;
    }
    return insets;
}

std::vector<BrowserChrome::DragRegion> BrowserChrome::DragRegionsForBounds(
    DipRect root_bounds, const ChromeTokens& tokens, bool sidebar_expanded, bool agent_panel_open,
    bool full_agent, bool show_sidebar) {
    std::vector<DragRegion> regions;
    if (tokens.titlebar_band_dip <= 0) {
        return regions;
    }
    LayoutColumns columns =
        ComputeColumns(root_bounds, tokens, sidebar_expanded, agent_panel_open, show_sidebar);
    const bool full = agent_panel_open && full_agent;
    if (full) {
        columns.agent.x = std::min(columns.agent.x, columns.content.x);
        columns.agent.width += columns.content.width;
        columns.content.width = 0;
    }
    const int band = tokens.titlebar_band_dip;
    regions.push_back(
        {{.x = columns.rail.x, .y = 0, .width = columns.rail.width, .height = band}, true});
    // The canvas margin above each card drags too.
    const CardInsets content =
        ContentInsets(root_bounds, tokens, sidebar_expanded, agent_panel_open, show_sidebar);
    if (!full) {
        regions.push_back({{.x = columns.content.x,
                            .y = 0,
                            .width = columns.content.width,
                            .height = content.top},
                           true});
    }
    if (columns.agent.width > 0) {
        const CardInsets agent =
            AgentPanelInsets(root_bounds, tokens, sidebar_expanded, full, show_sidebar);
        regions.push_back(
            {{.x = columns.agent.x, .y = 0, .width = columns.agent.width, .height = agent.top},
             true});
    }
    // Native has no drag band of its own: without the sidebar, the strip the toolbar keeps
    // free for the traffic lights is what moves the window.
    if (!show_sidebar && tokens.look == LookPreset::kNative) {
        regions.push_back({{.x = root_bounds.x,
                            .y = 0,
                            // The full-window agent has its own button past 78 DIP.
                            .width = full ? 78 : TrafficLightClearDip(),
                            .height = NativeToolbarHeightDip()},
                           true});
    }
    if (show_sidebar && sidebar_expanded) {
        // The navigation buttons stay clickable: carve them out of the band.
        const int lead =
            tokens.sidebar_side == SidebarSide::kLeft ? BrowserChrome::NavigationLeadDip() : 0;
        const int top = RailTopInsetDip(tokens);
        regions.push_back({{.x = columns.rail.x + tokens.spacing_3_dip + lead,
                            .y = top,
                            .width = 2 * tokens.control_height_dip + 2,
                            .height = tokens.control_height_dip},
                           false});
    }
    return regions;
}

// CEF resets every view's custom background (and the text colors derived from the
// theme) whenever CefViewDelegate::OnThemeChanged fires, and CefWindow::ThemeChanged()
// fires it after the chrome has painted. A view cannot know its own intended color, so
// every delegate reports the reset to the chrome, which coalesces the reports into one
// ReapplyThemeColors() pass that repaints every view from the resolved tokens and each
// entry's current state (selected tab, open agent panel, address focus).
class BrowserChrome::PanelDelegate final : public CefPanelDelegate {
  public:
    PanelDelegate(BrowserChrome* chrome, CefSize preferred_size, CefSize minimum_size = CefSize(),
                  CefSize maximum_size = CefSize())
        : alive_(chrome->alive_),
          preferred_size_(preferred_size),
          minimum_size_(minimum_size),
          maximum_size_(maximum_size) {}

    void OnThemeChanged(CefRefPtr<CefView>) override {
        if (BrowserChrome* chrome = *alive_) {
            chrome->HandleViewThemeReset();
        }
    }

    void SetFixedWidth(int width) {
        const FixedWidthColumn column = BrowserChrome::FixedWidthColumnFor(width);
        preferred_size_.width = width;
        preferred_size_.height = std::max(preferred_size_.height, column.min_height);
        minimum_size_ = CefSize(column.width, column.min_height);
        maximum_size_ = CefSize(column.width, column.max_height);
    }

    void SetPreferredSize(CefSize size) { preferred_size_ = size; }

    CefSize GetPreferredSize(CefRefPtr<CefView>) override { return preferred_size_; }
    CefSize GetMinimumSize(CefRefPtr<CefView>) override { return minimum_size_; }
    CefSize GetMaximumSize(CefRefPtr<CefView>) override { return maximum_size_; }

  private:
    std::shared_ptr<BrowserChrome*> alive_;
    CefSize preferred_size_;
    CefSize minimum_size_;
    CefSize maximum_size_;

    IMPLEMENT_REFCOUNTING(PanelDelegate);
};

// CefView resets any custom background color when CefViewDelegate::OnThemeChanged is
// called, and CefWindow::ThemeChanged() fires that reset asynchronously after the
// chrome applies its colors. The rail and its panels therefore re-assert their chrome
// surface in OnThemeChanged so the tinted rail survives the reset instead of falling
// back to the window's primary background.
class BrowserChrome::SurfacePanelDelegate final : public CefPanelDelegate {
  public:
    SurfacePanelDelegate(BrowserChrome* chrome, BrowserChrome::SurfaceSlot slot,
                         CefSize preferred_size = CefSize(), CefSize minimum_size = CefSize(),
                         CefSize maximum_size = CefSize())
        : chrome_(chrome),
          slot_(slot),
          preferred_size_(preferred_size),
          minimum_size_(minimum_size),
          maximum_size_(maximum_size) {}

    void Detach() { chrome_ = nullptr; }

    // The rail's fixed width becomes 0 while the sidebar is hidden, so the
    // box layout stops reserving space for it.
    void SetFixedWidth(int width) {
        preferred_size_.width = width;
        minimum_size_.width = width;
        maximum_size_.width = width;
    }

    void SetPreferredSize(CefSize size) { preferred_size_ = size; }
    // For a scroll view: runs after its height or its scrollbar's width changes, outside the
    // layout that changed it.
    void SetViewportChanged(void (BrowserChrome::*handler)()) { viewport_changed_ = handler; }
    void OnLayoutChanged(CefRefPtr<CefView> view, const CefRect& bounds) override {
        CefRefPtr<CefScrollView> scroll =
            viewport_changed_ == nullptr ? nullptr : view->AsScrollView();
        if (scroll == nullptr) {
            return;
        }
        const int bar = scroll->GetVerticalScrollbarWidth();
        if (bounds.height == height_ && bar == bar_) {
            return;
        }
        height_ = bounds.height;
        bar_ = bar;
        CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(&SurfacePanelDelegate::Notify,
                                                                CefRefPtr(this))));
    }
    // Pins a row's height in the box layout; a zero width means unbounded.
    void SetMinimumSize(CefSize size) { minimum_size_ = size; }
    void SetMaximumSize(CefSize size) { maximum_size_ = size; }

    CefSize GetPreferredSize(CefRefPtr<CefView>) override { return preferred_size_; }
    CefSize GetMinimumSize(CefRefPtr<CefView>) override { return minimum_size_; }
    CefSize GetMaximumSize(CefRefPtr<CefView>) override { return maximum_size_; }

    void OnThemeChanged(CefRefPtr<CefView> view) override {
        if (chrome_ != nullptr) {
            view->SetBackgroundColor(chrome_->ResolveSurfaceColor(slot_).argb);
            chrome_->HandleViewThemeReset();
        }
    }

  private:
    void Notify() {
        if (chrome_ != nullptr && viewport_changed_ != nullptr) {
            (chrome_->*viewport_changed_)();
        }
    }

    void (BrowserChrome::*viewport_changed_)() = nullptr;
    int height_ = 0;
    int bar_ = 0;
    BrowserChrome* chrome_;
    BrowserChrome::SurfaceSlot slot_;
    CefSize preferred_size_;
    CefSize minimum_size_;
    CefSize maximum_size_;

    IMPLEMENT_REFCOUNTING(SurfacePanelDelegate);
};

class BrowserChrome::RootPanelDelegate final : public CefPanelDelegate {
  public:
    RootPanelDelegate(BrowserChrome* chrome, ChromeTokens tokens)
        : chrome_(chrome), tokens_(tokens) {}

    void Detach() { chrome_ = nullptr; }

    void SetChildren(CefRefPtr<CefPanel> rail_host, CefRefPtr<PanelDelegate> rail_host_delegate,
                     CefRefPtr<CefPanel> content_column, CefRefPtr<CefPanel> rail,
                     CefRefPtr<CefPanel> collapsed_rail, CefRefPtr<CefPanel> toolbar,
                     CefRefPtr<CefPanel> toolbar_content, CefRefPtr<CefPanel> address_row,
                     CefRefPtr<CefPanel> browser_content,
                     CefRefPtr<PanelDelegate> browser_content_delegate,
                     CefRefPtr<CefPanel> agent_panel,
                     CefRefPtr<PanelDelegate> agent_panel_delegate) {
        rail_host_ = rail_host;
        rail_host_delegate_ = rail_host_delegate;
        content_column_ = content_column;
        rail_ = rail;
        collapsed_rail_ = collapsed_rail;
        toolbar_ = toolbar;
        toolbar_content_ = toolbar_content;
        address_row_ = address_row;
        browser_content_ = browser_content;
        browser_content_delegate_ = browser_content_delegate;
        agent_panel_ = agent_panel;
        agent_panel_delegate_ = agent_panel_delegate;
    }

    void SetTokens(ChromeTokens tokens) {
        tokens_ = tokens;
        applied_geometry_.reset();
    }

    void SetSidebarExpanded(bool expanded) {
        sidebar_expanded_ = expanded;
        applied_geometry_.reset();
    }
    void SetAgentPanelOpen(bool open) {
        agent_panel_open_ = open;
        applied_geometry_.reset();
    }

    void OnLayoutChanged(CefRefPtr<CefView> view, const CefRect& new_bounds) override {
        if (applying_layout_ || rail_host_ == nullptr || rail_ == nullptr ||
            content_column_ == nullptr || browser_content_ == nullptr) {
            return;
        }

        const ChromeGeometrySnapshot geometry = BrowserChrome::LayoutForBounds(
            {.x = new_bounds.x,
             .y = new_bounds.y,
             .width = new_bounds.width,
             .height = new_bounds.height},
            tokens_, sidebar_expanded_, agent_panel_open_,
            toolbar_ != nullptr && toolbar_->IsVisible(), rail_host_->IsVisible(),
            chrome_ && chrome_->full_agent());
        const DipRect column_bounds = ToDipRect(content_column_->GetBounds());
        const auto in_root = [&column_bounds](CefRefPtr<CefPanel> child) {
            if (child == nullptr) {
                return DipRect{};
            }
            const DipRect bounds = ToDipRect(child->GetBounds());
            if (bounds.width == 0 && bounds.height == 0) {
                return DipRect{};
            }
            return OffsetByColumn(column_bounds, bounds);
        };
        const ManagedChromeBounds actual = {
            .rail = ToDipRect(rail_host_->GetBounds()),
            .toolbar = in_root(toolbar_),
            .browser_content = in_root(browser_content_),
            .agent_panel =
                agent_panel_ == nullptr ? DipRect{} : ToDipRect(agent_panel_->GetBounds()),
        };
        if (!BrowserChrome::NeedsRelayout(applied_geometry_, geometry, actual)) {
            return;
        }
        // Layout() below can synchronously re-enter this delegate. The explicit guard makes that
        // nested callback a no-op. The root's BoxLayout then owns the geometry; unlike the old
        // default FillLayout, it never stretches every chrome region over the whole window.
        applying_layout_ = true;
        applied_geometry_ = geometry;
        rail_host_delegate_->SetFixedWidth(geometry.rail_bounds.width);
        browser_content_delegate_->SetPreferredSize(
            CefSize(geometry.browser_content_bounds.width, geometry.browser_content_bounds.height));
        agent_panel_delegate_->SetFixedWidth(geometry.agent_panel_bounds.width);

        CefRefPtr<CefPanel> root = view->AsPanel();
        if (tokens_.sidebar_side == SidebarSide::kRight) {
            if (!root->GetChildViewAt(0)->IsSame(agent_panel_)) {
                root->ReorderChildView(agent_panel_, 0);
                root->ReorderChildView(content_column_, 1);
                root->ReorderChildView(rail_host_, 2);
            }
        } else {
            if (!root->GetChildViewAt(0)->IsSame(rail_host_)) {
                root->ReorderChildView(rail_host_, 0);
                root->ReorderChildView(content_column_, 1);
                root->ReorderChildView(agent_panel_, 2);
            }
        }
        root->Layout();
        if (CefRefPtr<CefBoxLayout> column_layout = content_column_->GetLayout()->AsBoxLayout()) {
            // CEF 150 applies the nested column's remaining main-axis space through its leading
            // flex slot. The page's exact preferred size below keeps the toolbar at 52 DIP and
            // gives the page the rest of the column without an ancestor FillLayout.
            column_layout->SetFlexForView(toolbar_, 1);
            column_layout->SetFlexForView(browser_content_, 0);
        }
        content_column_->Layout();
        if (rail_host_->IsVisible()) {
            rail_host_->Layout();
        } else {
            ApplyBounds(rail_host_, geometry.rail_bounds);
        }
        if (toolbar_ != nullptr && !toolbar_->IsVisible()) {
            ApplyBounds(toolbar_, {});
        }
        if (agent_panel_ != nullptr && !agent_panel_->IsVisible()) {
            ApplyBounds(agent_panel_, geometry.agent_panel_bounds);
        }

        const CefRefPtr<CefPanel>& shown_rail =
            sidebar_expanded_ || collapsed_rail_ == nullptr ? rail_ : collapsed_rail_;
        if (rail_host_->IsVisible()) shown_rail->Layout();
        browser_content_->Layout();
        if (toolbar_ != nullptr) {
            // The leading inset clears the traffic lights when the sidebar does not (right side,
            // or the collapsed rail); the row layout is replaced only when its settings change.
            const ToolbarRowKey key = {geometry.toolbar_leading_inset_dip, tokens_.spacing_2_dip,
                                       tokens_.spacing_3_dip, tokens_.look};
            if (toolbar_content_ != nullptr && key != applied_toolbar_row_) {
                applied_toolbar_row_ = key;
                CefRefPtr<CefBoxLayout> layout = toolbar_content_->SetToBoxLayout(
                    ToolbarRowLayout(tokens_, geometry.toolbar_leading_inset_dip));
                if (address_row_ != nullptr && tokens_.look == LookPreset::kNative) {
                    layout->SetFlexForView(address_row_, 1);
                }
            }
            toolbar_->Layout();
            // CEF lays out the toolbar's direct child here, but does not always immediately
            // relayout that child's new box layout after a rail-width change. In particular,
            // Native's 52 DIP collapsed rail must move Back past the traffic lights now, not on
            // a later resize.
            if (toolbar_content_ != nullptr) {
                toolbar_content_->Layout();
            }
        }
        if (agent_panel_ != nullptr) {
            agent_panel_->Layout();
        }
        applying_layout_ = false;
        if (chrome_ != nullptr) {
            chrome_->RecordRelayout();
        }
    }

  private:
    static void ApplyBounds(CefRefPtr<CefPanel> panel, const DipRect& bounds) {
        const CefRect target(bounds.x, bounds.y, bounds.width, bounds.height);
        if (panel->GetBounds() != target) {
            panel->SetBounds(target);
        }
    }

    struct ToolbarRowKey {
        int leading_inset = -1;
        int spacing_2 = 0;
        int spacing_3 = 0;
        LookPreset look = LookPreset::kArc;

        bool operator==(const ToolbarRowKey&) const = default;
    };

    BrowserChrome* chrome_;
    ChromeTokens tokens_;
    bool sidebar_expanded_ = kSidebarExpandedByDefault;
    bool agent_panel_open_ = false;
    bool applying_layout_ = false;
    std::optional<ChromeGeometrySnapshot> applied_geometry_;
    ToolbarRowKey applied_toolbar_row_;
    CefRefPtr<CefPanel> rail_host_;
    CefRefPtr<PanelDelegate> rail_host_delegate_;
    CefRefPtr<CefPanel> content_column_;
    CefRefPtr<CefPanel> rail_;
    CefRefPtr<CefPanel> collapsed_rail_;
    CefRefPtr<CefPanel> toolbar_;
    CefRefPtr<CefPanel> toolbar_content_;
    CefRefPtr<CefPanel> address_row_;
    CefRefPtr<CefPanel> browser_content_;
    CefRefPtr<PanelDelegate> browser_content_delegate_;
    CefRefPtr<CefPanel> agent_panel_;
    CefRefPtr<PanelDelegate> agent_panel_delegate_;

    IMPLEMENT_REFCOUNTING(RootPanelDelegate);
};

class BrowserChrome::ButtonDelegate final : public CefButtonDelegate {
  public:
    explicit ButtonDelegate(BrowserChrome* chrome) : chrome_(chrome) {}

    void Detach() { chrome_ = nullptr; }

    void OnButtonPressed(CefRefPtr<CefButton> button) override {
        CEF_REQUIRE_UI_THREAD();
        if (chrome_ != nullptr) {
            chrome_->HandleButtonPressed(static_cast<ChromeViewId>(button->GetID()));
        }
    }

    void OnButtonStateChanged(CefRefPtr<CefButton>) override {
        if (chrome_ != nullptr) {
            chrome_->RefreshRowHover();
        }
    }

    void OnThemeChanged(CefRefPtr<CefView>) override {
        if (chrome_ != nullptr) {
            chrome_->HandleViewThemeReset();
        }
    }

  private:
    BrowserChrome* chrome_;

    IMPLEMENT_REFCOUNTING(ButtonDelegate);
};

// Per-entry button delegate for the collection regions. Entry rows share the
// contract ChromeViewIds, so the entry index travels with the delegate instead
// of the view id.
class BrowserChrome::CollectionButtonDelegate final : public CefButtonDelegate {
  public:
    CollectionButtonDelegate(BrowserChrome* chrome, CollectionButtonAction action,
                             std::size_t index)
        : chrome_(chrome), action_(action), index_(index) {}

    void Detach() { chrome_ = nullptr; }

    void OnButtonPressed(CefRefPtr<CefButton>) override {
        CEF_REQUIRE_UI_THREAD();
        if (chrome_ != nullptr) {
            chrome_->HandleCollectionButtonPressed(action_, index_);
        }
    }

    void OnButtonStateChanged(CefRefPtr<CefButton>) override {
        if (chrome_ != nullptr) {
            chrome_->RefreshRowHover();
        }
    }

    void OnThemeChanged(CefRefPtr<CefView>) override {
        if (chrome_ != nullptr) {
            chrome_->HandleViewThemeReset();
        }
    }

  private:
    BrowserChrome* chrome_;
    CollectionButtonAction action_;
    std::size_t index_;

    IMPLEMENT_REFCOUNTING(CollectionButtonDelegate);
};

class BrowserChrome::TextfieldDelegate final : public CefTextfieldDelegate {
  public:
    TextfieldDelegate(BrowserChrome* chrome, CefSize preferred_size)
        : chrome_(chrome), preferred_size_(preferred_size) {}

    void Detach() { chrome_ = nullptr; }
    void SetPreferredSize(CefSize size) { preferred_size_ = size; }

    CefSize GetPreferredSize(CefRefPtr<CefView>) override { return preferred_size_; }

    void OnThemeChanged(CefRefPtr<CefView>) override {
        if (chrome_ != nullptr) {
            chrome_->HandleViewThemeReset();
        }
    }

    bool OnKeyEvent(CefRefPtr<CefTextfield> textfield, const CefKeyEvent& event) override {
        CEF_REQUIRE_UI_THREAD();
        return chrome_ != nullptr && chrome_->HandleAddressKeyEvent(textfield, event);
    }

    void OnAfterUserAction(CefRefPtr<CefTextfield> textfield) override {
        CEF_REQUIRE_UI_THREAD();
        if (chrome_ != nullptr) {
            chrome_->HandleAddressUserAction(textfield);
        }
    }

    void OnFocus(CefRefPtr<CefView>) override {
        CEF_REQUIRE_UI_THREAD();
        if (chrome_ != nullptr) {
            chrome_->HandleAddressFocus();
        }
    }

    void OnBlur(CefRefPtr<CefView>) override {
        CEF_REQUIRE_UI_THREAD();
        if (chrome_ != nullptr) {
            chrome_->HandleAddressBlur();
        }
    }

  private:
    BrowserChrome* chrome_;
    CefSize preferred_size_;

    IMPLEMENT_REFCOUNTING(TextfieldDelegate);
};

// Enter or leaving the field keeps the name, Escape drops it.
class BrowserChrome::RenameFieldDelegate final : public CefTextfieldDelegate {
  public:
    RenameFieldDelegate(BrowserChrome* chrome, CefSize preferred_size)
        : chrome_(chrome), preferred_size_(preferred_size) {}

    void Detach() { chrome_ = nullptr; }

    CefSize GetPreferredSize(CefRefPtr<CefView>) override { return preferred_size_; }

    bool OnKeyEvent(CefRefPtr<CefTextfield>, const CefKeyEvent& event) override {
        CEF_REQUIRE_UI_THREAD();
        constexpr int kEnter = 0x0D;
        constexpr int kEscape = 0x1B;
        if (chrome_ == nullptr || event.type != KEYEVENT_RAWKEYDOWN ||
            (event.windows_key_code != kEnter && event.windows_key_code != kEscape)) {
            return false;
        }
        chrome_->FinishTabRename(event.windows_key_code == kEnter, /*refocus_page=*/true);
        return true;
    }

    void OnAfterUserAction(CefRefPtr<CefTextfield>) override {
        CEF_REQUIRE_UI_THREAD();
        if (chrome_ != nullptr) {
            chrome_->ReportTabRenameEdit();
        }
    }

    void OnBlur(CefRefPtr<CefView>) override {
        CEF_REQUIRE_UI_THREAD();
        if (chrome_ != nullptr) {
            chrome_->FinishTabRename(true, /*refocus_page=*/false);
        }
    }

  private:
    BrowserChrome* chrome_;
    CefSize preferred_size_;

    IMPLEMENT_REFCOUNTING(RenameFieldDelegate);
};

void BrowserChrome::AddRenameField(const TabStripEntrySnapshot& entry, CefRefPtr<CefPanel> row,
                                   CefRefPtr<CefBoxLayout> layout, int height) {
    rename_delegate_ =
        new RenameFieldDelegate(this, CefSize(tokens_.spacing_6_dip * 2, height));
    rename_field_ = CefTextfield::CreateTextfield(rename_delegate_);
    rename_field_->SetAccessibleName("Tab name");
    rename_field_->SetPlaceholderText(entry.page_title.empty() ? entry.title : entry.page_title);
    rename_field_->SetFontList(FontList(13, ChromeFontWeight::kRegular));
    rename_field_->SetBackgroundColor(AddressPlateStyleFor(tokens_).fill.argb);
    row->AddChildView(rename_field_);
    layout->SetFlexForView(rename_field_, 1);
}

void BrowserChrome::ReportTabRenameEdit() {
    if (rename_field_ != nullptr && host_ != nullptr) {
        host_->OnTabRenameEdited(rename_field_->GetText().ToString());
    }
}

void BrowserChrome::FinishTabRename(bool commit, bool refocus_page) {
    CEF_REQUIRE_UI_THREAD();
    if (rename_field_ == nullptr) {
        return;
    }
    std::optional<std::string> name;
    if (commit) {
        name = rename_field_->GetText().ToString();
    }
    // Only once: removing the field blurs it. The host rebuilds the rows, so it is told after
    // this call has left the field's own event.
    rename_delegate_->Detach();
    rename_field_ = nullptr;
    rename_text_.reset();
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(
                            [](std::shared_ptr<BrowserChrome*> alive,
                               std::optional<std::string> name, bool refocus_page) {
                                BrowserChrome* chrome = *alive;
                                if (chrome != nullptr && chrome->host_ != nullptr) {
                                    chrome->host_->OnTabRenameFinished(std::move(name),
                                                                       refocus_page);
                                }
                            },
                            alive_, std::move(name), refocus_page)));
}

BrowserChrome::BrowserChrome(BrowserChromeHost& host, CefRefPtr<CefBrowserView> browser_view,
                             ChromeTokens tokens, std::filesystem::path icon_resource_root)
    : host_(&host),
      tokens_(tokens),
      icon_catalog_(std::move(icon_resource_root)),
      alive_(std::make_shared<BrowserChrome*>(this)),
      browser_view_(browser_view) {
    CEF_REQUIRE_UI_THREAD();

    const int control_height = ControlHeight(tokens_);
    applied_control_height_ = control_height;
    root_delegate_ = new RootPanelDelegate(this, tokens_);
    root_ = CefPanel::CreatePanel(root_delegate_);
    root_->SetID(static_cast<int>(ChromeViewId::kRoot));
    CefBoxLayoutSettings root_settings;
    root_settings.horizontal = static_cast<int>(true);
    root_settings.between_child_spacing = 0;
    root_settings.default_flex = 0;
    root_layout_ = root_->SetToBoxLayout(root_settings);

    // A zero height reads as "no preference" to CEF, which then asks the layout manager: the
    // rail's preferred width followed its tab list's (a scroll view grows its content to fill
    // the viewport, the rail's preferred width followed, and the window-wide result stuck).
    // One DIP of height makes the 286 DIP width authoritative.
    const CefSize rail_size(tokens_.rail_width_dip, 1);
    CefRefPtr<SurfacePanelDelegate> rail_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kRail, rail_size, rail_size, rail_size);
    surface_delegates_.push_back(rail_delegate);
    rail_delegate_ = rail_delegate;
    sidebar_ = CefPanel::CreatePanel(rail_delegate);
    sidebar_->SetID(static_cast<int>(ChromeViewId::kRail));
    rail_layout_ = sidebar_->SetToBoxLayout(RailLayout(tokens_));

    CefRefPtr<SurfacePanelDelegate> navigation_row_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kNavigationRow, CefSize(0, control_height));
    surface_delegates_.push_back(navigation_row_delegate);
    navigation_row_delegate_ = navigation_row_delegate;
    CefRefPtr<CefPanel> navigation_row = CefPanel::CreatePanel(navigation_row_delegate);
    navigation_row->SetID(static_cast<int>(ChromeViewId::kNavigationRow));
    navigation_row_ = navigation_row;
    navigation_row_layout_ = navigation_row->SetToBoxLayout(NavigationRowLayout(tokens_));

    button_delegate_ = new ButtonDelegate(this);
    back_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    back_button_->SetID(static_cast<int>(ChromeViewId::kBack));
    back_button_->SetAccessibleName("Back");
    back_button_->SetTooltipText("Back");
    back_button_->SetFocusable(true);
    back_button_->SetMinimumSize(CefSize(control_height, control_height));
    navigation_row->AddChildView(back_button_);

    forward_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    forward_button_->SetID(static_cast<int>(ChromeViewId::kForward));
    forward_button_->SetAccessibleName("Forward");
    forward_button_->SetTooltipText("Forward");
    forward_button_->SetFocusable(true);
    forward_button_->SetMinimumSize(CefSize(control_height, control_height));
    navigation_row->AddChildView(forward_button_);
    sidebar_->AddChildView(navigation_row);

    CefRefPtr<SurfacePanelDelegate> address_row_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kAddressOutline, CefSize(0, control_height));
    surface_delegates_.push_back(address_row_delegate);
    address_row_delegate_ = address_row_delegate;
    CefRefPtr<CefPanel> address_row = CefPanel::CreatePanel(address_row_delegate);
    address_row->SetID(static_cast<int>(ChromeViewId::kAddressRow));
    address_row_ = address_row;
    // The address row is the one integrated pill: it paints the hairline color (the
    // accent while the field has focus) and insets the location glyph, the field,
    // and the reload control, all painted with the surface color, so together they
    // read as a single outlined field.
    address_layout_ = address_row->SetToBoxLayout(OutlinedLayout(kHairlineDip));
    CefRefPtr<CefBoxLayout> address_layout = address_layout_;
    // Every control sits in one inner panel that takes the ring inset. Its four corners are the
    // only rounded edges the focus ring has to follow (ComputeCornerPatches); square child corners
    // at the inset would cut a notch into the ring at the globe and reload ends.
    address_inner_ = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
    CefBoxLayoutSettings inner_settings;
    inner_settings.horizontal = static_cast<int>(true);
    inner_settings.between_child_spacing = 0;
    inner_settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
    inner_settings.inside_border_insets =
        CefInsets(0, kAddressEdgeDip, 0, kAddressEdgeDip - kAddressCellPadDip);
    CefRefPtr<CefBoxLayout> inner_layout = address_inner_->SetToBoxLayout(inner_settings);

    address_location_icon_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    address_location_icon_->SetID(static_cast<int>(ChromeViewId::kAddressLocationIcon));
    address_location_icon_->SetAccessibleName("Location");
    address_location_icon_->SetTooltipText("Location");
    address_location_icon_->SetFocusable(false);
    address_location_icon_->SetInsets(CefInsets());
    address_location_icon_->SetMinimumSize(
        CefSize(kAddressGlyphDip, control_height - kHairlineDip * 2));
    address_inner_->AddChildView(address_location_icon_);

    // Native address indicators (spec §3): the shield sits at the left edge, the agent dot at the
    // right. Both stay hidden until SetAddressIndicators has something to show.
    address_shield_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    address_shield_button_->SetID(static_cast<int>(ChromeViewId::kAddressShield));
    address_shield_button_->SetAccessibleName("Trackers blocked");
    address_shield_button_->SetTooltipText("Trackers blocked");
    address_shield_button_->SetFocusable(true);
    address_shield_button_->SetMinimumSize(CefSize(kIndicatorDip, kIndicatorDip));
    address_shield_button_->SetVisible(false);
    address_inner_->AddChildView(address_shield_button_);

    // Site search: the chip sits before the field, the hint after it. Both stay hidden until
    // SetSiteSearch names a site.
    site_chip_holder_ = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
    {
        CefBoxLayoutSettings chip_settings;
        chip_settings.horizontal = static_cast<int>(true);
        chip_settings.inside_border_insets = {kSiteChipInsetDip, kAddressGapDip, kSiteChipInsetDip,
                                              0};
        chip_settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_STRETCH;
        site_chip_holder_->SetToBoxLayout(chip_settings);
        site_chip_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
        site_chip_->SetID(static_cast<int>(ChromeViewId::kAddressSiteChip));
        site_chip_->SetFocusable(false);
        site_chip_holder_->AddChildView(site_chip_);
    }
    site_chip_holder_->SetVisible(false);
    address_inner_->AddChildView(site_chip_holder_);

    textfield_delegate_ = new TextfieldDelegate(
        this, CefSize(tokens_.spacing_6_dip * 4,
                      control_height - kHairlineDip * 2 - 2 * kAddressFieldRingGapDip));
    address_field_ = CefTextfield::CreateTextfield(textfield_delegate_);
    address_field_->SetID(static_cast<int>(ChromeViewId::kAddress));
    address_field_->SetAccessibleName("Address");
    address_field_->SetPlaceholderText(std::string(kAddressPlaceholderText));
    address_field_->SetFocusable(true);
    // The native textfield paints its own rounded corners; the surface-colored holder
    // behind it fills those corners so the field reads as one flat, square-edged cell
    // of the pill instead of showing the hairline through four small notches.
    address_field_holder_ = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
    {
        CefRefPtr<CefBoxLayout> holder_layout =
            address_field_holder_->SetToBoxLayout(AddressHolderLayoutSettings());
        address_field_holder_->AddChildView(address_field_);
        holder_layout->SetFlexForView(address_field_, 1);
        // CEF 150's CefTextfield has no horizontal-alignment API. Native therefore projects the
        // resting address through a centered label and swaps the real field back in for editing.
        address_idle_label_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
        address_idle_label_->SetID(static_cast<int>(ChromeViewId::kAddressIdleLabel));
        address_idle_label_->SetAccessibleName("Address");
        address_idle_label_->SetTooltipText("Edit address");
        address_idle_label_->SetFocusable(true);
        address_idle_label_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
        address_idle_label_->SetVisible(false);
        address_field_holder_->AddChildView(address_idle_label_);
        holder_layout->SetFlexForView(address_idle_label_, 1);
    }
    address_inner_->AddChildView(address_field_holder_);
    inner_layout->SetFlexForView(address_field_holder_, 1);

    site_hint_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    site_hint_->SetID(static_cast<int>(ChromeViewId::kAddressSiteHint));
    site_hint_->SetFocusable(false);
    site_hint_->SetVisible(false);
    // The hint ends where the last button's glyph would.
    site_hint_->SetInsets(CefInsets(0, 0, 0, kAddressCellPadDip));
    address_inner_->AddChildView(site_hint_);

    reload_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    reload_button_->SetID(static_cast<int>(ChromeViewId::kReload));
    reload_button_->SetAccessibleName("Reload");
    reload_button_->SetTooltipText("Reload");
    reload_button_->SetFocusable(true);
    reload_button_->SetInsets(CefInsets());
    reload_button_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
    reload_button_->SetMinimumSize(CefSize(kAddressCellDip, control_height - kHairlineDip * 2));
    address_inner_->AddChildView(reload_button_);

    // Reader view toggle: a quiet "Aa" cell at the end of the pill (no icon asset is needed, and
    // the glyph is what every reader mode uses). It is disabled on pages that are not web pages.
    reader_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "Aa");
    reader_button_->SetID(static_cast<int>(ChromeViewId::kReaderButton));
    reader_button_->SetAccessibleName("Reader view");
    reader_button_->SetTooltipText("Reader view");
    reader_button_->SetFocusable(true);
    reader_button_->SetEnabled(false);
    reader_button_->SetInsets(CefInsets());
    reader_button_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
    reader_button_->SetMinimumSize(CefSize(kAddressCellDip, control_height - kHairlineDip * 2));
    address_inner_->AddChildView(reader_button_);

    address_agent_dot_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    address_agent_dot_->SetID(static_cast<int>(ChromeViewId::kAddressAgentDot));
    address_agent_dot_->SetAccessibleName("Agent");
    address_agent_dot_->SetTooltipText("Agent");
    address_agent_dot_->SetFocusable(true);
    address_agent_dot_->SetMinimumSize(CefSize(kIndicatorDip, kIndicatorDip));
    address_agent_dot_->SetVisible(false);
    address_inner_->AddChildView(address_agent_dot_);
    address_row->AddChildView(address_inner_);
    address_layout->SetFlexForView(address_inner_, 1);
    sidebar_->AddChildView(address_row);

    validation_message_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    validation_message_->SetID(static_cast<int>(ChromeViewId::kValidationMessage));
    validation_message_->SetFocusable(false);
    validation_message_->SetEnabled(false);
    validation_message_->SetVisible(false);
    sidebar_->AddChildView(validation_message_);

    // The tab list scrolls inside the rail so a long list never pushes the
    // space bar and footer out of the window. The scroll view is a layout
    // wrapper only: kTabStrip stays the rail's contract child.
    tab_strip_delegate_ = new SurfacePanelDelegate(this, SurfaceSlot::kRail);
    surface_delegates_.push_back(tab_strip_delegate_);
    tab_strip_ = CefPanel::CreatePanel(tab_strip_delegate_);
    tab_strip_->SetID(static_cast<int>(ChromeViewId::kTabStrip));
    tab_strip_->SetToBoxLayout(TabListLayout(tokens_));
    CefRefPtr<SurfacePanelDelegate> tab_list_scroll_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kRail, CefSize(0, 0), CefSize(0, 0));
    surface_delegates_.push_back(tab_list_scroll_delegate);
    tab_list_scroll_delegate->SetViewportChanged(&BrowserChrome::OnTabListViewportChanged);
    CefRefPtr<CefScrollView> tab_list_scroll =
        CefScrollView::CreateScrollView(tab_list_scroll_delegate);
    tab_list_scroll->SetContentView(tab_strip_);
    tab_list_scroll_ = tab_list_scroll;
    sidebar_->AddChildView(tab_list_scroll);
    rail_layout_->SetFlexForView(tab_list_scroll, 1);
    UpdateTabStripPreferredSize();

    // The spacer keeps its contract slot but is inert: the scrolling tab list
    // takes the flex, so the bottom group (divider, space bar, footer) always
    // sits at the bottom of the rail.
    CefRefPtr<SurfacePanelDelegate> spacer_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kRail);
    surface_delegates_.push_back(spacer_delegate);
    CefRefPtr<CefPanel> spacer = CefPanel::CreatePanel(spacer_delegate);
    spacer->SetID(static_cast<int>(ChromeViewId::kSpacer));
    spacer_ = spacer;
    sidebar_->AddChildView(spacer);

    CefRefPtr<CefPanel> divider = CefPanel::CreatePanel(
        new PanelDelegate(this, CefSize(tokens_.rail_width_dip, DividerHeight(tokens_))));
    divider->SetID(static_cast<int>(ChromeViewId::kDivider));
    divider_ = divider;
    sidebar_->AddChildView(divider);

    // The space bar: Arc's row of space icons.
    CefRefPtr<SurfacePanelDelegate> space_switcher_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kRail);
    surface_delegates_.push_back(space_switcher_delegate);
    space_switcher_ = CefPanel::CreatePanel(space_switcher_delegate);
    space_switcher_->SetID(static_cast<int>(ChromeViewId::kSpaceSwitcher));
    {
        CefBoxLayoutSettings settings = CollectionLayout(tokens_);
        settings.horizontal = static_cast<int>(true);
        settings.between_child_spacing = tokens_.spacing_1_dip;
        space_switcher_->SetToBoxLayout(settings);
    }

    // The row that holds the space bar. Arc and Graphite put it at the very bottom of the rail:
    // the space icons centered, New Space at the right (ArrangeClassicSwitcherRow). Native moves
    // it into the footer with the three footer buttons (ApplyLookStructure).
    CefRefPtr<SurfacePanelDelegate> switcher_row_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kRail);
    surface_delegates_.push_back(switcher_row_delegate);
    switcher_row_ = CefPanel::CreatePanel(switcher_row_delegate);
    switcher_row_->SetID(static_cast<int>(ChromeViewId::kRailSwitcherRow));
    CefBoxLayoutSettings switcher_row_settings;
    switcher_row_settings.horizontal = static_cast<int>(true);
    switcher_row_settings.between_child_spacing = tokens_.spacing_1_dip;
    switcher_row_->SetToBoxLayout(switcher_row_settings);
    // Balances New Space, so the space icons are centered on the rail.
    switcher_balance_delegate_ = new SurfacePanelDelegate(
        this, SurfaceSlot::kRail, CefSize(RowHeight(), RowHeight()));
    surface_delegates_.push_back(switcher_balance_delegate_);
    switcher_balance_ = CefPanel::CreatePanel(switcher_balance_delegate_);

    // Footer: the agent toggle on the left, New Space on the right.
    CefRefPtr<SurfacePanelDelegate> footer_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kRail);
    surface_delegates_.push_back(footer_delegate);
    rail_footer_delegate_ = footer_delegate;
    rail_footer_ = CefPanel::CreatePanel(footer_delegate);
    rail_footer_->SetID(static_cast<int>(ChromeViewId::kRailFooter));
    CefBoxLayoutSettings footer_settings;
    footer_settings.horizontal = static_cast<int>(true);
    footer_settings.between_child_spacing = tokens_.spacing_1_dip / 2;
    footer_settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    CefRefPtr<CefBoxLayout> footer_layout = rail_footer_->SetToBoxLayout(footer_settings);
    agent_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "Agent");
    agent_button_->SetID(static_cast<int>(ChromeViewId::kRailAgentButton));
    agent_button_->SetAccessibleName("Agent panel");
    agent_button_->SetTooltipText("Ask the agent (Ctrl/Cmd+J)");
    agent_button_->SetFocusable(true);
    agent_button_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
    agent_button_->SetMinimumSize(CefSize(0, RowHeight()));
    rail_footer_->AddChildView(agent_button_);
    footer_layout->SetFlexForView(agent_button_, 1);
    // Native's Agent row (parented by ApplyLookStructure): the Agent button, the provider/progress
    // label with its status dot, and the shortcut keycap. All three open the panel.
    CefRefPtr<SurfacePanelDelegate> agent_row_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kRail);
    surface_delegates_.push_back(agent_row_delegate);
    agent_row_ = CefPanel::CreatePanel(agent_row_delegate);
    agent_row_->SetID(static_cast<int>(ChromeViewId::kRailAgentRow));
    agent_meta_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    agent_meta_->SetID(static_cast<int>(ChromeViewId::kRailAgentMeta));
    agent_meta_->SetTooltipText("Ask the agent (Ctrl/Cmd+J)");
    agent_meta_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
    agent_meta_->SetMinimumSize(CefSize(0, RowHeight()));
    // The status dot is an image-only label button (CEF has no image view). It has no view ID, so
    // it does nothing when pressed; the name and the Agent button open the panel.
    agent_dot_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    agent_dot_->SetFocusable(false);
    agent_dot_->SetInkDropEnabled(false);
    agent_spacer_ = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
    agent_keycap_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    agent_keycap_->SetID(static_cast<int>(ChromeViewId::kRailAgentKeycap));
    agent_keycap_->SetAccessibleName("Agent shortcut");
    agent_keycap_->SetTooltipText("Ask the agent (Ctrl/Cmd+J)");
    agent_row_->AddChildView(agent_meta_);
    agent_row_->AddChildView(agent_dot_);
    agent_row_->AddChildView(agent_spacer_);
    agent_row_->AddChildView(agent_keycap_);
    downloads_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    downloads_button_->SetID(static_cast<int>(ChromeViewId::kDownloadsButton));
    downloads_button_->SetAccessibleName("Downloads");
    downloads_button_->SetTooltipText("Downloads");
    downloads_button_->SetFocusable(true);
    downloads_button_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
    downloads_button_->SetMinimumSize(CefSize(RowHeight(), RowHeight()));
    downloads_button_->SetVisible(false);
    rail_footer_->AddChildView(downloads_button_);
    tabs_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    tabs_button_->SetID(static_cast<int>(ChromeViewId::kRailTabsButton));
    tabs_button_->SetAccessibleName("All tabs");
    tabs_button_->SetTooltipText("All tabs");
    tabs_button_->SetFocusable(true);
    tabs_button_->SetMinimumSize(CefSize(RowHeight(), RowHeight()));
    rail_footer_->AddChildView(tabs_button_);
    settings_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    settings_button_->SetID(static_cast<int>(ChromeViewId::kRailSettingsButton));
    settings_button_->SetAccessibleName("Settings");
    settings_button_->SetTooltipText("Settings");
    settings_button_->SetFocusable(true);
    settings_button_->SetMinimumSize(CefSize(RowHeight(), RowHeight()));
    rail_footer_->AddChildView(settings_button_);
    new_space_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    new_space_button_->SetID(static_cast<int>(ChromeViewId::kRailNewSpaceButton));
    new_space_button_->SetAccessibleName("New Space");
    new_space_button_->SetTooltipText("New Space");
    new_space_button_->SetFocusable(true);
    new_space_button_->SetMinimumSize(CefSize(RowHeight(), RowHeight()));
    // Bookmarks 0.9: the failure status row sits directly above the fixed footer, hidden until a
    // bookmark change fails. It stays outside the scrolling collection.
    bookmark_status_row_ = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
    bookmark_status_row_->SetID(static_cast<int>(ChromeViewId::kBookmarkStatusRow));
    CefBoxLayoutSettings status_settings;
    status_settings.horizontal = static_cast<int>(true);
    status_settings.between_child_spacing = tokens_.spacing_1_dip;
    status_settings.inside_border_insets = CefInsets(tokens_.spacing_1_dip, tokens_.spacing_2_dip,
                                                     tokens_.spacing_1_dip, tokens_.spacing_2_dip);
    CefRefPtr<CefBoxLayout> status_layout = bookmark_status_row_->SetToBoxLayout(status_settings);
    const auto status_delegate = [this](CollectionButtonAction action) {
        CefRefPtr<CollectionButtonDelegate> delegate =
            new CollectionButtonDelegate(this, action, 0);
        status_button_delegates_.push_back(delegate);
        return delegate;
    };
    bookmark_status_text_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    bookmark_status_text_->SetID(static_cast<int>(ChromeViewId::kBookmarkStatusText));
    bookmark_status_text_->SetAccessibleName("Bookmark status");
    bookmark_status_text_->SetFocusable(false);
    bookmark_status_text_->SetInkDropEnabled(false);
    bookmark_status_text_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
    bookmark_status_text_->SetFontList(FontList(12, ChromeFontWeight::kRegular));
    bookmark_status_row_->AddChildView(bookmark_status_text_);
    status_layout->SetFlexForView(bookmark_status_text_, 1);
    bookmark_status_retry_ = CefLabelButton::CreateLabelButton(
        status_delegate(CollectionButtonAction::kRetryBookmarkStatus), "Retry");
    bookmark_status_retry_->SetID(static_cast<int>(ChromeViewId::kBookmarkStatusRetry));
    bookmark_status_retry_->SetAccessibleName("Retry bookmark change");
    bookmark_status_retry_->SetFocusable(true);
    bookmark_status_retry_->SetInkDropEnabled(false);
    bookmark_status_retry_->SetFontList(FontList(12, ChromeFontWeight::kMedium));
    bookmark_status_row_->AddChildView(bookmark_status_retry_);
    bookmark_status_dismiss_ = CefLabelButton::CreateLabelButton(
        status_delegate(CollectionButtonAction::kDismissBookmarkStatus), "\xC3\x97");
    bookmark_status_dismiss_->SetID(static_cast<int>(ChromeViewId::kBookmarkStatusDismiss));
    bookmark_status_dismiss_->SetAccessibleName("Dismiss bookmark status");
    bookmark_status_dismiss_->SetTooltipText("Dismiss");
    bookmark_status_dismiss_->SetFocusable(true);
    bookmark_status_dismiss_->SetInkDropEnabled(false);
    bookmark_status_row_->AddChildView(bookmark_status_dismiss_);
    bookmark_status_row_->SetVisible(false);
    sidebar_->AddChildView(bookmark_status_row_);
    sidebar_->AddChildView(rail_footer_);
    ArrangeClassicSwitcherRow();
    sidebar_->AddChildView(switcher_row_);

    // The active-page card is a compact pill: a bounded single-row height so it reads
    // as a raised chip against the tinted rail, not a full-height stretched row.
    CefRefPtr<SurfacePanelDelegate> active_page_delegate = new SurfacePanelDelegate(
        this, SurfaceSlot::kActivePage, CefSize(0, control_height + tokens_.spacing_2_dip),
        CefSize(0, 0), CefSize(tokens_.rail_width_dip, control_height + tokens_.spacing_2_dip));
    surface_delegates_.push_back(active_page_delegate);
    active_page_ = CefPanel::CreatePanel(active_page_delegate);
    active_page_->SetID(static_cast<int>(ChromeViewId::kActivePage));
    CefRefPtr<CefBoxLayout> active_page_layout =
        active_page_->SetToBoxLayout(HorizontalLayout(tokens_));

    active_page_fallback_favicon_ = CefLabelButton::CreateLabelButton(button_delegate_, "");
    active_page_fallback_favicon_->SetID(
        static_cast<int>(ChromeViewId::kActivePageFallbackFavicon));
    active_page_fallback_favicon_->SetAccessibleName("Current page favicon placeholder");
    active_page_fallback_favicon_->SetTooltipText("Current page favicon placeholder");
    active_page_fallback_favicon_->SetFocusable(false);
    active_page_fallback_favicon_->SetMinimumSize(CefSize(control_height, control_height));
    active_page_->AddChildView(active_page_fallback_favicon_);

    active_tab_ = CefLabelButton::CreateLabelButton(button_delegate_, "Island");
    active_tab_->SetID(static_cast<int>(ChromeViewId::kActiveTab));
    active_tab_->SetAccessibleName("Current page");
    active_tab_->SetTooltipText("Focus current page");
    active_tab_->SetFocusable(true);
    active_tab_->SetMinimumSize(CefSize(tokens_.spacing_6_dip * 4, control_height));
    active_page_->AddChildView(active_tab_);
    active_page_layout->SetFlexForView(active_tab_, 1);

    active_page_indicator_ = CefPanel::CreatePanel(
        new PanelDelegate(this, CefSize(ActivePageIndicatorWidthDip(), control_height)));
    active_page_indicator_->SetID(static_cast<int>(ChromeViewId::kActivePageIndicator));
    active_page_->AddChildView(active_page_indicator_);
    // Arc's sidebar has no separate current-page card: the active tab row is
    // the raised card. The node keeps its contract slot (and its accessible
    // focus target) but takes no space in the rail.
    active_page_->SetVisible(false);
    sidebar_->AddChildView(active_page_);

    // The collapsed icon rail: same column as the sidebar, shown instead of it. Every part
    // is a surface-slot panel so a theme reset repaints it like the rest of the rail.
    const CefSize collapsed_size(kCollapsedRailWidthDip, 1);
    collapsed_rail_delegate_ = new SurfacePanelDelegate(this, SurfaceSlot::kRail, collapsed_size,
                                                        collapsed_size, collapsed_size);
    surface_delegates_.push_back(collapsed_rail_delegate_);
    collapsed_rail_ = CefPanel::CreatePanel(collapsed_rail_delegate_);
    collapsed_rail_->SetID(static_cast<int>(ChromeViewId::kCollapsedRail));
    CefBoxLayoutSettings collapsed_settings;
    collapsed_settings.horizontal = static_cast<int>(false);
    collapsed_settings.between_child_spacing = RailSectionSpacingDip();
    collapsed_settings.inside_border_insets =
        CefInsets(CollapsedRailTopInset(tokens_), 0, tokens_.spacing_3_dip, 0);
    collapsed_layout_ = collapsed_rail_->SetToBoxLayout(collapsed_settings);

    const auto make_surface_panel = [this](SurfaceSlot slot, CefSize preferred, int id) {
        CefRefPtr<SurfacePanelDelegate> delegate =
            new SurfacePanelDelegate(this, slot, preferred, preferred, preferred);
        surface_delegates_.push_back(delegate);
        CefRefPtr<CefPanel> panel = CefPanel::CreatePanel(delegate);
        panel->SetID(id);
        return panel;
    };

    // The tab list scrolls like the expanded one: the scroll view is a layout wrapper and
    // the list inside it keeps the buttons centered whatever width the viewport leaves.
    collapsed_tab_list_delegate_ = new SurfacePanelDelegate(this, SurfaceSlot::kRail);
    surface_delegates_.push_back(collapsed_tab_list_delegate_);
    collapsed_tab_list_ = CefPanel::CreatePanel(collapsed_tab_list_delegate_);
    collapsed_tab_list_->SetID(static_cast<int>(ChromeViewId::kCollapsedRailTabList));
    collapsed_tab_list_->SetToBoxLayout(CollapsedColumnLayout(kCollapsedRailButtonSpacingDip));
    CefRefPtr<SurfacePanelDelegate> collapsed_scroll_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kRail, CefSize(0, 0), CefSize(0, 0));
    surface_delegates_.push_back(collapsed_scroll_delegate);
    collapsed_scroll_delegate->SetViewportChanged(&BrowserChrome::OnTabListViewportChanged);
    CefRefPtr<CefScrollView> collapsed_scroll =
        CefScrollView::CreateScrollView(collapsed_scroll_delegate);
    collapsed_scroll->SetContentView(collapsed_tab_list_);
    collapsed_tab_scroll_ = collapsed_scroll;
    collapsed_rail_->AddChildView(collapsed_scroll);
    collapsed_layout_->SetFlexForView(collapsed_scroll, 1);

    // Bottom group: a hairline, then the space dots. The rail has no New Tab control.
    collapsed_bottom_group_ = make_surface_panel(SurfaceSlot::kRail, CefSize(), /*id=*/0);
    collapsed_bottom_group_->SetToBoxLayout(CollapsedColumnLayout(kCollapsedRailButtonSpacingDip));
    collapsed_divider_wrapper_ = make_surface_panel(
        SurfaceSlot::kRail, CefSize(kCollapsedRailButtonDip, kCollapsedRailSeparatorHeightDip),
        static_cast<int>(ChromeViewId::kCollapsedRailSeparator));
    collapsed_divider_wrapper_->SetToBoxLayout(CenteredLayout());
    collapsed_divider_ = make_surface_panel(
        SurfaceSlot::kHairline, CefSize(kCollapsedRailSeparatorWidthDip, DividerHeight(tokens_)),
        static_cast<int>(ChromeViewId::kCollapsedRailSeparator));
    collapsed_divider_wrapper_->AddChildView(collapsed_divider_);
    collapsed_bottom_group_->AddChildView(collapsed_divider_wrapper_);
    collapsed_space_list_ = make_surface_panel(
        SurfaceSlot::kRail, CefSize(), static_cast<int>(ChromeViewId::kCollapsedRailSpaceList));
    collapsed_space_list_->SetToBoxLayout(CollapsedColumnLayout(0));
    collapsed_bottom_group_->AddChildView(collapsed_space_list_);
    collapsed_rail_->AddChildView(collapsed_bottom_group_);

    browser_content_delegate_ = new PanelDelegate(this, CefSize(control_height, control_height),
                                                  CefSize(control_height, control_height));
    browser_content_ = CefPanel::CreatePanel(browser_content_delegate_);
    browser_content_->SetID(static_cast<int>(ChromeViewId::kBrowserContent));
    browser_content_layout_ = browser_content_->SetToBoxLayout(FloatingCanvasLayout(ContentInsets(
        {.x = 0, .y = 0, .width = 1200, .height = 800}, tokens_, sidebar_expanded_, false,
        rail_visible_)));
    browser_view_->SetID(static_cast<int>(ChromeViewId::kBrowserView));
    browser_content_->AddChildView(browser_view_);
    browser_content_layout_->SetFlexForView(browser_view_, 1);

    // The agent panel column floats on the same canvas as the page card: the
    // gutter on its top, right, and bottom matches the content gutter, and the
    // content's own right gutter separates the two.
    agent_panel_delegate_ = new PanelDelegate(this, CefSize(0, 0));
    agent_panel_ = CefPanel::CreatePanel(agent_panel_delegate_);
    agent_panel_->SetID(static_cast<int>(ChromeViewId::kAgentPanel));
    {
        const CardInsets insets = AgentPanelInsets({.x = 0, .y = 0, .width = 1200, .height = 800},
                                                   tokens_, sidebar_expanded_, false,
                                                   rail_visible_);
        CefBoxLayoutSettings settings;
        settings.horizontal = static_cast<int>(true);
        settings.inside_border_insets =
            CefInsets(insets.top, insets.left, insets.bottom, insets.right);
        agent_panel_layout_ = agent_panel_->SetToBoxLayout(settings);
    }
    agent_panel_->SetVisible(false);

    // Native puts navigation in a 52 DIP toolbar above the page. Arc and Graphite keep the
    // controls in the sidebar; ApplyLookStructure reparents the same views when the preset
    // changes so their state, delegates and stable IDs are never duplicated.
    const CefSize toolbar_size(0, NativeToolbarHeightDip());
    CefRefPtr<SurfacePanelDelegate> toolbar_delegate = new SurfacePanelDelegate(
        this, SurfaceSlot::kToolbar, toolbar_size, toolbar_size, toolbar_size);
    surface_delegates_.push_back(toolbar_delegate);
    toolbar_ = CefPanel::CreatePanel(toolbar_delegate);
    toolbar_->SetID(static_cast<int>(ChromeViewId::kToolbar));
    CefBoxLayoutSettings toolbar_stack;
    toolbar_stack.horizontal = static_cast<int>(false);
    toolbar_stack.between_child_spacing = 0;
    const int toolbar_content_inset = NativeToolbarHeightDip() - NativeAddressHeightDip() - 1;
    toolbar_stack.inside_border_insets = CefInsets(
        toolbar_content_inset / 2, 0, toolbar_content_inset - toolbar_content_inset / 2, 0);
    CefRefPtr<CefBoxLayout> toolbar_stack_layout = toolbar_->SetToBoxLayout(toolbar_stack);

    toolbar_content_ = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
    const CefBoxLayoutSettings toolbar_row = ToolbarRowLayout(tokens_, tokens_.spacing_3_dip);
    toolbar_content_->SetToBoxLayout(toolbar_row);

    share_button_ = CefLabelButton::CreateLabelButton(button_delegate_, "Share");
    share_button_->SetID(static_cast<int>(ChromeViewId::kToolbarShare));
    share_button_->SetAccessibleName("Copy tab URL");
    share_button_->SetTooltipText("Copy tab URL");
    share_button_->SetFocusable(true);
    share_button_->SetMinimumSize(CefSize(52, NativeToolbarButtonDip()));
    toolbar_content_->AddChildView(share_button_);

    toolbar_->AddChildView(toolbar_content_);
    toolbar_stack_layout->SetFlexForView(toolbar_content_, 1);

    CefRefPtr<SurfacePanelDelegate> toolbar_hairline_delegate =
        new SurfacePanelDelegate(this, SurfaceSlot::kHairline, CefSize(0, kHairlineDip),
                                 CefSize(0, kHairlineDip), CefSize(0, kHairlineDip));
    surface_delegates_.push_back(toolbar_hairline_delegate);
    toolbar_hairline_ = CefPanel::CreatePanel(toolbar_hairline_delegate);
    toolbar_->AddChildView(toolbar_hairline_);
    toolbar_->SetVisible(false);

    // The root uses one horizontal BoxLayout instead of the default FillLayout. Its middle
    // column owns the toolbar and page vertically, so no layout pass can stretch those regions
    // over the sidebar. The rail host still isolates the scroll view's preferred width.
    rail_host_delegate_ = new PanelDelegate(this, CefSize(tokens_.rail_width_dip, 0));
    rail_host_delegate_->SetFixedWidth(tokens_.rail_width_dip);
    rail_host_ = CefPanel::CreatePanel(rail_host_delegate_);
    {
        CefBoxLayoutSettings host_settings;
        host_settings.horizontal = static_cast<int>(true);
        host_settings.between_child_spacing = 0;
        rail_host_->SetToBoxLayout(host_settings);
    }
    rail_host_->AddChildView(sidebar_);
    rail_host_->AddChildView(collapsed_rail_);

    content_column_ = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
    CefBoxLayoutSettings content_column_settings;
    content_column_settings.horizontal = static_cast<int>(false);
    content_column_settings.between_child_spacing = 0;
    content_column_settings.default_flex = 0;
    content_column_layout_ = content_column_->SetToBoxLayout(content_column_settings);
    content_column_->AddChildView(toolbar_);
    content_column_->AddChildView(browser_content_);
    content_column_layout_->SetFlexForView(toolbar_, 1);
    content_column_layout_->SetFlexForView(browser_content_, 0);

    root_->AddChildView(rail_host_);
    root_->AddChildView(content_column_);
    root_->AddChildView(agent_panel_);
    root_layout_->SetFlexForView(content_column_, 1);
    root_delegate_->SetChildren(rail_host_, rail_host_delegate_, content_column_, sidebar_,
                                collapsed_rail_, toolbar_, toolbar_content_, address_row_,
                                browser_content_, browser_content_delegate_, agent_panel_,
                                agent_panel_delegate_);
    ApplyLookStructure();
    ApplyControlTheme();
    // Apply the expand state before the first layout so no frame ever shows a rail the
    // sidebar state says is not on screen.
    SetSidebarExpanded(sidebar_expanded_);
}

BrowserChrome::~BrowserChrome() { Detach(); }

CefRefPtr<CefPanel> BrowserChrome::root() const {
    CEF_REQUIRE_UI_THREAD();
    return root_;
}

CefRefPtr<CefPanel> BrowserChrome::sidebar() const {
    CEF_REQUIRE_UI_THREAD();
    return sidebar_;
}

std::vector<CefRefPtr<CefBrowserView>> BrowserChrome::visible_browser_views() const {
    std::vector<CefRefPtr<CefBrowserView>> views;
    if (browser_view_ != nullptr) {
        views.push_back(browser_view_);
    }
    if (split_view_ != nullptr) {
        views.push_back(split_view_);
    }
    return views;
}

void BrowserChrome::RecordRelayout() {
    ++relayout_count_;
    std::vector<CefRect> bounds;
    for (const CefRefPtr<CefBrowserView>& view : visible_browser_views()) {
        bounds.push_back(view->GetBounds());
    }
    if (!last_browser_view_bounds_.empty() && bounds != last_browser_view_bounds_) {
        ++browser_view_size_change_count_;
    }
    last_browser_view_bounds_ = std::move(bounds);
    // Resizing or relayout wakes the bounded corner-patch poll after an idle stop.
    PushCornerPatches();
}

ChromeViewTreeNode BrowserChrome::view_tree_snapshot() const {
    // The live projection: fixed regions from the contract, collection entries
    // from the snapshots the window last pushed, so the snapshot always matches
    // the rows actually in the view tree.
    return LiveViewTree(tab_entries_, space_entries_, tokens_.look, split_view_ != nullptr);
}

ChromeViewTreeNode BrowserChrome::LiveViewTree(
    const std::vector<TabStripEntrySnapshot>& tabs,
    const std::vector<SpaceSwitcherEntrySnapshot>& spaces, LookPreset look, bool split_active) {
    ChromeViewTreeNode tree = CollectionCountContract(tabs, spaces, look);
    if (!split_active) {
        return tree;
    }
    // An active split extends kBrowserContent with the divider and the second pane after the
    // first. Native puts kToolbar before it, so the region is found by id, not by index.
    for (ChromeViewTreeNode& region : tree.children) {
        if (region.id == ChromeViewId::kBrowserContent) {
            region.children.push_back({ChromeViewId::kSplitDivider, {}});
            region.children.push_back({ChromeViewId::kBrowserView, {}});
        }
    }
    return tree;
}

ChromeGeometrySnapshot BrowserChrome::view_bounds_snapshot() const {
    CEF_REQUIRE_UI_THREAD();
    return {
        .root_bounds = ToDipRect(root_->GetBounds()),
        .rail_bounds =
            rail_host_->IsVisible()
                ? ToDipRect((sidebar_expanded_ ? sidebar_ : collapsed_rail_)->GetBounds())
                : DipRect{},
        .browser_content_bounds = ToDipRect(browser_content_->GetBounds()),
        .browser_view_bounds = ToDipRect(browser_view_->GetBounds()),
    };
}

DipRect BrowserChrome::AddressBoundsInWindow() const {
    CEF_REQUIRE_UI_THREAD();
    if (address_row_ == nullptr || !address_row_->IsDrawn()) {
        return {};
    }
    CefPoint origin(0, 0);
    address_row_->ConvertPointToWindow(origin);
    const CefSize size = address_row_->GetSize();
    return {.x = origin.x, .y = origin.y, .width = size.width, .height = size.height};
}

DipRect BrowserChrome::PageBoundsInWindow() const {
    CEF_REQUIRE_UI_THREAD();
    return OffsetByColumn(ToDipRect(content_column_->GetBounds()),
                          ToDipRect(browser_content_->GetBounds()));
}

void BrowserChrome::SetDownloadsState(const DownloadsButtonState& state) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || state == downloads_state_) {
        return;
    }
    const bool appeared = state.shown != downloads_state_.shown;
    downloads_state_ = state;
    ApplyDownloadsButton();
    if (appeared) {
        downloads_button_->SetVisible(state.shown);
        toolbar_content_->Layout();
        rail_footer_->Layout();
    }
}

std::optional<DipRect> BrowserChrome::DownloadsButtonBoundsInWindow() const {
    CEF_REQUIRE_UI_THREAD();
    if (downloads_button_ == nullptr || !downloads_state_.shown || !downloads_button_->IsDrawn()) {
        return std::nullopt;
    }
    CefPoint origin(0, 0);
    downloads_button_->ConvertPointToWindow(origin);
    const CefSize size = downloads_button_->GetSize();
    return DipRect{.x = origin.x, .y = origin.y, .width = size.width, .height = size.height};
}

void BrowserChrome::ApplyDownloadsButton() {
    const bool native = tokens_.look == LookPreset::kNative;
    downloads_button_->SetBackgroundColor(
        (native ? tokens_.surface_secondary
                : ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kRail))
            .argb);
    downloads_button_->SetInkDropEnabled(true);
    const std::string label =
        downloads_state_.running
            ? (downloads_state_.progress
                   ? "Downloads, " +
                         std::to_string(static_cast<int>(*downloads_state_.progress * 100)) + "%"
                   : std::string("Downloads, in progress"))
            : std::string("Downloads");
    downloads_button_->SetAccessibleName(label);
    downloads_button_->SetTooltipText(label);
    const std::optional<CefRefPtr<CefImage>> arrow = icon_catalog_.LoadTinted(
        ChromeIcon::kDownload, downloads_state_.running ? tokens_.accent : tokens_.text_secondary,
        ChromeIconSize::k16);
    if (!arrow.has_value()) {
        return;
    }
    if (CefRefPtr<CefImage> image =
            DownloadsButtonImage(*arrow, downloads_state_.running, downloads_state_.progress,
                                 tokens_.border_strong, tokens_.accent)) {
        downloads_button_->SetImage(CEF_BUTTON_STATE_NORMAL, image);
    }
}

void BrowserChrome::SetReaderState(bool available, bool active) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || (available == reader_available_ && active == reader_active_)) {
        return;
    }
    reader_available_ = available;
    reader_active_ = active;
    reader_button_->SetEnabled(available);
    reader_button_->SetEnabledTextColors((active ? tokens_.accent : tokens_.text_secondary).argb);
    reader_button_->SetTooltipText(active ? "Exit reader view" : "Reader view");
    reader_button_->SetAccessibleName(active ? "Exit reader view" : "Reader view");
    ApplyAddressIndicators();
}

void BrowserChrome::SetAddressIndicators(const AddressIndicators& indicators) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || indicators == address_indicators_) {
        return;
    }
    address_indicators_ = indicators;
    ApplyAddressIndicators();
}

// Native shows an indicator only while it has something to say; the other looks keep the always
// present Reader cell and have no shield or dot.
void BrowserChrome::ApplyAddressIndicators() {
    const bool native = tokens_.look == LookPreset::kNative;
    const AddressIndicators& indicators = address_indicators_;
    const ArgbColor well = AddressPlateStyleFor(tokens_).fill;

    const bool shield = native && indicators.show_shield;
    address_shield_button_->SetVisible(shield);
    if (shield) {
        address_shield_button_->SetText(indicators.shield_label);
        address_shield_button_->SetTooltipText(indicators.shield_tooltip);
        address_shield_button_->SetAccessibleName(indicators.shield_tooltip);
        SetAllStateImages(address_shield_button_, MakeShieldImage(tokens_.text_secondary));
        address_shield_button_->SetEnabledTextColors(tokens_.text_secondary.argb);
        address_shield_button_->SetFontList(FontList(11, ChromeFontWeight::kMedium));
        address_shield_button_->SetBackgroundColor(well.argb);
    }

    // The narrow sidebar field gives up Reload and Reader to the site chip and hint.
    const bool site_ui = !site_chip_name_.empty() || !site_hint_name_.empty();
    reload_button_->SetVisible(native || !site_ui);
    reader_button_->SetVisible(native ? indicators.show_reader : !site_ui);

    const bool dot = native && indicators.agent != AgentTabState::kIdle;
    address_agent_dot_->SetVisible(dot);
    if (dot) {
        const bool waiting = indicators.agent == AgentTabState::kWaitingForYou;
        const char* name = waiting ? "Agent is waiting for you" : "Agent is reading this tab";
        SetAllStateImages(address_agent_dot_,
                          MakeAgentDotImage(waiting ? tokens_.warning_text : tokens_.accent));
        address_agent_dot_->SetTooltipText(name);
        address_agent_dot_->SetAccessibleName(name);
        address_agent_dot_->SetBackgroundColor(well.argb);
    }
    StyleSiteSearch();
}

void BrowserChrome::SetSiteSearch(std::string_view chip, std::string_view hint) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || (chip == site_chip_name_ && hint == site_hint_name_)) {
        return;
    }
    site_chip_name_ = std::string(chip);
    site_hint_name_ = std::string(hint);
    ApplySiteSearch();
}

void BrowserChrome::SetAddressText(const std::string& text) {
    CEF_REQUIRE_UI_THREAD();
    if (!detached_) {
        SetTextfieldText(address_field_, text);
    }
}

std::string BrowserChrome::address_text() const {
    CEF_REQUIRE_UI_THREAD();
    return address_field_->GetText().ToString();
}

void BrowserChrome::ApplySiteSearch() {
    ApplyAddressIndicators();
    address_inner_->Layout();
    PushCornerPatches();
}

// The chip and hint, restyled with the rest of the address field so a theme reset keeps them.
void BrowserChrome::StyleSiteSearch() {
    const ArgbColor well = AddressPlateStyleFor(tokens_).fill;
    const bool chip = !site_chip_name_.empty();
    const bool hint = !chip && !site_hint_name_.empty();
    const std::string search_name = chip ? "Search " + site_chip_name_ : std::string();
    // An empty label cannot be set, so a label with nothing to say keeps its text while hidden.
    if (chip) {
        site_chip_->SetText(site_chip_name_);
        site_chip_->SetAccessibleName(search_name);
        site_chip_->SetTooltipText("Backspace in an empty field cancels");
    }
    site_chip_->SetFontList(FontList(12, ChromeFontWeight::kMedium));
    // Native's selected fill is the solid accent, so its chip takes the soft accent pair, and
    // Graphite's is all but the field's own color, so its chip takes the neutral fill.
    const bool native = tokens_.look == LookPreset::kNative;
    const ArgbColor plate = native                                  ? tokens_.accent_soft
                            : tokens_.look == LookPreset::kGraphite ? tokens_.fill
                                                                    : tokens_.selected;
    site_chip_->SetEnabledTextColors((native ? tokens_.accent_text : tokens_.text).argb);
    site_chip_->SetBackgroundColor(plate.argb);
    site_chip_holder_->SetBackgroundColor(well.argb);
    site_chip_holder_->SetVisible(chip);
    if (hint) {
        const std::string text = "Tab: search " + site_hint_name_;
        site_hint_->SetText(text);
        site_hint_->SetAccessibleName(text);
    }
    site_hint_->SetFontList(FontList(11, ChromeFontWeight::kRegular));
    site_hint_->SetEnabledTextColors(tokens_.text_secondary.argb);
    site_hint_->SetBackgroundColor(well.argb);
    site_hint_->SetVisible(hint);
    address_field_->SetPlaceholderText(chip ? search_name : std::string(kAddressPlaceholderText));
    if (chip) {
        address_field_->SetAccessibleName(search_name);
    }
}

AddressSelectionSnapshot BrowserChrome::address_selection_snapshot() const {
    CEF_REQUIRE_UI_THREAD();
    return {
        .has_focus = address_field_->HasFocus(),
        .has_selection = address_field_->HasSelection(),
    };
}

std::string BrowserChrome::TruncateCollectionTitle(std::string title) {
    const std::size_t limit = CollectionTitleCharacterLimit();
    std::size_t characters = 0;
    std::size_t index = 0;
    while (index < title.size()) {
        index = AdvanceUtf8Character(title, index);
        ++characters;
    }
    if (characters <= limit) {
        return title;
    }
    // Keep the first limit-1 characters and append an ellipsis so the displayed
    // text never exceeds the limit and never splits a UTF-8 sequence. The
    // accessible names below still carry the full untruncated text.
    constexpr std::string_view kEllipsis = "\xE2\x80\xA6";
    std::size_t cut = 0;
    for (std::size_t kept = 1; kept < limit; ++kept) {
        cut = AdvanceUtf8Character(title, cut);
    }
    return title.substr(0, cut) + std::string(kEllipsis);
}

std::string BrowserChrome::TabEntryAccessibleName(const TabStripEntrySnapshot& entry) {
    return "Tab: " + (entry.group_label.empty() ? std::string() : entry.group_label + ", ") +
           entry.title + (entry.active ? ", active" : ", inactive") +
           (entry.sleeping ? ", sleeping" : "") +
           (entry.sound == TabSoundIndicator::kMuted     ? ", muted"
            : entry.sound == TabSoundIndicator::kPlaying ? ", playing sound"
                                                         : "");
}

std::string BrowserChrome::TabSoundAccessibleName(const TabStripEntrySnapshot& entry) {
    return (entry.sound == TabSoundIndicator::kMuted ? "Unmute tab: " : "Mute tab: ") + entry.title;
}

std::string BrowserChrome::TabCloseAccessibleName(const TabStripEntrySnapshot& entry) {
    return "Close tab: " + entry.title;
}

std::string BrowserChrome::SpaceEntryAccessibleName(const SpaceSwitcherEntrySnapshot& entry) {
    return "Space: " + entry.name + (entry.active ? ", active" : ", inactive");
}

CollapsedRailTabLayout BrowserChrome::CollapsedRailLayout(
    const std::vector<TabStripEntrySnapshot>& tabs) {
    CollapsedRailTabLayout layout;
    layout.order.reserve(tabs.size());
    for (std::size_t index = 0; index < tabs.size(); ++index) {
        if (tabs[index].pinned) {
            layout.order.push_back(index);
        }
    }
    const std::size_t pinned = layout.order.size();
    for (std::size_t index = 0; index < tabs.size(); ++index) {
        if (!tabs[index].pinned) {
            layout.order.push_back(index);
        }
    }
    if (pinned > 0 && pinned < tabs.size()) {
        layout.separator_before = pinned;
    }
    return layout;
}

std::string BrowserChrome::CollapsedRailTabTooltip(const TabStripEntrySnapshot& entry) {
    if (entry.sound == TabSoundIndicator::kMuted) {
        return entry.title + " (muted)";
    }
    if (entry.sound == TabSoundIndicator::kPlaying) {
        return entry.title + " (playing sound)";
    }
    return entry.sleeping ? entry.title + " (sleeping)" : entry.title;
}

std::string BrowserChrome::CollapsedRailSpaceTooltip(const SpaceSwitcherEntrySnapshot& entry) {
    return entry.name;
}

std::string BrowserChrome::SpacePillLabel(const SpaceSwitcherEntrySnapshot& entry) {
    if (entry.active) {
        return TruncateCollectionTitle(entry.name);
    }
    if (entry.name.empty()) {
        return "?";
    }
    // The first character (a whole UTF-8 sequence), upper-cased when ASCII.
    std::string initial = entry.name.substr(0, AdvanceUtf8Character(entry.name, 0));
    if (initial.size() == 1 && initial[0] >= 'a' && initial[0] <= 'z') {
        initial[0] = static_cast<char>(initial[0] - 'a' + 'A');
    }
    return initial;
}

std::string BrowserChrome::SpaceSegmentLabel(const SpaceSwitcherEntrySnapshot& entry,
                                             std::size_t space_count, LookPreset look) {
    if (look != LookPreset::kNative) {
        // Arc and Graphite: an icon or a dot; the name heads the tab list and is in the tooltip.
        return std::string();
    }
    if (!entry.icon_id.empty()) {
        // A chosen icon is the whole segment; the name stays in the tooltip, the accessible name
        // and the sidebar header.
        return std::string();
    }
    const SpaceSwitcherEntrySnapshot initial_only = {
        .color = entry.color, .name = entry.name, .icon_id = {}, .active = false};
    if (space_count > 4) {
        // Spaces without an icon retain their initial so they never become anonymous.
        return SpacePillLabel(initial_only);
    }
    // Estimate how many characters one equal-width segment holds; never show a lone ellipsis.
    constexpr int kTrackDip = 125;
    constexpr int kSegmentPaddingDip = 16;
    constexpr int kCharDip = 7;
    const int fits =
        (kTrackDip / static_cast<int>(std::max<std::size_t>(space_count, 1)) - kSegmentPaddingDip) /
        kCharDip;
    std::size_t characters = 0;
    for (std::size_t index = 0; index < entry.name.size();
         index = AdvanceUtf8Character(entry.name, index)) {
        ++characters;
    }
    // The whole name or the initial: a clipped prefix with an ellipsis reads as noise here.
    return static_cast<int>(characters) <= fits ? TruncateCollectionTitle(entry.name)
                                                : SpacePillLabel(initial_only);
}

std::string BrowserChrome::ActiveSpaceHeaderName() const {
    for (const SpaceSwitcherEntrySnapshot& entry : space_entries_) {
        if (entry.active && !entry.name.empty()) {
            return TruncateCollectionTitle(entry.name);
        }
    }
    return {};
}

int BrowserChrome::GlobalStripWidthDip(const ChromeTokens& tokens) {
    // The rail's own gutter (sidebar_padding_dip, structural per density) minus the scroll gutter.
    return std::max(0,
                    tokens.rail_width_dip - 2 * tokens.sidebar_padding_dip - TabListScrollGutterDip());
}

int BrowserChrome::GlobalStripContentWidthDip(const ChromeTokens& tokens) {
    return std::max(0, GlobalStripWidthDip(tokens) - 2 * kStripFocusInsetDip);
}

CefRefPtr<CefLabelButton> BrowserChrome::AddNewTabRow() {
    CEF_REQUIRE_UI_THREAD();
    CefRefPtr<CollectionButtonDelegate> delegate =
        new CollectionButtonDelegate(this, CollectionButtonAction::kNewTab, 0);
    tab_button_delegates_.push_back(delegate);
    CefRefPtr<CefLabelButton> row = CefLabelButton::CreateLabelButton(delegate, "New tab");
    row->SetID(static_cast<int>(ChromeViewId::kTabsNewTabRow));
    row->SetAccessibleName(std::string(kNewTabAccessibleName));
    row->SetTooltipText("New tab");
    row->SetFocusable(true);
    row->SetInkDropEnabled(false);
    row->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
    row->SetMinimumSize(CefSize(0, RowHeight()));
    row->SetFontList(FontList(13, ChromeFontWeight::kRegular));
    CefRefPtr<CefPanel> wrapper = CefPanel::CreatePanel(
        new PanelDelegate(this, CefSize(0, RowHeight() + 2 * kNewTabFocusInsetDip)));
    CefBoxLayoutSettings wrapper_settings;
    wrapper_settings.horizontal = static_cast<int>(false);
    wrapper_settings.inside_border_insets = CefInsets(kNewTabFocusInsetDip, kNewTabFocusInsetDip,
                                                      kNewTabFocusInsetDip, kNewTabFocusInsetDip);
    wrapper->SetToBoxLayout(wrapper_settings);
    wrapper->AddChildView(row);
    tab_strip_->AddChildView(wrapper);
    ApplyNewTabVisual(row, /*hovered=*/false);
    return row;
}

CefRefPtr<CefLabelButton> BrowserChrome::AddCollapsedNewTab() {
    CEF_REQUIRE_UI_THREAD();
    CefRefPtr<CollectionButtonDelegate> delegate =
        new CollectionButtonDelegate(this, CollectionButtonAction::kNewTab, 0);
    collapsed_tab_delegates_.push_back(delegate);
    CefRefPtr<CefLabelButton> button = CefLabelButton::CreateLabelButton(delegate, "");
    button->SetID(static_cast<int>(ChromeViewId::kCollapsedRailNewTab));
    button->SetAccessibleName(std::string(kNewTabAccessibleName));
    button->SetTooltipText("New tab");
    button->SetFocusable(true);
    button->SetInkDropEnabled(false);
    button->SetMinimumSize(CefSize(kCollapsedRailButtonDip, kCollapsedRailButtonDip));
    // The focus ring is drawn just outside the button, so a wrapper keeps air above and below it.
    const CefSize wrapper_size(kCollapsedRailButtonDip,
                               kCollapsedRailButtonDip + kCollapsedRailNewTabPadDip);
    CefRefPtr<CefPanel> wrapper = CefPanel::CreatePanel(new PanelDelegate(this, wrapper_size));
    CefBoxLayoutSettings wrapper_settings;
    wrapper_settings.horizontal = static_cast<int>(false);
    wrapper_settings.inside_border_insets =
        CefInsets(kCollapsedRailNewTabRingInsetDip, 0, kCollapsedRailNewTabRingInsetDip, 0);
    wrapper->SetToBoxLayout(wrapper_settings);
    wrapper->AddChildView(button);
    collapsed_tab_list_->AddChildView(wrapper);
    ApplyNewTabVisual(button, /*hovered=*/false);
    return button;
}

void BrowserChrome::ApplyNewTabVisual(const CefRefPtr<CefLabelButton>& button, bool hovered) {
    CEF_REQUIRE_UI_THREAD();
    if (button == nullptr) {
        return;
    }
    // The plate a tab row takes for the same hover state, so the New tab row and the tab rows
    // below it match. The label keeps the secondary text color (no accent).
    button->SetBackgroundColor(NewTabRowFill(tokens_, hovered).argb);
    button->SetEnabledTextColors(tokens_.text_secondary.argb);
    for (const cef_button_state_t state :
         {CEF_BUTTON_STATE_NORMAL, CEF_BUTTON_STATE_HOVERED, CEF_BUTTON_STATE_PRESSED}) {
        button->SetTextColor(state, tokens_.text_secondary.argb);
    }
    if (const std::optional<CefRefPtr<CefImage>> plus =
            icon_catalog_.Load(ChromeIcon::kPlus, ChromeIconTone::kSecondary, ChromeIconSize::k16);
        plus.has_value()) {
        button->SetImage(CEF_BUTTON_STATE_NORMAL,
                         button == new_tab_button_ ? BuildNewTabImage(*plus) : *plus);
    }
}

void BrowserChrome::AddWorkspaceHeader(const TabStripEntrySnapshot& entry, std::size_t index) {
    CEF_REQUIRE_UI_THREAD();
    CefRefPtr<CollectionButtonDelegate> delegate =
        new CollectionButtonDelegate(this, CollectionButtonAction::kToggleCollection, index);
    tab_button_delegates_.push_back(delegate);
    CefRefPtr<CefLabelButton> button =
        CefLabelButton::CreateLabelButton(delegate, TruncateCollectionTitle(entry.collection));
    button->SetID(static_cast<int>(ChromeViewId::kWorkspaceHeader));
    button->SetAccessibleName((entry.folded ? "Expand " : "Collapse ") + entry.collection);
    button->SetTooltipText(entry.collection);
    button->SetFocusable(true);
    // Hover is the row plate (RefreshRowHover), as on the tab rows.
    button->SetInkDropEnabled(false);
    button->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
    button->SetMinimumSize(CefSize(0, RowHeight()));
    tab_strip_->AddChildView(button);
    workspace_headers_.push_back({.button = button, .folded = entry.folded});
    ApplyWorkspaceHeaderVisual(workspace_headers_.back());
}

void BrowserChrome::ApplyWorkspaceHeaderVisual(const WorkspaceHeaderView& header) {
    CEF_REQUIRE_UI_THREAD();
    header.button->SetFontList(FontList(13, ChromeFontWeight::kMedium));
    header.button->SetBackgroundColor(NewTabRowFill(tokens_, header.hovered).argb);
    header.button->SetEnabledTextColors(tokens_.text.argb);
    if (const std::optional<CefRefPtr<CefImage>> chevron = icon_catalog_.LoadTinted(
            ChromeIcon::kForward, tokens_.text_secondary, ChromeIconSize::k13);
        chevron.has_value()) {
        SetAllStateImages(header.button, BuildChevronImage(*chevron, header.folded));
    }
}

CefRefPtr<CefLabelButton> BrowserChrome::AddSectionHeader(const std::string& text, ChromeViewId id,
                                                          const std::string& accessible_name) {
    CefRefPtr<CefLabelButton> header = CefLabelButton::CreateLabelButton(button_delegate_, text);
    header->SetID(static_cast<int>(id));
    header->SetFocusable(false);
    header->SetInkDropEnabled(false);
    header->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
    header->SetMinimumSize(CefSize(0, NativeSectionHeaderHeightDip()));
    header->SetAccessibleName(accessible_name);
    header->SetFontList(SectionHeaderFontList(tokens_));
    tab_strip_->AddChildView(header);
    return header;
}

void BrowserChrome::UpdateTabStripPreferredSize() {
    const int count = static_cast<int>(std::count_if(
        tab_entries_.begin(), tab_entries_.end(), [](const auto& entry) { return !entry.folded; }));
    // The global header row is already in favorite_block_height_dip_; only scope headers count.
    const int headers =
        (favorites_section_header_ != nullptr ? 1 : 0) + (tabs_section_header_ != nullptr ? 1 : 0);
    const int kickers = static_cast<int>(group_kickers_.size());
    const int spacing = TabListLayout(tokens_).between_child_spacing;
    const int new_tab_rows = new_tab_button_ != nullptr ? 1 : 0;
    const int groups = static_cast<int>(workspace_headers_.size());
    const int children =
        count + headers + groups + kickers + favorite_block_children_ + new_tab_rows;
    const int height = (count + groups) * RowHeight() + headers * NativeSectionHeaderHeightDip() +
                       kickers * GroupedTabKickerHeightDip() + favorite_block_height_dip_ +
                       new_tab_rows * (RowHeight() + 2 * kNewTabFocusInsetDip) +
                       std::max(0, children - 1) * spacing;
    const int width = GlobalStripWidthDip(tokens_);
    if (tab_strip_delegate_ != nullptr) {
        tab_strip_delegate_->SetPreferredSize(CefSize(width, height));
    }
    if (tab_strip_ != nullptr) {
        tab_strip_->SetSize(CefSize(width, height));
        tab_strip_->Layout();
    }
}

void BrowserChrome::SetSidebarCollection(const SidebarCollectionSnapshot& snapshot) {
    CEF_REQUIRE_UI_THREAD();
    sidebar_collection_ = snapshot;
    SetTabStripEntries(snapshot.tabs);
    UpdateBookmarkStatusRow();
}

void BrowserChrome::UpdateBookmarkStatusRow() {
    CEF_REQUIRE_UI_THREAD();
    if (bookmark_status_row_ == nullptr) {
        return;
    }
    const std::optional<BookmarkStatusSnapshot>& status = sidebar_collection_.bookmark_status;
    bookmark_status_row_->SetVisible(status.has_value());
    if (status.has_value()) {
        // A failure is warning-colored; a success notice is neutral, so the two read differently.
        bookmark_status_text_->SetText(status->text);
        bookmark_status_text_->SetTooltipText(status->text);
        const BookmarkStatusColors colors = BookmarkStatusRowColors(tokens_, status->ok);
        bookmark_status_text_->SetEnabledTextColors(colors.text.argb);
        bookmark_status_retry_->SetVisible(status->retryable);
        bookmark_status_retry_->SetEnabledTextColors(colors.retry.argb);
        bookmark_status_dismiss_->SetEnabledTextColors(colors.dismiss.argb);
        for (const CefRefPtr<CefLabelButton>& button :
             {bookmark_status_text_, bookmark_status_retry_, bookmark_status_dismiss_}) {
            button->SetBackgroundColor(colors.row.argb);
        }
        bookmark_status_row_->SetBackgroundColor(colors.row.argb);
    }
    sidebar_->Layout();
}

namespace {
bool FavoriteHovered(const CefRefPtr<CefButton>& button) {
    const cef_button_state_t state = button->GetState();
    return state == CEF_BUTTON_STATE_HOVERED || state == CEF_BUTTON_STATE_PRESSED;
}
}  // namespace

void BrowserChrome::AddFavoriteSections() {
    CEF_REQUIRE_UI_THREAD();
    favorite_block_height_dip_ = 0;
    favorite_block_children_ = 0;
    const SidebarCollectionSnapshot& collection = sidebar_collection_;
    const std::vector<FavoriteEntrySnapshot>& globals = collection.global_favorites;
    const std::vector<FavoriteEntrySnapshot>& spaces = collection.space_favorites;
    // Ruling a: min(6, count) icons then "+N"; the plate and gap shrink to fit the width.
    const GlobalStripLayout layout = ComputeGlobalStripLayout(
        globals.size(), GlobalStripContentWidthDip(tokens_));
    const int plate = layout.plate_dip;
    const int header_row = GlobalHeaderRowHeightDip();
    const std::optional<CefRefPtr<CefImage>> fallback_icon =
        icon_catalog_.Load(ChromeIcon::kLocation, FallbackFaviconIconTone(), ChromeIconSize::k16);

    if (GlobalHeaderRowVisible(layout, collection.add_current_page_available, tokens_.look)) {
        global_header_row_ = CefPanel::CreatePanel(new PanelDelegate(this, CefSize(0, header_row)));
        global_header_row_->SetID(static_cast<int>(ChromeViewId::kGlobalFavoritesHeaderRow));
        CefBoxLayoutSettings row_settings;
        row_settings.horizontal = static_cast<int>(true);
        row_settings.between_child_spacing = 0;
        CefRefPtr<CefBoxLayout> row_layout = global_header_row_->SetToBoxLayout(row_settings);
        global_header_ = CefLabelButton::CreateLabelButton(
            button_delegate_, GlobalFavoritesHeaderTitle(tokens_.look));
        global_header_->SetID(static_cast<int>(ChromeViewId::kGlobalFavoritesHeader));
        global_header_->SetFocusable(false);
        global_header_->SetInkDropEnabled(false);
        global_header_->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
        global_header_->SetMinimumSize(CefSize(0, NativeSectionHeaderHeightDip()));
        global_header_->SetAccessibleName("Global favorites section");
        global_header_->SetFontList(SectionHeaderFontList(tokens_));
        global_header_row_->AddChildView(global_header_);
        row_layout->SetFlexForView(global_header_, 1);
        if (collection.add_current_page_available) {
            CefRefPtr<CollectionButtonDelegate> delegate = new CollectionButtonDelegate(
                this, CollectionButtonAction::kAddCurrentPageAsGlobalFavorite, 0);
            tab_button_delegates_.push_back(delegate);
            global_add_ = CefLabelButton::CreateLabelButton(delegate, "");
            global_add_->SetID(static_cast<int>(ChromeViewId::kGlobalFavoritesAdd));
            global_add_->SetAccessibleName(std::string(AddGlobalFavoriteAccessibleName()));
            global_add_->SetTooltipText(std::string(AddGlobalFavoriteAccessibleName()));
            global_add_->SetFocusable(true);
            global_add_->SetInkDropEnabled(false);
            global_add_->SetMinimumSize(CefSize(header_row, header_row));
            if (const std::optional<CefRefPtr<CefImage>> plus = icon_catalog_.Load(
                    ChromeIcon::kPlus, ChromeIconTone::kSecondary, ChromeIconSize::k16);
                plus.has_value()) {
                SetAllStateImages(global_add_, *plus);
            }
            global_header_row_->AddChildView(global_add_);
        }
        tab_strip_->AddChildView(global_header_row_);
        favorite_block_height_dip_ += header_row;
        favorite_block_children_ += 1;
    }

    if (GlobalStripVisible(layout)) {
        // The keyboard focus ring is drawn just outside the icon and the strip clips it, so the
        // strip keeps a ring-wide inset on every side and the ring is centred on the plate.
        const bool tiles = tokens_.look != LookPreset::kNative;
        const int tile_height = tiles ? kFavoriteTileHeightDip : plate;
        const int strip_height = tile_height + 2 * kStripFocusInsetDip;
        global_strip_ = CefPanel::CreatePanel(new PanelDelegate(this, CefSize(0, strip_height)));
        global_strip_->SetID(static_cast<int>(ChromeViewId::kGlobalFavoritesStrip));
        CefBoxLayoutSettings strip_settings;
        strip_settings.horizontal = static_cast<int>(true);
        strip_settings.between_child_spacing = tiles ? tokens_.spacing_2_dip : layout.gap_dip;
        strip_settings.inside_border_insets = CefInsets(kStripFocusInsetDip, kStripFocusInsetDip,
                                                        kStripFocusInsetDip, kStripFocusInsetDip);
        strip_settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
        CefRefPtr<CefBoxLayout> strip_layout = global_strip_->SetToBoxLayout(strip_settings);
        tab_strip_->AddChildView(global_strip_);
        favorite_block_height_dip_ += strip_height;
        favorite_block_children_ += 1;
        for (std::size_t index = 0; index < layout.icons; ++index) {
            const FavoriteEntrySnapshot& entry = globals[index];
            const std::string name =
                GlobalFavoriteAccessibleName(entry.title, index + 1, globals.size());
            CefRefPtr<CollectionButtonDelegate> delegate = new CollectionButtonDelegate(
                this, CollectionButtonAction::kActivateGlobalFavorite, index);
            tab_button_delegates_.push_back(delegate);
            CefRefPtr<CefLabelButton> icon = CefLabelButton::CreateLabelButton(delegate, "");
            icon->SetID(static_cast<int>(ChromeViewId::kGlobalFavoriteIcon));
            icon->SetAccessibleName(name);
            icon->SetTooltipText(name);
            icon->SetFocusable(true);
            icon->SetInkDropEnabled(false);
            icon->SetMinimumSize(CefSize(plate, tile_height));
            icon->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
            if (entry.favicon != nullptr) {
                SetAllStateImages(icon, entry.favicon);
            } else if (fallback_icon.has_value()) {
                SetAllStateImages(icon, *fallback_icon);
            }
            global_strip_->AddChildView(icon);
            if (tiles) strip_layout->SetFlexForView(icon, 1);
        }
        if (layout.hidden > 0) {
            CefRefPtr<CollectionButtonDelegate> delegate = new CollectionButtonDelegate(
                this, CollectionButtonAction::kShowMoreGlobalFavorites, 0);
            tab_button_delegates_.push_back(delegate);
            CefRefPtr<CefLabelButton> more = CefLabelButton::CreateLabelButton(
                delegate, MoreGlobalFavoritesLabel(layout.hidden));
            more->SetID(static_cast<int>(ChromeViewId::kGlobalFavoritesMore));
            more->SetAccessibleName(MoreGlobalFavoritesAccessibleName(layout.hidden));
            more->SetTooltipText(MoreGlobalFavoritesAccessibleName(layout.hidden));
            more->SetFocusable(true);
            more->SetInkDropEnabled(false);
            more->SetMinimumSize(CefSize(plate, tile_height));
            more->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
            global_strip_->AddChildView(more);
            if (tiles) strip_layout->SetFlexForView(more, 1);
        }
    }

    if (!spaces.empty()) {
        const std::string title = SpaceFavoritesHeaderTitle(tokens_.look, ActiveSpaceHeaderName());
        favorites_section_header_ =
            AddSectionHeader(title, ChromeViewId::kFavoritesSectionHeader, title + " section");
        const int row_height = SpaceFavoriteRowHeightDip(tokens_.look, tokens_.density);
        const std::optional<CefRefPtr<CefImage>> fallback = icon_catalog_.Load(
            ChromeIcon::kLocation, FallbackFaviconIconTone(), ChromeIconSize::k16);
        for (std::size_t index = 0; index < spaces.size(); ++index) {
            const FavoriteEntrySnapshot& entry = spaces[index];
            CefRefPtr<CollectionButtonDelegate> delegate = new CollectionButtonDelegate(
                this, CollectionButtonAction::kActivateSpaceFavorite, index);
            tab_button_delegates_.push_back(delegate);
            CefRefPtr<CefLabelButton> row =
                CefLabelButton::CreateLabelButton(delegate, entry.title);
            row->SetID(static_cast<int>(ChromeViewId::kSpaceFavoriteRow));
            row->SetAccessibleName(SpaceFavoriteAccessibleName(entry.title));
            row->SetTooltipText(entry.title);
            row->SetFocusable(true);
            row->SetInkDropEnabled(false);
            row->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
            row->SetMinimumSize(CefSize(0, row_height));
            row->SetFontList(FontList(
                13, entry.displayed ? ChromeFontWeight::kMedium : ChromeFontWeight::kRegular));
            row->SetEnabledTextColors(FavoriteTextColor(tokens_).argb);
            if (entry.favicon != nullptr) {
                SetAllStateImages(row, entry.favicon);
            } else if (fallback.has_value()) {
                SetAllStateImages(row, *fallback);
            }
            tab_strip_->AddChildView(row);
            space_favorite_rows_.push_back(row);
        }
        favorite_block_height_dip_ += static_cast<int>(spaces.size()) * row_height;
        favorite_block_children_ += static_cast<int>(spaces.size());
    }
}

std::vector<std::pair<CefRefPtr<CefButton>, bool>> BrowserChrome::FavoriteSurfaces() const {
    std::vector<std::pair<CefRefPtr<CefButton>, bool>> surfaces;
    const std::vector<FavoriteEntrySnapshot>& globals = sidebar_collection_.global_favorites;
    const std::vector<FavoriteEntrySnapshot>& spaces = sidebar_collection_.space_favorites;
    if (global_add_ != nullptr) {
        surfaces.emplace_back(global_add_, false);
    }
    if (global_strip_ != nullptr) {
        std::size_t icon = 0;
        for (std::size_t child = 0; child < global_strip_->GetChildViewCount(); ++child) {
            const CefRefPtr<CefView> view = global_strip_->GetChildViewAt(static_cast<int>(child));
            const CefRefPtr<CefButton> button = view->AsButton();
            if (button == nullptr) {
                continue;
            }
            bool displayed = false;
            if (view->GetID() == static_cast<int>(ChromeViewId::kGlobalFavoriteIcon)) {
                displayed = icon < globals.size() && globals[icon].displayed;
                ++icon;
            }
            surfaces.emplace_back(button, displayed);
        }
    }
    for (std::size_t index = 0; index < space_favorite_rows_.size() && index < spaces.size();
         ++index) {
        surfaces.emplace_back(space_favorite_rows_[index], spaces[index].displayed);
    }
    for (std::size_t index = 0; index < collapsed_favorite_buttons_.size(); ++index) {
        // The rail lists every global favorite, then every space favorite.
        const FavoriteEntrySnapshot* entry = nullptr;
        if (index < globals.size()) {
            entry = &globals[index];
        } else if (index - globals.size() < spaces.size()) {
            entry = &spaces[index - globals.size()];
        }
        surfaces.emplace_back(collapsed_favorite_buttons_[index],
                              entry != nullptr && entry->displayed);
    }
    return surfaces;
}

bool BrowserChrome::IsFavoriteTile(const CefRefPtr<CefButton>& button) const {
    const int id = button->GetID();
    return tokens_.look != LookPreset::kNative &&
           (id == static_cast<int>(ChromeViewId::kGlobalFavoriteIcon) ||
            id == static_cast<int>(ChromeViewId::kGlobalFavoritesMore));
}

// The one fill of a favorite: the button paints it and the corner patches follow it. A tile is
// visible at rest too; a row or a plain icon takes a fill only when it matters.
ArgbColor BrowserChrome::FavoriteSurfaceColor(const CefRefPtr<CefButton>& button,
                                              bool displayed) const {
    const bool hovered = FavoriteHovered(button);
    if (!displayed && !hovered && IsFavoriteTile(button)) {
        return MixColor(tokens_.canvas, tokens_.selected, 0.5);
    }
    return FavoriteFillColor(tokens_, displayed, hovered);
}

void BrowserChrome::ApplyFavoriteVisuals() {
    CEF_REQUIRE_UI_THREAD();
    for (const auto& [button, displayed] : FavoriteSurfaces()) {
        button->SetBackgroundColor(FavoriteSurfaceColor(button, displayed).argb);
    }
}

// Re-asserts the favorites' ink. Runs from the theme path only (ApplyCollectionTheme), never from
// hover: it reloads tinted glyphs. What it paints is FavoriteInkPlan, which the style tests pin.
void BrowserChrome::ApplyFavoriteInk() {
    CEF_REQUIRE_UI_THREAD();
    const auto set_text = [](const CefRefPtr<CefLabelButton>& button, ArgbColor color) {
        for (const cef_button_state_t state :
             {CEF_BUTTON_STATE_NORMAL, CEF_BUTTON_STATE_HOVERED, CEF_BUTTON_STATE_PRESSED}) {
            button->SetTextColor(state, color.argb);
        }
        button->SetEnabledTextColors(color.argb);
    };
    const auto tinted = [this](ArgbColor color) {
        return icon_catalog_.LoadTinted(ChromeIcon::kLocation, color, ChromeIconSize::k16);
    };
    for (const FavoriteInkEntry& entry : FavoriteInkPlan(tokens_)) {
        switch (entry.target) {
            case FavoriteInkTarget::kRowText:
                for (const CefRefPtr<CefLabelButton>& row : space_favorite_rows_) {
                    set_text(row, entry.color);
                }
                break;
            case FavoriteInkTarget::kMoreText:
                if (global_strip_ != nullptr) {
                    for (std::size_t child = 0; child < global_strip_->GetChildViewCount();
                         ++child) {
                        const CefRefPtr<CefView> view =
                            global_strip_->GetChildViewAt(static_cast<int>(child));
                        if (view->GetID() == static_cast<int>(ChromeViewId::kGlobalFavoritesMore)) {
                            set_text(view->AsButton()->AsLabelButton(), entry.color);
                        }
                    }
                }
                break;
            case FavoriteInkTarget::kAddGlyph:
                if (global_add_ != nullptr) {
                    if (const auto plus = icon_catalog_.LoadTinted(
                            ChromeIcon::kPlus, entry.color, ChromeIconSize::k16);
                        plus.has_value()) {
                        SetAllStateImages(global_add_, *plus);
                    }
                }
                break;
            case FavoriteInkTarget::kFallbackGlyph:
                if (const auto fallback = tinted(entry.color); fallback.has_value()) {
                    // Favorites without a favicon show the generic glyph for the current theme.
                    const auto& globals = sidebar_collection_.global_favorites;
                    const auto& spaces = sidebar_collection_.space_favorites;
                    for (std::size_t index = 0;
                         index < space_favorite_rows_.size() && index < spaces.size(); ++index) {
                        if (spaces[index].favicon == nullptr) {
                            SetAllStateImages(space_favorite_rows_[index], *fallback);
                        }
                    }
                    if (global_strip_ != nullptr) {
                        std::size_t icon = 0;
                        for (std::size_t child = 0; child < global_strip_->GetChildViewCount();
                             ++child) {
                            const CefRefPtr<CefView> view =
                                global_strip_->GetChildViewAt(static_cast<int>(child));
                            if (view->GetID() !=
                                static_cast<int>(ChromeViewId::kGlobalFavoriteIcon)) {
                                continue;
                            }
                            if (icon < globals.size() && globals[icon].favicon == nullptr) {
                                SetAllStateImages(view->AsButton()->AsLabelButton(), *fallback);
                            }
                            ++icon;
                        }
                    }
                    for (std::size_t index = 0; index < collapsed_favorite_buttons_.size();
                         ++index) {
                        const FavoriteEntrySnapshot* fav = nullptr;
                        if (index < globals.size()) {
                            fav = &globals[index];
                        } else if (index - globals.size() < spaces.size()) {
                            fav = &spaces[index - globals.size()];
                        }
                        if (fav != nullptr && fav->favicon == nullptr) {
                            SetAllStateImages(collapsed_favorite_buttons_[index], *fallback);
                        }
                    }
                }
                break;
        }
    }
    if (collapsed_favorite_separator_wrapper_ != nullptr) {
        collapsed_favorite_separator_wrapper_->SetBackgroundColor(
            ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kRail).argb);
        collapsed_favorite_separator_->SetBackgroundColor(
            ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kHairline).argb);
    }
}

void BrowserChrome::AddCollapsedFavorites() {
    CEF_REQUIRE_UI_THREAD();
    collapsed_favorite_buttons_.clear();
    collapsed_favorite_separator_wrapper_ = nullptr;
    collapsed_favorite_separator_ = nullptr;
    const std::vector<FavoriteEntrySnapshot>& globals = sidebar_collection_.global_favorites;
    const std::vector<FavoriteEntrySnapshot>& spaces = sidebar_collection_.space_favorites;
    const int button = kCollapsedRailButtonDip;
    const std::optional<CefRefPtr<CefImage>> fallback_icon =
        icon_catalog_.Load(ChromeIcon::kLocation, FallbackFaviconIconTone(), ChromeIconSize::k16);
    // Each icon carries its own scope's name: a space favorite is never announced as global.
    const auto add_icon = [&](CollectionButtonAction action, std::size_t index,
                              const FavoriteEntrySnapshot& entry, ChromeViewId id,
                              const std::string& name) {
        CefRefPtr<CollectionButtonDelegate> delegate =
            new CollectionButtonDelegate(this, action, index);
        collapsed_tab_delegates_.push_back(delegate);
        CefRefPtr<CefLabelButton> icon = CefLabelButton::CreateLabelButton(delegate, "");
        icon->SetID(static_cast<int>(id));
        icon->SetAccessibleName(name);
        icon->SetTooltipText(name);
        icon->SetFocusable(true);
        icon->SetInkDropEnabled(false);
        icon->SetMinimumSize(CefSize(button, button));
        if (entry.favicon != nullptr) {
            SetAllStateImages(icon, entry.favicon);
        } else if (fallback_icon.has_value()) {
            SetAllStateImages(icon, *fallback_icon);
        }
        collapsed_tab_list_->AddChildView(icon);
        collapsed_favorite_buttons_.push_back(icon);
    };
    for (std::size_t index = 0; index < globals.size(); ++index) {
        add_icon(CollectionButtonAction::kActivateGlobalFavorite, index, globals[index],
                 ChromeViewId::kCollapsedRailGlobalFavorite,
                 GlobalFavoriteAccessibleName(globals[index].title, index + 1, globals.size()));
    }
    if (CollapsedRailSeparatorVisible(globals.size(), !spaces.empty() || !tab_entries_.empty())) {
        // The hairline between the global icons and everything below them.
        CefRefPtr<SurfacePanelDelegate> wrapper_delegate = new SurfacePanelDelegate(
            this, SurfaceSlot::kRail, CefSize(button, kCollapsedRailSeparatorHeightDip),
            CefSize(button, kCollapsedRailSeparatorHeightDip),
            CefSize(button, kCollapsedRailSeparatorHeightDip));
        surface_delegates_.push_back(wrapper_delegate);
        collapsed_favorite_separator_wrapper_ = CefPanel::CreatePanel(wrapper_delegate);
        collapsed_favorite_separator_wrapper_->SetID(
            static_cast<int>(ChromeViewId::kCollapsedRailSeparator));
        collapsed_favorite_separator_wrapper_->SetToBoxLayout(CenteredLayout());
        const CefSize line(kCollapsedRailSeparatorWidthDip, DividerHeight(tokens_));
        CefRefPtr<SurfacePanelDelegate> line_delegate =
            new SurfacePanelDelegate(this, SurfaceSlot::kHairline, line, line, line);
        surface_delegates_.push_back(line_delegate);
        collapsed_favorite_separator_ = CefPanel::CreatePanel(line_delegate);
        collapsed_favorite_separator_->SetID(
            static_cast<int>(ChromeViewId::kCollapsedRailSeparator));
        collapsed_favorite_separator_wrapper_->AddChildView(collapsed_favorite_separator_);
        collapsed_tab_list_->AddChildView(collapsed_favorite_separator_wrapper_);
    }
    for (std::size_t index = 0; index < spaces.size(); ++index) {
        add_icon(CollectionButtonAction::kActivateSpaceFavorite, index, spaces[index],
                 ChromeViewId::kCollapsedRailSpaceFavorite,
                 SpaceFavoriteAccessibleName(spaces[index].title));
    }
}

bool BrowserChrome::FocusGlobalFavoriteIcon(std::size_t index) {
    CEF_REQUIRE_UI_THREAD();
    if (global_strip_ == nullptr) {
        return false;
    }
    std::size_t icon = 0;
    for (std::size_t child = 0; child < global_strip_->GetChildViewCount(); ++child) {
        const CefRefPtr<CefView> view = global_strip_->GetChildViewAt(static_cast<int>(child));
        if (view->GetID() != static_cast<int>(ChromeViewId::kGlobalFavoriteIcon)) {
            continue;
        }
        if (icon++ == index) {
            view->RequestFocus();
            return true;
        }
    }
    return false;
}

bool BrowserChrome::FocusNewTab() {
    CEF_REQUIRE_UI_THREAD();
    // The collapsed rail and the expanded tab list are never drawn together; take whichever
    // "+" is on screen.
    for (const CefRefPtr<CefLabelButton>& button : {new_tab_button_, collapsed_new_tab_button_}) {
        if (button != nullptr && button->IsDrawn()) {
            button->RequestFocus();
            return true;
        }
    }
    return false;
}

void BrowserChrome::SetTabStripEntries(const std::vector<TabStripEntrySnapshot>& entries) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    if (rename_field_ != nullptr) {
        // The rows are rebuilt under the person's fingers (a title loaded): keep what they typed.
        rename_text_ = rename_field_->GetText().ToString();
        rename_delegate_->Detach();
        rename_field_ = nullptr;
    }
    for (const CefRefPtr<CollectionButtonDelegate>& delegate : tab_button_delegates_) {
        delegate->Detach();
    }
    tab_button_delegates_.clear();
    tab_entry_views_.clear();
    tab_entries_ = entries;
    sidebar_collection_.tabs = entries;
    group_kicker_panels_.clear();
    group_kickers_.clear();
    workspace_headers_.clear();
    favorites_section_header_ = nullptr;
    tabs_section_header_ = nullptr;
    new_tab_button_ = nullptr;
    global_header_ = nullptr;
    global_header_row_ = nullptr;
    global_add_ = nullptr;
    global_strip_ = nullptr;
    space_favorite_rows_.clear();
    tab_strip_->RemoveAllChildViews();

    const bool native = tokens_.look == LookPreset::kNative;
    // The global strip and the current space's favorites come first, then the tabs header, then
    // the tabs (pinned or not). The header sits before the first tab row (spec §6): a pinned tab
    // never reads as a favorite, and no header trails an empty list.
    AddFavoriteSections();
    const bool favorites_precede = FavoritesPrecedeTabs(sidebar_collection_.global_favorites.size(),
                                                        sidebar_collection_.space_favorites.size());
    if (TabsHeaderBeforeFirstRow(tokens_.look, favorites_precede, !entries.empty())) {
        const std::string title = TabsHeaderTitle(tokens_.look, ActiveSpaceHeaderName());
        tabs_section_header_ =
            AddSectionHeader(title, ChromeViewId::kTabsSectionHeader, title + " section");
    }
    const int row_height = RowHeight();
    const std::optional<CefRefPtr<CefImage>> fallback_icon =
        icon_catalog_.Load(ChromeIcon::kLocation, FallbackFaviconIconTone(), ChromeIconSize::k16);
    const std::optional<CefRefPtr<CefImage>> close_icon =
        icon_catalog_.Load(ChromeIcon::kClose, ChromeIconTone::kSecondary, ChromeIconSize::k13);
    const std::optional<CefRefPtr<CefImage>> pin_icon =
        icon_catalog_.Load(ChromeIcon::kPin, ChromeIconTone::kSecondary, ChromeIconSize::k13);
    // Building a row can already report a button state change (a disabled kicker does), which runs
    // RefreshRowHover. The rows are published only when every one has its buttons.
    std::vector<TabEntryViews> entry_views(entries.size());
    for (const auto [index, header] : WorkspaceRows(entries)) {
        const TabStripEntrySnapshot& entry = entries[index];
        const int indent = TabRowIndentDip(entry, tokens_.density);
        if (header) {
            AddWorkspaceHeader(entry, index);
        }
        if (!entry.folded && native && NeedsGroupKicker(entries, index)) {
            // The branch label is its own line above the run, indented like the child rows.
            CefRefPtr<CefPanel> panel = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
            panel->SetID(static_cast<int>(ChromeViewId::kTabGroupKicker));
            CefBoxLayoutSettings panel_settings;
            panel_settings.horizontal = static_cast<int>(true);
            panel_settings.between_child_spacing = 0;
            panel_settings.inside_border_insets = CefInsets(0, indent, 0, 0);
            CefRefPtr<CefBoxLayout> panel_layout = panel->SetToBoxLayout(panel_settings);
            CefRefPtr<CefLabelButton> kicker =
                CefLabelButton::CreateLabelButton(button_delegate_, entry.group_label);
            kicker->SetFocusable(false);
            kicker->SetEnabled(false);
            kicker->SetInkDropEnabled(false);
            kicker->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
            kicker->SetMinimumSize(CefSize(0, GroupedTabKickerHeightDip()));
            kicker->SetAccessibleName(entry.group_label + " branch");
            kicker->SetFontList(FontList(GroupedTabKickerFontPx(), ChromeFontWeight::kRegular));
            panel->AddChildView(kicker);
            panel_layout->SetFlexForView(kicker, 1);
            tab_strip_->AddChildView(panel);
            group_kicker_panels_.push_back(panel);
            group_kickers_.push_back(kicker);
        }
        TabEntryViews views;
        // The row is the outline (hairline when selected, rail otherwise); the inner
        // panel is the fill that carries the favicon, title, and trailing control.
        views.row = CefPanel::CreatePanel(new PanelDelegate(this, CefSize(0, row_height)));
        views.row->SetID(static_cast<int>(ChromeViewId::kTabStripEntry));
        CefRefPtr<CefBoxLayout> outline_layout = views.row->SetToBoxLayout(OutlinedLayout(0));
        views.inner = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
        CefBoxLayoutSettings row_settings;
        row_settings.horizontal = static_cast<int>(true);
        row_settings.between_child_spacing = 0;
        row_settings.inside_border_insets = CefInsets(0, indent, 0, 0);
        CefRefPtr<CefBoxLayout> row_layout = views.inner->SetToBoxLayout(row_settings);
        views.row->AddChildView(views.inner);
        outline_layout->SetFlexForView(views.inner, 1);
        const int slot = row_height;

        views.favicon = CefLabelButton::CreateLabelButton(button_delegate_, "");
        views.favicon->SetID(static_cast<int>(ChromeViewId::kTabStripEntryFavicon));
        views.favicon->SetAccessibleName(entry.favicon != nullptr || entry.fallback_icon.has_value()
                                             ? "Tab favicon"
                                             : "Tab favicon placeholder");
        views.favicon->SetFocusable(false);
        views.favicon->SetMinimumSize(CefSize(slot, slot));
        views.favicon_is_page = entry.favicon != nullptr;
        if (entry.favicon != nullptr) {
            views.favicon_source = entry.favicon;
        } else if (entry.fallback_icon.has_value()) {
            const std::optional<CefRefPtr<CefImage>> semantic_icon = icon_catalog_.Load(
                *entry.fallback_icon, ChromeIconTone::kSecondary, ChromeIconSize::k16);
            if (semantic_icon.has_value()) {
                views.favicon_source = *semantic_icon;
            }
        } else if (fallback_icon.has_value()) {
            views.favicon_source = *fallback_icon;
        }
        views.inner->AddChildView(views.favicon);

        CefRefPtr<CollectionButtonDelegate> title_delegate =
            new CollectionButtonDelegate(this, CollectionButtonAction::kActivateTab, index);
        tab_button_delegates_.push_back(title_delegate);
        views.title =
            CefLabelButton::CreateLabelButton(title_delegate, TruncateCollectionTitle(entry.title));
        views.title->SetID(static_cast<int>(ChromeViewId::kTabStripEntryTitle));
        views.title->SetAccessibleName(TabEntryAccessibleName(entry));
        views.title->SetTooltipText(entry.page_title.empty() ? entry.title : entry.page_title);
        views.title->SetFocusable(true);
        views.title->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_LEFT);
        views.title->SetMinimumSize(CefSize(tokens_.spacing_6_dip * 2, slot));
        views.title->SetFontList(
            FontList(13, entry.active ? ChromeFontWeight::kMedium : ChromeFontWeight::kRegular));
        if (indent > 0 && tokens_.density == Density::kCompact) {
            // The favicon and close cells keep their own padding, so the title can give its up.
            views.title->SetInsets(CefInsets());
        }
        views.inner->AddChildView(views.title);
        row_layout->SetFlexForView(views.title, 1);
        if (entry.renaming) {
            views.title->SetVisible(false);
            AddRenameField(entry, views.inner, row_layout, slot);
        }

        if (entry.sound != TabSoundIndicator::kNone) {
            CefRefPtr<CollectionButtonDelegate> sound_delegate = new CollectionButtonDelegate(
                this, CollectionButtonAction::kToggleTabSound, index);
            tab_button_delegates_.push_back(sound_delegate);
            views.sound = CefLabelButton::CreateLabelButton(sound_delegate, "");
            views.sound->SetID(static_cast<int>(ChromeViewId::kTabStripEntrySound));
            views.sound->SetAccessibleName(TabSoundAccessibleName(entry));
            const bool muted = entry.sound == TabSoundIndicator::kMuted;
            views.sound->SetTooltipText(muted ? "Unmute tab" : "Mute tab");
            views.sound->SetFocusable(true);
            views.sound->SetInkDropEnabled(false);
            views.sound->SetInsets(CefInsets());
            views.sound->SetMinimumSize(CefSize(kTabSoundButtonDip, slot));
            const std::optional<CefRefPtr<CefImage>> glyph =
                icon_catalog_.Load(muted ? ChromeIcon::kSoundOff : ChromeIcon::kSoundOn,
                                   ChromeIconTone::kSecondary, ChromeIconSize::k15);
            if (glyph.has_value()) {
                views.sound_source = *glyph;
            }
            views.inner->AddChildView(views.sound);
        }

        // Regular tabs close; pinned tabs unpin (Arc keeps pinned tabs until
        // they are explicitly released).
        CefRefPtr<CollectionButtonDelegate> close_delegate = new CollectionButtonDelegate(
            this,
            entry.pinned ? CollectionButtonAction::kUnpinTab : CollectionButtonAction::kCloseTab,
            index);
        tab_button_delegates_.push_back(close_delegate);
        views.close = CefLabelButton::CreateLabelButton(close_delegate, "");
        views.close->SetID(static_cast<int>(ChromeViewId::kTabStripEntryClose));
        views.close->SetAccessibleName(entry.pinned ? "Unpin tab: " + entry.title
                                                    : TabCloseAccessibleName(entry));
        views.close->SetTooltipText(entry.pinned ? "Unpin tab" : "Close tab");
        views.close->SetFocusable(true);
        views.close->SetMinimumSize(CefSize(slot, slot));
        const std::optional<CefRefPtr<CefImage>>& trailing = entry.pinned ? pin_icon : close_icon;
        if (trailing.has_value()) {
            views.trailing_source = *trailing;
        } else {
            views.close->SetText(entry.pinned ? "-" : "\xC3\x97");
        }
        views.inner->AddChildView(views.close);

        for (const CefRefPtr<CefLabelButton>& button : {views.favicon, views.title, views.close}) {
            // Hover is drawn into the edge images (RefreshRowHover); the square ink drop would
            // show through the rounded fill.
            button->SetInkDropEnabled(false);
        }

        entry_views[index] = views;
        views.row->SetVisible(!entry.folded || entry.renaming);
        tab_strip_->AddChildView(views.row);
    }
    tab_entry_views_ = std::move(entry_views);
    new_tab_hovered_ = false;
    new_tab_button_ = AddNewTabRow();
    UpdateTabStripPreferredSize();
    RebuildCollapsedTabs();
    ApplyCollectionTheme();
    // Tab, space and sidebar changes move the patched rows without any pointer activity.
    PushCornerPatches();
    if (rename_field_ != nullptr) {
        const auto renamed = std::ranges::find_if(entries, &TabStripEntrySnapshot::renaming);
        const bool fresh = !rename_text_.has_value();
        SetTextfieldText(rename_field_, fresh ? renamed->title : *rename_text_);
        rename_field_->RequestFocus();
        if (fresh) {
            rename_field_->SelectAll(false);
        }
    } else {
        rename_text_.reset();
    }
}

void BrowserChrome::RebuildCollapsedTabs() {
    for (const CefRefPtr<CollectionButtonDelegate>& delegate : collapsed_tab_delegates_) {
        delegate->Detach();
    }
    collapsed_tab_delegates_.clear();
    collapsed_tab_views_.clear();
    collapsed_tab_list_->RemoveAllChildViews();
    collapsed_pinned_separator_ = nullptr;
    collapsed_pinned_separator_wrapper_ = nullptr;
    collapsed_new_tab_button_ = nullptr;
    AddCollapsedFavorites();

    const CollapsedRailTabLayout layout = CollapsedRailLayout(tab_entries_);
    const std::optional<CefRefPtr<CefImage>> fallback_icon =
        icon_catalog_.Load(ChromeIcon::kLocation, FallbackFaviconIconTone(), ChromeIconSize::k16);
    const int button = kCollapsedRailButtonDip;
    for (std::size_t position = 0; position < layout.order.size(); ++position) {
        if (position == layout.separator_before) {
            // Pinned tabs end here; the same hairline as the bottom group's.
            CefRefPtr<SurfacePanelDelegate> wrapper_delegate = new SurfacePanelDelegate(
                this, SurfaceSlot::kRail, CefSize(button, kCollapsedRailSeparatorHeightDip),
                CefSize(button, kCollapsedRailSeparatorHeightDip),
                CefSize(button, kCollapsedRailSeparatorHeightDip));
            surface_delegates_.push_back(wrapper_delegate);
            collapsed_pinned_separator_wrapper_ = CefPanel::CreatePanel(wrapper_delegate);
            collapsed_pinned_separator_wrapper_->SetID(
                static_cast<int>(ChromeViewId::kCollapsedRailSeparator));
            collapsed_pinned_separator_wrapper_->SetToBoxLayout(CenteredLayout());
            const CefSize line(kCollapsedRailSeparatorWidthDip, DividerHeight(tokens_));
            CefRefPtr<SurfacePanelDelegate> line_delegate =
                new SurfacePanelDelegate(this, SurfaceSlot::kHairline, line, line, line);
            surface_delegates_.push_back(line_delegate);
            collapsed_pinned_separator_ = CefPanel::CreatePanel(line_delegate);
            collapsed_pinned_separator_->SetID(
                static_cast<int>(ChromeViewId::kCollapsedRailSeparator));
            collapsed_pinned_separator_wrapper_->AddChildView(collapsed_pinned_separator_);
            collapsed_tab_list_->AddChildView(collapsed_pinned_separator_wrapper_);
        }
        const std::size_t source = layout.order[position];
        const TabStripEntrySnapshot& entry = tab_entries_[source];
        CollapsedTabViews views;
        views.source_index = source;
        // The row is the outline (hairline when active, rail otherwise); the inner panel is
        // the fill: the same language as the expanded selected tab row.
        views.row = CefPanel::CreatePanel(new PanelDelegate(this, CefSize(button, button)));
        views.row->SetID(static_cast<int>(ChromeViewId::kCollapsedRailTab));
        CefRefPtr<CefBoxLayout> outline_layout = views.row->SetToBoxLayout(OutlinedLayout(0));
        views.inner = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
        CefBoxLayoutSettings inner_settings;
        inner_settings.horizontal = static_cast<int>(true);
        inner_settings.between_child_spacing = 0;
        CefRefPtr<CefBoxLayout> inner_layout = views.inner->SetToBoxLayout(inner_settings);
        views.row->AddChildView(views.inner);
        outline_layout->SetFlexForView(views.inner, 1);

        CefRefPtr<CollectionButtonDelegate> delegate =
            new CollectionButtonDelegate(this, CollectionButtonAction::kActivateTab, source);
        collapsed_tab_delegates_.push_back(delegate);
        views.button = CefLabelButton::CreateLabelButton(delegate, "");
        views.button->SetID(static_cast<int>(ChromeViewId::kCollapsedRailTab));
        views.button->SetAccessibleName(TabEntryAccessibleName(entry));
        views.button->SetTooltipText(CollapsedRailTabTooltip(entry));
        views.button->SetFocusable(true);
        views.button->SetInkDropEnabled(false);
        views.button->SetMinimumSize(CefSize(button, button));
        views.favicon_is_page = entry.favicon != nullptr;
        if (entry.favicon != nullptr) {
            views.favicon_source = entry.favicon;
        } else if (entry.fallback_icon.has_value()) {
            const std::optional<CefRefPtr<CefImage>> semantic_icon = icon_catalog_.Load(
                *entry.fallback_icon, ChromeIconTone::kSecondary, ChromeIconSize::k16);
            if (semantic_icon.has_value()) {
                views.favicon_source = *semantic_icon;
            }
        } else if (fallback_icon.has_value()) {
            views.favicon_source = *fallback_icon;
        }
        views.inner->AddChildView(views.button);
        inner_layout->SetFlexForView(views.button, 1);

        collapsed_tab_views_.push_back(views);
        collapsed_tab_list_->AddChildView(views.row);
    }
    // The "+" New tab icon comes after the tab favicons, at the end of the rail's list.
    collapsed_new_tab_hovered_ = false;
    collapsed_new_tab_button_ = AddCollapsedNewTab();
    UpdateCollapsedTabListSize();
}

void BrowserChrome::OnTabListViewportChanged() {
    CEF_REQUIRE_UI_THREAD();
    UpdateTabStripPreferredSize();
    UpdateCollapsedTabListSize();
    const CefRefPtr<CefView> expanded = tab_list_scroll_.get();
    for (const CefRefPtr<CefView>& view : {expanded, collapsed_tab_scroll_}) {
        if (view != nullptr) {
            view->InvalidateLayout();
        }
    }
    PushCornerPatches();
}

void BrowserChrome::UpdateCollapsedTabListSize() {
    const std::size_t separators = (collapsed_pinned_separator_wrapper_ != nullptr ? 1 : 0) +
                                   (collapsed_favorite_separator_wrapper_ != nullptr ? 1 : 0);
    const std::size_t new_tab_icons = collapsed_new_tab_button_ != nullptr ? 1 : 0;
    const std::size_t buttons =
        tab_entries_.size() + collapsed_favorite_buttons_.size() + new_tab_icons;
    const int height = CollapsedRailListHeightDip(buttons, separators) +
                       static_cast<int>(new_tab_icons) * kCollapsedRailNewTabPadDip;
    if (collapsed_tab_list_delegate_ != nullptr) {
        collapsed_tab_list_delegate_->SetPreferredSize(CefSize(kCollapsedRailButtonDip, height));
    }
    if (collapsed_tab_list_ != nullptr) {
        collapsed_tab_list_->SetSize(CefSize(kCollapsedRailButtonDip, height));
        collapsed_tab_list_->Layout();
    }
}

void BrowserChrome::RebuildCollapsedSpaces() {
    for (const CefRefPtr<CollectionButtonDelegate>& delegate : collapsed_space_delegates_) {
        delegate->Detach();
    }
    collapsed_space_delegates_.clear();
    collapsed_space_views_.clear();
    collapsed_space_list_->RemoveAllChildViews();
    for (std::size_t index = 0; index < space_entries_.size(); ++index) {
        const SpaceSwitcherEntrySnapshot& entry = space_entries_[index];
        CollapsedSpaceViews views;
        views.source_index = index;
        CefRefPtr<CollectionButtonDelegate> delegate =
            new CollectionButtonDelegate(this, CollectionButtonAction::kActivateSpace, index);
        collapsed_space_delegates_.push_back(delegate);
        views.button = CefLabelButton::CreateLabelButton(delegate, "");
        views.button->SetID(static_cast<int>(ChromeViewId::kCollapsedRailSpace));
        views.button->SetAccessibleName(SpaceEntryAccessibleName(entry));
        views.button->SetTooltipText(CollapsedRailSpaceTooltip(entry));
        views.button->SetFocusable(true);
        views.button->SetInkDropEnabled(true);
        views.button->SetMinimumSize(
            CefSize(kCollapsedRailButtonDip, kCollapsedRailSpaceButtonHeightDip));
        collapsed_space_views_.push_back(views);
        collapsed_space_list_->AddChildView(views.button);
    }
}

void BrowserChrome::SetSpaceSwitcherEntries(
    const std::vector<SpaceSwitcherEntrySnapshot>& entries) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    for (const CefRefPtr<CollectionButtonDelegate>& delegate : space_button_delegates_) {
        delegate->Detach();
    }
    space_button_delegates_.clear();
    space_entry_views_.clear();
    space_entries_ = entries;
    space_switcher_->RemoveAllChildViews();

    const bool native = tokens_.look == LookPreset::kNative;
    const BrowserChrome::NativeSwitcherMetrics switcher = BrowserChrome::NativeSwitcherSizes();
    const int pill_height = native ? switcher.segment_dip : RowHeight();
    ClassicSpaceRowMetrics classic{};
    if (!native && !entries.empty()) {
        int active = 0;
        for (std::size_t index = 0; index < entries.size(); ++index) {
            if (entries[index].active) active = static_cast<int>(index);
        }
        classic = ClassicSpaceRow(GlobalStripContentWidthDip(tokens_), tokens_.control_height_dip,
                                  static_cast<int>(entries.size()), active);
        const int control = tokens_.control_height_dip;
        switcher_balance_delegate_->SetPreferredSize(CefSize(control, control));
        switcher_balance_->SetVisible(classic.balanced);
        CefBoxLayoutSettings chips = CollectionLayout(tokens_);
        chips.horizontal = static_cast<int>(true);
        chips.between_child_spacing = classic.gap_dip;
        chips.main_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
        space_switcher_->SetToBoxLayout(chips);
    }
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const SpaceSwitcherEntrySnapshot& entry = entries[index];
        const bool native_icon = native && !entry.icon_id.empty();
        SpaceEntryViews views;
        views.row = CefPanel::CreatePanel(new PanelDelegate(this, CefSize(0, pill_height)));
        views.row->SetID(static_cast<int>(ChromeViewId::kSpaceSwitcherEntry));
        CefRefPtr<CefBoxLayout> outline_layout =
            views.row->SetToBoxLayout(OutlinedLayout(kHairlineDip));
        views.inner = CefPanel::CreatePanel(new PanelDelegate(this, CefSize()));
        CefBoxLayoutSettings pill_settings;
        pill_settings.horizontal = static_cast<int>(true);
        pill_settings.between_child_spacing = tokens_.spacing_1_dip;
        pill_settings.inside_border_horizontal_spacing =
            native_icon ? kHairlineDip : (native ? tokens_.spacing_2_dip : 0);
        pill_settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
        CefRefPtr<CefBoxLayout> pill_layout = views.inner->SetToBoxLayout(pill_settings);
        views.row->AddChildView(views.inner);
        // Native segments share the track equally; Arc and Graphite chips keep their own width.
        if (native) {
            outline_layout->SetFlexForView(views.inner, 1);
        }

        CefRefPtr<CollectionButtonDelegate> name_delegate =
            new CollectionButtonDelegate(this, CollectionButtonAction::kActivateSpace, index);
        space_button_delegates_.push_back(name_delegate);
        views.name = CefLabelButton::CreateLabelButton(
            name_delegate, SpaceSegmentLabel(entry, entries.size(), tokens_.look));
        views.name->SetID(static_cast<int>(ChromeViewId::kSpaceSwitcherEntryName));
        views.name->SetAccessibleName(SpaceEntryAccessibleName(entry));
        views.name->SetTooltipText(entry.name);
        views.name->SetFocusable(true);
        views.name->SetInkDropEnabled(true);
        if (native) {
            views.name->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
        }
        views.name->SetFontList(
            FontList(12, entry.active ? ChromeFontWeight::kMedium : ChromeFontWeight::kRegular));
        views.name->SetMinimumSize(
            CefSize(pill_height - 2 * kHairlineDip - 2 * tokens_.spacing_2_dip,
                    pill_height - 2 * kHairlineDip));
        if (!native) {
            const CefSize chip(classic.chip_dip - 2 * kHairlineDip, pill_height - 2 * kHairlineDip);
            views.name->SetMinimumSize(chip);
            views.name->SetMaximumSize(chip);
            // A label button's own side insets would crop the icon of a shrunk chip.
            views.name->SetInsets(CefInsets());
            views.name->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER);
        }
        if (!native) {
            const int position = static_cast<int>(index);
            const int end = classic.first + classic.shown;
            views.row->SetVisible(position >= classic.first && position < end);
            const bool before = classic.first > 0 && position == classic.first;
            const bool after =
                end < static_cast<int>(entries.size()) && position == end - 1;
            if ((before || after) && !entry.active) {
                views.more_marker = true;
                views.name->SetText(before ? "\u2039" : "\u203a");
                views.name->SetTooltipText("More spaces: " + entry.name);
                // SetText replaced the accessible name with the bare arrow.
                views.name->SetAccessibleName("More spaces: " + entry.name);
            }
        }
        views.inner->AddChildView(views.name);
        // Native labels fill their segment so the selected surface covers the whole cell.
        if (native) {
            pill_layout->SetFlexForView(views.name, 1);
        }

        space_entry_views_.push_back(views);
        space_switcher_->AddChildView(views.row);
        if (native) {
            if (CefRefPtr<CefBoxLayout> track = space_switcher_->GetLayout()->AsBoxLayout()) {
                track->SetFlexForView(views.row, 1);
            }
        }
    }
    // A rename changes both scope headers in place.
    const std::string space_name = ActiveSpaceHeaderName();
    if (favorites_section_header_ != nullptr) {
        const std::string title = SpaceFavoritesHeaderTitle(tokens_.look, space_name);
        favorites_section_header_->SetText(title);
        favorites_section_header_->SetAccessibleName(title + " section");
    }
    if (tabs_section_header_ != nullptr) {
        const std::string title = TabsHeaderTitle(tokens_.look, space_name);
        tabs_section_header_->SetText(title);
        tabs_section_header_->SetAccessibleName(title + " section");
    }
    RebuildCollapsedSpaces();
    ApplyCollectionTheme();
    sidebar_->Layout();
    collapsed_rail_->Layout();
    // Tab, space and sidebar changes move the patched rows without any pointer activity.
    PushCornerPatches();
}

// A view added since the last pass is left 1 DIP wide by Layout() alone, which works from the
// sizes it computed before the view had its flex.
void BrowserChrome::RelayoutContent() {
    browser_content_->InvalidateLayout();
    browser_content_->Layout();
}

void BrowserChrome::AttachBrowserView(CefRefPtr<CefBrowserView> browser_view) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || browser_view == nullptr) {
        return;
    }
    // Leaving split view tears the second pane and divider down even when the
    // surviving view is the one already attached. The divider panel itself is
    // kept for the next split, only removed from the view tree.
    if (split_view_ != nullptr && browser_view->IsSame(split_view_)) {
        // The former second pane becomes the single view. It stays in the tree: removing and
        // re-adding a young CefBrowserView can crash CEF. The other pane and the divider leave.
        if (browser_view_ != nullptr) {
            browser_content_->RemoveChildView(browser_view_);
        }
        browser_content_->RemoveChildView(split_divider_);
        browser_view_ = split_view_;
        split_view_ = nullptr;
        browser_view_->SetID(static_cast<int>(ChromeViewId::kBrowserView));
        if (browser_content_layout_ != nullptr) {
            browser_content_layout_->SetFlexForView(browser_view_, 1);
        }
        RelayoutContent();
        return;
    }
    if (split_view_ != nullptr) {
        browser_content_->RemoveChildView(split_view_);
        split_view_ = nullptr;
        browser_content_->RemoveChildView(split_divider_);
    }
    if (browser_view_ != nullptr && browser_view->IsSame(browser_view_)) {
        RelayoutContent();
        return;
    }
    if (browser_view_ != nullptr) {
        browser_content_->RemoveChildView(browser_view_);
    }
    browser_view_ = browser_view;
    browser_view_->SetID(static_cast<int>(ChromeViewId::kBrowserView));
    browser_content_->AddChildView(browser_view_);
    if (browser_content_layout_ != nullptr) {
        browser_content_layout_->SetFlexForView(browser_view_, 1);
    }
    RelayoutContent();
}

void BrowserChrome::AttachSplitBrowserViews(CefRefPtr<CefBrowserView> first,
                                            CefRefPtr<CefBrowserView> second) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || first == nullptr || second == nullptr || first->IsSame(second)) {
        return;
    }
    // Keep the first pane in place when it is already the attached single view. Removing and
    // immediately re-adding a newly created CefBrowserView can crash CEF while OnAfterCreated is
    // still settling it. The divider panel is reused across splits.
    const bool first_already_attached = browser_view_ != nullptr && browser_view_->IsSame(first);
    if (first_already_attached && split_view_ != nullptr && split_view_->IsSame(second)) {
        // The same pair is already attached: neither pane (nor the divider) is removed.
        const int flex = SplitFlexForRatio(split_ratio_);
        if (browser_content_layout_ != nullptr) {
            browser_content_layout_->SetFlexForView(browser_view_, flex);
            browser_content_layout_->SetFlexForView(split_view_, 100 - flex);
        }
        RelayoutContent();
        return;
    }
    if (split_view_ != nullptr) {
        browser_content_->RemoveChildView(split_view_);
        split_view_ = nullptr;
    }
    if (split_divider_ != nullptr) {
        browser_content_->RemoveChildView(split_divider_);
    }
    if (browser_view_ != nullptr && !first_already_attached) {
        browser_content_->RemoveChildView(browser_view_);
    }
    if (split_divider_ == nullptr) {
        CefRefPtr<SurfacePanelDelegate> divider_delegate = new SurfacePanelDelegate(
            this, SurfaceSlot::kHairline, CefSize(SplitDividerWidthDip(), 0),
            CefSize(SplitDividerWidthDip(), 0), CefSize(SplitDividerWidthDip(), 0));
        surface_delegates_.push_back(divider_delegate);
        split_divider_ = CefPanel::CreatePanel(divider_delegate);
        split_divider_->SetID(static_cast<int>(ChromeViewId::kSplitDivider));
    }
    browser_view_ = first;
    split_view_ = second;
    // Both panes announce as the browser view region; the divider sits between
    // them in the live snapshot only.
    browser_view_->SetID(static_cast<int>(ChromeViewId::kBrowserView));
    split_view_->SetID(static_cast<int>(ChromeViewId::kBrowserView));
    const int first_flex = SplitFlexForRatio(split_ratio_);
    if (!first_already_attached) {
        browser_content_->AddChildView(browser_view_);
    }
    browser_content_->AddChildView(split_divider_);
    browser_content_->AddChildView(split_view_);
    if (browser_content_layout_ != nullptr) {
        browser_content_layout_->SetFlexForView(browser_view_, first_flex);
        browser_content_layout_->SetFlexForView(split_divider_, 0);
        browser_content_layout_->SetFlexForView(split_view_, 100 - first_flex);
    }
    RelayoutContent();
}

void BrowserChrome::SetSplitRatio(double ratio) {
    CEF_REQUIRE_UI_THREAD();
    split_ratio_ = std::clamp(ratio, SplitRatioMin(), SplitRatioMax());
    if (split_view_ == nullptr || browser_content_layout_ == nullptr) {
        return;
    }
    const int first_flex = SplitFlexForRatio(split_ratio_);
    browser_content_layout_->SetFlexForView(browser_view_, first_flex);
    browser_content_layout_->SetFlexForView(split_view_, 100 - first_flex);
    RelayoutContent();
}

void BrowserChrome::SetPageFullscreen(CefRefPtr<CefBrowserView> page) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    page_fullscreen_ = page != nullptr;
    rail_host_->SetVisible(rail_visible_ && !page_fullscreen_);
    toolbar_->SetVisible(tokens_.look == LookPreset::kNative &&
                         (!start_surface_ || address_editing_) && !page_fullscreen_);
    agent_panel_->SetVisible(agent_panel_open_ && !page_fullscreen_);
    root_delegate_->SetAgentPanelOpen(agent_panel_open_ && !page_fullscreen_);
    if (split_view_ != nullptr) {
        for (const CefRefPtr<CefBrowserView>& view : {browser_view_, split_view_}) {
            view->SetVisible(!page_fullscreen_ || view->IsSame(page));
        }
        split_divider_->SetVisible(!page_fullscreen_);
        browser_content_->Layout();
    }
    ApplyLayoutTokens();
    root_delegate_->OnLayoutChanged(root_, root_->GetBounds());
    PushCornerPatches();
}

void BrowserChrome::OnNavigationChanged(const NavigationSnapshot& snapshot) {
    CEF_REQUIRE_UI_THREAD();
    if (!detached_) {
        ProjectNavigation(snapshot);
    }
}

void BrowserChrome::SetStartSurface(bool start) {
    start_surface_ = start;
    if (detached_ || tokens_.look != LookPreset::kNative) return;
    const bool show = (!start || address_editing_) && !page_fullscreen_;
    if (toolbar_->IsVisible() == show) return;
    toolbar_->SetVisible(show);
    root_delegate_->OnLayoutChanged(root_, root_->GetBounds());
    PushCornerPatches();
}

void BrowserChrome::OnAddressChanged(const AddressBarSnapshot& snapshot) {
    CEF_REQUIRE_UI_THREAD();
    if (!detached_) {
        ProjectAddress(snapshot);
    }
}

void BrowserChrome::ApplyTheme(ChromeTokens tokens) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    tokens_ = tokens;
    root_delegate_->SetTokens(tokens_);
    ApplyLookStructure();
    ApplyDensity();
    ApplyLayoutTokens();
    ApplyControlTheme();
    ApplySiteSearch();
    rail_delegate_->SetFixedWidth(sidebar_expanded_ ? tokens_.rail_width_dip : 0);
    root_delegate_->OnLayoutChanged(root_, root_->GetBounds());
    // Native's address patch carries the toolbar color, so a theme change repaints it now.
    PushCornerPatches();
}

std::string BrowserChrome::FontList(int size_px, ChromeFontWeight weight) const {
    return FontListForTokens(tokens_, size_px, weight);
}

void BrowserChrome::ApplyLookStructure() {
    CEF_REQUIRE_UI_THREAD();
    const bool native = tokens_.look == LookPreset::kNative;
    const AddressPlateStyle address_style = AddressPlateStyleFor(tokens_);
    if (applied_look_ != tokens_.look) {
        // Index of `child` among `parent`'s children, for putting a view back in its Arc place.
        // A missing child is a broken view tree: fail here rather than re-parent at index 0.
        const auto index_of = [](const CefRefPtr<CefPanel>& parent,
                                 const CefRefPtr<CefView>& child) {
            for (std::size_t i = 0; i < parent->GetChildViewCount(); ++i) {
                if (parent->GetChildViewAt(static_cast<int>(i))->IsSame(child)) {
                    return static_cast<int>(i);
                }
            }
            CHECK(false) << "view is not a child of the parent it is restored to";
            return -1;
        };
        if (native) {
            sidebar_->RemoveChildView(navigation_row_);
            sidebar_->RemoveChildView(address_row_);
            toolbar_content_->AddChildViewAt(navigation_row_, 0);
            toolbar_content_->AddChildViewAt(address_row_, 1);
            rail_footer_->RemoveChildView(downloads_button_);
            toolbar_content_->AddChildViewAt(downloads_button_, 2);  // before Share
            // Native: the segments and the three buttons move into the switcher row, and the
            // footer stacks that row over the Agent entry. kDivider is the footer's hairline,
            // immediately above this panel.
            sidebar_->RemoveChildView(switcher_row_);
            switcher_row_->RemoveChildView(switcher_balance_);
            switcher_row_->RemoveChildView(space_switcher_);
            switcher_row_->RemoveChildView(new_space_button_);
            for (const CefRefPtr<CefLabelButton>& button : {tabs_button_, settings_button_}) {
                rail_footer_->RemoveChildView(button);
            }
            switcher_row_->AddChildView(space_switcher_);
            switcher_row_->AddChildView(new_space_button_);
            switcher_row_->AddChildView(tabs_button_);
            switcher_row_->AddChildView(settings_button_);
            rail_footer_->AddChildViewAt(switcher_row_, 0);
            // The Agent button joins its status label and keycap in one row (Arc keeps it alone).
            rail_footer_->RemoveChildView(agent_button_);
            agent_row_->AddChildViewAt(agent_button_, 0);
            rail_footer_->AddChildView(agent_row_);
            CefBoxLayoutSettings agent_row_settings;
            agent_row_settings.horizontal = static_cast<int>(true);
            // The label buttons carry their own side padding; extra gaps would only eat the
            // room the provider name needs.
            agent_row_settings.between_child_spacing = 0;
            agent_row_settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
            agent_row_settings.inside_border_insets =
                CefInsets(0, 0, 0, NativeSwitcherSizes().footer_gap_dip);
            CefRefPtr<CefBoxLayout> agent_row_layout =
                agent_row_->SetToBoxLayout(agent_row_settings);
            // The "Agent" label keeps its natural width; the provider name takes the rest.
            agent_row_layout->SetFlexForView(agent_button_, 0);
            agent_row_layout->SetFlexForView(agent_meta_, 0);
            agent_row_layout->SetFlexForView(agent_dot_, 0);
            agent_row_layout->SetFlexForView(agent_spacer_, 1);
            agent_row_layout->SetFlexForView(agent_keycap_, 0);
            CefBoxLayoutSettings footer_settings;
            footer_settings.horizontal = static_cast<int>(false);
            footer_settings.between_child_spacing = NativeSwitcherSizes().footer_gap_dip;
            CefRefPtr<CefBoxLayout> native_footer_layout =
                rail_footer_->SetToBoxLayout(footer_settings);
            // The flex the Arc footer row gave the Agent entry stays on the view (box-layout
            // flex is a view property), and in this vertical footer it would stretch the entry
            // down the whole rail and push the tab list to zero height. Clear it.
            native_footer_layout->SetFlexForView(agent_button_, 0);
            native_footer_layout->SetFlexForView(agent_row_, 0);
            CefBoxLayoutSettings row_settings;
            row_settings.horizontal = static_cast<int>(true);
            row_settings.between_child_spacing = tokens_.spacing_1_dip;
            CefRefPtr<CefBoxLayout> row_layout = switcher_row_->SetToBoxLayout(row_settings);
            row_layout->SetFlexForView(space_switcher_, 1);
            CefBoxLayoutSettings track_settings;
            track_settings.horizontal = static_cast<int>(true);
            track_settings.between_child_spacing = 0;
            const int inset = NativeSwitcherSizes().track_inset_dip;
            track_settings.inside_border_insets = CefInsets(inset, inset, inset, inset);
            space_switcher_->SetToBoxLayout(track_settings);
        } else if (applied_look_ == LookPreset::kNative) {
            toolbar_content_->RemoveChildView(navigation_row_);
            toolbar_content_->RemoveChildView(address_row_);
            toolbar_content_->RemoveChildView(downloads_button_);
            sidebar_->AddChildViewAt(navigation_row_, 0);
            sidebar_->AddChildViewAt(address_row_, 1);
            // Arc and Graphite: the footer row, then the switcher row at the bottom.
            rail_footer_->RemoveChildView(switcher_row_);
            switcher_row_->RemoveChildView(space_switcher_);
            switcher_row_->RemoveChildView(new_space_button_);
            switcher_row_->RemoveChildView(tabs_button_);
            switcher_row_->RemoveChildView(settings_button_);
            // A box-layout flex stays on the view itself across layouts and parents: the
            // switcher row's flex must not make the space bar grow in the rail column.
            // The same holds for the address row, which the Native toolbar row gives flex 1:
            // in the vertical rail it would stretch into a tall empty plate.
            if (CefRefPtr<CefBoxLayout> rail = sidebar_->GetLayout()->AsBoxLayout()) {
                rail->SetFlexForView(navigation_row_, 0);
                rail->SetFlexForView(address_row_, 0);
            }
            agent_row_->RemoveChildView(agent_button_);
            rail_footer_->RemoveChildView(agent_row_);
            rail_footer_->AddChildViewAt(agent_button_, 0);
            rail_footer_->AddChildView(downloads_button_);
            rail_footer_->AddChildView(tabs_button_);
            rail_footer_->AddChildView(settings_button_);
            ArrangeClassicSwitcherRow();
            sidebar_->AddChildViewAt(switcher_row_, index_of(sidebar_, rail_footer_) + 1);
            CefBoxLayoutSettings footer_settings;
            footer_settings.horizontal = static_cast<int>(true);
            footer_settings.between_child_spacing = tokens_.spacing_1_dip / 2;
            // Every footer control is one control height; centering keeps the plate level
            // with them.
            footer_settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
            CefRefPtr<CefBoxLayout> footer_layout = rail_footer_->SetToBoxLayout(footer_settings);
            footer_layout->SetFlexForView(agent_button_, 1);
        }
        applied_look_ = tokens_.look;
        // Rows and segments take their structure at build time: rebuild them for the new look.
        const std::vector<TabStripEntrySnapshot> tabs = tab_entries_;
        const std::vector<SpaceSwitcherEntrySnapshot> spaces = space_entries_;
        SetTabStripEntries(tabs);
        SetSpaceSwitcherEntries(spaces);
    }
    toolbar_->SetVisible(native && (!start_surface_ || address_editing_) && !page_fullscreen_);
    const bool native_idle = native && !address_editing_;
    address_idle_label_->SetVisible(native_idle);
    address_field_->SetVisible(!native_idle);
    address_layout_ = address_row_->SetToBoxLayout(OutlinedLayout(address_style.outline_dip));
    address_layout_->SetFlexForView(address_inner_, 1);
    const int navigation_size = NavigationButtonSize();
    navigation_row_delegate_->SetPreferredSize(
        CefSize(native ? 2 * navigation_size + tokens_.spacing_1_dip : 0, navigation_size));
    address_row_delegate_->SetPreferredSize(CefSize(0, AddressHeight()));
    textfield_delegate_->SetPreferredSize(
        CefSize(tokens_.spacing_6_dip * 4,
                AddressHeight() - address_style.outline_dip * 2 - 2 * kAddressFieldRingGapDip));
    // The holder's insets follow the look too (SetToBoxLayout replaces the layout, so the field
    // and the idle label take their flex again).
    if (CefRefPtr<CefBoxLayout> holder_layout =
            address_field_holder_->SetToBoxLayout(AddressHolderLayoutSettings())) {
        holder_layout->SetFlexForView(address_field_, 1);
        holder_layout->SetFlexForView(address_idle_label_, 1);
    }
    for (const CefRefPtr<CefLabelButton>& button : {back_button_, forward_button_}) {
        button->SetMinimumSize(CefSize(navigation_size, navigation_size));
    }
    ApplyAddressCellSizes(AddressHeight() - address_style.outline_dip * 2);
    // ApplyDensity sizes the footer buttons for Arc and Graphite; Native's Agent entry and
    // switcher buttons have their own sizes.
    const int control = tokens_.control_height_dip;
    if (native) {
        // The fixed height keeps the vertical box layout from stretching the Agent entry down
        // the rail. The divider immediately above this panel supplies the one-DIP hairline.
        const NativeSwitcherMetrics metrics = BrowserChrome::NativeSwitcherSizes();
        const int footer_height = metrics.row_dip + metrics.footer_gap_dip + metrics.agent_dip;
        rail_footer_delegate_->SetPreferredSize(CefSize(0, footer_height));
        downloads_button_->SetMinimumSize(
            CefSize(NativeToolbarButtonDip(), NativeToolbarButtonDip()));
        agent_button_->SetMinimumSize(CefSize(0, metrics.agent_dip));
        agent_meta_->SetMinimumSize(CefSize(0, metrics.agent_dip));
        agent_keycap_->SetMinimumSize(CefSize(0, kAgentKeycapHeightDip));
        for (const CefRefPtr<CefLabelButton>& button :
             {tabs_button_, settings_button_, new_space_button_}) {
            const int size = metrics.button_dip;
            button->SetMinimumSize(CefSize(size, size));
        }
    } else {
        rail_footer_delegate_->SetPreferredSize(CefSize());
        agent_button_->SetMinimumSize(CefSize(0, control));
        downloads_button_->SetMinimumSize(CefSize(control, control));
        for (const CefRefPtr<CefLabelButton>& button :
             {tabs_button_, settings_button_, new_space_button_}) {
            button->SetMinimumSize(CefSize(control, control));
        }
    }
    if (native) {
        if (CefRefPtr<CefBoxLayout> layout = toolbar_content_->GetLayout()->AsBoxLayout()) {
            layout->SetFlexForView(address_row_, 1);
        }
    }
    ApplyAddressIndicators();
}

void BrowserChrome::ArrangeClassicSwitcherRow() {
    switcher_row_->AddChildView(switcher_balance_);
    switcher_row_->AddChildView(space_switcher_);
    switcher_row_->AddChildView(new_space_button_);
    CefBoxLayoutSettings row_settings;
    row_settings.horizontal = static_cast<int>(true);
    row_settings.between_child_spacing = tokens_.spacing_1_dip;
    row_settings.cross_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    CefRefPtr<CefBoxLayout> row_layout = switcher_row_->SetToBoxLayout(row_settings);
    row_layout->SetFlexForView(space_switcher_, 1);
    CefBoxLayoutSettings collection = CollectionLayout(tokens_);
    collection.horizontal = static_cast<int>(true);
    collection.between_child_spacing = tokens_.spacing_1_dip;
    collection.main_axis_alignment = CEF_AXIS_ALIGNMENT_CENTER;
    space_switcher_->SetToBoxLayout(collection);
}

void BrowserChrome::ApplyAddressCellSizes(int height) {
    address_location_icon_->SetMinimumSize(CefSize(kAddressGlyphDip, height));
    reload_button_->SetMinimumSize(CefSize(kAddressCellDip, height));
    reader_button_->SetMinimumSize(CefSize(kAddressCellDip, height));
}

void BrowserChrome::ApplyDensity() {
    const int h = tokens_.control_height_dip;
    if (h == applied_control_height_) {
        return;
    }
    applied_control_height_ = h;
    navigation_row_delegate_->SetPreferredSize(CefSize(0, h));
    address_row_delegate_->SetPreferredSize(CefSize(0, h));
    const int outline = AddressPlateStyleFor(tokens_).outline_dip;
    textfield_delegate_->SetPreferredSize(
        CefSize(tokens_.spacing_6_dip * 4, h - outline * 2 - 2 * kAddressFieldRingGapDip));
    for (const CefRefPtr<CefLabelButton>& button : {back_button_, forward_button_}) {
        button->SetMinimumSize(CefSize(h, h));
    }
    ApplyAddressCellSizes(h - outline * 2);
    agent_button_->SetMinimumSize(CefSize(0, h));
    for (const CefRefPtr<CefLabelButton>& button :
         {tabs_button_, settings_button_, new_space_button_}) {
        button->SetMinimumSize(CefSize(h, h));
    }
    ApplyLookStructure();
    // Rows and pills take their height at construction: rebuild them from the snapshots.
    const std::vector<TabStripEntrySnapshot> tabs = tab_entries_;
    const std::vector<SpaceSwitcherEntrySnapshot> spaces = space_entries_;
    SetTabStripEntries(tabs);
    SetSpaceSwitcherEntries(spaces);
}

void BrowserChrome::ApplyLayoutTokens() {
    CEF_REQUIRE_UI_THREAD();
    CefRect bounds = root_->GetBounds();
    if (bounds.width <= 0 || bounds.height <= 0) {
        bounds = CefRect(0, 0, 1200, 800);
    }
    const DipRect root = {.x = 0, .y = 0, .width = bounds.width, .height = bounds.height};
    const CardInsets content =
        ContentInsets(root, tokens_, sidebar_expanded_, agent_panel_open_, rail_visible_);
    const CardInsets agent =
        AgentPanelInsets(root, tokens_, sidebar_expanded_, full_agent_, rail_visible_);
    const std::string key = std::to_string(tokens_.titlebar_band_dip) + "/" +
                            std::to_string(static_cast<int>(tokens_.sidebar_side)) + "/" +
                            std::to_string(tokens_.control_height_dip) + "/" +
                            std::to_string(tokens_.row_gap_dip) + "/" +
                            std::to_string(tokens_.sidebar_padding_dip) + "/" +
                            std::to_string(content.left) + "," + std::to_string(content.top) + "," +
                            std::to_string(content.right) + "," + std::to_string(content.bottom) +
                            "/" + std::to_string(agent.left) + "," + std::to_string(agent.top) +
                            "," + std::to_string(agent.right) + "," + std::to_string(agent.bottom);
    if (key == layout_key_) {
        return;
    }
    layout_key_ = key;

    rail_layout_ = sidebar_->SetToBoxLayout(RailLayout(tokens_));
    rail_layout_->SetFlexForView(tab_list_scroll_, 1);
    navigation_row_layout_ = navigation_row_->SetToBoxLayout(NavigationRowLayout(tokens_));
    tab_strip_->SetToBoxLayout(TabListLayout(tokens_));

    CefBoxLayoutSettings collapsed_settings;
    collapsed_settings.horizontal = static_cast<int>(false);
    collapsed_settings.between_child_spacing = RailSectionSpacingDip();
    collapsed_settings.inside_border_insets =
        CefInsets(CollapsedRailTopInset(tokens_), 0, tokens_.spacing_3_dip, 0);
    collapsed_layout_ = collapsed_rail_->SetToBoxLayout(collapsed_settings);
    collapsed_layout_->SetFlexForView(collapsed_tab_scroll_, 1);

    browser_content_layout_ = browser_content_->SetToBoxLayout(FloatingCanvasLayout(content));
    if (split_view_ != nullptr) {
        const int first_flex = SplitFlexForRatio(split_ratio_);
        browser_content_layout_->SetFlexForView(browser_view_, first_flex);
        browser_content_layout_->SetFlexForView(split_divider_, 0);
        browser_content_layout_->SetFlexForView(split_view_, 100 - first_flex);
    } else if (browser_view_ != nullptr) {
        browser_content_layout_->SetFlexForView(browser_view_, 1);
    }

    CefBoxLayoutSettings agent_settings;
    agent_settings.horizontal = static_cast<int>(true);
    agent_settings.inside_border_insets =
        CefInsets(agent.top, agent.left, agent.bottom, agent.right);
    agent_panel_layout_ = agent_panel_->SetToBoxLayout(agent_settings);
    if (agent_panel_view_ != nullptr) {
        agent_panel_layout_->SetFlexForView(agent_panel_view_, 1);
    }
    UpdateTabStripPreferredSize();
}

void BrowserChrome::SetSidebarExpanded(bool expanded, bool visible) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    sidebar_expanded_ = expanded;
    rail_visible_ = visible;
    rail_host_->SetVisible(visible && !page_fullscreen_);
    // Exactly one of the two rails takes the rail column; the other leaves layout. Both stay
    // in the view tree, so ViewTreeContract() is unaffected.
    rail_delegate_->SetFixedWidth(expanded ? tokens_.rail_width_dip : 0);
    collapsed_rail_delegate_->SetFixedWidth(expanded ? 0 : kCollapsedRailWidthDip);
    sidebar_->SetVisible(expanded);
    collapsed_rail_->SetVisible(!expanded);
    root_delegate_->SetSidebarExpanded(expanded);
    ApplyLayoutTokens();
    root_delegate_->OnLayoutChanged(root_, root_->GetBounds());
    // Tab, space and sidebar changes move the patched rows without any pointer activity.
    PushCornerPatches();
}

void BrowserChrome::SetAgentPanelView(CefRefPtr<CefView> view) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || view == nullptr || agent_panel_view_ != nullptr) {
        return;
    }
    agent_panel_view_ = view;
    agent_panel_->AddChildView(view);
    CefRefPtr<CefBoxLayout> layout = agent_panel_->GetLayout()->AsBoxLayout();
    if (layout != nullptr) {
        layout->SetFlexForView(view, 1);
    }
}

void BrowserChrome::SetAgentPanelOpen(bool open, bool full) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    agent_panel_open_ = open;
    full_agent_ = open && full;
    content_column_->SetVisible(!full_agent_);
    agent_panel_->SetVisible(open && !page_fullscreen_);
    ApplyRailButtonTheme();
    PushCornerPatches();
    root_delegate_->SetAgentPanelOpen(open && !page_fullscreen_);
    ApplyLayoutTokens();
    root_delegate_->OnLayoutChanged(root_, root_->GetBounds());
}

std::string AgentButtonLabel(const agent::AgentTaskQueue& queue) {
    const agent::AgentTask* live = queue.current();
    if (live != nullptr && live->total > 0) {
        return "Agent \xC2\xB7 " + std::to_string(live->done) + "/" + std::to_string(live->total);
    }
    if (queue.queued_count() > 0) {
        return "Agent \xC2\xB7 " + std::to_string(queue.queued_count()) + " queued";
    }
    return "Agent";
}

void BrowserChrome::SetAgentButtonLabel(std::string label) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || label == agent_button_label_) {
        return;
    }
    agent_button_label_ = std::move(label);
    const std::string& visible =
        tokens_.look == LookPreset::kNative ? std::string("Agent") : agent_button_label_;
    agent_button_->SetText(visible);
    agent_button_->SetAccessibleName(agent_button_label_ == "Agent" ? "Agent panel"
                                                                    : agent_button_label_);
}

void BrowserChrome::SetAgentNeedsYou(bool needs_you) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || needs_you == agent_needs_you_) {
        return;
    }
    agent_needs_you_ = needs_you;
    ApplyRailButtonTheme();
}

// The name fills the room between "Agent" and the status dot. Its width is measured with the
// label's own preferred size, so it is shortened with an ellipsis only when the real text does not
// fit.
void BrowserChrome::FitAgentEntryName() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || tokens_.look != LookPreset::kNative || agent_row_ == nullptr ||
        agent_meta_ == nullptr) {
        return;
    }
    // Room measured from the laid-out row: the name starts where the laid-out button ends and may
    // run until the dot, a gap and the keycap (all at their laid-out sizes) fill the row's right
    // side. Spacer bounds are not used: an overfull row clamps the spacer to 0, which would make
    // the current text look like it fits.
    const int name_left = agent_meta_->GetBounds().x;
    const int row_width = agent_row_->GetBounds().width;
    if (name_left <= 0 || row_width <= 0 || agent_dot_->GetBounds().width <= 0) {
        // Before the first layout nothing has bounds yet; the next pass fits the name.
        return;
    }
    const bool keycap = agent_keycap_->IsVisible();
    if (row_width == agent_fit_row_width_ && agent_meta_text_ == agent_fit_text_ &&
        keycap == agent_fit_keycap_) {
        return;
    }
    const int gap = 0;  // matches the row's between_child_spacing
    const int right_edge = row_width - NativeSwitcherSizes().footer_gap_dip -
                           (keycap ? agent_keycap_->GetPreferredSize().width + gap : 0);
    const int room = right_edge - name_left - 2 * gap - agent_dot_->GetBounds().width;
    // With no text the label is hidden, and setting it would not clear the old name.
    if (agent_meta_text_.empty()) {
        return;
    }
    const std::string fitted =
        FitAgentEntryText(agent_meta_text_, room, [this](std::string_view text) {
            agent_meta_->SetText(std::string(text));
            return agent_meta_->GetPreferredSize().width;
        });
    agent_meta_->SetText(fitted);
    agent_fit_row_width_ = row_width;
    agent_fit_text_ = agent_meta_text_;
    agent_fit_keycap_ = keycap;
}

// Native's Agent entry, right side: the provider name (or queue progress) in secondary text with
// the status dot, and the shortcut keycap. They share the row's fill so hover covers the whole row.
void BrowserChrome::ApplyAgentEntryStatus(ArgbColor row_fill) {
    CEF_REQUIRE_UI_THREAD();
    agent_row_->SetBackgroundColor(row_fill.argb);
    agent_meta_->SetBackgroundColor(row_fill.argb);
    agent_meta_->SetEnabledTextColors(tokens_.text_secondary.argb);
    agent_meta_->SetFontList(FontList(12, ChromeFontWeight::kRegular));
    agent_meta_text_ = AgentEntryMetaText(agent_status_);
    agent_meta_->SetVisible(!agent_meta_text_.empty());
    agent_dot_->SetBackgroundColor(row_fill.argb);
    agent_dot_->SetImage(CEF_BUTTON_STATE_NORMAL,
                         BuildStatusDotImage(AgentStatusDotColor(tokens_, agent_status_.activity)));
    const std::string description = AgentEntryDescription(agent_status_);
    agent_meta_->SetAccessibleName("Agent status: " + description);
    agent_button_->SetAccessibleName("Agent panel");
    agent_keycap_->SetVisible(!agent_shortcut_label_.empty());
    agent_keycap_->SetText(agent_shortcut_label_);
    // Native light uses the stronger keycap plate (NativeKeycapColors); the other looks keep the
    // fill / text_secondary pairing.
    const KeycapColors keycap = tokens_.look == LookPreset::kNative
                                    ? NativeKeycapColors(tokens_)
                                    : KeycapColors{tokens_.fill, tokens_.text_secondary};
    agent_keycap_->SetBackgroundColor(keycap.fill.argb);
    agent_keycap_->SetEnabledTextColors(keycap.text.argb);
    agent_keycap_->SetFontList(FontList(11, ChromeFontWeight::kMedium));
    FitAgentEntryName();
}

void BrowserChrome::SetAgentEntryStatus(AgentEntryStatus status) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || status == agent_status_) {
        return;
    }
    agent_status_ = std::move(status);
    ApplyRailButtonTheme();
    PushCornerPatches();
}

void BrowserChrome::SetAgentShortcutLabel(std::string label) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || label == agent_shortcut_label_) {
        return;
    }
    agent_shortcut_label_ = std::move(label);
    ApplyRailButtonTheme();
    PushCornerPatches();
}

void BrowserChrome::SetUpdateNotice(std::string notice) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || notice == update_notice_) {
        return;
    }
    update_notice_ = std::move(notice);
    const std::string label =
        update_notice_.empty() ? std::string("Settings") : "Settings: " + update_notice_;
    settings_button_->SetTooltipText(label);
    settings_button_->SetAccessibleName(label);
    ApplyRailButtonTheme();
}

void BrowserChrome::BeginAddressEditing() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    if (tokens_.look == LookPreset::kNative) {
        address_editing_ = true;
        SetStartSurface(start_surface_);
        address_idle_label_->SetVisible(false);
        address_field_->SetVisible(true);
    }
    host_->BeginAddressEditing();
    address_field_->RequestFocus();
    ScheduleAddressSelection();
}

void BrowserChrome::Detach() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    detached_ = true;
    host_ = nullptr;
    *alive_ = nullptr;
    root_delegate_->Detach();
    button_delegate_->Detach();
    textfield_delegate_->Detach();
    if (rename_delegate_ != nullptr) {
        rename_delegate_->Detach();
        rename_field_ = nullptr;
    }
    for (const CefRefPtr<CollectionButtonDelegate>& delegate : tab_button_delegates_) {
        delegate->Detach();
    }
    for (const CefRefPtr<CollectionButtonDelegate>& delegate : space_button_delegates_) {
        delegate->Detach();
    }
    for (const CefRefPtr<CollectionButtonDelegate>& delegate : collapsed_tab_delegates_) {
        delegate->Detach();
    }
    for (const CefRefPtr<CollectionButtonDelegate>& delegate : collapsed_space_delegates_) {
        delegate->Detach();
    }
    for (const CefRefPtr<CollectionButtonDelegate>& delegate : status_button_delegates_) {
        delegate->Detach();
    }
    for (const CefRefPtr<SurfacePanelDelegate>& surface_delegate : surface_delegates_) {
        surface_delegate->Detach();
    }
    if (browser_content_ != nullptr) {
        const auto remove_child = [this](const CefRefPtr<CefView>& view) {
            const CefRefPtr<CefView> parent = view != nullptr ? view->GetParentView() : nullptr;
            if (parent != nullptr && parent->IsSame(browser_content_)) {
                browser_content_->RemoveChildView(view);
            }
        };
        remove_child(split_view_);
        remove_child(split_divider_);
        remove_child(browser_view_);
    }
    split_view_ = nullptr;
    split_divider_ = nullptr;
    browser_view_ = nullptr;
    if (agent_panel_view_ != nullptr && agent_panel_ != nullptr) {
        agent_panel_->RemoveChildView(agent_panel_view_);
    }
    agent_panel_view_ = nullptr;
}

void BrowserChrome::HandleButtonPressed(ChromeViewId view_id) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }

    switch (view_id) {
        case ChromeViewId::kBack:
            host_->ExecuteBrowserCommand(BrowserCommand::kBack);
            host_->FocusBrowserView();
            return;
        case ChromeViewId::kForward:
            host_->ExecuteBrowserCommand(BrowserCommand::kForward);
            host_->FocusBrowserView();
            return;
        case ChromeViewId::kReload:
            host_->ExecuteBrowserCommand(BrowserCommand::kReload);
            host_->FocusBrowserView();
            return;
        case ChromeViewId::kReaderButton:
            host_->ExecuteBrowserCommand(BrowserCommand::kToggleReaderMode);
            return;
        case ChromeViewId::kAddressShield:
            host_->OpenBlockerSettings();
            return;
        case ChromeViewId::kAddressAgentDot:
            host_->ToggleAgentPanel();
            return;
        case ChromeViewId::kAddress:
        case ChromeViewId::kAddressIdleLabel:
            BeginAddressEditing();
            return;
        case ChromeViewId::kActiveTab:
            host_->FocusBrowserView();
            return;
        case ChromeViewId::kRailAgentButton:
        case ChromeViewId::kRailAgentMeta:
        case ChromeViewId::kRailAgentKeycap:
            host_->ToggleAgentPanel();
            return;
        case ChromeViewId::kDownloadsButton:
            host_->ExecuteBrowserCommand(BrowserCommand::kShowDownloads);
            return;
        case ChromeViewId::kToolbarShare:
            host_->ExecuteBrowserCommand(BrowserCommand::kCopyTabUrl);
            host_->FocusBrowserView();
            return;
        case ChromeViewId::kRailNewSpaceButton:
            host_->ExecuteBrowserCommand(BrowserCommand::kNewSpace);
            return;
        case ChromeViewId::kRailTabsButton:
            host_->ToggleTabOverview();
            return;
        case ChromeViewId::kRailSettingsButton:
            host_->OpenSettings();
            return;
        default:
            return;
    }
}

namespace {

// Runs a collection action after the button's own press callback has returned: the actions
// rebuild the very rows (and delegates) the pressed button lives in, and destroying a view
// from inside its own event handler is a use-after-free in CEF's event dispatch.
class CollectionActionTask final : public CefTask {
  public:
    CollectionActionTask(std::shared_ptr<BrowserChrome*> alive, CollectionButtonAction action,
                         std::size_t index)
        : alive_(std::move(alive)), action_(action), index_(index) {}

    void Execute() override {
        if (BrowserChrome* chrome = *alive_) {
            chrome->DispatchCollectionAction(action_, index_);
        }
    }

  private:
    std::shared_ptr<BrowserChrome*> alive_;
    CollectionButtonAction action_;
    std::size_t index_;

    IMPLEMENT_REFCOUNTING(CollectionActionTask);
};

}  // namespace

void BrowserChrome::HandleCollectionButtonPressed(CollectionButtonAction action,
                                                  std::size_t index) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    CefPostTask(TID_UI, new CollectionActionTask(alive_, action, index));
}

void BrowserChrome::DispatchCollectionAction(CollectionButtonAction action, std::size_t index) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    switch (action) {
        case CollectionButtonAction::kToggleCollection:
            host_->ToggleCollection(index);
            return;
        case CollectionButtonAction::kActivateTab:
            host_->SelectTab(index);
            return;
        case CollectionButtonAction::kCloseTab:
            host_->CloseTab(index);
            return;
        case CollectionButtonAction::kActivateSpace:
            // The active space's segment opens its menu; any other space is selected.
            if (SpaceSegmentClickFor(index < space_entries_.size() &&
                                     space_entries_[index].active) ==
                SpaceSegmentClick::kOpenMenu) {
                host_->ShowSpaceMenu(index);
            } else {
                host_->SelectSpace(index);
            }
            return;
        case CollectionButtonAction::kNewTab:
            host_->ExecuteBrowserCommand(BrowserCommand::kNewTab);
            return;
        case CollectionButtonAction::kToggleTabSound:
            host_->ToggleTabSoundMuted(index);
            return;
        case CollectionButtonAction::kUnpinTab:
            host_->SetTabPinned(index, false);
            return;
        case CollectionButtonAction::kActivateGlobalFavorite:
            if (index < sidebar_collection_.global_favorites.size()) {
                const FavoriteEntrySnapshot& entry = sidebar_collection_.global_favorites[index];
                host_->ActivateFavoriteFromSidebar(entry.scope, entry.bookmark_id);
            }
            return;
        case CollectionButtonAction::kActivateSpaceFavorite:
            if (index < sidebar_collection_.space_favorites.size()) {
                const FavoriteEntrySnapshot& entry = sidebar_collection_.space_favorites[index];
                host_->ActivateFavoriteFromSidebar(entry.scope, entry.bookmark_id);
            }
            return;
        case CollectionButtonAction::kShowMoreGlobalFavorites:
            host_->OpenMoreGlobalFavorites();
            return;
        case CollectionButtonAction::kAddCurrentPageAsGlobalFavorite:
            host_->AddCurrentPageToGlobalFavorites();
            return;
        case CollectionButtonAction::kRetryBookmarkStatus:
            host_->RetryFailedBookmarkMutation();
            return;
        case CollectionButtonAction::kDismissBookmarkStatus:
            host_->DismissFailedBookmarkStatus();
            return;
    }
}

bool BrowserChrome::HandleAddressKeyEvent(CefRefPtr<CefTextfield> textfield,
                                          const CefKeyEvent& event) {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || event.type != KEYEVENT_RAWKEYDOWN) {
        return false;
    }
    if (event.windows_key_code == kArrowUpKeyCode || event.windows_key_code == kArrowDownKeyCode) {
        return host_->MoveAddressSuggestion(event.windows_key_code == kArrowUpKeyCode ? -1 : 1);
    }
    if (event.windows_key_code == kBackspaceKeyCode && textfield->GetText().empty()) {
        return host_->LeaveSiteSearch();
    }
    if (event.windows_key_code == kReturnKeyCode) {
        if (host_->AcceptAddressSuggestion()) {
            return true;
        }
        const std::string draft = textfield->GetText().ToString();
        host_->SubmitAddressDraft(draft);
        return true;
    }
    if (event.windows_key_code == kEscapeKeyCode) {
        // The first Escape closes the list, the next one gives up the edit.
        if (host_->CloseAddressSuggestions() || host_->LeaveSiteSearch()) {
            return true;
        }
        host_->CancelAddressEditing();
        return true;
    }
    return false;
}

void BrowserChrome::HandleAddressUserAction(CefRefPtr<CefTextfield> textfield) {
    CEF_REQUIRE_UI_THREAD();
    if (!detached_ && address_editing_) {
        host_->OnAddressTextEdited(textfield->GetText().ToString());
    }
}

void BrowserChrome::HandleAddressFocus() {
    CEF_REQUIRE_UI_THREAD();
    if (!detached_) {
        host_->SetAddressFocusRingSuppressed(true);
        host_->BeginAddressEditing();
        UpdateAddressFocusLeadingEdge();
        // The focus-specific inner corner patch completes the ring at both ends. Push it in this
        // event rather than waiting for an unrelated layout or theme-reset callback.
        PushCornerPatches();
        ScheduleAddressSelection();
    }
}

void BrowserChrome::HandleAddressBlur() {
    CEF_REQUIRE_UI_THREAD();
    if (!detached_) {
        host_->SetAddressFocusRingSuppressed(false);
        host_->CancelAddressEditing();
        UpdateAddressFocusLeadingEdge();
        PushCornerPatches();
    }
}

void BrowserChrome::ProjectNavigation(const NavigationSnapshot& snapshot) {
    back_button_->SetEnabled(snapshot.can_go_back);
    forward_button_->SetEnabled(snapshot.can_go_forward);
    reload_button_->SetEnabled(true);
    active_tab_->SetText(snapshot.page_title.empty() ? "Island" : snapshot.page_title);
    active_tab_->SetAccessibleName("Current page");
}

void BrowserChrome::ProjectAddress(const AddressBarSnapshot& snapshot) {
    const bool editing = snapshot.mode != AddressBarMode::kResting;
    address_editing_ = editing;
    SetStartSurface(start_surface_);
    const bool native_idle = tokens_.look == LookPreset::kNative && !editing;
    const std::string& text = editing ? snapshot.edit_text : snapshot.display_text;
    // Native projects the resting address through the label. An empty address shows the placeholder
    // there, in the placeholder colour; the textfield itself keeps its empty text.
    address_idle_showing_placeholder_ = native_idle && snapshot.display_text.empty();
    address_idle_label_->SetText(address_idle_showing_placeholder_
                                     ? std::string(kAddressPlaceholderText)
                                     : snapshot.display_text);
    address_idle_label_->SetEnabledTextColors(
        (address_idle_showing_placeholder_ ? tokens_.text_secondary : tokens_.text).argb);
    address_idle_label_->SetVisible(native_idle);
    address_field_->SetVisible(!native_idle);
    if (AddressFieldNeedsText(address_field_->GetText().ToString(), text,
                              projected_address_text_, editing)) {
        SetTextfieldText(address_field_, text);
    }
    projected_address_text_ = text;
    address_field_->SetReadOnly(!editing);
    if (!editing && tokens_.look != LookPreset::kNative) {
        // CEF leaves the caret at the end after SetText(), which horizontally scrolls an idle
        // Arc/Graphite address field to its URL suffix. Keep the resting field at its start.
        address_field_->SelectRange(CefRange(0, 0));
    }
    if (editing && !address_field_->HasFocus()) {
        address_field_->RequestFocus();
        ScheduleAddressSelection();
    }
    const std::string validation_message = AddressErrorMessage(snapshot.validation_error);
    validation_message_->SetText(validation_message);
    validation_message_->SetAccessibleName(validation_message);
    validation_message_->SetVisible(!validation_message.empty());
    address_field_->SetAccessibleName(
        validation_message.empty() ? "Address" : "Address, invalid: " + validation_message);
    if (!site_chip_name_.empty()) {
        address_field_->SetAccessibleName("Search " + site_chip_name_);
    }
}

void BrowserChrome::ScheduleAddressSelection() {
    CEF_REQUIRE_UI_THREAD();
    CefPostTask(TID_UI, CefCreateClosureTask(base::BindOnce(SelectAllWhenFocused, address_field_)));
}

namespace {

// One posted pass after a burst of theme resets; holds the chrome through the shared
// alive handle so a task outliving the chrome is a no-op.
class ThemeReapplyTask final : public CefTask {
  public:
    explicit ThemeReapplyTask(std::shared_ptr<BrowserChrome*> alive) : alive_(std::move(alive)) {}

    void Execute() override {
        if (BrowserChrome* chrome = *alive_) {
            chrome->ReapplyThemeColors();
        }
    }

  private:
    std::shared_ptr<BrowserChrome*> alive_;

    IMPLEMENT_REFCOUNTING(ThemeReapplyTask);
};

}  // namespace

void BrowserChrome::HandleViewThemeReset() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_ || theme_reapply_pending_) {
        return;
    }
    theme_reapply_pending_ = true;
    CefPostTask(TID_UI, new ThemeReapplyTask(alive_));
}

void BrowserChrome::ReapplyThemeColors() {
    CEF_REQUIRE_UI_THREAD();
    theme_reapply_pending_ = false;
    if (detached_) {
        return;
    }
    ApplyControlTheme();
}

void BrowserChrome::ApplyControlTheme() {
    const ArgbColor background = ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kRoot);
    const ArgbColor rail = ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kRail);
    const ArgbColor browser_content =
        ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kBrowserContent);
    const ArgbColor hairline = ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kHairline);
    const ArgbColor address_well = AddressPlateStyleFor(tokens_).fill;
    const ArgbColor active_page_fill = ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kActivePage);
    const ArgbColor accent = ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kAccent);

    root_->SetBackgroundColor(background.argb);
    sidebar_->SetBackgroundColor(rail.argb);
    browser_content_->SetBackgroundColor(browser_content.argb);
    toolbar_->SetBackgroundColor(tokens_.surface_secondary.argb);
    toolbar_content_->SetBackgroundColor(tokens_.surface_secondary.argb);
    toolbar_hairline_->SetBackgroundColor(tokens_.border.argb);
    // The page card's rounded corners (macOS) show whatever the browser view paints behind them:
    // the canvas, not the toolkit's default.
    for (const CefRefPtr<CefBrowserView>& view : visible_browser_views()) {
        view->SetBackgroundColor(browser_content.argb);
    }
    agent_panel_->SetBackgroundColor(browser_content.argb);
    // Rail-descendant panels are created with no delegate and would otherwise inherit
    // the window's primary background; painting them the rail color keeps the whole
    // column one uniform tinted surface so the floating card separates cleanly.
    navigation_row_->SetBackgroundColor(NavigationRowSurface(tokens_).argb);
    address_row_->SetBackgroundColor(rail.argb);
    tab_strip_->SetBackgroundColor(rail.argb);
    tab_list_scroll_->SetBackgroundColor(rail.argb);
    // Native's track is the `fill` well; its segments sit on it (ApplyCollectionTheme).
    space_switcher_->SetBackgroundColor(
        (tokens_.look == LookPreset::kNative ? tokens_.fill : rail).argb);
    switcher_row_->SetBackgroundColor(rail.argb);
    rail_footer_->SetBackgroundColor(rail.argb);
    spacer_->SetBackgroundColor(rail.argb);
    divider_->SetBackgroundColor(hairline.argb);
    // The address pill's three parts (location glyph, field, reload) share the
    // surface fill; the row around them paints the hairline (accent on focus).
    address_location_icon_->SetBackgroundColor(address_well.argb);
    address_field_->SetBackgroundColor(address_well.argb);
    if (rename_field_ != nullptr) {
        rename_field_->SetBackgroundColor(address_well.argb);
    }
    address_inner_->SetBackgroundColor(address_well.argb);
    address_field_holder_->SetBackgroundColor(address_well.argb);
    reload_button_->SetBackgroundColor(address_well.argb);
    reader_button_->SetBackgroundColor(address_well.argb);
    // Back and Forward are ghost icon buttons: no fill of their own, so only the
    // native hover/pressed ink shows when targeted.
    const ArgbColor navigation_surface = NavigationRowSurface(tokens_);
    back_button_->SetBackgroundColor(navigation_surface.argb);
    forward_button_->SetBackgroundColor(navigation_surface.argb);
    share_button_->SetBackgroundColor(tokens_.surface_secondary.argb);
    ApplyDownloadsButton();
    // The active-page card lifts to the primary surface against the tinted rail.
    active_page_->SetBackgroundColor(active_page_fill.argb);
    active_page_indicator_->SetBackgroundColor(accent.argb);
    UpdateAddressFocusLeadingEdge();
    address_field_->SetFontList(FontList(13, ChromeFontWeight::kRegular));
    address_idle_label_->SetBackgroundColor(address_well.argb);
    address_idle_label_->SetFontList(FontList(13, ChromeFontWeight::kRegular));
    address_idle_label_->SetEnabledTextColors(
        (address_idle_showing_placeholder_ ? tokens_.text_secondary : tokens_.text).argb);
    active_tab_->SetFontList(FontList(13, ChromeFontWeight::kRegular));
    back_button_->SetEnabledTextColors(tokens_.text.argb);
    forward_button_->SetEnabledTextColors(tokens_.text.argb);
    reload_button_->SetEnabledTextColors(tokens_.text.argb);
    reader_button_->SetFontList(FontList(12, ChromeFontWeight::kMedium));
    reader_button_->SetEnabledTextColors(
        (reader_active_ ? tokens_.accent : tokens_.text_secondary).argb);
    reader_button_->SetTextColor(CEF_BUTTON_STATE_DISABLED,
                                 MixColor(tokens_.surface, tokens_.text_secondary, 0.45).argb);
    address_location_icon_->SetEnabledTextColors(tokens_.text_secondary.argb);
    active_page_fallback_favicon_->SetEnabledTextColors(tokens_.text_secondary.argb);
    active_tab_->SetEnabledTextColors(tokens_.text.argb);
    validation_message_->SetEnabledTextColors(tokens_.accent.argb);
    share_button_->SetFontList(FontList(13, ChromeFontWeight::kRegular));
    share_button_->SetEnabledTextColors(tokens_.text_secondary.argb);

    const std::optional<CefRefPtr<CefImage>> back =
        icon_catalog_.Load(ChromeIcon::kBack, NavigationIconTone(), ChromeIconSize::k16);
    const std::optional<CefRefPtr<CefImage>> forward =
        icon_catalog_.Load(ChromeIcon::kForward, NavigationIconTone(), ChromeIconSize::k16);
    const std::optional<CefRefPtr<CefImage>> reload =
        icon_catalog_.Load(ChromeIcon::kReload, NavigationIconTone(), ChromeIconSize::k16);
    const std::optional<CefRefPtr<CefImage>> location =
        icon_catalog_.Load(ChromeIcon::kLocation, AddressLocationIconTone(), ChromeIconSize::k16);
    if (back.has_value()) {
        back_button_->SetImage(CEF_BUTTON_STATE_NORMAL, *back);
    }
    if (forward.has_value()) {
        forward_button_->SetImage(CEF_BUTTON_STATE_NORMAL, *forward);
    }
    if (reload.has_value()) {
        reload_button_->SetImage(CEF_BUTTON_STATE_NORMAL, *reload);
    }
    if (location.has_value()) {
        address_location_icon_->SetImage(CEF_BUTTON_STATE_NORMAL, *location);
        active_page_fallback_favicon_->SetImage(CEF_BUTTON_STATE_NORMAL, *location);
    }
    for (const CefRefPtr<CefLabelButton>& button :
         {back_button_, forward_button_, reload_button_, reader_button_, share_button_}) {
        button->SetInkDropEnabled(true);
    }
    ApplyRailButtonTheme();
    ApplyCollectionTheme();
    ApplyAddressIndicators();
}

void BrowserChrome::ApplyRailButtonTheme() {
    CEF_REQUIRE_UI_THREAD();
    const ArgbColor rail = ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kRail);
    const std::optional<CefRefPtr<CefImage>> plus =
        icon_catalog_.Load(ChromeIcon::kPlus, ChromeIconTone::kSecondary, ChromeIconSize::k16);
    const bool native = tokens_.look == LookPreset::kNative;
    agent_button_->SetText(native ? "Agent" : agent_button_label_);
    // Native's sparkle is recolored to the text color, like its label (the baked glyph tones do not
    // follow the theme). The other looks take the accent only while the panel is open.
    const std::optional<CefRefPtr<CefImage>> sparkles = icon_catalog_.LoadTinted(
        ChromeIcon::kSparkles, native ? tokens_.text : tokens_.text_secondary, ChromeIconSize::k16);
    const std::optional<CefRefPtr<CefImage>> grid =
        icon_catalog_.Load(ChromeIcon::kGrid, ChromeIconTone::kSecondary, ChromeIconSize::k16);
    const std::optional<CefRefPtr<CefImage>> gear = icon_catalog_.Load(
        ChromeIcon::kSettings,
        update_notice_.empty() ? ChromeIconTone::kSecondary : ChromeIconTone::kAccent,
        ChromeIconSize::k16);
    if (grid.has_value()) {
        tabs_button_->SetImage(CEF_BUTTON_STATE_NORMAL, *grid);
    }
    if (gear.has_value()) {
        settings_button_->SetImage(CEF_BUTTON_STATE_NORMAL, *gear);
    }
    for (const CefRefPtr<CefLabelButton>& button :
         {agent_button_, new_space_button_, tabs_button_, settings_button_}) {
        button->SetInkDropEnabled(true);
        button->SetFontList(FontList(13, ChromeFontWeight::kRegular));
        button->SetEnabledTextColors(tokens_.text_secondary.argb);
        button->SetBackgroundColor(rail.argb);
    }
    if (plus.has_value()) {
        new_space_button_->SetImage(CEF_BUTTON_STATE_NORMAL, *plus);
    }
    if (sparkles.has_value()) {
        // Legacy looks use an icon badge while their panel is closed. Native has a dedicated
        // footer status dot, so adding a second badge there is redundant.
        agent_button_->SetImage(CEF_BUTTON_STATE_NORMAL,
                                !native && agent_needs_you_
                                    ? BuildBadgedImage(*sparkles, AgentNeedsYouBadgeColor(tokens_))
                                    : *sparkles);
    }
    // The Agent entry is a neutral plate in every look: hover paints `hover`, an open panel the
    // raised `segment_selected` plate, both with normal text (no accent fill or label). Arc and
    // Graphite rest on the rail; Native rests on the canvas (NativeAgentEntryColors).
    const ArgbColor agent_fill =
        native ? NativeAgentEntryColors(tokens_, agent_panel_open_, agent_hovered_).fill
               : FooterAgentPlate(tokens_, agent_panel_open_, agent_hovered_, rail);
    agent_button_->SetBackgroundColor(agent_fill.argb);
    agent_button_->SetEnabledTextColors(tokens_.text.argb);
    // Set per state as well: the enabled colors alone left this label in the disabled grey.
    for (const cef_button_state_t state :
         {CEF_BUTTON_STATE_NORMAL, CEF_BUTTON_STATE_HOVERED, CEF_BUTTON_STATE_PRESSED}) {
        agent_button_->SetTextColor(state, tokens_.text.argb);
    }
    if (native) {
        ApplyAgentEntryStatus(agent_fill);
    }
}

// Entry rows sit on the rail when inactive; the active tab and space take the
// surface fill with a hairline outline (DESIGN.md §5). Re-asserted here (not through a
// SurfacePanelDelegate) because the tint depends on the entry's active state,
// which changes independently of the theme.
void BrowserChrome::ApplyCollectionTheme() {
    CEF_REQUIRE_UI_THREAD();
    ApplyNewTabVisual(new_tab_button_, new_tab_hovered_);
    ApplyNewTabVisual(collapsed_new_tab_button_, collapsed_new_tab_hovered_);
    ApplyCollapsedRailTheme();
    ApplyFavoriteVisuals();
    ApplyFavoriteInk();
    UpdateBookmarkStatusRow();
    if (global_header_row_ != nullptr) {
        global_header_row_->SetBackgroundColor(tokens_.canvas.argb);
    }
    for (const CefRefPtr<CefLabelButton>& header :
         {global_header_, favorites_section_header_, tabs_section_header_}) {
        if (header != nullptr) {
            header->SetBackgroundColor(tokens_.canvas.argb);
            header->SetEnabledTextColors(tokens_.text_secondary.argb);
            header->SetFontList(SectionHeaderFontList(tokens_));
        }
    }
    for (const CefRefPtr<CefPanel>& panel : group_kicker_panels_) {
        panel->SetBackgroundColor(tokens_.canvas.argb);
    }
    for (const CefRefPtr<CefLabelButton>& kicker : group_kickers_) {
        kicker->SetBackgroundColor(tokens_.canvas.argb);
        kicker->SetTextColor(CEF_BUTTON_STATE_NORMAL, tokens_.text_secondary.argb);
        kicker->SetTextColor(CEF_BUTTON_STATE_DISABLED, tokens_.text_secondary.argb);
        kicker->SetFontList(FontList(GroupedTabKickerFontPx(), ChromeFontWeight::kRegular));
    }
    for (const WorkspaceHeaderView& header : workspace_headers_) {
        ApplyWorkspaceHeaderVisual(header);
    }
    for (std::size_t index = 0; index < tab_entry_views_.size() && index < tab_entries_.size();
         ++index) {
        ApplyTabRowVisual(index);
    }
    for (std::size_t index = 0; index < space_entry_views_.size() && index < space_entries_.size();
         ++index) {
        const SpaceSwitcherEntrySnapshot& entry = space_entries_[index];
        const SpaceEntryViews& views = space_entry_views_[index];
        const EntryColors colors = SpaceChipColors(tokens_, entry.active);
        views.row->SetBackgroundColor(colors.outline.argb);
        views.inner->SetBackgroundColor(colors.fill.argb);
        views.name->SetBackgroundColor(colors.fill.argb);
        views.name->SetEnabledTextColors(colors.title.argb);
        if (views.more_marker) {
            SetAllStateImages(views.name, nullptr);
        } else if (!entry.icon_id.empty()) {
            const ArgbColor icon_color =
                tokens_.look == LookPreset::kNative ? colors.title : entry.color;
            const std::optional<CefRefPtr<CefImage>> icon = icon_catalog_.LoadSpaceIcon(
                entry.icon_id, icon_color,
                tokens_.look == LookPreset::kNative ? ChromeIconSize::k16 : ChromeIconSize::k15);
            SetAllStateImages(views.name, icon.has_value() ? *icon : nullptr);
        } else if (tokens_.look != LookPreset::kNative) {
            SetAllStateImages(views.name,
                              MakeSpaceDotImage(entry.color,
                                                entry.active ? tokens_.text : tokens_.text_secondary,
                                                entry.active));
        } else {
            SetAllStateImages(views.name, nullptr);
        }
    }
    // Arc and Graphite: the space's own icon stands beside its name over the tabs.
    if (tokens_.look != LookPreset::kNative && tabs_section_header_ != nullptr) {
        CefRefPtr<CefImage> image;
        for (const SpaceSwitcherEntrySnapshot& entry : space_entries_) {
            if (!entry.active || entry.icon_id.empty()) continue;
            const std::optional<CefRefPtr<CefImage>> icon = icon_catalog_.LoadSpaceIcon(
                entry.icon_id, tokens_.text_secondary, ChromeIconSize::k15);
            if (icon.has_value()) image = *icon;
        }
        SetAllStateImages(tabs_section_header_, image);
    }
}

void BrowserChrome::ApplyTabRowVisual(std::size_t index) {
    if (index >= tab_entry_views_.size() || index >= tab_entries_.size()) {
        return;
    }
    const TabStripEntrySnapshot& entry = tab_entries_[index];
    const TabEntryViews& views = tab_entry_views_[index];
    // R15: a favorite on screen takes the accent away from the space's active ordinary tab.
    const bool accent_selected = entry.active && !entry.behind_favorite;
    EntryColors colors = TabRowColors(tokens_, accent_selected, entry.pinned);
    if (entry.behind_favorite) {
        colors.title = tokens_.text;
    }
    const ArgbColor bg =
        TabRowFill(tokens_, entry.active, entry.pinned, views.hovered, entry.behind_favorite)
            .value_or(tokens_.canvas);
    const RowColors row_colors =
        ResolveRowColors(tokens_, accent_selected, views.hovered, entry.sleeping);
    views.row->SetBackgroundColor(bg.argb);
    views.inner->SetBackgroundColor(bg.argb);
    views.favicon->SetBackgroundColor(bg.argb);
    views.title->SetBackgroundColor(bg.argb);
    views.close->SetBackgroundColor(bg.argb);
    views.title->SetEnabledTextColors(
        (tokens_.look == LookPreset::kNative
             ? row_colors.title
             : (entry.sleeping ? SleepingTitleColor(colors.title, bg) : colors.title))
            .argb);
    views.close->SetEnabledTextColors(colors.trailing.argb);
    if (views.sound != nullptr) {
        views.sound->SetBackgroundColor(bg.argb);
        if (views.sound_source != nullptr) {
            SetAllStateImages(views.sound, views.sound_source);
        }
    }
    if (views.favicon_source != nullptr) {
        CefRefPtr<CefImage> source = entry.sleeping
                                         ? DimmedImage(views.favicon_source, kSleepingIconAlpha)
                                         : views.favicon_source;
        SetAllStateImages(views.favicon,
                          BuildFaviconImage(source, views.favicon_is_page, tokens_.plate));
    }
    if (views.trailing_source != nullptr) {
        SetAllStateImages(views.close, views.trailing_source);
    }
}

void BrowserChrome::ApplyCollapsedTabVisual(std::size_t position) {
    if (position >= collapsed_tab_views_.size()) {
        return;
    }
    const CollapsedTabViews& views = collapsed_tab_views_[position];
    if (views.source_index >= tab_entries_.size()) {
        return;
    }
    const TabStripEntrySnapshot& entry = tab_entries_[views.source_index];
    const bool accent_selected = entry.active && !entry.behind_favorite;
    EntryColors colors = TabRowColors(tokens_, accent_selected, entry.pinned);
    if (entry.behind_favorite) {
        colors.title = tokens_.text;
    }
    const ArgbColor bg =
        TabRowFill(tokens_, entry.active, entry.pinned, views.hovered, entry.behind_favorite)
            .value_or(tokens_.canvas);
    views.row->SetBackgroundColor(bg.argb);
    views.inner->SetBackgroundColor(bg.argb);
    views.button->SetBackgroundColor(bg.argb);
    const RowColors row_colors =
        ResolveRowColors(tokens_, accent_selected, views.hovered, entry.sleeping);
    views.button->SetEnabledTextColors(
        (tokens_.look == LookPreset::kNative
             ? row_colors.title
             : (entry.sleeping ? SleepingTitleColor(colors.title, bg) : colors.title))
            .argb);
    if (views.favicon_source != nullptr) {
        CefRefPtr<CefImage> source = entry.sleeping
                                         ? DimmedImage(views.favicon_source, kSleepingIconAlpha)
                                         : views.favicon_source;
        CefRefPtr<CefImage> image =
            BuildFaviconImage(source, views.favicon_is_page, tokens_.plate);
        if (entry.sound != TabSoundIndicator::kNone) {
            const std::optional<CefRefPtr<CefImage>> glyph = icon_catalog_.Load(
                entry.sound == TabSoundIndicator::kMuted ? ChromeIcon::kSoundOff
                                                         : ChromeIcon::kSoundOn,
                ChromeIconTone::kSecondary, ChromeIconSize::k13);
            if (glyph.has_value()) {
                image = BadgedImage(image, *glyph, bg);
            }
        }
        SetAllStateImages(views.button, image);
    }
}

namespace {

struct WindowRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

WindowRect InWindow(const CefRefPtr<CefView>& view) {
    CefPoint origin(0, 0);
    view->ConvertPointToWindow(origin);
    const CefSize size = view->GetSize();
    return {origin.x, origin.y, size.width, size.height};
}

bool Contains(const WindowRect& outer, const WindowRect& inner) {
    return inner.x >= outer.x && inner.y >= outer.y &&
           inner.x + inner.width <= outer.x + outer.width &&
           inner.y + inner.height <= outer.y + outer.height;
}

}  // namespace

std::vector<CornerPatch> BrowserChrome::ComputeCornerPatches() const {
    std::vector<CornerPatch> patches;
    if (detached_ || root_ == nullptr) {
        return patches;
    }
    const auto add = [&patches](const WindowRect& rect) {
        if (rect.width > 0 && rect.height > 0) {
            patches.push_back({rect.x, rect.y, rect.width, rect.height, kRowFillRadiusDip});
        }
    };
    const auto filled = [this](const TabStripEntrySnapshot& entry, bool hovered) {
        return TabRowFill(tokens_, entry.active, entry.pinned, hovered, entry.behind_favorite)
            .has_value();
    };
    if (rail_host_->IsVisible()) {
        for (const auto& [button, displayed] : FavoriteSurfaces()) {
            if (FavoriteSurfaceColor(button, displayed).argb != tokens_.canvas.argb) {
                add(InWindow(button));
                if (IsFavoriteTile(button) && !patches.empty()) {
                    patches.back().radius = kFavoriteTileRadiusDip;
                }
            }
        }
    }
    // Native keeps the address field in the content column, which the expanded view hides.
    const WindowRect address =
        (tokens_.look == LookPreset::kNative && (full_agent_ || !toolbar_->IsVisible())) ||
                (tokens_.look != LookPreset::kNative && !rail_visible_)
            ? WindowRect{}
            : InWindow(address_row_);
    // The ring is the outline color between two rounded edges. The inner one is painted first, so
    // the outer patch trims whatever of it reaches past the outline.
    if (address.width > 0 && address_inner_ != nullptr && address_field_ != nullptr &&
        (tokens_.look == LookPreset::kNative || sidebar_expanded_)) {
        const WindowRect plate = InWindow(address_inner_);
        if (const std::optional<CornerPatch> patch = AddressRingCornerPatch(
                tokens_, {.x = plate.x, .y = plate.y, .width = plate.width, .height = plate.height},
                address_field_->HasFocus())) {
            patches.push_back(*patch);
        }
    }
    if (const std::optional<CornerPatch> patch = AddressCornerPatch(
            tokens_,
            {.x = address.x, .y = address.y, .width = address.width, .height = address.height},
            sidebar_expanded_)) {
        patches.push_back(*patch);
    }
    if (site_chip_holder_ != nullptr && !site_chip_name_.empty() && toolbar_ != nullptr &&
        (tokens_.look == LookPreset::kNative ? toolbar_->IsVisible() && !full_agent_
                                             : rail_visible_ && sidebar_expanded_)) {
        const WindowRect chip = InWindow(site_chip_);
        if (chip.width > 0 && chip.height > 0) {
            patches.push_back({.x = chip.x,
                               .y = chip.y,
                               .width = chip.width,
                               .height = chip.height,
                               .radius = kSiteChipRadiusDip,
                               .outside = AddressPlateStyleFor(tokens_).fill});
        }
    }
    if (!rail_host_->IsVisible()) return patches;
    if (tokens_.look != LookPreset::kNative && sidebar_expanded_ &&
        (agent_panel_open_ || agent_hovered_)) {
        // Arc and Graphite: the Agent plate is a square CefLabelButton fill; round it like a row.
        const WindowRect agent = InWindow(agent_button_);
        if (agent.width > 0 && agent.height > 0) {
            patches.push_back({.x = agent.x,
                               .y = agent.y,
                               .width = agent.width,
                               .height = agent.height,
                               .radius = kRowFillRadiusDip});
        }
    }
    if (tokens_.look != LookPreset::kNative && sidebar_expanded_) {
        // The selected space icon's plate is round like a row.
        for (std::size_t index = 0;
             index < space_entry_views_.size() && index < space_entries_.size(); ++index) {
            if (space_entries_[index].active) {
                add(InWindow(space_entry_views_[index].row));
            }
        }
    }
    if (tokens_.look == LookPreset::kNative && sidebar_expanded_) {
        const WindowRect agent = InWindow(agent_row_);
        if (agent_panel_open_ || agent_hovered_) {
            patches.push_back({agent.x, agent.y, agent.width, agent.height, kRowFillRadiusDip});
        }
        const WindowRect keycap = InWindow(agent_keycap_);
        if (keycap.width > 0 && keycap.height > 0 && !agent_shortcut_label_.empty()) {
            patches.push_back(
                {keycap.x, keycap.y, keycap.width, keycap.height, kAgentKeycapRadiusDip,
                 NativeAgentEntryColors(tokens_, agent_panel_open_, agent_hovered_).fill});
        }
        const WindowRect track = InWindow(space_switcher_);
        if (track.width > 0 && track.height > 0) {
            patches.push_back({track.x, track.y, track.width, track.height, kRowFillRadiusDip});
        }
        // The selected segment sits on the track, so its corners are repainted in the track fill.
        for (std::size_t index = 0;
             index < space_entry_views_.size() && index < space_entries_.size(); ++index) {
            if (!space_entries_[index].active) {
                continue;
            }
            const WindowRect segment = InWindow(space_entry_views_[index].row);
            if (segment.width > 0 && segment.height > 0) {
                patches.push_back({segment.x, segment.y, segment.width, segment.height,
                                   kNativeSegmentRadiusDip, tokens_.fill});
            }
        }
    }
    if (sidebar_expanded_) {
        const WindowRect viewport = InWindow(tab_list_scroll_);
        if (new_tab_button_ != nullptr) {
            const WindowRect row = InWindow(new_tab_button_);
            if (Contains(viewport, row)) {
                if (const std::optional<CornerPatch> patch = NewTabCornerPatch(
                        {.x = row.x, .y = row.y, .width = row.width, .height = row.height},
                        new_tab_hovered_)) {
                    patches.push_back(*patch);
                }
            }
        }
        for (const WorkspaceHeaderView& header : workspace_headers_) {
            const WindowRect row = InWindow(header.button);
            if (header.hovered && Contains(viewport, row)) {
                add(row);
            }
        }
        for (std::size_t index = 0; index < tab_entry_views_.size() && index < tab_entries_.size();
             ++index) {
            if (tab_entries_[index].folded ||
                !filled(tab_entries_[index], tab_entry_views_[index].hovered)) {
                continue;
            }
            const WindowRect rect = InWindow(tab_entry_views_[index].row);
            if (Contains(viewport, rect)) {
                add(rect);
            }
        }
    } else {
        const WindowRect viewport = InWindow(collapsed_tab_scroll_);
        if (collapsed_new_tab_button_ != nullptr) {
            const WindowRect button = InWindow(collapsed_new_tab_button_);
            if (Contains(viewport, button)) {
                if (const std::optional<CornerPatch> patch = NewTabCornerPatch(
                        {.x = button.x, .y = button.y, .width = button.width,
                         .height = button.height},
                        collapsed_new_tab_hovered_)) {
                    patches.push_back(*patch);
                }
            }
        }
        for (const CollapsedTabViews& views : collapsed_tab_views_) {
            if (views.source_index >= tab_entries_.size() ||
                !filled(tab_entries_[views.source_index], views.hovered)) {
                continue;
            }
            const WindowRect rect = InWindow(views.row);
            if (Contains(viewport, rect)) {
                add(rect);
            }
        }
    }
    return patches;
}

void BrowserChrome::SetCornerPatchSink(std::function<void(const std::vector<CornerPatch>&)> sink) {
    corner_sink_ = std::move(sink);
    last_patches_.clear();
    PushCornerPatches();
}

bool BrowserChrome::RefreshCornerPatches() {
    if (!corner_sink_ || detached_) {
        return false;
    }
    std::vector<CornerPatch> patches = ComputeCornerPatches();
    if (patches == last_patches_) {
        return false;
    }
    last_patches_ = patches;
    corner_sink_(patches);
    return true;
}

void BrowserChrome::PushCornerPatches() {
    FitAgentEntryName();
    patch_poll_unchanged_ticks_ = 0;
    static_cast<void>(RefreshCornerPatches());
#if defined(__APPLE__)
    // Only macOS has a native overlay to feed. Layout, pointer, tab and space changes wake the
    // poll, which then ticks quickly for a bounded burst and slowly after it.
    SchedulePatchPoll(kPatchPollMs);
#endif
}

int BrowserChrome::CornerPatchPollDelayMs(const CornerPatchPollState& state) {
    return state.continue_polling ? kPatchPollMs : kPatchIdlePollMs;
}

BrowserChrome::CornerPatchPollState BrowserChrome::AdvanceCornerPatchPoll(
    std::size_t unchanged_ticks, bool patches_changed) {
    const std::size_t next = patches_changed ? 0 : unchanged_ticks + 1;
    return {.unchanged_ticks = next, .continue_polling = next < CornerPatchPollUnchangedLimit()};
}

void BrowserChrome::SchedulePatchPoll(int delay_ms) {
    if (patch_poll_pending_ || detached_ || !corner_sink_) {
        return;
    }
    patch_poll_pending_ = true;
    CefPostDelayedTask(TID_UI,
                       CefCreateClosureTask(base::BindOnce(
                           [](std::shared_ptr<BrowserChrome*> alive) {
                               if (BrowserChrome* chrome = *alive) {
                                   chrome->patch_poll_pending_ = false;
                                   const CornerPatchPollState state =
                                       AdvanceCornerPatchPoll(chrome->patch_poll_unchanged_ticks_,
                                                              chrome->RefreshCornerPatches());
                                   chrome->patch_poll_unchanged_ticks_ = state.unchanged_ticks;
                                   chrome->SchedulePatchPoll(CornerPatchPollDelayMs(state));
                               }
                           },
                           alive_)),
                       delay_ms);
}

void BrowserChrome::RefreshRowHover() {
    CEF_REQUIRE_UI_THREAD();
    if (detached_) {
        return;
    }
    const auto over = [](const CefRefPtr<CefLabelButton>& button) {
        const cef_button_state_t state = button->GetState();
        return state == CEF_BUTTON_STATE_HOVERED || state == CEF_BUTTON_STATE_PRESSED;
    };
    for (std::size_t index = 0; index < tab_entry_views_.size(); ++index) {
        TabEntryViews& views = tab_entry_views_[index];
        const bool hovered = over(views.favicon) || over(views.title) || over(views.close) ||
                             (views.sound != nullptr && over(views.sound));
        if (hovered != views.hovered) {
            views.hovered = hovered;
            ApplyTabRowVisual(index);
        }
    }
    for (std::size_t position = 0; position < collapsed_tab_views_.size(); ++position) {
        CollapsedTabViews& views = collapsed_tab_views_[position];
        const bool hovered = over(views.button);
        if (hovered != views.hovered) {
            views.hovered = hovered;
            ApplyCollapsedTabVisual(position);
        }
    }
    for (WorkspaceHeaderView& header : workspace_headers_) {
        const bool hovered = over(header.button);
        if (hovered != header.hovered) {
            header.hovered = hovered;
            ApplyWorkspaceHeaderVisual(header);
        }
    }
    const bool new_tab_hovered = new_tab_button_ != nullptr && over(new_tab_button_);
    if (new_tab_hovered != new_tab_hovered_) {
        new_tab_hovered_ = new_tab_hovered;
        ApplyNewTabVisual(new_tab_button_, new_tab_hovered_);
    }
    const bool collapsed_new_tab_hovered =
        collapsed_new_tab_button_ != nullptr && over(collapsed_new_tab_button_);
    if (collapsed_new_tab_hovered != collapsed_new_tab_hovered_) {
        collapsed_new_tab_hovered_ = collapsed_new_tab_hovered;
        ApplyNewTabVisual(collapsed_new_tab_button_, collapsed_new_tab_hovered_);
    }
    // Button state callbacks can arrive while the sidebar is still being built, before the
    // Agent entry exists; it has no hover to track until then.
    const bool agent_hovered =
        agent_button_ != nullptr &&
        (over(agent_button_) || (tokens_.look == LookPreset::kNative && agent_row_ != nullptr &&
                                 (over(agent_meta_) || over(agent_keycap_))));
    if (agent_hovered != agent_hovered_) {
        agent_hovered_ = agent_hovered;
        ApplyRailButtonTheme();
    }
    ApplyFavoriteVisuals();
    PushCornerPatches();
}

// The icon rail re-asserts everything it owns: the surfaces, the hairlines, the "+" glyph,
// the tab buttons (active = surface fill + hairline, like the expanded row) and the space
// dots, whose ring color follows the theme.
void BrowserChrome::ApplyCollapsedRailTheme() {
    CEF_REQUIRE_UI_THREAD();
    const ArgbColor rail = ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kRail);
    const ArgbColor hairline = ChromeSurfaceRoleForResolvedTokens(SurfaceSlot::kHairline);
    collapsed_rail_->SetBackgroundColor(rail.argb);
    collapsed_tab_scroll_->SetBackgroundColor(rail.argb);
    collapsed_tab_list_->SetBackgroundColor(rail.argb);
    collapsed_bottom_group_->SetBackgroundColor(rail.argb);
    collapsed_space_list_->SetBackgroundColor(rail.argb);
    collapsed_divider_wrapper_->SetBackgroundColor(rail.argb);
    collapsed_divider_->SetBackgroundColor(hairline.argb);
    if (collapsed_pinned_separator_wrapper_ != nullptr) {
        collapsed_pinned_separator_wrapper_->SetBackgroundColor(rail.argb);
        collapsed_pinned_separator_->SetBackgroundColor(hairline.argb);
    }
    for (const CollapsedTabViews& views : collapsed_tab_views_) {
        if (views.source_index >= tab_entries_.size()) {
            continue;
        }
        ApplyCollapsedTabVisual(static_cast<std::size_t>(&views - collapsed_tab_views_.data()));
    }
    for (const CollapsedSpaceViews& views : collapsed_space_views_) {
        if (views.source_index >= space_entries_.size()) {
            continue;
        }
        const SpaceSwitcherEntrySnapshot& entry = space_entries_[views.source_index];
        if (tokens_.look == LookPreset::kNative) {
            const ArgbColor fill = entry.active ? tokens_.fill : rail;
            views.button->SetBackgroundColor(fill.argb);
            views.button->SetText(entry.icon_id.empty() ? SpacePillLabel({.color = entry.color,
                                                                          .name = entry.name,
                                                                          .icon_id = {},
                                                                          .active = false})
                                                        : std::string());
            views.button->SetEnabledTextColors(
                (entry.active ? tokens_.text : tokens_.text_secondary).argb);
            views.button->SetFontList(FontList(
                12, entry.active ? ChromeFontWeight::kMedium : ChromeFontWeight::kRegular));
            const ArgbColor icon_color = entry.active ? tokens_.text : tokens_.text_secondary;
            const std::optional<CefRefPtr<CefImage>> icon =
                icon_catalog_.LoadSpaceIcon(entry.icon_id, icon_color, ChromeIconSize::k16);
            SetAllStateImages(views.button, icon.has_value() ? *icon : nullptr);
        } else {
            views.button->SetText("");
            views.button->SetBackgroundColor(rail.argb);
            const std::optional<CefRefPtr<CefImage>> icon =
                icon_catalog_.LoadSpaceIcon(entry.icon_id, entry.color, ChromeIconSize::k16);
            if (icon.has_value()) {
                // The dots mark the active space with a ring; an icon gets the selected plate
                // instead, so the current space stays distinguishable.
                SetAllStateImages(
                    views.button,
                    entry.active ? BuildRowImage({.width_dip = kCollapsedRailButtonDip,
                                                  .height_dip = kCollapsedRailButtonDip,
                                                  .radii = {kRowFillRadiusDip, kRowFillRadiusDip,
                                                            kRowFillRadiusDip, kRowFillRadiusDip},
                                                  .fill = tokens_.selected,
                                                  .plate = std::nullopt,
                                                  .glyph = *icon})
                                 : *icon);
            } else {
                views.button->SetImage(
                    CEF_BUTTON_STATE_NORMAL,
                    MakeSpaceDotImage(entry.color,
                                      entry.active ? tokens_.text : tokens_.text_secondary,
                                      entry.active));
            }
        }
    }
}

// The address outline is the hairline at rest and the accent while the field has
// focus (DESIGN.md §8: visible accent focus ring).
void BrowserChrome::UpdateAddressFocusLeadingEdge() {
    CEF_REQUIRE_UI_THREAD();
    if (address_row_ == nullptr) {
        return;
    }
    address_row_->SetBackgroundColor(ResolveSurfaceColor(SurfaceSlot::kAddressOutline).argb);
}

ArgbColor BrowserChrome::ResolveSurfaceColor(SurfaceSlot slot) const {
    if (slot == SurfaceSlot::kAddressOutline) {
        return AddressOutlineColor(tokens_,
                                   address_field_ != nullptr && address_field_->HasFocus());
    }
    return ChromeSurfaceRoleForResolvedTokens(slot);
}

}  // namespace island
