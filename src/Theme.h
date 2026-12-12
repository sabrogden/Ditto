#pragma once

#include "tinyxml\Tinyxml.h"
#include "tinyxml\tinystr.h"

enum class ThemeWindowStyle
{
	Classic = 0,
	MacOS = 1,
	Win11 = 2
};

enum class ThemeGlassMode
{
	None = 0,
	Mica = 1,
	Acrylic = 2,
	MicaAlt = 3
};

enum class ThemeSearchPosition
{
	Bottom = 0,
	Top = 1
};

class CTheme
{
public:
	CTheme(void);
	~CTheme(void);

	bool Load(CString csTheme, bool bHeaderOnly = false, bool bCheckLastWriteTime = false);	

	COLORREF CaptionLeft() const { return m_CaptionLeft; }
	COLORREF CaptionRight() const { return m_CaptionRight; }
	COLORREF Border() const { return m_Border; }
	COLORREF BorderTopMost() const { return m_BorderTopMost; }
	COLORREF BorderNotConnected() const { return m_BorderNotConnected; }
	COLORREF CaptionLeftTopMost() const { return m_CaptionLeftTopMost; }
	COLORREF CaptionRightTopMost() const { return m_CaptionRightTopMost; }
	COLORREF CaptionLeftNotConnected() const { return m_CaptionLeftNotConnected; }
	COLORREF CaptionRightNotConnected() const { return m_CaptionRightNotConnected; }
	COLORREF CaptionTextColor() const { return m_CaptionTextColor; }
	
	COLORREF ListBoxOddRowsBG() const { return m_ListBoxOddRowsBG; }
	COLORREF ListBoxEvenRowsBG() const { return m_ListBoxEvenRowsBG; }
	COLORREF ListBoxOddRowsText() const { return m_ListBoxOddRowsText; }
	COLORREF ListBoxEvenRowsText() const { return m_ListBoxEvenRowsText; }
	COLORREF ListBoxSelectedBG() const { return m_ListBoxSelectedBG; }
	COLORREF ListBoxSelectedNoFocusBG() const { return m_ListBoxSelectedNoFocusBG; }
	COLORREF ListBoxSelectedText() const { return m_ListBoxSelectedText; }
	COLORREF ListBoxSelectedNoFocusText() const { return m_ListBoxSelectedNoFocusText; }
	COLORREF ClipPastedColor() const { return m_clipPastedColor; }

	COLORREF ListSmallQuickPasteIndexColor() const { return m_listSmallQuickPasteIndexColor; }
	COLORREF MainWindowBG() const { return m_mainWindowBG; }
	COLORREF SearchTextBoxFocusBG() const { return m_searchTextBoxFocusBG; }
	COLORREF SearchTextBoxFocusText() const { return m_searchTextBoxFocusText; }
	COLORREF SearchTextBoxFocusBorder() const { return m_searchTextBoxFocusBorder; }
	COLORREF SearchTextHighlight() const { return m_searchTextHighlight; }

	COLORREF GroupTreeBG() const { return m_groupTreeBG; }
	COLORREF GroupTreeText() const { return m_groupTreeText; }

	int GetCaptionSize() const { return m_captionSize; }
	int GetCaptionFontSize() const { return m_captionFontSize; }

	COLORREF DescriptionWindowBG() const { return m_descriptionWindowBG; }
	COLORREF DescriptionWindowText() const { return m_descriptionWindowText; }

	// Modern scrollbar colors
	COLORREF ScrollBarThumb() const { return m_scrollBarThumb; }
	COLORREF ScrollBarThumbHover() const { return m_scrollBarThumbHover; }
	COLORREF ScrollBarTrack() const { return m_scrollBarTrack; }

	// v4 Modern UI style / glass properties
	ThemeWindowStyle WindowStyle() const { return m_windowStyle; }
	bool IsModernStyle() const { return m_windowStyle != ThemeWindowStyle::Classic; }
	ThemeGlassMode GlassMode() const { return m_glassMode; }
	bool HasGlassBackdrop() const { return m_glassMode != ThemeGlassMode::None; }
	COLORREF GlassTintColor() const { return m_glassTintColor; }
	int GlassTintAlpha() const { return m_glassTintAlpha; }
	bool IsDarkTheme() const { return m_isDarkTheme; }
	ThemeSearchPosition SearchBarPosition() const { return m_searchBarPosition; }
	bool ForceCaptionTop() const { return m_forceCaptionTop; }
	bool SelectionAccentBar() const { return m_selectionAccentBar; }
	CString FontFamily() const { return m_fontFamily; }

	// v4 Geometry
	int CornerRadius() const { return m_cornerRadius; }
	int ItemCornerRadius() const { return m_itemCornerRadius; }
	int SearchCornerRadius() const { return m_searchCornerRadius; }
	int WindowPadding() const { return m_windowPadding; }
	int ItemPaddingX() const { return m_itemPaddingX; }
	int ItemPaddingY() const { return m_itemPaddingY; }
	int ItemGap() const { return m_itemGap; }
	int HeaderHeight() const { return m_headerHeight; }
	int FooterHeight() const { return m_footerHeight; }

	// v4 Extended palette
	COLORREF ListBoxHoverBG() const { return m_listBoxHoverBG; }
	COLORREF ListBoxHoverText() const { return m_listBoxHoverText; }
	COLORREF ItemDividerColor() const { return m_itemDividerColor; }
	COLORREF AccentColor() const { return m_accentColor; }
	COLORREF HeaderBG() const { return m_headerBG; }
	COLORREF HeaderTextColor() const { return m_headerTextColor; }
	COLORREF HeaderDividerColor() const { return m_headerDividerColor; }
	COLORREF FooterBG() const { return m_footerBG; }
	COLORREF FooterTextColor() const { return m_footerTextColor; }
	COLORREF SearchBoxBG() const { return m_searchBoxBG; }
	COLORREF SearchBoxBorder() const { return m_searchBoxBorder; }
	COLORREF SearchBoxPlaceholder() const { return m_searchBoxPlaceholder; }
	COLORREF SearchBoxIconColor() const { return m_searchBoxIconColor; }
	COLORREF KeyBadgeBG() const { return m_keyBadgeBG; }
	COLORREF KeyBadgeText() const { return m_keyBadgeText; }
	COLORREF KeyBadgeBorder() const { return m_keyBadgeBorder; }
	COLORREF IconColor() const { return m_iconColor; }
	COLORREF IconHoverBG() const { return m_iconHoverBG; }

	CString Notes() const { return m_csNotes; }
	CString Author() const { return m_csAuthor; }
	long FileVersion() const { return m_lFileVersion; }
	CString LastThemeName() const { return m_lastTheme; }

	CString LastError() const { return m_csLastError; }

	static bool IsAutoThemeName(const CString& csTheme);
	static CString ResolveAutoThemeName(const CString& csTheme);

protected:
	bool LoadElement(TiXmlElement *pParent, CStringA csNode, COLORREF &Color, int &intValue, bool bOptional = false);

	bool LoadInt(TiXmlElement *pParent, CStringA csNode, int &intValue, bool bOptional = false);
	bool LoadColor(TiXmlElement *pParent, CStringA csNode, COLORREF &Color, bool bOptional = false);
	bool LoadString(TiXmlElement *pParent, CStringA csNode, CString &strValue);
	void LoadWindowsAccentColor();
	void ApplyModernWindowsAccent();

protected:
	COLORREF m_CaptionLeft;
	COLORREF m_CaptionRight;
	COLORREF m_CaptionLeftTopMost;
	COLORREF m_CaptionRightTopMost;
	COLORREF m_CaptionLeftNotConnected;
	COLORREF m_CaptionRightNotConnected;
	COLORREF m_CaptionTextColor;

	COLORREF m_ListBoxOddRowsBG;
	COLORREF m_ListBoxEvenRowsBG;
	COLORREF m_ListBoxOddRowsText;
	COLORREF m_ListBoxEvenRowsText;
	COLORREF m_ListBoxSelectedBG;
	COLORREF m_ListBoxSelectedNoFocusBG;
	COLORREF m_ListBoxSelectedText;
	COLORREF m_ListBoxSelectedNoFocusText;	
	COLORREF m_clipPastedColor;
	COLORREF m_listSmallQuickPasteIndexColor;
	COLORREF m_mainWindowBG;
	COLORREF m_Border;
	COLORREF m_BorderTopMost;
	COLORREF m_BorderNotConnected;
	COLORREF m_searchTextBoxFocusBG;
	COLORREF m_searchTextBoxFocusText;
	COLORREF m_searchTextBoxFocusBorder;
	COLORREF m_searchTextHighlight;

	COLORREF m_groupTreeBG;
	COLORREF m_groupTreeText;

	COLORREF m_descriptionWindowBG;
	COLORREF m_descriptionWindowText;

	// Modern scrollbar colors
	COLORREF m_scrollBarThumb;
	COLORREF m_scrollBarThumbHover;
	COLORREF m_scrollBarTrack;

	// v4 Modern UI properties
	ThemeWindowStyle m_windowStyle;
	ThemeGlassMode m_glassMode;
	COLORREF m_glassTintColor;
	int m_glassTintAlpha;
	bool m_isDarkTheme;
	ThemeSearchPosition m_searchBarPosition;
	bool m_forceCaptionTop;
	bool m_selectionAccentBar;
	CString m_fontFamily;

	int m_cornerRadius;
	int m_itemCornerRadius;
	int m_searchCornerRadius;
	int m_windowPadding;
	int m_itemPaddingX;
	int m_itemPaddingY;
	int m_itemGap;
	int m_headerHeight;
	int m_footerHeight;

	COLORREF m_listBoxHoverBG;
	COLORREF m_listBoxHoverText;
	COLORREF m_itemDividerColor;
	COLORREF m_accentColor;
	COLORREF m_headerBG;
	COLORREF m_headerTextColor;
	COLORREF m_headerDividerColor;
	COLORREF m_footerBG;
	COLORREF m_footerTextColor;
	COLORREF m_searchBoxBG;
	COLORREF m_searchBoxBorder;
	COLORREF m_searchBoxPlaceholder;
	COLORREF m_searchBoxIconColor;
	COLORREF m_keyBadgeBG;
	COLORREF m_keyBadgeText;
	COLORREF m_keyBadgeBorder;
	COLORREF m_iconColor;
	COLORREF m_iconHoverBG;

	int m_captionSize;
	int m_captionFontSize;

	CString m_csLastError;
	long m_lFileVersion;
	CString m_csAuthor;
	CString m_csNotes;

	__int64 m_LastWriteTime;
	CString m_lastTheme;
	bool m_lastFollowWindows;
	COLORREF m_lastWindowsAccent;

	void LoadDefaults();
};
