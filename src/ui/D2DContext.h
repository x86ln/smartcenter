#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wil/com.h>
#include <string>
#include <unordered_map>

namespace sc {

class D2DContext {
public:
    static D2DContext& Instance();

    bool Initialize();
    void Shutdown();

    ID2D1Factory* D2DFactory() const { return d2dFactory_.get(); }
    IDWriteFactory* DWriteFactory() const { return dwriteFactory_.get(); }
    IWICImagingFactory* WicFactory() const { return wicFactory_.get(); }

    // Shared classic typography (DIPs)
    IDWriteTextFormat* FontUi() const { return fontUi_.get(); }               // 11.5pt crisp UI sans
    IDWriteTextFormat* FontUiBold() const { return fontUiBold_.get(); }       // 11.5pt bold
    IDWriteTextFormat* FontSmall() const { return fontSmall_.get(); }         // 10pt compact left-aligned
    IDWriteTextFormat* FontSmallCenter() const { return fontSmallCenter_.get(); } // 10pt compact centered
    IDWriteTextFormat* FontSmallBold() const { return fontSmallBold_.get(); } // 10pt bold centered
    IDWriteTextFormat* FontTinyBold() const { return fontTinyBold_.get(); }   // 8pt bold centered (16px icons)
    IDWriteTextFormat* FontLotusBtn() const { return fontLotusBtn_.get(); }   // Crisp serif/bold command label
    IDWriteTextFormat* FontCalNum() const { return fontCalNum_.get(); }       // Bold red tear-off date number
    IDWriteTextFormat* FontCalHour() const { return fontCalHour_.get(); }     // Hour column bold numeral
    IDWriteTextFormat* FontNote() const { return fontNote_.get(); }           // Sticky note readable text

    wil::com_ptr<ID2D1HwndRenderTarget> CreateHwndRenderTarget(HWND hwnd, UINT widthPx, UINT heightPx, UINT dpi);

    // Converts a shell HICON to a Direct2D bitmap usable on the given render target
    wil::com_ptr<ID2D1Bitmap> CreateBitmapFromIcon(ID2D1RenderTarget* rt, HICON hIcon);

    // Measures text layout height for wrapping text (e.g. multi-line sticky note cards)
    float MeasureTextHeight(IDWriteTextFormat* fmt, const std::wstring& text, float maxWidthDip);

private:
    D2DContext() = default;

    wil::com_ptr<ID2D1Factory> d2dFactory_;
    wil::com_ptr<IDWriteFactory> dwriteFactory_;
    wil::com_ptr<IWICImagingFactory> wicFactory_;

    wil::com_ptr<IDWriteTextFormat> fontUi_;
    wil::com_ptr<IDWriteTextFormat> fontUiBold_;
    wil::com_ptr<IDWriteTextFormat> fontSmall_;
    wil::com_ptr<IDWriteTextFormat> fontSmallCenter_;
    wil::com_ptr<IDWriteTextFormat> fontSmallBold_;
    wil::com_ptr<IDWriteTextFormat> fontTinyBold_;
    wil::com_ptr<IDWriteTextFormat> fontLotusBtn_;
    wil::com_ptr<IDWriteTextFormat> fontCalNum_;
    wil::com_ptr<IDWriteTextFormat> fontCalHour_;
    wil::com_ptr<IDWriteTextFormat> fontNote_;
};

// Lightweight per-render-target icon cache (cleared automatically on device loss / RT recreation)
class TargetIconCache {
public:
    ID2D1Bitmap* GetIcon(ID2D1RenderTarget* rt, const std::wstring& path, bool largeIcon);
    void Clear();

private:
    std::unordered_map<std::wstring, wil::com_ptr<ID2D1Bitmap>> cache_;
};

} // namespace sc
