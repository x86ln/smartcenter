#include "ui/D2DContext.h"
#include "core/WinUtil.h"
#include <wil/resource.h>

namespace sc {

D2DContext& D2DContext::Instance() {
    static D2DContext ctx;
    return ctx;
}

bool D2DContext::Initialize() {
    if (d2dFactory_) return true;

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(d2dFactory_.put())))) {
        return false;
    }
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(dwriteFactory_.put())))) {
        return false;
    }
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(wicFactory_.put())))) {
        return false;
    }

    auto makeFont = [&](const wchar_t* family, float sizeDip, DWRITE_FONT_WEIGHT weight,
                        DWRITE_TEXT_ALIGNMENT align, DWRITE_PARAGRAPH_ALIGNMENT valign,
                        bool wrap, wil::com_ptr<IDWriteTextFormat>& out) -> bool {
        if (FAILED(dwriteFactory_->CreateTextFormat(
                family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                sizeDip, L"en-US", out.put()))) {
            return false;
        }
        out->SetTextAlignment(align);
        out->SetParagraphAlignment(valign);
        out->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        if (!wrap) {
            DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            wil::com_ptr<IDWriteInlineObject> ellipsis;
            if (SUCCEEDED(dwriteFactory_->CreateEllipsisTrimmingSign(out.get(), ellipsis.put()))) {
                out->SetTrimming(&trim, ellipsis.get());
            }
        }
        return true;
    };

    // Tahoma / Segoe UI give crisp 1990s Windows clarity at both 96 DPI and high DPI
    makeFont(L"Tahoma", 11.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, fontUi_);
    makeFont(L"Tahoma", 11.5f, DWRITE_FONT_WEIGHT_BOLD,   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, fontUiBold_);
    makeFont(L"Tahoma", 10.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, fontSmall_);
    makeFont(L"Tahoma", 10.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER,  DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, fontSmallCenter_);
    makeFont(L"Tahoma", 10.0f, DWRITE_FONT_WEIGHT_BOLD,   DWRITE_TEXT_ALIGNMENT_CENTER,  DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, fontSmallBold_);
    makeFont(L"Tahoma", 8.0f,  DWRITE_FONT_WEIGHT_BOLD,   DWRITE_TEXT_ALIGNMENT_CENTER,  DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, fontTinyBold_);
    makeFont(L"Georgia", 12.5f, DWRITE_FONT_WEIGHT_BOLD,  DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, fontLotusBtn_);
    makeFont(L"Georgia", 19.0f, DWRITE_FONT_WEIGHT_BOLD,  DWRITE_TEXT_ALIGNMENT_CENTER,  DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, fontCalNum_);
    makeFont(L"Tahoma", 12.0f, DWRITE_FONT_WEIGHT_BOLD,   DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR,  false, fontCalHour_);
    makeFont(L"Tahoma", 11.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR,   true,  fontNote_);

    return fontUi_ != nullptr;
}

void D2DContext::Shutdown() {
    fontUi_.reset();
    fontUiBold_.reset();
    fontSmall_.reset();
    fontSmallCenter_.reset();
    fontSmallBold_.reset();
    fontTinyBold_.reset();
    fontLotusBtn_.reset();
    fontCalNum_.reset();
    fontCalHour_.reset();
    fontNote_.reset();
    wicFactory_.reset();
    dwriteFactory_.reset();
    d2dFactory_.reset();
}

wil::com_ptr<ID2D1HwndRenderTarget> D2DContext::CreateHwndRenderTarget(HWND hwnd, UINT widthPx, UINT heightPx, UINT dpi) {
    if (!d2dFactory_ || !hwnd) return nullptr;
    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(dpi), static_cast<float>(dpi));
    D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        hwnd, D2D1::SizeU(widthPx > 0 ? widthPx : 1, heightPx > 0 ? heightPx : 1));
    wil::com_ptr<ID2D1HwndRenderTarget> rt;
    if (FAILED(d2dFactory_->CreateHwndRenderTarget(rtProps, hwndProps, rt.put()))) {
        return nullptr;
    }
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    return rt;
}

wil::com_ptr<ID2D1Bitmap> D2DContext::CreateBitmapFromIcon(ID2D1RenderTarget* rt, HICON hIcon) {
    if (!rt || !hIcon || !wicFactory_) return nullptr;
    wil::com_ptr<IWICBitmap> wicBmp;
    if (FAILED(wicFactory_->CreateBitmapFromHICON(hIcon, wicBmp.put()))) {
        return nullptr;
    }
    wil::com_ptr<IWICFormatConverter> converter;
    if (FAILED(wicFactory_->CreateFormatConverter(converter.put()))) {
        return nullptr;
    }
    if (FAILED(converter->Initialize(wicBmp.get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return nullptr;
    }
    wil::com_ptr<ID2D1Bitmap> d2dBmp;
    if (FAILED(rt->CreateBitmapFromWicBitmap(converter.get(), nullptr, d2dBmp.put()))) {
        return nullptr;
    }
    return d2dBmp;
}

float D2DContext::MeasureTextHeight(IDWriteTextFormat* fmt, const std::wstring& text, float maxWidthDip) {
    if (!dwriteFactory_ || !fmt || maxWidthDip <= 4.0f) return 16.0f;
    wil::com_ptr<IDWriteTextLayout> layout;
    std::wstring measureStr = text.empty() ? L"Ay" : text;
    if (FAILED(dwriteFactory_->CreateTextLayout(
            measureStr.c_str(), static_cast<UINT32>(measureStr.size()),
            fmt, maxWidthDip, 1000.0f, layout.put()))) {
        return 16.0f;
    }
    DWRITE_TEXT_METRICS tm{};
    if (FAILED(layout->GetMetrics(&tm))) return 16.0f;
    return tm.height;
}

ID2D1Bitmap* TargetIconCache::GetIcon(ID2D1RenderTarget* rt, const std::wstring& path, bool largeIcon) {
    std::wstring key = (largeIcon ? L"L|" : L"S|") + path;
    auto it = cache_.find(key);
    if (it != cache_.end()) {
        return it->second.get();
    }
    wil::unique_hicon hIcon(ExtractFileIcon(path, largeIcon));
    wil::com_ptr<ID2D1Bitmap> bmp;
    if (hIcon) {
        bmp = D2DContext::Instance().CreateBitmapFromIcon(rt, hIcon.get());
    }
    ID2D1Bitmap* raw = bmp.get();
    cache_.emplace(std::move(key), std::move(bmp));
    return raw;
}

void TargetIconCache::Clear() {
    cache_.clear();
}

} // namespace sc
