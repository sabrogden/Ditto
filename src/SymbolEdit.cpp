// AeroEdit.cpp : implementation file
//

#include "stdafx.h"
#include "SymbolEdit.h"
#include "cp_main.h"
#include "QListCtrl.h"
#include "..\Shared\TextConvert.h"
#include "ModernUI.h"
#include <algorithm>

// CSymbolEdit

#define RANGE_START 3000
#define CLEAR_LIST 3010
#define LIST_MAX_COUNT 10
#define MAX_SAVED_SEARCH_LENGTH 50

IMPLEMENT_DYNAMIC(CSymbolEdit, CEdit)

CSymbolEdit::CSymbolEdit() :
	m_hSymbolIcon(NULL),
	m_bInternalIcon(false),
	m_colorPromptText(RGB(127, 127, 127)),
	m_centerTextDiff(0),
	m_lastHeight(0),
	m_trackingMouseLeave(false)
{
	m_fontPrompt.CreateFont(
		16,                        // nHeight
		0,                         // nWidth
		0,                         // nEscapement
		0,                         // nOrientation
		FW_NORMAL,                 // nWeight
		TRUE,                      // bItalic
		FALSE,                     // bUnderline
		0,                         // cStrikeOut
		DEFAULT_CHARSET,           // nCharSet
		OUT_DEFAULT_PRECIS,        // nOutPrecision
		CLIP_DEFAULT_PRECIS,       // nClipPrecision
		DEFAULT_QUALITY,           // nQuality
		DEFAULT_PITCH | FF_SWISS,  // nPitchAndFamily
		_T("Calibri"));

	m_mouseDownOnSearches = false;
	m_mouseHoveringOverSearches = false;
	m_mouseDownOnClose = false;
	m_mouseHoveringOverClose = false;
	m_windowDpi = NULL;

	//m_searchButton.LoadStdImageDPI(Search_16, Search_20, Search_24, Search_32, _T("PNG"));
	
}

CSymbolEdit::~CSymbolEdit()
{
	DestroyIcon();
}


BEGIN_MESSAGE_MAP(CSymbolEdit, CEdit)
	ON_WM_PAINT()
	ON_WM_SIZE()
	ON_MESSAGE(WM_SETFONT, OnSetFont)
	//ON_MESSAGE(WM_EXITMENULOOP, OnMenuExit)
	ON_WM_CTLCOLOR_REFLECT()
	ON_WM_SETFOCUS()
	ON_WM_KILLFOCUS()
	ON_WM_SETCURSOR()
	ON_WM_LBUTTONUP()
	ON_WM_LBUTTONDOWN()
	ON_WM_MOUSEMOVE()
	ON_MESSAGE(WM_MOUSELEAVE, OnMouseLeave)
	ON_WM_CHAR()
	ON_WM_KEYDOWN()
	ON_COMMAND_RANGE(RANGE_START, (RANGE_START + LIST_MAX_COUNT), OnSelectSearchString)
	ON_WM_EXITSIZEMOVE()
	//ON_WM_ERASEBKGND()
	ON_WM_NCCALCSIZE()
	ON_WM_NCPAINT()
	ON_WM_TIMER()
END_MESSAGE_MAP()

BOOL CSymbolEdit::PreTranslateMessage(MSG* pMsg)
{
	// TODO: Add your specialized code here and/or call the base class
	// Intercept Ctrl + Z (Undo), Ctrl + X (Cut), Ctrl + C (Copy), Ctrl + V (Paste) and Ctrl + A (Select All)
	// before CEdit base class gets a hold of them.
	if (pMsg->message == WM_KEYDOWN &&
		CONTROL_PRESSED)
	{
		switch (pMsg->wParam)
		{
		case 'Z':
			Undo();
			return TRUE;
		case 'X':
			Cut();
			return TRUE;
		case 'C':
			{
				int startChar;
				int endChar;
				this->GetSel(startChar, endChar);
				if (startChar == endChar)
				{
					CWnd *pWnd = GetParent();
					if (pWnd)
					{
						pWnd->SendMessage(NM_COPY_CLIP, pMsg->wParam, pMsg->lParam);
					}
				}
				else
				{
					Copy();
				}
			}
			return TRUE;
		case 'V':
			Paste();
			return TRUE;
		case 'A':
			SetSel(0, -1);
			return TRUE;
		}
	}

	switch (pMsg->message)
	{
	case WM_KEYDOWN:
	{
		if (pMsg->wParam == VK_RETURN)
		{
			CWnd *pWnd = GetParent();
			if (pWnd)
			{
				if (CGetSetOptions::m_bFindAsYouType)
				{
					pWnd->SendMessage(NM_SEARCH_ENTER_PRESSED, 0, 0);
				}
				else
				{
					//Send a message to the parent to refill the lb from the search
					pWnd->PostMessage(CB_SEARCH, 0, 0);
				}

				AddToSearchHistory();
			}

			return TRUE;
		}
		else if (pMsg->wParam == VK_DOWN &&
			((GetKeyState(VK_CONTROL) & 0x8000) || ((GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000))))
		{
			if (ShowSearchHistoryMenu())
			{
				return TRUE;
			}
		}
		else if (pMsg->wParam == VK_DOWN ||
			pMsg->wParam == VK_UP ||
			pMsg->wParam == VK_PRIOR ||
			pMsg->wParam == VK_NEXT)
		{
			CWnd *pWnd = GetParent();
			if (pWnd)
			{
				pWnd->SendMessage(CB_UPDOWN, pMsg->wParam, pMsg->lParam);
				return TRUE;
			}
		}
		else if (pMsg->wParam == VK_DELETE)
		{
			int startChar;
			int endChar;
			this->GetSel(startChar, endChar);
			CString cs;
			this->GetWindowText(cs);
			//if selection is at the end then forward this on to the parent to delete the selected clip
			if(startChar == cs.GetLength() &&
				endChar == cs.GetLength())
			{ 
				CWnd *pWnd = GetParent();
				if (pWnd)
				{
					pWnd->SendMessage(NM_DELETE, pMsg->wParam, pMsg->lParam);
					return TRUE;
				}
			}
		}
		break;
	}
	}

	return CEdit::PreTranslateMessage(pMsg);
}

CString CSymbolEdit::SavePastSearches()
{
	TiXmlDocument doc;

	TiXmlElement* outer = new TiXmlElement("PastSearches");
	doc.LinkEndChild(outer);

	int count = (int)m_searches.GetCount();
	for (int i = 0; i < count; i++)
	{		
		TiXmlElement* searchElement = new TiXmlElement("Search");

		CStringA t = CTextConvert::UnicodeToUTF8(m_searches[i]);
		searchElement->SetAttribute("text", t);

		outer->LinkEndChild(searchElement);
	}

	TiXmlPrinter printer;
	printer.SetLineBreak("");
	doc.Accept(&printer);
	CString cs = printer.CStr();

	return cs;
}

void CSymbolEdit::LoadPastSearches(CString values)
{
	m_searches.RemoveAll();

	TiXmlDocument doc;
	CStringA xmlA = CTextConvert::UnicodeToUTF8(values);
	doc.Parse(xmlA);

	TiXmlElement *ItemHeader = doc.FirstChildElement("PastSearches");

	if (ItemHeader != NULL)
	{
		TiXmlElement *ItemElement = ItemHeader->FirstChildElement();

		int count = 0;

		while (ItemElement)
		{
			if (count < LIST_MAX_COUNT)
			{
				CString item = ItemElement->Attribute("text");

				CString toAdd = item.Left(MAX_SAVED_SEARCH_LENGTH);
				if (toAdd != _T(""))
				{
					m_searches.Add(toAdd);
				}

				ItemElement = ItemElement->NextSiblingElement();
			}
			else
			{
				break;
			}

			count++;
		}
	}
}

void CSymbolEdit::AddToSearchHistory()
{
	CString cs;
	this->GetWindowText(cs);
	if (cs != _T(""))
	{
		//only save up to 50, had reports of somehow getting extremely large amounts of junk text
		//save and causing memory issues.
		cs = cs.Left(MAX_SAVED_SEARCH_LENGTH);

		if (m_searches.GetCount() >= LIST_MAX_COUNT)
		{
			m_searches.RemoveAt(0);
		}

		bool existing = false;
		int count = (int)m_searches.GetCount();
		for (int i = 0; i < count; i++)
		{
			if (m_searches[i] == cs)
			{
				m_searches.RemoveAt(i);
				m_searches.Add(cs);
				existing = true;
				break;
			}
		}

		if (existing == false)
		{
			m_searches.Add(cs);
		}
	}
}

bool CSymbolEdit::ShowSearchHistoryMenu()
{
	if (m_searches.GetCount() == 0)
	{
		return false;
	}

	CMenu cmPopUp;
	cmPopUp.CreatePopupMenu();

	int count = min((int)m_searches.GetCount(), LIST_MAX_COUNT);
	for (int i = count-1; i >= 0; i--)
	{
		CString text = m_searches[i];

		if (i == count - 1 &&
			m_lastSearchShortCut.Key > 0)
		{
			CString cmdShortcutText = CHotKey::GetHotKeyDisplayStatic(m_lastSearchShortCut.Key);
			if (m_lastSearchShortCut.Key2 != 0)
			{
				CString cmdShortcutText2 = CHotKey::GetHotKeyDisplayStatic(m_lastSearchShortCut.Key2);

				if (cmdShortcutText2.GetLength() > 0)
				{
					cmdShortcutText += _T(" - ");
					cmdShortcutText += cmdShortcutText2;
				}
			}

			text += "\t";
			text += cmdShortcutText;
		}

		cmPopUp.AppendMenuW(MF_STRING, (RANGE_START + i), text);
	}

	cmPopUp.AppendMenu(MF_SEPARATOR);
	cmPopUp.AppendMenuW(MF_STRING, CLEAR_LIST, _T("Clear List"));

	CRect windowRect;
	this->GetWindowRect(&windowRect);
	POINT pp;
	GetCursorPos(&pp);
	POINT x = this->GetCaretPos();
	ClientToScreen(&x);
	x.y += windowRect.Height();

	cmPopUp.TrackPopupMenu(TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON, x.x, x.y, this, NULL);
	
	Invalidate();
	
	return true;
}

void CSymbolEdit::DestroyIcon()
{
	// if icon was loaded internally, destroy it
	if (m_bInternalIcon || m_hSymbolIcon != NULL)
		::DestroyIcon(m_hSymbolIcon);
}

void CSymbolEdit::PreSubclassWindow()
{
	RecalcLayout();
}

void CSymbolEdit::SetSymbolIcon(HICON hIcon, BOOL redraw)
{
	DestroyIcon();

	m_hSymbolIcon = hIcon;

	// icon was not loaded internally
	m_bInternalIcon = false;

	RecalcLayout();

	if (redraw)
		Invalidate(TRUE);
}

void CSymbolEdit::SetSymbolIcon(UINT id, BOOL redraw)
{
	DestroyIcon();

	m_hSymbolIcon = (HICON)::LoadImage(
		AfxGetResourceHandle(),
		MAKEINTRESOURCE(id),
		IMAGE_ICON,
		16,
		16,
		LR_DEFAULTCOLOR | LR_LOADTRANSPARENT);

	ASSERT(m_hSymbolIcon != NULL);

	// icon was loaded internally
	m_bInternalIcon = true;

	RecalcLayout();

	if (redraw)
		Invalidate(TRUE);
}

void CSymbolEdit::SetPromptText(CString text, BOOL redraw)
{
	m_strPromptText = text;

	if (redraw)
		Invalidate(TRUE);
}

void CSymbolEdit::SetPromptText(LPCTSTR szText, BOOL redraw)
{
	m_strPromptText = szText;

	if (redraw)
		Invalidate(TRUE);
}

void CSymbolEdit::SetPromptTextColor(COLORREF color, BOOL redraw)
{
	m_colorPromptText = color;

	if (redraw)
		Invalidate(TRUE);
}

void CSymbolEdit::SetPromptFont(CFont& font, BOOL redraw)
{
	LOGFONT lf;
	memset(&lf, 0, sizeof(LOGFONT));

	font.GetLogFont(&lf);
	SetPromptFont(&lf);

	if (redraw)
		Invalidate(TRUE);
}

void CSymbolEdit::SetPromptFont(const LOGFONT* lpLogFont, BOOL redraw)
{
	m_fontPrompt.DeleteObject();
	m_fontPrompt.CreateFontIndirect(lpLogFont);

	if (redraw)
		Invalidate(TRUE);
}

void CSymbolEdit::RecalcLayout()
{
	if (CGetSetOptions::m_Theme.IsModernStyle() && m_windowDpi != NULL)
	{
		SetMargins(m_windowDpi->Scale(2), m_windowDpi->Scale(40));
		return;
	}

	int width = GetSystemMetrics(SM_CXSMICON);

	if (m_hSymbolIcon)
	{
		DWORD dwMargins = GetMargins();
		SetMargins(LOWORD(dwMargins), width + 6);
	}
	else
	{
		if (m_windowDpi != NULL)
		{
			SetMargins(m_windowDpi->Scale(4), m_windowDpi->Scale(34));
		}
	}
}

void CSymbolEdit::OnPaint()
{
	if (CGetSetOptions::m_Theme.IsModernStyle() && m_windowDpi != NULL)
	{
		CPaintDC dc(this);
		CRect rect;
		GetClientRect(&rect);
		if (rect.Width() <= 0 || rect.Height() <= 0)
		{
			return;
		}

		const CTheme& theme = CGetSetOptions::m_Theme;
		const float scale = (std::max)(1.0f, static_cast<float>(m_windowDpi->GetDPI()) / 96.0f);
		const bool focused = (this == GetFocus());
		const COLORREF bg = focused ? theme.SearchTextBoxFocusBG() : theme.SearchBoxBG();

		CString text;
		GetWindowText(text);

		DWORD margins = GetMargins();

		ModernDIBBuffer buf(dc.m_hDC, rect.Width(), rect.Height());
		if (buf.IsValid())
		{
			buf.ClearPremultiplied(ModernUI::ToGdipColor(bg, 255));

			if (!text.IsEmpty())
			{
				// Delegate actual edit rendering to native EDIT so selection highlight,
				// horizontal scrolling (ES_AUTOHSCROLL), and IME render authentically.
				DefWindowProc(WM_PRINTCLIENT, reinterpret_cast<WPARAM>(buf.DC()), PRF_CLIENT);
				buf.ForceOpaqueAlpha(&rect);
			}
			else if (!m_strPromptText.IsEmpty())
			{
				CRect promptRect(rect);
				promptRect.left += LOWORD(margins);
				promptRect.right -= m_windowDpi->Scale(focused ? 22 : 4);
				LOGFONT lf = {};
				if (GetFont() != NULL)
				{
					GetFont()->GetLogFont(&lf);
				}
				const int promptPx = (lf.lfHeight != 0)
					? (std::max)(10, abs(static_cast<int>(lf.lfHeight)))
					: m_windowDpi->Scale(14);
				ModernUI::DrawClearTypeText(
					buf,
					m_strPromptText,
					promptRect,
					theme.FontFamily(),
					promptPx,
					false,
					theme.SearchBoxPlaceholder(),
					DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
			}

			{
				ModernGraphicsScope gs(buf);
				if (gs.IsValid())
				{
					Gdiplus::Graphics& g = gs.G();

					int right = rect.right;
					const int btnW = m_windowDpi->Scale(19);
					if (text.GetLength() > 0 || focused)
					{
						m_searchesButtonRect.SetRect(right - btnW, 0, right, rect.bottom);
						right -= btnW;

						const float iconSz = 12.0f * scale;
						Gdiplus::RectF btnF = ModernUI::ToRectF(m_searchesButtonRect);
						if (m_mouseHoveringOverSearches || m_mouseDownOnSearches)
						{
							const float pillSz = (std::min)(btnF.Width, btnF.Height) - 2.0f * scale;
							if (pillSz > 4.0f)
							{
								Gdiplus::RectF pill(btnF.X + (btnF.Width - pillSz) * 0.5f, btnF.Y + (btnF.Height - pillSz) * 0.5f, pillSz, pillSz);
								ModernUI::FillRoundedRect(g, pill, pillSz * 0.5f, ModernUI::ToGdipColor(theme.IconHoverBG(), 255));
							}
						}
						Gdiplus::RectF ico(btnF.X + (btnF.Width - iconSz) * 0.5f, btnF.Y + (btnF.Height - iconSz) * 0.5f, iconSz, iconSz);
						ModernUI::DrawVectorIcon(g, ModernIcon::ChevronDown, ico, ModernUI::ToGdipColor(theme.IconColor(), 255), 1.45f * scale);
					}
					else
					{
						m_searchesButtonRect.SetRectEmpty();
					}

					if (text.GetLength() > 0)
					{
						m_closeButtonRect.SetRect(right - btnW, 0, right, rect.bottom);
						const float iconSz = 11.0f * scale;
						Gdiplus::RectF btnF = ModernUI::ToRectF(m_closeButtonRect);
						if (m_mouseHoveringOverClose || m_mouseDownOnClose)
						{
							const float pillSz = (std::min)(btnF.Width, btnF.Height) - 2.0f * scale;
							if (pillSz > 4.0f)
							{
								Gdiplus::RectF pill(btnF.X + (btnF.Width - pillSz) * 0.5f, btnF.Y + (btnF.Height - pillSz) * 0.5f, pillSz, pillSz);
								ModernUI::FillRoundedRect(g, pill, pillSz * 0.5f, ModernUI::ToGdipColor(theme.IconHoverBG(), 255));
							}
						}
						Gdiplus::RectF ico(btnF.X + (btnF.Width - iconSz) * 0.5f, btnF.Y + (btnF.Height - iconSz) * 0.5f, iconSz, iconSz);
						ModernUI::DrawVectorIcon(g, ModernIcon::Clear, ico, ModernUI::ToGdipColor(theme.IconColor(), 255), 1.45f * scale);
					}
					else
					{
						m_closeButtonRect.SetRectEmpty();
					}
				}
			}

			buf.BlitTo(dc.m_hDC, 0, 0);
		}

		if (text != m_lastTextOnPaint && text == _T(""))
		{
			::SetWindowPos(m_hWnd, NULL, 0, 0, 0, 0, SWP_DRAWFRAME | SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
		}
		m_lastTextOnPaint = text;
		return;
	}

	CPaintDC dc(this);

	CRect rect;
	GetClientRect(&rect);

	DWORD margins = GetMargins();
	
	CRect textRect(rect);
	textRect.left += LOWORD(margins);
	textRect.right -= HIWORD(margins);

	// Clearing the background
	dc.FillSolidRect(rect, GetSysColor(COLOR_WINDOW));	

	if (m_hSymbolIcon)
	{
		// Drawing the icon
		int width = GetSystemMetrics(SM_CXSMICON);
		int height = GetSystemMetrics(SM_CYSMICON);

		::DrawIconEx(
			dc.m_hDC,
			rect.right - width - 1,
			1,
			m_hSymbolIcon,
			width,
			height,
			0,
			NULL,
			DI_NORMAL);

		rect.left += LOWORD(margins) + 1;
		rect.right -= (width + 7);
	}
	else
	{
		//rect.left += (LOWORD(dwMargins) + 1);
		//rect.right -= (HIWORD(dwMargins) + 1);
	}

	CString text;
	GetWindowText(text);
	CFont* oldFont = NULL;

	//rect.top += 1;


	if(this == GetFocus() || text.GetLength() > 0)
	{
		dc.FillSolidRect(rect, CGetSetOptions::m_Theme.SearchTextBoxFocusBG());

		//CBrush borderBrush(CGetSetOptions::m_Theme.SearchTextBoxFocusBorder());
		//dc.FrameRect(rect, &borderBrush);

		//rect.DeflateRect(1, 1, 1, 1);
		//textRect.DeflateRect(0, 1, 1, 1);

		oldFont = dc.SelectObject(GetFont());		

		COLORREF oldColor = dc.GetTextColor();
		dc.SetTextColor(CGetSetOptions::m_Theme.SearchTextBoxFocusText());
			
		dc.DrawText(text, textRect, DT_SINGLELINE | DT_INTERNAL | DT_EDITCONTROL | DT_NOPREFIX);

		dc.SelectObject(oldFont);
		dc.SetTextColor(oldColor);
	}
	else
	{
		dc.FillSolidRect(rect, CGetSetOptions::m_Theme.MainWindowBG());
	}


	if (text.GetLength() == 0 && m_strPromptText.GetLength() > 0)
	{
		//if we aren't showing the close icon, then use the full space
		textRect.right += m_windowDpi->Scale(16);
		//textRect.right -= LOWORD(margins);

		oldFont = dc.SelectObject(&m_fontPrompt);
		COLORREF color = dc.GetTextColor();
		dc.SetTextColor(m_colorPromptText);

		dc.DrawText(m_strPromptText, textRect, DT_LEFT | DT_SINGLELINE | DT_EDITCONTROL | DT_VCENTER | DT_NOPREFIX);
		dc.SetTextColor(color);
		dc.SelectObject(oldFont);
	}

	int right = rect.right;
	if ((text.GetLength() > 0 || this == GetFocus()))
	{
		m_searchesButtonRect.SetRect(rect.right - m_windowDpi->Scale(18), 0, rect.right, rect.bottom);
		right = rect.right - m_windowDpi->Scale(18);
		m_searchesButton.Draw(&dc, *m_windowDpi, this, m_searchesButtonRect.left, 4, m_mouseHoveringOverSearches, m_mouseDownOnSearches);
	}
	else
	{
		m_searchesButtonRect.SetRect(0, 0, 0, 0);
		//m_searchButton.Draw(&dc, this, rect.right - 22, 4, false, false);
	}

	if (text.GetLength() > 0)
	{
		//OutputDebugString(_T("showing close button\n"));

		m_closeButtonRect.SetRect(right - m_windowDpi->Scale(16), 0, right, rect.bottom);
		m_closeButton.Draw(&dc, *m_windowDpi, this, m_closeButtonRect.left, 4, m_mouseHoveringOverClose, m_mouseDownOnClose);
	}
	else
	{
		//OutputDebugString(_T("not showing close button\n"));
		m_closeButtonRect.SetRect(0, 0, 0, 0);
		//m_searchButton.Draw(&dc, this, rect.right - 22, 4, false, false);
	}

	//OutputDebugString(_T("OnPaint"));

	if (text != m_lastTextOnPaint &&
		text == _T(""))
	{
		::SetWindowPos(m_hWnd, NULL, 0, 0, 0, 0, SWP_DRAWFRAME | SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
	}

	m_lastTextOnPaint = text;

	//OutputDebugString(_T("OnPaint \r\n"));

}

void CSymbolEdit::OnSize(UINT nType, int cx, int cy)
{
	CEdit::OnSize(nType, cx, cy);

	RecalcLayout();

	if (CGetSetOptions::m_Theme.IsModernStyle() && cy > 0)
	{
		if (cy != m_lastHeight)
		{
			m_lastHeight = cy;
			::SetWindowPos(m_hWnd, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		}
		Invalidate(FALSE);
	}
}

LRESULT CSymbolEdit::OnSetFont(WPARAM wParam, LPARAM lParam)
{
	DefWindowProc(WM_SETFONT, wParam, lParam);

	RecalcLayout();
	if (CGetSetOptions::m_Theme.IsModernStyle() && ::IsWindow(m_hWnd))
	{
		::SetWindowPos(m_hWnd, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		Invalidate(FALSE);
	}

	return 0;
}

HBRUSH CSymbolEdit::CtlColor(CDC* pDC, UINT n)
{
	COLORREF color = -1;	

	if (CGetSetOptions::m_Theme.IsModernStyle())
	{
		pDC->SetTextColor(CGetSetOptions::m_Theme.SearchTextBoxFocusText());
		color = (::GetFocus() == m_hWnd)
			? CGetSetOptions::m_Theme.SearchTextBoxFocusBG()
			: CGetSetOptions::m_Theme.SearchBoxBG();
		pDC->SetBkColor(color);
	}
	else if (::GetFocus() == m_hWnd)
	{
		pDC->SetTextColor(CGetSetOptions::m_Theme.SearchTextBoxFocusText());
		pDC->SetBkColor(CGetSetOptions::m_Theme.SearchTextBoxFocusBG());
		color = CGetSetOptions::m_Theme.SearchTextBoxFocusBG();
	}
	else
	{
		pDC->SetBkColor(CGetSetOptions::m_Theme.MainWindowBG());
		color = CGetSetOptions::m_Theme.MainWindowBG();
	}

	if (color != m_lastBrushColor)
	{
		DeleteObject(m_brush);
		m_brush.CreateSolidBrush(color);
		m_lastBrushColor = color;
	}

	return m_brush;
}

void CSymbolEdit::OnSetFocus(CWnd* pOldWnd)
{
	if (!CGetSetOptions::m_Theme.IsModernStyle())
	{
		//was seeing issues when refreshing non client area inline, do it delayed
		SetTimer(1, 500, NULL);
	}
	
	CWnd *pWnd = GetParent();
	if (pWnd)
	{
		if (CGetSetOptions::m_bFindAsYouType)
		{
			pWnd->SendMessage(NM_FOCUS_ON_SEARCH, 0, 0);
		}
		if (CGetSetOptions::m_Theme.IsModernStyle())
		{
			pWnd->Invalidate(FALSE);
		}
	}

	CEdit::OnSetFocus(pOldWnd);
	if (CGetSetOptions::m_Theme.IsModernStyle())
	{
		::SetWindowPos(m_hWnd, NULL, 0, 0, 0, 0, SWP_DRAWFRAME | SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
		Invalidate(FALSE);
	}
}

void CSymbolEdit::OnKillFocus(CWnd* pNewWnd)
{
	AddToSearchHistory();

	if (!CGetSetOptions::m_Theme.IsModernStyle())
	{
		//was seeing issues when refreshing non client area inline, do it delayed
		SetTimer(1, 500, NULL);
	}
	
	CEdit::OnKillFocus(pNewWnd);
	if (CGetSetOptions::m_Theme.IsModernStyle())
	{
		if (CWnd *pWnd = GetParent())
		{
			pWnd->Invalidate(FALSE);
		}
		::SetWindowPos(m_hWnd, NULL, 0, 0, 0, 0, SWP_DRAWFRAME | SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
		Invalidate(FALSE);
	}
}

BOOL CSymbolEdit::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
	CPoint pntCursor;
	GetCursorPos(&pntCursor);
	ScreenToClient(&pntCursor);

	if(m_closeButtonRect.PtInRect(pntCursor))
	{
		HCURSOR h = ::LoadCursor(NULL, IDC_ARROW);
		::SetCursor(h);
		return TRUE;
	}

	if (m_searchesButtonRect.PtInRect(pntCursor))
	{
		HCURSOR h = ::LoadCursor(NULL, IDC_ARROW);
		::SetCursor(h);
		return TRUE;
	}

	return CEdit::OnSetCursor(pWnd, nHitTest, message);
}

void CSymbolEdit::OnLButtonUp(UINT nFlags, CPoint point)
{
	if (m_mouseDownOnClose)
	{
		ReleaseCapture();
		InvalidateRect(m_closeButtonRect);
	}

	if (m_mouseDownOnSearches)
	{
		ReleaseCapture();
		InvalidateRect(m_searchesButtonRect);
	}

	m_mouseDownOnClose = false;
	m_mouseDownOnSearches = false;

	if (m_closeButtonRect.PtInRect(point))
	{
		if ((GetWindowTextLength() > 0))
		{
			CWnd *pOwner = GetOwner();
			if (pOwner)
			{
				pOwner->SendMessage(NM_CANCEL_SEARCH, 0, 0);
			}
		}		
	}	

	if (m_searchesButtonRect.PtInRect(point))
	{
		this->ShowSearchHistoryMenu();
	}

	CEdit::OnLButtonUp(nFlags, point);
}

void CSymbolEdit::OnLButtonDown(UINT nFlags, CPoint point)
{
	if (m_closeButtonRect.PtInRect(point))
	{
		m_mouseDownOnClose = true;
		SetCapture();
		InvalidateRect(m_closeButtonRect);
	}
	else
	{
		m_mouseDownOnClose = false;
	}

	if (m_searchesButtonRect.PtInRect(point))
	{
		m_mouseDownOnSearches = true;
		SetCapture();
		InvalidateRect(m_searchesButtonRect);
	}
	else
	{
		m_mouseDownOnSearches = false;
	}

	CEdit::OnLButtonDown(nFlags, point);

	Invalidate();
}

void CSymbolEdit::OnMouseMove(UINT nFlags, CPoint point)
{
	if (!m_trackingMouseLeave)
	{
		TRACKMOUSEEVENT tme = { sizeof(TRACKMOUSEEVENT) };
		tme.dwFlags = TME_LEAVE;
		tme.hwndTrack = m_hWnd;
		::TrackMouseEvent(&tme);
		m_trackingMouseLeave = true;
	}

	if (m_closeButtonRect.PtInRect(point))
	{
		if (m_mouseHoveringOverClose == false)
		{
			m_mouseHoveringOverClose = true;
			InvalidateRect(m_closeButtonRect, FALSE);
		}
	}
	else if (m_mouseHoveringOverClose)
	{
		m_mouseHoveringOverClose = false;
		InvalidateRect(m_closeButtonRect, FALSE);
	}

	if (m_searchesButtonRect.PtInRect(point))
	{
		if (m_mouseHoveringOverSearches == false)
		{
			m_mouseHoveringOverSearches = true;
			InvalidateRect(m_searchesButtonRect, FALSE);
		}
	}
	else if (m_mouseHoveringOverSearches)
	{
		m_mouseHoveringOverSearches = false;
		InvalidateRect(m_searchesButtonRect, FALSE);
	}

	CEdit::OnMouseMove(nFlags, point);

	if (CGetSetOptions::m_Theme.IsModernStyle() && (nFlags & MK_LBUTTON))
	{
		Invalidate(FALSE);
	}
}

LRESULT CSymbolEdit::OnMouseLeave(WPARAM wParam, LPARAM lParam)
{
	m_trackingMouseLeave = false;
	if (m_mouseHoveringOverClose)
	{
		m_mouseHoveringOverClose = false;
		InvalidateRect(m_closeButtonRect, FALSE);
	}
	if (m_mouseHoveringOverSearches)
	{
		m_mouseHoveringOverSearches = false;
		InvalidateRect(m_searchesButtonRect, FALSE);
	}
	return 0;
}

void CSymbolEdit::OnChar(UINT nChar, UINT nRepCnt, UINT nFlags)
{
	CEdit::OnChar(nChar, nRepCnt, nFlags);
	if (CGetSetOptions::m_Theme.IsModernStyle())
	{
		Invalidate(FALSE);
	}
}

void CSymbolEdit::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
{
	CEdit::OnKeyDown(nChar, nRepCnt, nFlags);
	if (CGetSetOptions::m_Theme.IsModernStyle())
	{
		Invalidate(FALSE);
	}
}

void CSymbolEdit::OnSelectSearchString(UINT idIn)
{
	int index = idIn - RANGE_START;

	if (idIn == CLEAR_LIST)
	{
		m_searches.RemoveAll();
	}
	else if (index >= 0 &&
		index < m_searches.GetCount())
	{
		CString cs = m_searches[index];
		this->SetWindowTextW(cs);

		this->SetFocus();
		this->SetSel(-1);

		this->Invalidate();

		m_searches.RemoveAt(index);
		m_searches.Add(cs);
	}
}

bool CSymbolEdit::ApplyLastSearch()
{
	bool ret = false;
	if (m_searches.GetCount() > 0)
	{
		CString cs = m_searches[m_searches.GetCount()-1];
		this->SetWindowTextW(cs);

		this->SetFocus();
		this->SetSel(-1);

		this->Invalidate();

		ret = true;
	}

	return ret;
}

void CSymbolEdit::OnDpiChanged()
{
	SetDpiInfo(m_windowDpi);
}

void CSymbolEdit::SetDpiInfo(CDPI *dpi)
{ 
	m_windowDpi = dpi; 

	m_closeButton.Reset();
	m_closeButton.LoadStdImageDPI(m_windowDpi->GetDPI(), search_close_16, search_close_20, search_close_24, search_close_28, search_close_32, _T("PNG"));

	m_searchesButton.Reset();
	m_searchesButton.LoadStdImageDPI(m_windowDpi->GetDPI(), down_16, down_20, down_24, down_28, down_32, _T("PNG"));

	RecalcLayout();

	Invalidate();
}

BOOL CSymbolEdit::OnEraseBkgnd(CDC* pDC)
{
	// TODO: Add your message handler code here and/or call default

	//return CEdit::OnEraseBkgnd(pDC);
	return FALSE;
}


void CSymbolEdit::OnNcCalcSize(BOOL bCalcValidRects, NCCALCSIZE_PARAMS* lpncsp)
{
	if (m_windowDpi != NULL)
	{
		const bool isModern = CGetSetOptions::m_Theme.IsModernStyle();
		if (!isModern)
		{
			lpncsp->rgrc[0].left += m_windowDpi->Scale(1);
			lpncsp->rgrc[0].top += m_windowDpi->Scale(1);
			lpncsp->rgrc[0].right -= m_windowDpi->Scale(1);
			lpncsp->rgrc[0].bottom -= m_windowDpi->Scale(1);
		}

		// Calculate client area height needed for current font
		CFont *pFont = GetFont();
		CRect rectText(0, 0, 0, 0);

		CDC *pDC = GetDC();
		if (pDC != NULL)
		{
			CFont *pOld = (pFont != NULL) ? pDC->SelectObject(pFont) : NULL;
			pDC->DrawText(_T("Ky"), rectText, DT_CALCRECT | DT_LEFT);
			if (pOld != NULL)
			{
				pDC->SelectObject(pOld);
			}
			ReleaseDC(pDC);
		}

		int uiVClientHeight = rectText.Height();
		if (uiVClientHeight <= 0)
		{
			uiVClientHeight = m_windowDpi->Scale(16);
		}

		// Use proposed new window rect (lpncsp->rgrc[0]), NOT stale GetWindowRect
		CRect rectWnd(lpncsp->rgrc[0]);
		const int availHeight = rectWnd.Height();

		m_centerTextDiff = (availHeight - uiVClientHeight) / 2;

		if (m_centerTextDiff < 0 || m_centerTextDiff * 2 >= availHeight)
		{
			m_centerTextDiff = 0;
		}

		lpncsp->rgrc[0].top += m_centerTextDiff;
		lpncsp->rgrc[0].bottom -= m_centerTextDiff;
	}
}


void CSymbolEdit::OnNcPaint()
{
	if (CGetSetOptions::m_Theme.IsModernStyle() && m_windowDpi != NULL)
	{
		CWindowDC dc(this);
		CRect r;
		this->GetWindowRect(r);
		const int w = r.Width();
		const int h = r.Height();
		if (w <= 0 || h <= 0 || m_centerTextDiff <= 0)
		{
			return;
		}

		const COLORREF bg = (this == GetFocus())
			? CGetSetOptions::m_Theme.SearchTextBoxFocusBG()
			: CGetSetOptions::m_Theme.SearchBoxBG();
		const Gdiplus::Color gdipBg = ModernUI::ToGdipColor(bg, 255);

		ModernDIBBuffer topBuf(dc.m_hDC, w, m_centerTextDiff);
		if (topBuf.IsValid())
		{
			topBuf.ClearPremultiplied(gdipBg);
			topBuf.BlitTo(dc.m_hDC, 0, 0);
		}

		const int botH = (std::min)(h, m_centerTextDiff);
		ModernDIBBuffer botBuf(dc.m_hDC, w, botH);
		if (botBuf.IsValid())
		{
			botBuf.ClearPremultiplied(gdipBg);
			botBuf.BlitTo(dc.m_hDC, 0, h - botH);
		}
		return;
	}

	CString text;
	GetWindowText(text);

	CWindowDC dc(this);
	
	CRect r;
	this->GetWindowRect(r);
	this->ScreenToClient(r);

	CRect t(0, 0, r.Width(), m_centerTextDiff+ m_windowDpi->Scale(1));

	CRect b(0, r.Height() - m_centerTextDiff- m_windowDpi->Scale(1), r.Width(), r.Height());

	COLORREF c = CGetSetOptions::m_Theme.MainWindowBG();

	if (this == GetFocus() || text.GetLength() > 0)
	{		
		dc.FillSolidRect(t, CGetSetOptions::m_Theme.SearchTextBoxFocusBG());
		dc.FillSolidRect(b, CGetSetOptions::m_Theme.SearchTextBoxFocusBG());

		c = CGetSetOptions::m_Theme.SearchTextBoxFocusBorder();
	}
	else
	{
		dc.FillSolidRect(t, CGetSetOptions::m_Theme.MainWindowBG());
		dc.FillSolidRect(b, CGetSetOptions::m_Theme.MainWindowBG());
	}	

	//if ((text.GetLength() > 0 || this == GetFocus()) && m_windowDpi)
	{
		CWindowDC dc(this);

		CRect rcFrame;
		this->GetWindowRect(rcFrame);
		this->ScreenToClient(rcFrame);

		CRect rcBorder(0, 0, rcFrame.Width(), rcFrame.Height());

		int border = m_windowDpi->Scale(1);
		CBrush borderBrush(c);

		for (int x = 0; x < border; x++)
		{
			dc.FrameRect(rcBorder, &borderBrush);
			rcBorder.DeflateRect(1, 1, 1, 1);
		}
	}

	//OutputDebugString(_T("OnNCPaint \r\n"));
}

void CSymbolEdit::OnTimer(UINT_PTR nIDEvent)
{
	switch (nIDEvent)
	{
	case 1:
			KillTimer(1);
			//Invalidate();
			::SetWindowPos(m_hWnd, NULL, 0, 0, 0, 0, SWP_DRAWFRAME | SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
			break;
	}

	CEdit::OnTimer(nIDEvent);
}
