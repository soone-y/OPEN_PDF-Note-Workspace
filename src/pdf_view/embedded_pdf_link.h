#pragma once

#include "core/text_encoding.h"
#include "fpdf_doc.h"

#include <array>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

namespace embedded_pdf_link {

// The same client origin, size and extra rotation used by PDF rendering.
struct PageView {
    int index = -1;
    LONG left = 0;
    LONG top = 0;
    int width = 0;
    int height = 0;
    int rotation = 0;

    [[nodiscard]] bool Contains(POINT point) const {
        return point.x >= left && point.x - left < width &&
               point.y >= top && point.y - top < height;
    }

    [[nodiscard]] bool operator==(const PageView& other) const {
        return index == other.index && left == other.left && top == other.top &&
               width == other.width && height == other.height && rotation == other.rotation;
    }
};

// The caller holds the PDFium lock and owns the document. Return only text,
// with no PDFium handles or actions retained after the page closes.
[[nodiscard]] inline std::wstring ReadUri(FPDF_DOCUMENT doc, const PageView& view,
                                         const POINT* points, size_t count) {
    if (!doc || view.index < 0 || count == 0) return {};
    struct Page {
        FPDF_PAGE handle;
        ~Page() { if (handle) FPDF_ClosePage(handle); }
    } page{FPDF_LoadPage(doc, view.index)};
    if (!page.handle) return {};

    FPDF_LINK target = nullptr;
    for (size_t i = 0; i < count; ++i) {
        const POINT point = points[i];
        if (!view.Contains(point)) return {};
        double x = 0, y = 0;
        if (!FPDF_DeviceToPage(page.handle, 0, 0, view.width, view.height, view.rotation,
                              point.x - view.left, point.y - view.top, &x, &y)) return {};
        const FPDF_LINK hit = FPDFLink_GetLinkAtPoint(page.handle, x, y);
        if (!hit || (target && target != hit)) return {};
        target = hit;
    }
    const FPDF_ACTION action = FPDFLink_GetAction(target);
    if (!action || FPDFAction_GetType(action) != PDFACTION_URI) return {};
    const auto length = FPDFAction_GetURIPath(doc, action, nullptr, 0);
    constexpr unsigned long kMaxUriBytes = 64 * 1024;
    if (length <= 1 || length > kMaxUriBytes) return {};
    std::string bytes(length, '\0');
    if (FPDFAction_GetURIPath(doc, action, bytes.data(), length) != length || bytes.back() != '\0')
        return {};
    const std::string_view uri(bytes.data(), bytes.size() - 1);
    for (unsigned char ch : uri) {
        if (ch < 0x20 || ch == 0x7f) return {};
    }
    auto text = text_encoding::DecodeUtf8Strict(uri);
    return text ? std::move(*text) : std::wstring{};
}

struct ClickSequence {
    PageView page;
    std::array<POINT, 6> points{};
    size_t count = 0;
    bool pressed = false;
    DWORD pressedAt = 0;
    DWORD lastRelease = 0;

    [[nodiscard]] static bool Nearby(POINT a, POINT b) {
        return std::abs(a.x - b.x) <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 &&
               std::abs(a.y - b.y) <= GetSystemMetrics(SM_CYDOUBLECLK) / 2;
    }

    void Begin(const PageView& view, POINT point, DWORD tick, UINT limitMs) {
        if (pressed || count == points.size() || !(page == view) ||
            (count != 0 && (tick - lastRelease > limitMs || !Nearby(points[0], point)))) {
            *this = {};
        }
        if (!view.Contains(point)) return;
        page = view;
        points[count] = point;
        pressed = true;
        pressedAt = tick;
    }

    void Drag(POINT point) {
        if (pressed && !Nearby(points[count], point)) *this = {};
    }

    [[nodiscard]] bool End(const PageView& view, POINT point, DWORD tick, UINT limitMs) {
        if (!pressed || !(page == view) || !Nearby(points[count], point) ||
            tick - pressedAt > limitMs || (count != 0 && tick - lastRelease > limitMs)) {
            *this = {};
            return false;
        }
        pressed = false;
        points[count + 1] = point;
        count += 2;
        lastRelease = tick;
        return count == points.size();
    }
};

} // namespace embedded_pdf_link
