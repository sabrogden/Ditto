#pragma once

#include <dwmapi.h>
#include <uxtheme.h>
#include <memory>
#include <vector>

class CTheme;

enum class ModernIcon
{
	Search,
	Clear,
	ChevronDown,
	Palette,
	Groups,
	Menu,
	Pin,
	Back,
	Close,
	Minimize,
	Star,
	StarFilled,
	StickyPin,
	FolderFilled,
	InFolder,
	ShortcutKey
};

class ModernDIBBuffer
{
public:
	ModernDIBBuffer(HDC refDC, int width, int height);
	~ModernDIBBuffer();

	ModernDIBBuffer(const ModernDIBBuffer&) = delete;
	ModernDIBBuffer& operator=(const ModernDIBBuffer&) = delete;

	bool IsValid() const { return m_memDC != NULL && m_hBitmap != NULL && m_pBits != nullptr && m_width > 0 && m_height > 0; }
	HDC DC() const { return m_memDC; }
	int Width() const { return m_width; }
	int Height() const { return m_height; }
	void* Bits() const { return m_pBits; }

	void ClearPremultiplied(Gdiplus::Color color);
	void ForceOpaqueAlpha(const CRect* pRect = nullptr);
	void FixZeroAlphaPixels(const CRect& rc, BYTE alpha = 255);
	void BlitTo(HDC targetDC, int dstX = 0, int dstY = 0) const;

private:
	HDC m_memDC;
	HBITMAP m_hBitmap;
	HBITMAP m_hOldBitmap;
	void* m_pBits;
	int m_width;
	int m_height;
};

class ModernGraphicsScope
{
public:
	explicit ModernGraphicsScope(ModernDIBBuffer& buf);
	~ModernGraphicsScope();

	ModernGraphicsScope(const ModernGraphicsScope&) = delete;
	ModernGraphicsScope& operator=(const ModernGraphicsScope&) = delete;

	bool IsValid() const { return m_graphics != nullptr; }
	Gdiplus::Graphics& G() { return *m_graphics; }

private:
	std::unique_ptr<Gdiplus::Bitmap> m_bitmap;
	std::unique_ptr<Gdiplus::Graphics> m_graphics;
};

namespace ModernUI
{
	struct ClearTypeLineLayout
	{
		CString text;
		CRect rect;
		bool isLastLine = false;
		int matchStart = -1;
		int matchLen = 0;
		int matchX = 0;
		int matchW = 0;
	};

	bool IsGlassBackdropActive(const CTheme& theme);
	void ApplyWindowThemeEffects(HWND hWnd, const CTheme& theme, bool forceOpaqueClient = false);
	void ApplyAppDarkMenuMode(bool isDark);
	void ApplyControlTheme(HWND hWnd, bool isDark);

	Gdiplus::Color ToGdipColor(COLORREF c, BYTE alpha = 255);
	Gdiplus::RectF ToRectF(const CRect& rc);

	void AddRoundedRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius);
	void FillRoundedRect(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, float radius, Gdiplus::Color fill);
	void StrokeRoundedRect(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, float radius, Gdiplus::Color stroke, float penWidth = 1.0f);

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
		bool onGlass);

	void DrawClearTypeText(
		ModernDIBBuffer& buf,
		const CString& text,
		const CRect& rect,
		const CString& fontName,
		int fontSizePx,
		bool bold,
		COLORREF color,
		UINT dtFlags,
		bool onGlass = false);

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
		float& outFirstLineCenterY);

	void DrawClearTypeLines(
		ModernDIBBuffer& buf,
		const std::vector<ClearTypeLineLayout>& lines,
		const CRect& clipRect,
		const CString& fontName,
		int fontSizePx,
		bool bold,
		COLORREF textColor,
		COLORREF highlightColor,
		bool onGlass = false);

	float MeasureGdipTextWidth(
		Gdiplus::Graphics& g,
		const CString& text,
		const CString& fontName,
		float fontSizePx,
		bool bold);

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
		float scale);

	void DrawVectorIcon(
		Gdiplus::Graphics& g,
		ModernIcon icon,
		const Gdiplus::RectF& r,
		Gdiplus::Color color,
		float strokeWidth = 1.5f);
}
