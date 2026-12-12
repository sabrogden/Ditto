#include "stdafx.h"
#include "ModernUI.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "msimg32.lib")

namespace
{
	constexpr DWORD MODERN_DWMWA_USE_IMMERSIVE_DARK_MODE = 20;
	constexpr DWORD MODERN_DWMWA_WINDOW_CORNER_PREFERENCE = 33;
	constexpr DWORD MODERN_DWMWA_BORDER_COLOR = 34;
	constexpr DWORD MODERN_DWMWA_SYSTEMBACKDROP_TYPE = 38;

	constexpr int MODERN_DWMWCP_DEFAULT = 0;
	constexpr int MODERN_DWMWCP_DONOTROUND = 1;
	constexpr int MODERN_DWMWCP_ROUND = 2;
	constexpr int MODERN_DWMWCP_ROUNDSMALL = 3;

	constexpr COLORREF MODERN_DWMWA_COLOR_DEFAULT = 0xFFFFFFFF;
	constexpr COLORREF MODERN_DWMWA_COLOR_NONE = 0xFFFFFFFE;

	constexpr int MODERN_DWMSBT_AUTO = 0;
	constexpr int MODERN_DWMSBT_NONE = 1;
	constexpr int MODERN_DWMSBT_MAINWINDOW = 2;      // Mica
	constexpr int MODERN_DWMSBT_TRANSIENTWINDOW = 3; // Acrylic
	constexpr int MODERN_DWMSBT_TABBEDWINDOW = 4;    // Mica Alt

	enum PreferredAppMode
	{
		PAM_Default = 0,
		PAM_AllowDark = 1,
		PAM_ForceDark = 2,
		PAM_ForceLight = 3,
		PAM_Max = 4
	};

	using FnSetPreferredAppMode = PreferredAppMode(WINAPI*)(PreferredAppMode appMode);
	using FnFlushMenuThemes = void(WINAPI*)();

	bool IsWindows11BuildOrGreater(DWORD minBuild)
	{
		static DWORD cachedBuild = 0;
		static DWORD cachedMajor = 0;
		static bool initialized = false;

		if (!initialized)
		{
			initialized = true;
			using FnRtlGetVersion = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
			HMODULE hNtDll = ::GetModuleHandleW(L"ntdll.dll");
			if (hNtDll != NULL)
			{
				auto pRtlGetVersion = reinterpret_cast<FnRtlGetVersion>(::GetProcAddress(hNtDll, "RtlGetVersion"));
				if (pRtlGetVersion != nullptr)
				{
					RTL_OSVERSIONINFOW rovi = {};
					rovi.dwOSVersionInfoSize = sizeof(rovi);
					if (pRtlGetVersion(&rovi) == 0)
					{
						cachedMajor = rovi.dwMajorVersion;
						cachedBuild = rovi.dwBuildNumber;
					}
				}
			}
		}

		return cachedMajor > 10 || (cachedMajor == 10 && cachedBuild >= minBuild);
	}

	std::unique_ptr<Gdiplus::Font> CreateResolvedFont(const CString& fontName, float fontSizePx, bool bold)
	{
		const INT style = bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular;
		const float clampedPx = (std::max)(8.0f, fontSizePx);

		CString primaryName = fontName;
		primaryName.Trim();
		if (!primaryName.IsEmpty())
		{
			Gdiplus::FontFamily family(primaryName);
			if (family.IsAvailable())
			{
				auto font = std::make_unique<Gdiplus::Font>(&family, clampedPx, style, Gdiplus::UnitPixel);
				if (font->IsAvailable())
				{
					return font;
				}
			}
		}

		Gdiplus::FontFamily fallbackFamily(L"Segoe UI");
		if (fallbackFamily.IsAvailable())
		{
			auto font = std::make_unique<Gdiplus::Font>(&fallbackFamily, clampedPx, style, Gdiplus::UnitPixel);
			if (font->IsAvailable())
			{
				return font;
			}
		}

		return std::make_unique<Gdiplus::Font>(Gdiplus::FontFamily::GenericSansSerif(), clampedPx, style, Gdiplus::UnitPixel);
	}

	HFONT CreateResolvedGdiFont(const CString& fontName, int fontSizePx, bool bold)
	{
		const int clampedPx = (std::max)(8, fontSizePx);
		CString face = fontName;
		face.Trim();
		if (face.IsEmpty())
		{
			face = _T("Segoe UI");
		}

		LOGFONT lf = {};
		lf.lfHeight = -clampedPx;
		lf.lfWeight = bold ? FW_SEMIBOLD : FW_NORMAL;
		lf.lfCharSet = DEFAULT_CHARSET;
		lf.lfOutPrecision = OUT_DEFAULT_PRECIS;
		lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
		// Use the same hinted glyphs for measurement, opaque rows and glass.
		// CompositeHintedMaskText collapses RGB coverage to grayscale before blending.
		lf.lfQuality = CLEARTYPE_QUALITY;
		lf.lfPitchAndFamily = DEFAULT_PITCH | FF_SWISS;
		lstrcpyn(lf.lfFaceName, face, LF_FACESIZE);

		return ::CreateFontIndirect(&lf);
	}
}

ModernDIBBuffer::ModernDIBBuffer(HDC refDC, int width, int height)
	: m_memDC(NULL)
	, m_hBitmap(NULL)
	, m_hOldBitmap(NULL)
	, m_pBits(nullptr)
	, m_width(width)
	, m_height(height)
{
	if (width <= 0 || height <= 0 || refDC == NULL)
	{
		return;
	}

	BITMAPINFO bmi = {};
	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth = width;
	bmi.bmiHeader.biHeight = -height; // Top-down DIB matches Gdiplus::Bitmap row order
	bmi.bmiHeader.biPlanes = 1;
	bmi.bmiHeader.biBitCount = 32;
	bmi.bmiHeader.biCompression = BI_RGB;

	m_memDC = ::CreateCompatibleDC(refDC);
	if (m_memDC == NULL)
	{
		return;
	}

	m_hBitmap = ::CreateDIBSection(m_memDC, &bmi, DIB_RGB_COLORS, &m_pBits, NULL, 0);
	if (m_hBitmap == NULL || m_pBits == nullptr)
	{
		::DeleteDC(m_memDC);
		m_memDC = NULL;
		m_hBitmap = NULL;
		m_pBits = nullptr;
		return;
	}

	m_hOldBitmap = static_cast<HBITMAP>(::SelectObject(m_memDC, m_hBitmap));
}

ModernDIBBuffer::~ModernDIBBuffer()
{
	if (m_memDC != NULL)
	{
		if (m_hOldBitmap != NULL)
		{
			::SelectObject(m_memDC, m_hOldBitmap);
		}
		if (m_hBitmap != NULL)
		{
			::DeleteObject(m_hBitmap);
		}
		::DeleteDC(m_memDC);
	}
}

void ModernDIBBuffer::ClearPremultiplied(Gdiplus::Color color)
{
	if (!IsValid())
	{
		return;
	}

	const DWORD a = color.GetA();
	const DWORD r = (color.GetR() * a + 127) / 255;
	const DWORD g = (color.GetG() * a + 127) / 255;
	const DWORD b = (color.GetB() * a + 127) / 255;
	const DWORD packed = (a << 24) | (r << 16) | (g << 8) | b;

	DWORD* pixels = static_cast<DWORD*>(m_pBits);
	const size_t total = static_cast<size_t>(m_width) * static_cast<size_t>(m_height);
	std::fill_n(pixels, total, packed);
}

void ModernDIBBuffer::ForceOpaqueAlpha(const CRect* pRect)
{
	if (!IsValid())
	{
		return;
	}

	CRect rc(0, 0, m_width, m_height);
	if (pRect != nullptr)
	{
		rc.IntersectRect(rc, *pRect);
	}
	if (rc.IsRectEmpty())
	{
		return;
	}

	::GdiFlush();
	DWORD* pixels = static_cast<DWORD*>(m_pBits);
	for (int y = rc.top; y < rc.bottom; ++y)
	{
		DWORD* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(m_width);
		for (int x = rc.left; x < rc.right; ++x)
		{
			row[x] |= 0xFF000000;
		}
	}
}

void ModernDIBBuffer::FixZeroAlphaPixels(const CRect& rcIn, BYTE alpha)
{
	if (!IsValid())
	{
		return;
	}

	CRect rc(0, 0, m_width, m_height);
	rc.IntersectRect(rc, rcIn);
	if (rc.IsRectEmpty())
	{
		return;
	}

	::GdiFlush();
	const DWORD alphaMask = static_cast<DWORD>(alpha) << 24;
	DWORD* pixels = static_cast<DWORD*>(m_pBits);
	for (int y = rc.top; y < rc.bottom; ++y)
	{
		DWORD* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(m_width);
		for (int x = rc.left; x < rc.right; ++x)
		{
			if ((row[x] & 0xFF000000) == 0)
			{
				row[x] |= alphaMask;
			}
		}
	}
}

void ModernDIBBuffer::BlitTo(HDC targetDC, int dstX, int dstY) const
{
	if (!IsValid() || targetDC == NULL)
	{
		return;
	}

	::BitBlt(targetDC, dstX, dstY, m_width, m_height, m_memDC, 0, 0, SRCCOPY);
}

ModernGraphicsScope::ModernGraphicsScope(ModernDIBBuffer& buf)
{
	if (!buf.IsValid())
	{
		return;
	}

	m_bitmap = std::make_unique<Gdiplus::Bitmap>(
		buf.Width(),
		buf.Height(),
		buf.Width() * 4,
		PixelFormat32bppPARGB,
		static_cast<BYTE*>(buf.Bits()));

	if (m_bitmap != nullptr && m_bitmap->GetLastStatus() == Gdiplus::Ok)
	{
		m_graphics = std::make_unique<Gdiplus::Graphics>(m_bitmap.get());
		if (m_graphics != nullptr && m_graphics->GetLastStatus() == Gdiplus::Ok)
		{
			m_graphics->SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
			m_graphics->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
			m_graphics->SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
			m_graphics->SetCompositingMode(Gdiplus::CompositingModeSourceOver);
		}
		else
		{
			m_graphics.reset();
		}
	}
}

ModernGraphicsScope::~ModernGraphicsScope()
{
	if (m_graphics != nullptr)
	{
		m_graphics->Flush(Gdiplus::FlushIntentionSync);
		m_graphics.reset();
	}
	m_bitmap.reset();
}

namespace ModernUI
{
	bool IsGlassBackdropActive(const CTheme& theme)
	{
		if (!theme.IsModernStyle() || !theme.HasGlassBackdrop())
		{
			return false;
		}

		if (!IsWindows11BuildOrGreater(22621))
		{
			return false;
		}

		BOOL compositionEnabled = FALSE;
		if (FAILED(::DwmIsCompositionEnabled(&compositionEnabled)) || !compositionEnabled)
		{
			return false;
		}

		DWORD enableTransparency = 1;
		DWORD dataSize = sizeof(enableTransparency);
		if (::RegGetValueW(
				HKEY_CURRENT_USER,
				L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
				L"EnableTransparency",
				RRF_RT_REG_DWORD,
				nullptr,
				&enableTransparency,
				&dataSize) == ERROR_SUCCESS)
		{
			if (enableTransparency == 0)
			{
				return false;
			}
		}

		return true;
	}

	void ApplyAppDarkMenuMode(bool isDark)
	{
		HMODULE hUxTheme = ::GetModuleHandleW(L"uxtheme.dll");
		if (hUxTheme == NULL)
		{
			hUxTheme = ::LoadLibraryW(L"uxtheme.dll");
		}
		if (hUxTheme == NULL)
		{
			return;
		}

		auto pSetPreferredAppMode = reinterpret_cast<FnSetPreferredAppMode>(
			::GetProcAddress(hUxTheme, MAKEINTRESOURCEA(135)));
		if (pSetPreferredAppMode != nullptr)
		{
			pSetPreferredAppMode(isDark ? PAM_ForceDark : PAM_ForceLight);
		}

		auto pFlushMenuThemes = reinterpret_cast<FnFlushMenuThemes>(
			::GetProcAddress(hUxTheme, MAKEINTRESOURCEA(136)));
		if (pFlushMenuThemes != nullptr)
		{
			pFlushMenuThemes();
		}
	}

	void ApplyControlTheme(HWND hWnd, bool isDark)
	{
		if (!::IsWindow(hWnd))
		{
			return;
		}

		::SetWindowTheme(hWnd, isDark ? L"DarkMode_Explorer" : L"Explorer", NULL);
	}

	void ApplyWindowThemeEffects(HWND hWnd, const CTheme& theme, bool forceOpaqueClient)
	{
		if (!::IsWindow(hWnd))
		{
			return;
		}

		if (theme.IsModernStyle())
		{
			BOOL darkMode = theme.IsDarkTheme() ? TRUE : FALSE;
			::DwmSetWindowAttribute(hWnd, MODERN_DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));

			int cornerPref = (theme.CornerRadius() > 0) ? MODERN_DWMWCP_ROUND : MODERN_DWMWCP_DONOTROUND;
			::DwmSetWindowAttribute(hWnd, MODERN_DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));

			COLORREF borderColor = theme.Border();
			::DwmSetWindowAttribute(hWnd, MODERN_DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));

			int backdrop = MODERN_DWMSBT_NONE;
			MARGINS margins = { 0, 0, 0, 1 };

			if (!forceOpaqueClient && IsGlassBackdropActive(theme))
			{
				switch (theme.GlassMode())
				{
				case ThemeGlassMode::Mica:
					backdrop = MODERN_DWMSBT_MAINWINDOW;
					break;
				case ThemeGlassMode::Acrylic:
					backdrop = MODERN_DWMSBT_TRANSIENTWINDOW;
					break;
				case ThemeGlassMode::MicaAlt:
					backdrop = MODERN_DWMSBT_TABBEDWINDOW;
					break;
				default:
					backdrop = MODERN_DWMSBT_NONE;
					break;
				}
			}

			HRESULT hr = ::DwmSetWindowAttribute(hWnd, MODERN_DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
			if (backdrop != MODERN_DWMSBT_NONE && SUCCEEDED(hr))
			{
				margins = { -1, -1, -1, -1 };
			}
			::DwmExtendFrameIntoClientArea(hWnd, &margins);
		}
		else
		{
			BOOL darkMode = FALSE;
			::DwmSetWindowAttribute(hWnd, MODERN_DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));

			int cornerPref = MODERN_DWMWCP_DONOTROUND;
			::DwmSetWindowAttribute(hWnd, MODERN_DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));

			COLORREF borderColor = MODERN_DWMWA_COLOR_DEFAULT;
			::DwmSetWindowAttribute(hWnd, MODERN_DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));

			int backdrop = MODERN_DWMSBT_NONE;
			::DwmSetWindowAttribute(hWnd, MODERN_DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));

			MARGINS margins = { 0, 0, 0, 0 };
			::DwmExtendFrameIntoClientArea(hWnd, &margins);
		}
	}

	Gdiplus::Color ToGdipColor(COLORREF c, BYTE alpha)
	{
		return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
	}

	Gdiplus::RectF ToRectF(const CRect& rc)
	{
		return Gdiplus::RectF(
			static_cast<float>(rc.left),
			static_cast<float>(rc.top),
			static_cast<float>(rc.Width()),
			static_cast<float>(rc.Height()));
	}

	void AddRoundedRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius)
	{
		if (rect.Width <= 0.0f || rect.Height <= 0.0f)
		{
			return;
		}

		const float maxRadius = (std::min)(rect.Width, rect.Height) * 0.5f;
		const float r = (std::min)(radius, maxRadius);

		if (r <= 0.5f)
		{
			path.AddRectangle(rect);
			return;
		}

		const float d = r * 2.0f;
		path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
		path.AddArc(rect.GetRight() - d, rect.Y, d, d, 270.0f, 90.0f);
		path.AddArc(rect.GetRight() - d, rect.GetBottom() - d, d, d, 0.0f, 90.0f);
		path.AddArc(rect.X, rect.GetBottom() - d, d, d, 90.0f, 90.0f);
		path.CloseFigure();
	}

	void FillRoundedRect(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, float radius, Gdiplus::Color fill)
	{
		if (rect.Width <= 0.0f || rect.Height <= 0.0f)
		{
			return;
		}

		Gdiplus::GraphicsPath path;
		AddRoundedRectPath(path, rect, radius);
		Gdiplus::SolidBrush brush(fill);
		g.FillPath(&brush, &path);
	}

	void StrokeRoundedRect(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, float radius, Gdiplus::Color stroke, float penWidth)
	{
		if (rect.Width <= 0.0f || rect.Height <= 0.0f)
		{
			return;
		}

		const float half = penWidth * 0.5f;
		Gdiplus::RectF inset(rect.X + half, rect.Y + half, (std::max)(0.0f, rect.Width - penWidth), (std::max)(0.0f, rect.Height - penWidth));
		Gdiplus::GraphicsPath path;
		AddRoundedRectPath(path, inset, (std::max)(0.0f, radius - half));
		Gdiplus::Pen pen(stroke, penWidth);
		pen.SetAlignment(Gdiplus::PenAlignmentCenter);
		g.DrawPath(&pen, &path);
	}

	void DrawGdipText(
		Gdiplus::Graphics& g,
		const CString& text,
		const Gdiplus::RectF& rect,
		const CString& fontName,
		float fontSizePx,
		bool bold,
		Gdiplus::Color color,
		Gdiplus::StringAlignment hAlign,
		Gdiplus::StringAlignment vAlign,
		bool singleLine,
		bool ellipsis,
		bool onGlass)
	{
		if (text.IsEmpty() || rect.Width <= 1.0f || rect.Height <= 1.0f)
		{
			return;
		}

		auto font = CreateResolvedFont(fontName, fontSizePx, bold);

		// GenericTypographic matches MeasureGdipTextWidth exactly (zero phantom side padding)
		Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
		INT flags = fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces;
		if (singleLine)
		{
			flags |= Gdiplus::StringFormatFlagsNoWrap;
		}
		else
		{
			flags |= Gdiplus::StringFormatFlagsLineLimit;
		}
		fmt.SetFormatFlags(flags);
		fmt.SetAlignment(hAlign);
		fmt.SetLineAlignment(vAlign);
		fmt.SetTrimming(ellipsis ? Gdiplus::StringTrimmingEllipsisCharacter : Gdiplus::StringTrimmingNone);

		// PixelOffsetModeHighQuality (-0.5px shift) causes vertical-stem moire on GDI+ text.
		// Always reset PixelOffsetModeDefault for crisp, evenly-lit glyphs.
		const auto prevPixelOffset = g.GetPixelOffsetMode();
		const auto prevHint = g.GetTextRenderingHint();
		g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeDefault);
		g.SetTextRenderingHint(onGlass
			? Gdiplus::TextRenderingHintAntiAlias
			: Gdiplus::TextRenderingHintAntiAliasGridFit);

		Gdiplus::SolidBrush brush(color);
		g.DrawString(text, text.GetLength(), font.get(), rect, &fmt, &brush);

		g.SetTextRenderingHint(prevHint);
		g.SetPixelOffsetMode(prevPixelOffset);
	}

	static void CompositeHintedMaskText(
		ModernDIBBuffer& dstBuf,
		const CRect& dstRect,
		const CString& text,
		HFONT hFont,
		COLORREF textColor,
		UINT dtFlags)
	{
		if (!dstBuf.IsValid() || text.IsEmpty() || hFont == NULL || dstRect.Width() <= 1 || dstRect.Height() <= 1)
		{
			return;
		}

		CRect rcClip(0, 0, dstBuf.Width(), dstBuf.Height());
		rcClip.IntersectRect(rcClip, dstRect);
		if (rcClip.IsRectEmpty())
		{
			return;
		}

		const int w = rcClip.Width();
		const int h = rcClip.Height();
		ModernDIBBuffer maskBuf(dstBuf.DC(), w, h);
		if (!maskBuf.IsValid())
		{
			return;
		}

		ZeroMemory(maskBuf.Bits(), static_cast<size_t>(w) * static_cast<size_t>(h) * sizeof(DWORD));

		HDC maskDC = maskBuf.DC();
		HFONT hOldFont = static_cast<HFONT>(::SelectObject(maskDC, hFont));
		const int oldBk = ::SetBkMode(maskDC, TRANSPARENT);
		const COLORREF oldCol = ::SetTextColor(maskDC, RGB(255, 255, 255));

		CRect rcLocal(
			dstRect.left - rcClip.left,
			dstRect.top - rcClip.top,
			dstRect.right - rcClip.left,
			dstRect.bottom - rcClip.top);
		::DrawTextW(maskDC, text, text.GetLength(), &rcLocal, dtFlags | DT_NOPREFIX);

		::SetTextColor(maskDC, oldCol);
		::SetBkMode(maskDC, oldBk);
		::SelectObject(maskDC, hOldFont);
		::GdiFlush();

		const DWORD tr = GetRValue(textColor);
		const DWORD tg = GetGValue(textColor);
		const DWORD tb = GetBValue(textColor);
		const DWORD* srcPixels = static_cast<const DWORD*>(maskBuf.Bits());
		DWORD* dstPixels = static_cast<DWORD*>(dstBuf.Bits());
		const int dstStride = dstBuf.Width();

		for (int y = 0; y < h; ++y)
		{
			const DWORD* srcRow = srcPixels + static_cast<size_t>(y) * static_cast<size_t>(w);
			DWORD* dstRow = dstPixels + static_cast<size_t>(rcClip.top + y) * static_cast<size_t>(dstStride) + static_cast<size_t>(rcClip.left);
			for (int x = 0; x < w; ++x)
			{
				const DWORD p = srcRow[x];
				const DWORD cov = (((p >> 16) & 0xFFu) + (((p >> 8) & 0xFFu) * 2u) + (p & 0xFFu) + 2u) >> 2;
				if (cov == 0)
				{
					continue;
				}
				if (cov >= 255)
				{
					dstRow[x] = (0xFFu << 24) | (tr << 16) | (tg << 8) | tb;
					continue;
				}

				const DWORD dst = dstRow[x];
				const DWORD dstA = (dst >> 24) & 0xFFu;
				const DWORD dstR = (dst >> 16) & 0xFFu;
				const DWORD dstG = (dst >> 8) & 0xFFu;
				const DWORD dstB = dst & 0xFFu;

				const DWORD invA = 255u - cov;
				const DWORD outA = cov + ((dstA * invA + 127u) / 255u);
				const DWORD outR = ((tr * cov + 127u) / 255u) + ((dstR * invA + 127u) / 255u);
				const DWORD outG = ((tg * cov + 127u) / 255u) + ((dstG * invA + 127u) / 255u);
				const DWORD outB = ((tb * cov + 127u) / 255u) + ((dstB * invA + 127u) / 255u);

				const DWORD cA = (outA > 255u) ? 255u : outA;
				const DWORD cR = (outR > cA) ? cA : outR;
				const DWORD cG = (outG > cA) ? cA : outG;
				const DWORD cB = (outB > cA) ? cA : outB;
				dstRow[x] = (cA << 24) | (cR << 16) | (cG << 8) | cB;
			}
		}
	}

	void DrawClearTypeText(
		ModernDIBBuffer& buf,
		const CString& text,
		const CRect& rect,
		const CString& fontName,
		int fontSizePx,
		bool bold,
		COLORREF color,
		UINT dtFlags,
		bool onGlass)
	{
		if (!buf.IsValid() || text.IsEmpty() || rect.Width() <= 1 || rect.Height() <= 1)
		{
			return;
		}

		HFONT hFont = CreateResolvedGdiFont(fontName, fontSizePx, bold);
		if (hFont == NULL)
		{
			return;
		}

		if (onGlass)
		{
			CompositeHintedMaskText(buf, rect, text, hFont, color, dtFlags);
			::DeleteObject(hFont);
			return;
		}

		HDC hdc = buf.DC();
		HFONT hOldFont = static_cast<HFONT>(::SelectObject(hdc, hFont));
		const int oldBk = ::SetBkMode(hdc, TRANSPARENT);
		const COLORREF oldCol = ::SetTextColor(hdc, color);

		CRect rcDraw(rect);
		::DrawTextW(hdc, text, text.GetLength(), &rcDraw, dtFlags | DT_NOPREFIX);

		::SetTextColor(hdc, oldCol);
		::SetBkMode(hdc, oldBk);
		::SelectObject(hdc, hOldFont);
		::DeleteObject(hFont);

		buf.ForceOpaqueAlpha(&rect);
	}

	void LayoutClearTypeLines(
		HDC hdc,
		const CString& text,
		const CRect& rcCard,
		const CRect& rcTextBounds,
		const CString& fontName,
		int fontSizePx,
		bool bold,
		int maxLines,
		const CString& searchQuery,
		std::vector<ClearTypeLineLayout>& outLines,
		float& outFirstLineCenterY)
	{
		outLines.clear();
		outFirstLineCenterY = static_cast<float>(rcCard.top) + static_cast<float>(rcCard.Height()) * 0.5f;

		if (hdc == NULL || text.IsEmpty() || rcTextBounds.Width() <= 2 || rcCard.Height() <= 2)
		{
			return;
		}

		HFONT hFont = CreateResolvedGdiFont(fontName, fontSizePx, bold);
		if (hFont == NULL)
		{
			return;
		}
		HFONT hBoldFont = (!searchQuery.IsEmpty() && !bold)
			? CreateResolvedGdiFont(fontName, fontSizePx, true)
			: NULL;

		HFONT hOldFont = static_cast<HFONT>(::SelectObject(hdc, hFont));

		TEXTMETRICW tm = {};
		::GetTextMetricsW(hdc, &tm);
		const int lineH = (std::max)(1, static_cast<int>(tm.tmHeight + tm.tmExternalLeading));
		const int availW = (std::max)(1, static_cast<int>(rcTextBounds.Width()));
		const int clampedMaxLines = (std::max)(1, maxLines);

		std::vector<CString> rawLines;
		rawLines.reserve(static_cast<size_t>(clampedMaxLines));

		if (clampedMaxLines == 1)
		{
			rawLines.push_back(text);
		}
		else
		{
			int pos = 0;
			const int len = text.GetLength();
			while (static_cast<int>(rawLines.size()) < clampedMaxLines && pos < len)
			{
				if (static_cast<int>(rawLines.size()) == clampedMaxLines - 1)
				{
					CString rem = text.Mid(pos);
					rem.Replace(_T("\r\n"), _T(" "));
					rem.Replace(_T("\n"), _T(" "));
					rem.Replace(_T("\r"), _T(" "));
					rem.TrimLeft(_T(" "));
					if (!rem.IsEmpty())
					{
						rawLines.push_back(rem);
					}
					break;
				}

				int segEnd = pos;
				while (segEnd < len && text[segEnd] != _T('\r') && text[segEnd] != _T('\n'))
				{
					++segEnd;
				}

				const int segLen = segEnd - pos;
				if (segLen == 0)
				{
					if (text[pos] == _T('\r') && (pos + 1) < len && text[pos + 1] == _T('\n'))
					{
						pos += 2;
					}
					else
					{
						pos += 1;
					}
					continue;
				}

				int nFit = 0;
				SIZE sz = {};
				if (!::GetTextExtentExPointW(hdc, static_cast<LPCTSTR>(text) + pos, segLen, availW, &nFit, NULL, &sz))
				{
					nFit = segLen;
				}

				if (nFit >= segLen)
				{
					rawLines.push_back(text.Mid(pos, segLen));
					pos = segEnd;
					if (pos < len)
					{
						if (text[pos] == _T('\r') && (pos + 1) < len && text[pos + 1] == _T('\n'))
						{
							pos += 2;
						}
						else
						{
							pos += 1;
						}
					}
				}
				else
				{
					nFit = (std::max)(1, nFit);
					int breakLen = nFit;
					int skipAfter = 0;
					const int minBreak = nFit / 3;
					for (int k = nFit; k > minBreak; --k)
					{
						const TCHAR ch = text[pos + k - 1];
						if (ch == _T(' ') || ch == _T('\t'))
						{
							breakLen = k - 1;
							skipAfter = 1;
							break;
						}
						if (ch == _T('-') || ch == _T('/') || ch == _T('\\'))
						{
							breakLen = k;
							skipAfter = 0;
							break;
						}
					}
					if (breakLen <= 0)
					{
						breakLen = nFit;
						skipAfter = 0;
					}

					rawLines.push_back(text.Mid(pos, breakLen));
					pos += breakLen + skipAfter;
					while (pos < segEnd && text[pos] == _T(' '))
					{
						++pos;
					}
				}
			}
		}

		const int numLines = static_cast<int>(rawLines.size());
		if (numLines > 0)
		{
			int lineGap = (numLines > 1) ? (std::max)(1, fontSizePx / 6) : 0;
			int totalH = numLines * lineH + (numLines - 1) * lineGap;
			if (totalH > static_cast<int>(rcCard.Height()) - 4)
			{
				lineGap = 0;
				totalH = numLines * lineH;
			}

			int startY = static_cast<int>(rcCard.top) + (static_cast<int>(rcCard.Height()) - totalH) / 2;
			startY = (std::max)(static_cast<int>(rcCard.top) + 2, startY);
			outFirstLineCenterY = static_cast<float>(startY) + static_cast<float>(lineH) * 0.5f;

			CString lowerQuery = searchQuery;
			lowerQuery.MakeLower();

			outLines.reserve(rawLines.size());
			for (int i = 0; i < numLines; ++i)
			{
				ClearTypeLineLayout line;
				line.text = rawLines[static_cast<size_t>(i)];
				line.isLastLine = (i == numLines - 1);

				const int lineTop = startY + i * (lineH + lineGap);
				const int lineBot = (std::min)(static_cast<int>(rcCard.bottom) - 1, lineTop + lineH);
				line.rect = CRect(rcTextBounds.left, lineTop, rcTextBounds.right, (std::max)(lineTop + 1, lineBot));

				if (!lowerQuery.IsEmpty() && !line.text.IsEmpty())
				{
					CString lowerLine = line.text;
					lowerLine.MakeLower();
					const int idx = lowerLine.Find(lowerQuery);
					if (idx >= 0)
					{
						SIZE szPre = {};
						if (idx > 0)
						{
							::GetTextExtentPoint32W(hdc, static_cast<LPCTSTR>(line.text), idx, &szPre);
						}

						if (szPre.cx < line.rect.Width() - 10)
						{
							HFONT prevF = NULL;
							if (hBoldFont != NULL)
							{
								prevF = static_cast<HFONT>(::SelectObject(hdc, hBoldFont));
							}

							SIZE szHit = {};
							::GetTextExtentPoint32W(
								hdc,
								static_cast<LPCTSTR>(line.text) + idx,
								lowerQuery.GetLength(),
								&szHit);

							if (prevF != NULL)
							{
								::SelectObject(hdc, prevF);
							}

							line.matchStart = idx;
							line.matchLen = lowerQuery.GetLength();
							line.matchX = static_cast<int>(line.rect.left) + static_cast<int>(szPre.cx);
							line.matchW = (std::min)(
								static_cast<int>(szHit.cx),
								(std::max)(0, static_cast<int>(line.rect.right) - line.matchX));
						}
					}
				}

				outLines.push_back(line);
			}
		}

		::SelectObject(hdc, hOldFont);
		if (hBoldFont != NULL)
		{
			::DeleteObject(hBoldFont);
		}
		::DeleteObject(hFont);
	}

	void DrawClearTypeLines(
		ModernDIBBuffer& buf,
		const std::vector<ClearTypeLineLayout>& lines,
		const CRect& clipRect,
		const CString& fontName,
		int fontSizePx,
		bool bold,
		COLORREF textColor,
		COLORREF highlightColor,
		bool onGlass)
	{
		if (!buf.IsValid() || lines.empty() || clipRect.Width() <= 1 || clipRect.Height() <= 1)
		{
			return;
		}

		HFONT hFont = CreateResolvedGdiFont(fontName, fontSizePx, bold);
		if (hFont == NULL)
		{
			return;
		}
		HFONT hBoldFont = bold ? NULL : CreateResolvedGdiFont(fontName, fontSizePx, true);

		if (onGlass)
		{
			HFONT hHitFont = (hBoldFont != NULL) ? hBoldFont : hFont;
			for (size_t i = 0; i < lines.size(); ++i)
			{
				const ClearTypeLineLayout& line = lines[i];
				if (line.text.IsEmpty() || line.rect.Width() <= 1 || line.rect.Height() <= 1)
				{
					continue;
				}

				const UINT lastFlag = line.isLastLine ? DT_END_ELLIPSIS : 0;
				const UINT baseFlags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;

				if (line.matchStart < 0 || line.matchLen <= 0)
				{
					CompositeHintedMaskText(buf, line.rect, line.text, hFont, textColor, baseFlags | lastFlag);
				}
				else
				{
					const CString pre = line.text.Left(line.matchStart);
					const CString hit = line.text.Mid(line.matchStart, line.matchLen);
					const CString post = line.text.Mid(line.matchStart + line.matchLen);

					int curX = line.rect.left;
					if (!pre.IsEmpty())
					{
						CRect rcPre(curX, line.rect.top, (std::min)(static_cast<int>(line.rect.right), line.matchX + 1), line.rect.bottom);
						CompositeHintedMaskText(buf, rcPre, pre, hFont, textColor, baseFlags);
						curX = line.matchX;
					}

					if (curX < line.rect.right && !hit.IsEmpty())
					{
						CRect rcHit(curX, line.rect.top, line.rect.right, line.rect.bottom);
						CompositeHintedMaskText(buf, rcHit, hit, hHitFont, highlightColor, baseFlags | DT_END_ELLIPSIS);
						curX = line.matchX + line.matchW;
					}

					if (!post.IsEmpty() && curX < line.rect.right)
					{
						CRect rcPost(curX, line.rect.top, line.rect.right, line.rect.bottom);
						CompositeHintedMaskText(buf, rcPost, post, hFont, textColor, baseFlags | lastFlag);
					}
				}
			}

			if (hBoldFont != NULL)
			{
				::DeleteObject(hBoldFont);
			}
			::DeleteObject(hFont);
			return;
		}

		HDC hdc = buf.DC();
		HFONT hOldFont = static_cast<HFONT>(::SelectObject(hdc, hFont));
		const int oldBk = ::SetBkMode(hdc, TRANSPARENT);
		const COLORREF oldCol = ::SetTextColor(hdc, textColor);

		for (size_t i = 0; i < lines.size(); ++i)
		{
			const ClearTypeLineLayout& line = lines[i];
			if (line.text.IsEmpty() || line.rect.Width() <= 1 || line.rect.Height() <= 1)
			{
				continue;
			}

			const UINT lastFlag = line.isLastLine ? DT_END_ELLIPSIS : 0;
			const UINT baseFlags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;

			if (line.matchStart < 0 || line.matchLen <= 0)
			{
				CRect rc(line.rect);
				::DrawTextW(hdc, line.text, line.text.GetLength(), &rc, baseFlags | lastFlag);
			}
			else
			{
				const CString pre = line.text.Left(line.matchStart);
				const CString hit = line.text.Mid(line.matchStart, line.matchLen);
				const CString post = line.text.Mid(line.matchStart + line.matchLen);

				int curX = line.rect.left;
				if (!pre.IsEmpty())
				{
					CRect rcPre(curX, line.rect.top, (std::min)(static_cast<int>(line.rect.right), line.matchX + 1), line.rect.bottom);
					::DrawTextW(hdc, pre, pre.GetLength(), &rcPre, baseFlags);
					curX = line.matchX;
				}

				if (curX < line.rect.right && !hit.IsEmpty())
				{
					if (hBoldFont != NULL)
					{
						::SelectObject(hdc, hBoldFont);
					}
					::SetTextColor(hdc, highlightColor);
					CRect rcHit(curX, line.rect.top, line.rect.right, line.rect.bottom);
					::DrawTextW(hdc, hit, hit.GetLength(), &rcHit, baseFlags | DT_END_ELLIPSIS);
					if (hBoldFont != NULL)
					{
						::SelectObject(hdc, hFont);
					}
					::SetTextColor(hdc, textColor);
					curX = line.matchX + line.matchW;
				}

				if (!post.IsEmpty() && curX < line.rect.right)
				{
					CRect rcPost(curX, line.rect.top, line.rect.right, line.rect.bottom);
					::DrawTextW(hdc, post, post.GetLength(), &rcPost, baseFlags | lastFlag);
				}
			}
		}

		::SetTextColor(hdc, oldCol);
		::SetBkMode(hdc, oldBk);
		::SelectObject(hdc, hOldFont);
		if (hBoldFont != NULL)
		{
			::DeleteObject(hBoldFont);
		}
		::DeleteObject(hFont);

		buf.ForceOpaqueAlpha(&clipRect);
	}

	float MeasureGdipTextWidth(
		Gdiplus::Graphics& g,
		const CString& text,
		const CString& fontName,
		float fontSizePx,
		bool bold)
	{
		if (text.IsEmpty())
		{
			return 0.0f;
		}

		auto font = CreateResolvedFont(fontName, fontSizePx, bold);
		Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
		fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces | Gdiplus::StringFormatFlagsNoWrap);

		const auto prevPixelOffset = g.GetPixelOffsetMode();
		g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeDefault);

		Gdiplus::RectF layout(0.0f, 0.0f, 4096.0f, 512.0f);
		Gdiplus::RectF bounds;
		g.MeasureString(text, text.GetLength(), font.get(), layout, &fmt, &bounds);

		g.SetPixelOffsetMode(prevPixelOffset);
		return bounds.Width;
	}

	void DrawTrafficLights(
		Gdiplus::Graphics& g,
		const CRect& rcClose,
		const CRect& rcMin,
		const CRect& rcPin,
		bool windowActive,
		bool groupHovered,
		int hoveredIndex,
		bool isPinned,
		bool isDark,
		float scale)
	{
		struct DotDef
		{
			CRect rect;
			Gdiplus::Color fill;
			Gdiplus::Color stroke;
			Gdiplus::Color glyph;
			int buttonId;
		};

		const DotDef dots[3] = {
			{ rcClose, Gdiplus::Color(255, 255, 95, 87),  Gdiplus::Color(255, 224, 68, 62),  Gdiplus::Color(225, 77, 0, 0),   1 },
			{ rcMin,   Gdiplus::Color(255, 254, 188, 46), Gdiplus::Color(255, 216, 158, 36), Gdiplus::Color(225, 105, 65, 0), 2 },
			{ rcPin,   Gdiplus::Color(255, 40, 200, 64),  Gdiplus::Color(255, 26, 171, 41),  Gdiplus::Color(225, 0, 75, 12),  3 }
		};

		const Gdiplus::Color inactiveFill = isDark
			? Gdiplus::Color(115, 128, 128, 136)
			: Gdiplus::Color(155, 195, 195, 202);
		const Gdiplus::Color inactiveStroke = isDark
			? Gdiplus::Color(145, 96, 96, 104)
			: Gdiplus::Color(175, 168, 168, 176);

		const float diameter = 12.0f * scale;

		for (int i = 0; i < 3; ++i)
		{
			const auto& dot = dots[i];
			if (dot.rect.IsRectEmpty())
			{
				continue;
			}

			const float cx = (dot.rect.left + dot.rect.right) * 0.5f;
			const float cy = (dot.rect.top + dot.rect.bottom) * 0.5f;
			const float x = cx - diameter * 0.5f;
			const float y = cy - diameter * 0.5f;

			const bool showColor = windowActive || groupHovered || (dot.buttonId == 3 && isPinned);
			const Gdiplus::Color fill = showColor ? dot.fill : inactiveFill;
			const Gdiplus::Color stroke = showColor ? dot.stroke : inactiveStroke;

			if (dot.buttonId == 3 && isPinned)
			{
				const float ringExpand = 2.2f * scale;
				Gdiplus::Pen pinRing(Gdiplus::Color(175, 40, 200, 64), 1.35f * scale);
				g.DrawEllipse(&pinRing, x - ringExpand, y - ringExpand, diameter + ringExpand * 2.0f, diameter + ringExpand * 2.0f);
			}

			Gdiplus::SolidBrush fillBrush(fill);
			g.FillEllipse(&fillBrush, x, y, diameter, diameter);

			Gdiplus::Pen strokePen(stroke, 0.75f * scale);
			g.DrawEllipse(&strokePen, x, y, diameter, diameter);

			if (groupHovered || hoveredIndex == dot.buttonId)
			{
				Gdiplus::Pen glyphPen(dot.glyph, (std::max)(1.1f, 1.3f * scale));
				glyphPen.SetStartCap(Gdiplus::LineCapRound);
				glyphPen.SetEndCap(Gdiplus::LineCapRound);

				const float r = 2.5f * scale;
				if (dot.buttonId == 1)
				{
					g.DrawLine(&glyphPen, cx - r, cy - r, cx + r, cy + r);
					g.DrawLine(&glyphPen, cx + r, cy - r, cx - r, cy + r);
				}
				else if (dot.buttonId == 2)
				{
					g.DrawLine(&glyphPen, cx - r - 0.3f * scale, cy, cx + r + 0.3f * scale, cy);
				}
				else
				{
					g.DrawLine(&glyphPen, cx - r, cy, cx + r, cy);
					g.DrawLine(&glyphPen, cx, cy - r, cx, cy + r);
				}
			}
		}
	}

	void DrawVectorIcon(Gdiplus::Graphics& g, ModernIcon icon, const Gdiplus::RectF& r, Gdiplus::Color color, float strokeWidth)
	{
		if (r.Width <= 1.0f || r.Height <= 1.0f)
		{
			return;
		}

		const float s = (std::min)(r.Width, r.Height);
		const float cx = r.X + r.Width * 0.5f;
		const float cy = r.Y + r.Height * 0.5f;

		Gdiplus::Pen pen(color, strokeWidth);
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		pen.SetLineJoin(Gdiplus::LineJoinRound);

		switch (icon)
		{
		case ModernIcon::Search:
		{
			const float rad = s * 0.28f;
			const float ox = cx - s * 0.08f;
			const float oy = cy - s * 0.08f;
			g.DrawEllipse(&pen, ox - rad, oy - rad, rad * 2.0f, rad * 2.0f);
			g.DrawLine(&pen, ox + rad * 0.72f, oy + rad * 0.72f, cx + s * 0.34f, cy + s * 0.34f);
			break;
		}
		case ModernIcon::Clear:
		case ModernIcon::Close:
		{
			const float d = s * 0.26f;
			g.DrawLine(&pen, cx - d, cy - d, cx + d, cy + d);
			g.DrawLine(&pen, cx + d, cy - d, cx - d, cy + d);
			break;
		}
		case ModernIcon::Minimize:
		{
			const float d = s * 0.30f;
			g.DrawLine(&pen, cx - d, cy, cx + d, cy);
			break;
		}
		case ModernIcon::ChevronDown:
		{
			const float w = s * 0.28f;
			const float h = s * 0.16f;
			g.DrawLine(&pen, cx - w, cy - h * 0.5f, cx, cy + h);
			g.DrawLine(&pen, cx, cy + h, cx + w, cy - h * 0.5f);
			break;
		}
		case ModernIcon::Back:
		{
			const float w = s * 0.16f;
			const float h = s * 0.28f;
			g.DrawLine(&pen, cx + w * 0.6f, cy - h, cx - w * 0.6f, cy);
			g.DrawLine(&pen, cx - w * 0.6f, cy, cx + w * 0.6f, cy + h);
			break;
		}
		case ModernIcon::Menu:
		{
			Gdiplus::SolidBrush dotBrush(color);
			const float dr = (std::max)(1.3f, s * 0.08f);
			const float spacing = s * 0.27f;
			for (int i = -1; i <= 1; ++i)
			{
				const float dx = cx + i * spacing;
				g.FillEllipse(&dotBrush, dx - dr, cy - dr, dr * 2.0f, dr * 2.0f);
			}
			break;
		}
		case ModernIcon::Groups:
		{
			const float l = cx - s * 0.34f;
			const float t = cy - s * 0.26f;
			const float w = s * 0.68f;
			const float h = s * 0.52f;
			Gdiplus::PointF pts[6] = {
				Gdiplus::PointF(l, t + h * 0.16f),
				Gdiplus::PointF(l + w * 0.36f, t + h * 0.16f),
				Gdiplus::PointF(l + w * 0.48f, t + h * 0.30f),
				Gdiplus::PointF(l + w, t + h * 0.30f),
				Gdiplus::PointF(l + w, t + h),
				Gdiplus::PointF(l, t + h)
			};
			g.DrawPolygon(&pen, pts, 6);
			break;
		}
		case ModernIcon::Palette:
		{
			// Clean half-filled contrast / appearance circle (universal Light/Dark theme icon)
			const float rad = s * 0.34f;
			const float d = rad * 2.0f;
			g.DrawEllipse(&pen, cx - rad, cy - rad, d, d);

			Gdiplus::GraphicsPath halfPath;
			halfPath.AddPie(cx - rad, cy - rad, d, d, -90.0f, 180.0f);
			Gdiplus::SolidBrush fillBrush(color);
			g.FillPath(&fillBrush, &halfPath);
			break;
		}
		case ModernIcon::Pin:
		{
			const float topY = cy - s * 0.30f;
			const float midY = cy + s * 0.04f;
			g.DrawLine(&pen, cx - s * 0.16f, topY, cx + s * 0.16f, topY);
			g.DrawLine(&pen, cx - s * 0.11f, topY, cx - s * 0.15f, midY);
			g.DrawLine(&pen, cx + s * 0.11f, topY, cx + s * 0.15f, midY);
			g.DrawLine(&pen, cx - s * 0.24f, midY, cx + s * 0.24f, midY);
			g.DrawLine(&pen, cx, midY, cx, cy + s * 0.34f);
			break;
		}
		case ModernIcon::Star:
		case ModernIcon::StarFilled:
		{
			const float outerR = s * 0.38f;
			const float innerR = s * 0.17f;
			Gdiplus::PointF pts[10];
			for (int i = 0; i < 10; ++i)
			{
				const float angle = (-90.0f + i * 36.0f) * 3.14159265f / 180.0f;
				const float rad = (i % 2 == 0) ? outerR : innerR;
				pts[i] = Gdiplus::PointF(cx + cosf(angle) * rad, cy + sinf(angle) * rad);
			}
			if (icon == ModernIcon::StarFilled)
			{
				Gdiplus::SolidBrush b(color);
				g.FillPolygon(&b, pts, 10);
			}
			else
			{
				g.DrawPolygon(&pen, pts, 10);
			}
			break;
		}
		case ModernIcon::StickyPin:
		{
			// Crisp angled modern pushpin icon for sticky/pinned clips
			Gdiplus::SolidBrush b(color);
			const float u = s * 0.08f;
			Gdiplus::PointF head[4] = {
				Gdiplus::PointF(cx + 0.2f * u, cy - 4.2f * u),
				Gdiplus::PointF(cx + 4.2f * u, cy - 0.2f * u),
				Gdiplus::PointF(cx + 2.8f * u, cy + 1.2f * u),
				Gdiplus::PointF(cx - 1.2f * u, cy - 2.8f * u)
			};
			g.FillPolygon(&b, head, 4);

			Gdiplus::PointF body[4] = {
				Gdiplus::PointF(cx - 0.6f * u, cy - 2.2f * u),
				Gdiplus::PointF(cx + 2.2f * u, cy + 0.6f * u),
				Gdiplus::PointF(cx + 0.2f * u, cy + 2.6f * u),
				Gdiplus::PointF(cx - 2.6f * u, cy - 0.2f * u)
			};
			g.FillPolygon(&b, body, 4);

			Gdiplus::Pen needlePen(color, (std::max)(1.3f, s * 0.11f));
			needlePen.SetStartCap(Gdiplus::LineCapRound);
			needlePen.SetEndCap(Gdiplus::LineCapRound);
			g.DrawLine(&needlePen, cx - 1.2f * u, cy + 1.2f * u, cx - 4.0f * u, cy + 4.0f * u);
			break;
		}
		case ModernIcon::FolderFilled:
		{
			const float l = cx - s * 0.36f;
			const float t = cy - s * 0.28f;
			const float w = s * 0.72f;
			const float h = s * 0.56f;
			Gdiplus::PointF pts[6] = {
				Gdiplus::PointF(l, t + h * 0.14f),
				Gdiplus::PointF(l + w * 0.38f, t + h * 0.14f),
				Gdiplus::PointF(l + w * 0.50f, t + h * 0.30f),
				Gdiplus::PointF(l + w, t + h * 0.30f),
				Gdiplus::PointF(l + w, t + h),
				Gdiplus::PointF(l, t + h)
			};
			Gdiplus::SolidBrush b(color);
			g.FillPolygon(&b, pts, 6);
			break;
		}
		case ModernIcon::InFolder:
		{
			const float l = cx - s * 0.34f;
			const float t = cy - s * 0.24f;
			const float w = s * 0.68f;
			const float h = s * 0.50f;
			Gdiplus::PointF pts[6] = {
				Gdiplus::PointF(l, t + h * 0.16f),
				Gdiplus::PointF(l + w * 0.36f, t + h * 0.16f),
				Gdiplus::PointF(l + w * 0.48f, t + h * 0.30f),
				Gdiplus::PointF(l + w, t + h * 0.30f),
				Gdiplus::PointF(l + w, t + h),
				Gdiplus::PointF(l, t + h)
			};
			g.DrawPolygon(&pen, pts, 6);
			break;
		}
		case ModernIcon::ShortcutKey:
		{
			// Crisp lightning / hotkey badge
			Gdiplus::PointF bolt[6] = {
				Gdiplus::PointF(cx + s * 0.06f, cy - s * 0.38f),
				Gdiplus::PointF(cx - s * 0.24f, cy + s * 0.04f),
				Gdiplus::PointF(cx - s * 0.02f, cy + s * 0.04f),
				Gdiplus::PointF(cx - s * 0.08f, cy + s * 0.38f),
				Gdiplus::PointF(cx + s * 0.24f, cy - s * 0.04f),
				Gdiplus::PointF(cx + s * 0.02f, cy - s * 0.04f)
			};
			Gdiplus::SolidBrush b(color);
			g.FillPolygon(&b, bolt, 6);
			break;
		}
		}
	}
}
