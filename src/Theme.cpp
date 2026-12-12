#include "stdafx.h"
#include ".\theme.h"
#include "..\Shared\TextConvert.h"
#include "Misc.h"
#include "Options.h"
#include "..\Shared\Tokenizer.h"
#include "CP_Main.h"

namespace
{
	bool ThemeXmlExists(const CString& themeName)
	{
		CString path = CGetSetOptions::GetPath(PATH_THEMES);
		path += themeName;
		path += _T(".xml");
		DWORD attrs = ::GetFileAttributes(path);
		return (attrs != INVALID_FILE_ATTRIBUTES) && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
	}
	COLORREF BlendColor(COLORREF base, COLORREF target, float t)
	{
		const float inv = 1.0f - t;
		const BYTE r = static_cast<BYTE>(GetRValue(base) * inv + GetRValue(target) * t + 0.5f);
		const BYTE g = static_cast<BYTE>(GetGValue(base) * inv + GetGValue(target) * t + 0.5f);
		const BYTE b = static_cast<BYTE>(GetBValue(base) * inv + GetBValue(target) * t + 0.5f);
		return RGB(r, g, b);
	}

	double PerceivedLuminance(COLORREF c)
	{
		return (0.299 * GetRValue(c) + 0.587 * GetGValue(c) + 0.114 * GetBValue(c)) / 255.0;
	}
}

bool CTheme::IsAutoThemeName(const CString& csTheme)
{
	return csTheme.IsEmpty() ||
		csTheme.CompareNoCase(_T("macOS (Auto)")) == 0 ||
		csTheme.CompareNoCase(_T("macOS Glass (Auto)")) == 0 ||
		csTheme.CompareNoCase(_T("Win11 Fluent (Auto)")) == 0;
}

CString CTheme::ResolveAutoThemeName(const CString& csTheme)
{
	const bool isDark = (DarkAppWindows10Setting() != FALSE);

	if (csTheme.IsEmpty() || csTheme.CompareNoCase(_T("macOS (Auto)")) == 0)
	{
		if (isDark)
		{
			return ThemeXmlExists(_T("macOS Dark")) ? _T("macOS Dark") : _T("DarkerDitto");
		}
		return ThemeXmlExists(_T("macOS Light")) ? _T("macOS Light") : _T("");
	}

	if (csTheme.CompareNoCase(_T("macOS Glass (Auto)")) == 0)
	{
		if (isDark)
		{
			return ThemeXmlExists(_T("macOS Glass Dark")) ? _T("macOS Glass Dark")
				: (ThemeXmlExists(_T("macOS Dark")) ? _T("macOS Dark") : _T("DarkerDitto"));
		}
		return ThemeXmlExists(_T("macOS Glass Light")) ? _T("macOS Glass Light")
			: (ThemeXmlExists(_T("macOS Light")) ? _T("macOS Light") : _T(""));
	}

	if (csTheme.CompareNoCase(_T("Win11 Fluent (Auto)")) == 0)
	{
		if (isDark)
		{
			return ThemeXmlExists(_T("Win11 Fluent Dark")) ? _T("Win11 Fluent Dark") : _T("DarkerDitto");
		}
		return ThemeXmlExists(_T("Win11 Fluent Light")) ? _T("Win11 Fluent Light") : _T("");
	}

	return csTheme;
}

CTheme::CTheme(void)
{
	m_lFileVersion = 0;
	m_LastWriteTime = 0;
	m_lastTheme = _T("");
	m_lastFollowWindows = false;
	m_lastWindowsAccent = CLR_NONE;

	LoadDefaults();
}

CTheme::~CTheme(void)
{
}


void CTheme::LoadDefaults()
{
	m_CaptionLeft = RGB(255, 255, 255);
	m_CaptionRight = RGB(204, 204, 204);

	m_Border = RGB(204, 204, 204);
	m_BorderTopMost = RGB(204, 204, 204);
	m_BorderNotConnected = RGB(204, 204, 204);

	m_CaptionLeftTopMost = RGB(255, 255, 255);
	m_CaptionRightTopMost = RGB(204, 204, 204);
	
	m_CaptionLeftNotConnected = RGB(255, 255, 255);
	m_CaptionRightNotConnected = RGB(255, 255, 0);

	m_CaptionTextColor = RGB(191, 191, 191);
	m_ListBoxOddRowsBG = RGB(255, 255, 255);
	m_ListBoxEvenRowsBG = RGB(243, 243, 243);
	m_ListBoxOddRowsText = RGB(0, 0, 0);
	m_ListBoxEvenRowsText = RGB(0, 0, 0);
	m_ListBoxSelectedBG = RGB(204, 204, 204);
	m_ListBoxSelectedNoFocusBG = RGB(204, 204, 204);
	m_ListBoxSelectedText = RGB(0, 0, 0);
	m_ListBoxSelectedNoFocusText = RGB(0, 0, 0);
	m_clipPastedColor = RGB(0, 255, 0);
	m_listSmallQuickPasteIndexColor = RGB(180, 180, 180);
	m_mainWindowBG = RGB(240, 240, 240);
	m_searchTextBoxFocusBG = RGB(255, 255, 255);
	m_searchTextBoxFocusText = RGB(0, 0, 0);
	m_searchTextBoxFocusBorder = RGB(255, 255, 255);
	m_searchTextHighlight = RGB(255, 0, 0);

	m_groupTreeBG = RGB(240, 240, 240);
	m_groupTreeText = RGB(127, 127, 127);

	m_descriptionWindowBG = RGB(240, 240, 240);
	m_descriptionWindowText = RGB(0, 0, 0);

	// Modern scrollbar defaults - rounded look
	m_scrollBarThumb = RGB(180, 180, 180);
	m_scrollBarThumbHover = RGB(140, 140, 140);
	m_scrollBarTrack = RGB(240, 240, 240);

	// v4 Modern UI defaults (Classic mode unless opted into via XML)
	m_windowStyle = ThemeWindowStyle::Classic;
	m_glassMode = ThemeGlassMode::None;
	m_glassTintColor = RGB(245, 245, 247);
	m_glassTintAlpha = 200;
	m_isDarkTheme = false;
	m_searchBarPosition = ThemeSearchPosition::Bottom;
	m_forceCaptionTop = false;
	m_selectionAccentBar = false;
	m_fontFamily = _T("Segoe UI Variable Text");

	m_cornerRadius = 0;
	m_itemCornerRadius = 0;
	m_searchCornerRadius = 0;
	m_windowPadding = 10;
	m_itemPaddingX = 10;
	m_itemPaddingY = 6;
	m_itemGap = 4;
	m_headerHeight = 38;
	m_footerHeight = 28;

	m_listBoxHoverBG = RGB(232, 232, 237);
	m_listBoxHoverText = RGB(0, 0, 0);
	m_itemDividerColor = RGB(229, 229, 234);
	m_accentColor = RGB(0, 122, 255);
	m_headerBG = RGB(239, 239, 242);
	m_headerTextColor = RGB(29, 29, 31);
	m_headerDividerColor = RGB(218, 218, 224);
	m_footerBG = RGB(239, 239, 242);
	m_footerTextColor = RGB(110, 110, 115);
	m_searchBoxBG = RGB(255, 255, 255);
	m_searchBoxBorder = RGB(210, 210, 215);
	m_searchBoxPlaceholder = RGB(142, 142, 147);
	m_searchBoxIconColor = RGB(142, 142, 147);
	m_keyBadgeBG = RGB(229, 229, 234);
	m_keyBadgeText = RGB(110, 110, 115);
	m_keyBadgeBorder = RGB(210, 210, 215);
	m_iconColor = RGB(99, 99, 102);
	m_iconHoverBG = RGB(220, 220, 226);

	m_captionSize = 25;
	m_captionFontSize = 19;
}

bool CTheme::Load(CString csTheme, bool bHeaderOnly, bool bCheckLastWriteTime)
{
	const bool followWindows10Theme = IsAutoThemeName(csTheme);
	if (followWindows10Theme)
	{
		csTheme = ResolveAutoThemeName(csTheme);
		Log(StrF(_T("Resolved auto Windows theme to: %s"), csTheme.IsEmpty() ? _T("(Default)") : csTheme));
	}

	COLORREF currentWinAccent = CLR_NONE;
	if (followWindows10Theme)
	{
		GetWindowsAccentColorRGB(currentWinAccent);
	}

	if (csTheme.IsEmpty() || csTheme == _T("Ditto") || csTheme == _T("(Default)") || csTheme == _T("(Ditto)"))
	{
		LoadDefaults();

		if (followWindows10Theme)
		{
			LoadWindowsAccentColor();
		}

		m_LastWriteTime = 0;
		m_lastTheme = _T("");
		m_lastFollowWindows = followWindows10Theme;
		m_lastWindowsAccent = currentWinAccent;

		Log(_T("Loading default ditto values for themes"));

		return false;
	}

	CString csPath = CGetSetOptions::GetPath(PATH_THEMES);
	csPath += csTheme;
	csPath += ".xml";

	__int64 LastWrite = GetLastWriteTime(csPath);

	if (bCheckLastWriteTime)
	{
		if (m_lastTheme == csTheme &&
			LastWrite == m_LastWriteTime &&
			m_lastFollowWindows == followWindows10Theme &&
			(!followWindows10Theme || m_lastWindowsAccent == currentWinAccent))
		{
			return true;
		}
	}

	LoadDefaults();

	m_LastWriteTime = LastWrite;
	m_lastTheme = csTheme;
	m_lastFollowWindows = followWindows10Theme;
	m_lastWindowsAccent = currentWinAccent;

	Log(StrF(_T("Loading Theme %s"), csPath));

	TiXmlDocument doc;
	if(!doc.LoadFile(csPath.GetBuffer()))
	{
		m_csLastError.Format(_T("Error loading Theme %s - reason = %s"), csPath, doc.ErrorDesc());
		ASSERT(!m_csLastError);
		Log(m_csLastError);
		return false;
	}

	TiXmlElement *ItemHeader = doc.FirstChildElement("Ditto_Theme_File");
	if(!ItemHeader)
	{
		m_csLastError.Format(_T("Error finding the section Ditto_Theme_File"));
		ASSERT(!m_csLastError);
		Log(m_csLastError);
		return false;
	}

	CString csVersion = ItemHeader->Attribute("Version");
	m_lFileVersion = ATOI(csVersion);
	m_csAuthor = ItemHeader->Attribute("Author");
	m_csNotes = ItemHeader->Attribute("Notes");

	if(bHeaderOnly)
		return true;


	LoadColor(ItemHeader, "CaptionLeft", m_CaptionLeft);
	LoadColor(ItemHeader, "CaptionRight", m_CaptionRight);
	LoadColor(ItemHeader, "CaptionLeftTopMost", m_CaptionLeftTopMost);
	LoadColor(ItemHeader, "CaptionRightTopMost", m_CaptionRightTopMost);
	LoadColor(ItemHeader, "CaptionLeftNotConnected", m_CaptionLeftNotConnected);
	LoadColor(ItemHeader, "CaptionRightNotConnected", m_CaptionRightNotConnected);
	LoadColor(ItemHeader, "CaptionTextColor", m_CaptionTextColor);
	LoadColor(ItemHeader, "ListBoxOddRowsBG", m_ListBoxOddRowsBG);
	LoadColor(ItemHeader, "ListBoxEvenRowsBG", m_ListBoxEvenRowsBG);
	LoadColor(ItemHeader, "ListBoxOddRowsText", m_ListBoxOddRowsText);
	LoadColor(ItemHeader, "ListBoxEvenRowsText", m_ListBoxEvenRowsText);
	LoadColor(ItemHeader, "ListBoxSelectedBG", m_ListBoxSelectedBG);
	LoadColor(ItemHeader, "ListBoxSelectedNoFocusBG", m_ListBoxSelectedNoFocusBG);
	LoadColor(ItemHeader, "ListBoxSelectedText", m_ListBoxSelectedText);
	LoadColor(ItemHeader, "ListBoxSelectedNoFocusText", m_ListBoxSelectedNoFocusText);
	LoadColor(ItemHeader, "ClipPastedColor", m_clipPastedColor);
	LoadColor(ItemHeader, "MainWindowBG", m_mainWindowBG);
	LoadColor(ItemHeader, "SearchTextBoxFocusBG", m_searchTextBoxFocusBG);
	LoadColor(ItemHeader, "SearchTextBoxFocusText", m_searchTextBoxFocusText);
	LoadColor(ItemHeader, "SearchTextBoxFocusBorder", m_searchTextBoxFocusBorder);
	LoadColor(ItemHeader, "SearchTextHighlight", m_searchTextHighlight);

	LoadColor(ItemHeader, "Border", m_Border);
	LoadColor(ItemHeader, "BorderTopMost", m_BorderTopMost);
	LoadColor(ItemHeader, "BorderNotConnected", m_BorderNotConnected);

	LoadColor(ItemHeader, "GroupTreeBG", m_groupTreeBG);
	LoadColor(ItemHeader, "GroupTreeText", m_groupTreeText);
	
	LoadInt(ItemHeader, "CaptionSize", m_captionSize);
	LoadInt(ItemHeader, "CaptionFontSize", m_captionFontSize);

	LoadColor(ItemHeader, "DescriptionWindowBG", m_descriptionWindowBG);
	LoadColor(ItemHeader, "DescriptionWindowText", m_descriptionWindowText);

	// Modern scrollbar colors
	LoadColor(ItemHeader, "ScrollBarThumb", m_scrollBarThumb, true);
	LoadColor(ItemHeader, "ScrollBarThumbHover", m_scrollBarThumbHover, true);
	LoadColor(ItemHeader, "ScrollBarTrack", m_scrollBarTrack, true);

	// Derive sensible v4 fallbacks from loaded base colors before reading explicit v4 overrides
	m_listBoxHoverText = m_ListBoxOddRowsText;
	m_searchBoxBG = m_mainWindowBG;
	m_headerBG = m_mainWindowBG;
	m_footerBG = m_mainWindowBG;
	m_headerTextColor = m_CaptionTextColor;
	m_glassTintColor = m_mainWindowBG;

	// v4 Modern UI fields (all optional so v2/v3 XML themes remain 100% compatible)
	CString csWindowStyle;
	if (LoadString(ItemHeader, "WindowStyle", csWindowStyle))
	{
		if (csWindowStyle.CompareNoCase(_T("MacOS")) == 0 || csWindowStyle.CompareNoCase(_T("Mac")) == 0)
		{
			m_windowStyle = ThemeWindowStyle::MacOS;
		}
		else if (csWindowStyle.CompareNoCase(_T("Win11")) == 0 || csWindowStyle.CompareNoCase(_T("Fluent")) == 0)
		{
			m_windowStyle = ThemeWindowStyle::Win11;
		}
		else
		{
			m_windowStyle = ThemeWindowStyle::Classic;
		}
	}

	CString csGlassMode;
	if (LoadString(ItemHeader, "GlassMode", csGlassMode))
	{
		if (csGlassMode.CompareNoCase(_T("Acrylic")) == 0)
		{
			m_glassMode = ThemeGlassMode::Acrylic;
		}
		else if (csGlassMode.CompareNoCase(_T("Mica")) == 0)
		{
			m_glassMode = ThemeGlassMode::Mica;
		}
		else if (csGlassMode.CompareNoCase(_T("MicaAlt")) == 0)
		{
			m_glassMode = ThemeGlassMode::MicaAlt;
		}
		else
		{
			m_glassMode = ThemeGlassMode::None;
		}
	}

	LoadColor(ItemHeader, "GlassTintColor", m_glassTintColor, true);
	LoadInt(ItemHeader, "GlassTintAlpha", m_glassTintAlpha, true);
	if (m_glassTintAlpha < 0) m_glassTintAlpha = 0;
	if (m_glassTintAlpha > 255) m_glassTintAlpha = 255;

	int intFlag = 0;
	if (LoadInt(ItemHeader, "IsDarkTheme", intFlag, true))
	{
		m_isDarkTheme = (intFlag != 0);
	}

	CString csSearchPos;
	if (LoadString(ItemHeader, "SearchBarPosition", csSearchPos))
	{
		if (csSearchPos.CompareNoCase(_T("Top")) == 0)
		{
			m_searchBarPosition = ThemeSearchPosition::Top;
		}
		else
		{
			m_searchBarPosition = ThemeSearchPosition::Bottom;
		}
	}

	if (LoadInt(ItemHeader, "ForceCaptionTop", intFlag, true))
	{
		m_forceCaptionTop = (intFlag != 0);
	}
	if (LoadInt(ItemHeader, "SelectionAccentBar", intFlag, true))
	{
		m_selectionAccentBar = (intFlag != 0);
	}

	CString csFontFamily;
	if (LoadString(ItemHeader, "FontFamily", csFontFamily) && !csFontFamily.IsEmpty())
	{
		m_fontFamily = csFontFamily;
	}

	LoadInt(ItemHeader, "CornerRadius", m_cornerRadius, true);
	LoadInt(ItemHeader, "ItemCornerRadius", m_itemCornerRadius, true);
	LoadInt(ItemHeader, "SearchCornerRadius", m_searchCornerRadius, true);
	LoadInt(ItemHeader, "WindowPadding", m_windowPadding, true);
	LoadInt(ItemHeader, "ItemPaddingX", m_itemPaddingX, true);
	LoadInt(ItemHeader, "ItemPaddingY", m_itemPaddingY, true);
	LoadInt(ItemHeader, "ItemGap", m_itemGap, true);
	LoadInt(ItemHeader, "HeaderHeight", m_headerHeight, true);
	LoadInt(ItemHeader, "FooterHeight", m_footerHeight, true);

	LoadColor(ItemHeader, "ListBoxHoverBG", m_listBoxHoverBG, true);
	LoadColor(ItemHeader, "ListBoxHoverText", m_listBoxHoverText, true);
	LoadColor(ItemHeader, "ItemDividerColor", m_itemDividerColor, true);
	LoadColor(ItemHeader, "AccentColor", m_accentColor, true);
	LoadColor(ItemHeader, "HeaderBG", m_headerBG, true);
	LoadColor(ItemHeader, "HeaderTextColor", m_headerTextColor, true);
	LoadColor(ItemHeader, "HeaderDividerColor", m_headerDividerColor, true);
	LoadColor(ItemHeader, "FooterBG", m_footerBG, true);
	LoadColor(ItemHeader, "FooterTextColor", m_footerTextColor, true);
	LoadColor(ItemHeader, "SearchBoxBG", m_searchBoxBG, true);
	LoadColor(ItemHeader, "SearchBoxBorder", m_searchBoxBorder, true);
	LoadColor(ItemHeader, "SearchBoxPlaceholder", m_searchBoxPlaceholder, true);
	LoadColor(ItemHeader, "SearchBoxIconColor", m_searchBoxIconColor, true);
	LoadColor(ItemHeader, "KeyBadgeBG", m_keyBadgeBG, true);
	LoadColor(ItemHeader, "KeyBadgeText", m_keyBadgeText, true);
	LoadColor(ItemHeader, "KeyBadgeBorder", m_keyBadgeBorder, true);
	LoadColor(ItemHeader, "IconColor", m_iconColor, true);
	LoadColor(ItemHeader, "IconHoverBG", m_iconHoverBG, true);
	LoadColor(ItemHeader, "ListSmallQuickPasteIndexColor", m_listSmallQuickPasteIndexColor, true);

	if (followWindows10Theme)
	{
		if (IsModernStyle())
		{
			ApplyModernWindowsAccent();
		}
		else
		{
			LoadWindowsAccentColor();
		}
	}

	return true;
}

void CTheme::ApplyModernWindowsAccent()
{
	COLORREF accent = CLR_NONE;
	if (!GetWindowsAccentColorRGB(accent))
	{
		return;
	}

	// Keep accent legible and balanced on dark or light surfaces
	COLORREF harmonized = accent;
	double lum = PerceivedLuminance(harmonized);
	if (m_isDarkTheme)
	{
		if (lum < 0.34)
		{
			harmonized = BlendColor(harmonized, RGB(255, 255, 255), 0.28f);
		}
	}
	else
	{
		if (lum > 0.68)
		{
			harmonized = BlendColor(harmonized, RGB(0, 0, 0), 0.28f);
		}
	}

	m_accentColor = harmonized;
	m_searchTextBoxFocusBorder = harmonized;
	m_searchTextHighlight = m_isDarkTheme ? BlendColor(harmonized, RGB(255, 255, 255), 0.30f) : harmonized;
	m_BorderTopMost = harmonized;

	if (m_windowStyle == ThemeWindowStyle::MacOS)
	{
		m_ListBoxSelectedBG = harmonized;
		m_ListBoxSelectedText = (PerceivedLuminance(harmonized) > 0.62) ? RGB(17, 17, 20) : RGB(255, 255, 255);
	}
}

void CTheme::LoadWindowsAccentColor()
{
	DWORD accent = Windows10AccentColor();
	if (accent != -1)
	{
		//windows seems to be bgr, convert to rgb
		auto r = GetRValue(accent);
		auto g = GetGValue(accent);
		auto b = GetBValue(accent);

		m_clipPastedColor = RGB(b, g, r);
		m_searchTextBoxFocusBorder = m_clipPastedColor;
		m_searchTextHighlight = m_clipPastedColor;

		//if (Windows10ColorTitleBar())
		//{
		//	m_CaptionRight = m_clipPastedColor;
		//	m_CaptionLeft = m_clipPastedColor;
		//	m_Border = m_clipPastedColor;
		//}
	}
}

COLORREF HslToRgb(float h, float s, float l)
{
	if (s == 0.0f)
	{
		// Grayscale, achromatic
		BYTE gray = static_cast<BYTE>(l * 255.0f + 0.5f);
		return RGB(gray, gray, gray);
	}

	auto hueToRgb = [](float p, float q, float t) -> float
	{
		if (t < 0.0f) t += 1.0f;
		if (t > 1.0f) t -= 1.0f;
		if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
		if (t < 1.0f / 2.0f) return q;
		if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
		return p;
	};

	float q = l < 0.5f ? l * (1.0f + s) : l + s - l * s;
	float p = 2.0f * l - q;
	float h_norm = h / 360.0f;

	float r_f = hueToRgb(p, q, h_norm + 1.0f / 3.0f);
	float g_f = hueToRgb(p, q, h_norm);
	float b_f = hueToRgb(p, q, h_norm - 1.0f / 3.0f);

	BYTE r = static_cast<BYTE>(r_f * 255.0f + 0.5f);
	BYTE g = static_cast<BYTE>(g_f * 255.0f + 0.5f);
	BYTE b = static_cast<BYTE>(b_f * 255.0f + 0.5f);

	return RGB(r, g, b);
}

bool CTheme::LoadColor(TiXmlElement *pParent, CStringA csNode, COLORREF &Color, bool bOptional)
{
	int intValue = 0;
	return LoadElement(pParent, csNode, Color, intValue, bOptional);
}

bool CTheme::LoadInt(TiXmlElement *pParent, CStringA csNode, int &intValue, bool bOptional)
{
	COLORREF colorValue = 0;
	return LoadElement(pParent, csNode, colorValue, intValue, bOptional);
}

bool CTheme::LoadString(TiXmlElement *pParent, CStringA csNode, CString &strValue)
{
	TiXmlElement *pNode = pParent->FirstChildElement(csNode);
	if (pNode == NULL)
	{
		return false;
	}

	TiXmlNode *pText = pNode->FirstChild();
	if (pText == NULL)
	{
		return false;
	}

	strValue = pText->Value();
	strValue.Trim();
	return !strValue.IsEmpty();
}

bool CTheme::LoadElement(TiXmlElement *pParent, CStringA csNode, COLORREF &Color, int &intValue, bool bOptional)
{
	TiXmlElement *pColorNode = pParent->FirstChildElement(csNode);
	if(pColorNode == NULL)
	{
		if (!bOptional)
		{
			m_csLastError.Format(_T("Theme Load, error loading Node = %s"), csNode);
			Log(m_csLastError);
		}
		return false;
	}

	TiXmlNode *pColor = pColorNode->FirstChild();
	if(pColor == NULL)
	{
		if (!bOptional)
		{
			m_csLastError.Format(_T("Theme Load, error getting node text for = %s"), csNode);
			Log(m_csLastError);
		}
		return false;
	}
	
	CString csColor = pColor->Value();
	csColor.Trim();

	if (csColor.IsEmpty())
	{
		return false;
	}

	if (csColor.GetLength() > 4 && csColor.Left(4).CompareNoCase(_T("rgb(")) == 0)
	{
		CString values = csColor.Mid(4, csColor.GetLength() - 5);
		values.Trim();

		CTokenizer token(values, _T(", "));
		CString csR, csG, csB;

		token.Next(csR);
		token.Next(csG);
		token.Next(csB);

		csR.Trim();
		csG.Trim();
		csB.Trim();

		if (!csR.IsEmpty() && csG.IsEmpty() && csB.IsEmpty())
		{
			Color = ATOI(csR);
		}
		else if (!csR.IsEmpty() && !csG.IsEmpty() && !csB.IsEmpty())
		{
			Color = RGB(ATOI(csR), ATOI(csG), ATOI(csB));
		}
		else
		{
			m_csLastError.Format(_T("Theme Load, malformed/incomplete RGB value for Node = %s, Value = %s"), csNode, csColor);
			Log(m_csLastError);
			return false;
		}
	}
	else if (csColor.GetLength() > 4 && csColor.Left(4).CompareNoCase(_T("hsl(")) == 0)
	{
		CString values = csColor.Mid(4, csColor.GetLength() - 5);
		values.Trim();

		CTokenizer token(values, _T(", %"));
		CString csH, csS, csL;

		token.Next(csH);
		token.Next(csS);
		token.Next(csL);

		csH.Trim();
		csS.Trim();
		csL.Trim();

		if (!csH.IsEmpty() && !csS.IsEmpty() && !csL.IsEmpty())
		{
			float h = (float)_tstof(csH);
			float s = (float)_tstof(csS);
			float l = (float)_tstof(csL);

			s = max(0.0f, min(100.0f, s)) / 100.0f;
			l = max(0.0f, min(100.0f, l)) / 100.0f;

			Color = HslToRgb(h, s, l);
		}
		else
		{
			m_csLastError.Format(_T("Theme Load, malformed/incomplete HSL value for Node = %s, Value = %s"), csNode, csColor);
			Log(m_csLastError);
			return false;
		}
	}
	else if (csColor.GetAt(0) == _T('#') && csColor.GetLength() == 7)
	{
		long r = _tcstol(csColor.Mid(1, 2), NULL, 16);
		long g = _tcstol(csColor.Mid(3, 2), NULL, 16);
		long b = _tcstol(csColor.Mid(5, 2), NULL, 16);

		Color = RGB(r, g, b);
	}
	else
	{
		intValue = ATOI(csColor);
		Color = (COLORREF)intValue;
	}

	return true;
}
