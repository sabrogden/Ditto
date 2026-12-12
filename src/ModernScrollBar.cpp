#include "stdafx.h"
#include "ModernScrollBar.h"
#include "CP_Main.h"
#include "QListCtrl.h"
#include "ModernUI.h"
#include <gdiplus.h>
#include <algorithm>

#pragma comment(lib, "gdiplus.lib")

using namespace Gdiplus;

IMPLEMENT_DYNAMIC(CModernScrollBar, CWnd)

CModernScrollBar::CModernScrollBar()
	: m_pListCtrl(NULL)
	, m_pParentWnd(NULL)
	, m_pDPI(NULL)
	, m_orientation(ScrollBarOrientation::Vertical)
	, m_trackColor(RGB(240, 240, 240))
	, m_thumbColor(RGB(180, 180, 180))
	, m_thumbHoverColor(RGB(140, 140, 140))
	, m_scrollBarWidth(8)
	, m_scrollBarHoverWidth(12)
	, m_cornerRadius(4)
	, m_minThumbSize(30)
	, m_isMouseOver(false)
	, m_isDragging(false)
	, m_dragStartPos(0)
	, m_dragStartScrollPos(0)
	, m_isVisible(false)
	, m_trackingMouse(false)
{
}

CModernScrollBar::~CModernScrollBar()
{
}

BEGIN_MESSAGE_MAP(CModernScrollBar, CWnd)
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_MOUSEMOVE()
	ON_WM_MOUSELEAVE()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONUP()
	ON_WM_CAPTURECHANGED()
	ON_WM_TIMER()
	ON_MESSAGE(WM_MOUSEHOVER, OnMouseHover)
END_MESSAGE_MAP()

BOOL CModernScrollBar::Create(CWnd* pParentWnd, CListCtrl* pListCtrl, ScrollBarOrientation orientation)
{
	m_pParentWnd = pParentWnd;
	m_pListCtrl = pListCtrl;
	m_orientation = orientation;

	// Create as a child window with no border
	CString className = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW,
		::LoadCursor(NULL, IDC_ARROW), NULL, NULL);

	DWORD dwStyle = WS_CHILD | WS_CLIPSIBLINGS;
	DWORD dwExStyle = 0;

	CRect rect(0, 0, 10, 100);

	if (!CWnd::CreateEx(dwExStyle, className, _T(""), dwStyle, rect, pParentWnd, 0))
		return FALSE;

	return TRUE;
}

void CModernScrollBar::SetColors(COLORREF trackColor, COLORREF thumbColor, COLORREF thumbHoverColor)
{
	m_trackColor = trackColor;
	m_thumbColor = thumbColor;
	m_thumbHoverColor = thumbHoverColor;

	if (m_hWnd && IsWindowVisible())
		Invalidate(FALSE);
}

void CModernScrollBar::UpdateScrollBar()
{
	if (!m_pListCtrl || !m_pListCtrl->m_hWnd || !m_hWnd)
		return;

	const bool isModern = CGetSetOptions::m_Theme.IsModernStyle();

	// Modern card layout uses single-column ellipsized rows; never show horizontal scrollbar
	if (isModern && m_orientation == ScrollBarOrientation::Horizontal)
	{
		Hide(false);
		return;
	}

	int scrollBarType = (m_orientation == ScrollBarOrientation::Vertical) ? SB_VERT : SB_HORZ;

	SCROLLINFO si = { sizeof(SCROLLINFO) };
	si.fMask = SIF_ALL;
	m_pListCtrl->GetScrollInfo(scrollBarType, &si);

	bool needsScrollBar = (si.nMax > 0 && si.nPage > 0 && static_cast<int>(si.nPage) <= si.nMax);

	if (!needsScrollBar)
	{
		Hide(false);
		return;
	}

	CRect listRectInParent;
	m_pListCtrl->GetWindowRect(&listRectInParent);
	m_pParentWnd->ScreenToClient(&listRectInParent);

	CRect parentClientRect;
	m_pParentWnd->GetClientRect(&parentClientRect);

	int scrollSize = 0;
	if (isModern)
	{
		// Fixed-width container so hovering expands the pill inside without resizing the CWnd
		scrollSize = m_pDPI ? m_pDPI->Scale(8) : 8;
	}
	else
	{
		scrollSize = (m_isMouseOver || m_isDragging) ? m_scrollBarHoverWidth : m_scrollBarWidth;
		if (m_pDPI)
		{
			scrollSize = m_pDPI->Scale(scrollSize);
		}
	}

	int visibleTop = listRectInParent.top;
	int visibleBottom = parentClientRect.bottom;
	int visibleRight = parentClientRect.right;

	if (!m_visibleBounds.IsRectEmpty())
	{
		int padY = m_pDPI ? m_pDPI->Scale(4) : 4;
		// Keep a 4px right inset so the outer resize border (HTRIGHT) never collides with the scrollbar
		int rightInset = m_pDPI ? m_pDPI->Scale(4) : 4;
		visibleTop = m_visibleBounds.top + padY;
		visibleBottom = m_visibleBounds.bottom - padY;
		visibleRight = m_visibleBounds.right - rightInset;
	}
	else
	{
		int searchRowStart = 33;
		if (m_pDPI)
			searchRowStart = m_pDPI->Scale(33);

		visibleBottom = parentClientRect.bottom - searchRowStart;
		if (listRectInParent.right < visibleRight)
			visibleRight = listRectInParent.right;
	}

	CRect scrollRect;

	if (m_orientation == ScrollBarOrientation::Vertical)
	{
		scrollRect.left = (std::max)(0, visibleRight - scrollSize);
		scrollRect.top = visibleTop;
		scrollRect.right = (std::max)(static_cast<int>(scrollRect.left) + 1, visibleRight);
		scrollRect.bottom = (std::max)(visibleTop + 1, visibleBottom);
	}
	else
	{
		int vertScrollWidth = m_scrollBarHoverWidth;
		if (m_pDPI)
			vertScrollWidth = m_pDPI->Scale(vertScrollWidth);

		scrollRect.left = m_visibleBounds.IsRectEmpty() ? listRectInParent.left : m_visibleBounds.left;
		scrollRect.top = visibleBottom - scrollSize;
		scrollRect.right = visibleRight - vertScrollWidth;
		scrollRect.bottom = visibleBottom;
	}

	CRect currentRect;
	GetWindowRect(&currentRect);
	m_pParentWnd->ScreenToClient(&currentRect);

	if (currentRect != scrollRect)
	{
		MoveWindow(&scrollRect, FALSE);
	}

	if ((CGetSetOptions::m_showScrollBar || m_isVisible) && !IsWindowVisible())
	{
		ShowWindow(SW_SHOWNA);
	}

	if (IsWindowVisible())
	{
		Invalidate(FALSE);
		SetWindowPos(&CWnd::wndTop, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	}
}

CRect CModernScrollBar::GetThumbRect()
{
	CRect thumbRect(0, 0, 0, 0);

	if (!m_pListCtrl || !m_pListCtrl->m_hWnd)
		return thumbRect;

	CRect clientRect;
	GetClientRect(&clientRect);

	int scrollBarType = (m_orientation == ScrollBarOrientation::Vertical) ? SB_VERT : SB_HORZ;

	SCROLLINFO si = { sizeof(SCROLLINFO) };
	si.fMask = SIF_ALL;
	m_pListCtrl->GetScrollInfo(scrollBarType, &si);

	if (si.nMax <= 0 || si.nPage <= 0)
		return thumbRect;

	int trackSize = (m_orientation == ScrollBarOrientation::Vertical) ? clientRect.Height() : clientRect.Width();
	if (trackSize <= 0)
		return thumbRect;

	int totalRange = si.nMax - si.nMin + 1;
	if (totalRange <= 0)
		return thumbRect;

	int thumbSize = static_cast<int>(static_cast<double>(si.nPage) / totalRange * trackSize);

	int minSize = m_minThumbSize;
	if (m_pDPI)
		minSize = m_pDPI->Scale(m_minThumbSize);

	if (thumbSize < minSize)
		thumbSize = minSize;

	if (thumbSize > trackSize)
		thumbSize = trackSize;

	int scrollableRange = totalRange - static_cast<int>(si.nPage);
	double scrollRatio = 0.0;
	if (scrollableRange > 0)
		scrollRatio = static_cast<double>(si.nPos - si.nMin) / scrollableRange;

	int thumbPos = static_cast<int>(scrollRatio * (trackSize - thumbSize) + 0.5);

	if (thumbPos < 0) thumbPos = 0;
	if (thumbPos + thumbSize > trackSize)
		thumbPos = trackSize - thumbSize;

	if (m_orientation == ScrollBarOrientation::Vertical)
	{
		thumbRect.left = 0;
		thumbRect.right = clientRect.Width();
		thumbRect.top = thumbPos;
		thumbRect.bottom = thumbPos + thumbSize;
	}
	else
	{
		thumbRect.left = thumbPos;
		thumbRect.right = thumbPos + thumbSize;
		thumbRect.top = 0;
		thumbRect.bottom = clientRect.Height();
	}

	return thumbRect;
}

void CModernScrollBar::DrawRoundedRect(CDC* pDC, CRect rect, int radius, COLORREF color)
{
	Graphics graphics(pDC->GetSafeHdc());
	graphics.SetSmoothingMode(SmoothingModeAntiAlias);

	Color gdipColor(255, GetRValue(color), GetGValue(color), GetBValue(color));
	SolidBrush brush(gdipColor);

	GraphicsPath path;

	int diameter = radius * 2;

	if (rect.Width() < diameter || rect.Height() < diameter)
	{
		if (rect.Width() <= 0 || rect.Height() <= 0)
			return;
		path.AddEllipse(rect.left, rect.top, rect.Width(), rect.Height());
	}
	else
	{
		path.AddArc(rect.left, rect.top, diameter, diameter, 180, 90);
		path.AddArc(rect.right - diameter, rect.top, diameter, diameter, 270, 90);
		path.AddArc(rect.right - diameter, rect.bottom - diameter, diameter, diameter, 0, 90);
		path.AddArc(rect.left, rect.bottom - diameter, diameter, diameter, 90, 90);
		path.CloseFigure();
	}

	graphics.FillPath(&brush, &path);
}

void CModernScrollBar::OnPaint()
{
	CPaintDC dc(this);

	CRect clientRect;
	GetClientRect(&clientRect);
	if (clientRect.Width() <= 0 || clientRect.Height() <= 0)
	{
		return;
	}

	if (CGetSetOptions::m_Theme.IsModernStyle())
	{
		const CTheme& theme = CGetSetOptions::m_Theme;
		const bool onGlass = ModernUI::IsGlassBackdropActive(theme);
		const float scale = m_pDPI ? (std::max)(1.0f, static_cast<float>(m_pDPI->GetDPI()) / 96.0f) : 1.0f;

		ModernDIBBuffer buf(dc.m_hDC, clientRect.Width(), clientRect.Height());
		if (buf.IsValid())
		{
			if (onGlass)
			{
				buf.ClearPremultiplied(ModernUI::ToGdipColor(theme.GlassTintColor(), static_cast<BYTE>(theme.GlassTintAlpha())));
			}
			else
			{
				buf.ClearPremultiplied(ModernUI::ToGdipColor(theme.MainWindowBG(), 255));
			}

			CRect thumbRect = GetThumbRect();
			if (!thumbRect.IsRectEmpty())
			{
				const bool active = (m_isMouseOver || m_isDragging);
				const float pillThickness = active ? (6.0f * scale) : (4.0f * scale);
				Gdiplus::RectF pillF;
				if (m_orientation == ScrollBarOrientation::Vertical)
				{
					const float x = (static_cast<float>(clientRect.Width()) - pillThickness) * 0.5f;
					pillF = Gdiplus::RectF(x, static_cast<float>(thumbRect.top), pillThickness, static_cast<float>(thumbRect.Height()));
				}
				else
				{
					const float y = (static_cast<float>(clientRect.Height()) - pillThickness) * 0.5f;
					pillF = Gdiplus::RectF(static_cast<float>(thumbRect.left), y, static_cast<float>(thumbRect.Width()), pillThickness);
				}

				const COLORREF thumbColor = active ? m_thumbHoverColor : m_thumbColor;
				const BYTE thumbAlpha = active ? 235 : 175;

				ModernGraphicsScope gs(buf);
				if (gs.IsValid())
				{
					ModernUI::FillRoundedRect(
						gs.G(),
						pillF,
						pillThickness * 0.5f,
						ModernUI::ToGdipColor(thumbColor, thumbAlpha));
				}
			}

			buf.BlitTo(dc.m_hDC, 0, 0);
			return;
		}
	}

	CDC memDC;
	memDC.CreateCompatibleDC(&dc);

	CBitmap memBitmap;
	memBitmap.CreateCompatibleBitmap(&dc, clientRect.Width(), clientRect.Height());
	CBitmap* pOldBitmap = memDC.SelectObject(&memBitmap);

	memDC.FillSolidRect(&clientRect, m_trackColor);

	CRect thumbRect = GetThumbRect();

	if (!thumbRect.IsRectEmpty())
	{
		int radius = m_cornerRadius;
		if (m_pDPI)
			radius = m_pDPI->Scale(m_cornerRadius);

		COLORREF thumbColor = m_isMouseOver || m_isDragging ? m_thumbHoverColor : m_thumbColor;

		DrawRoundedRect(&memDC, thumbRect, radius, thumbColor);
	}

	dc.BitBlt(0, 0, clientRect.Width(), clientRect.Height(), &memDC, 0, 0, SRCCOPY);

	memDC.SelectObject(pOldBitmap);
}

BOOL CModernScrollBar::OnEraseBkgnd(CDC* pDC)
{
	return TRUE;
}

void CModernScrollBar::OnMouseMove(UINT nFlags, CPoint point)
{
	if (!m_trackingMouse)
	{
		TRACKMOUSEEVENT tme = { sizeof(TRACKMOUSEEVENT) };
		tme.dwFlags = TME_LEAVE | TME_HOVER;
		tme.hwndTrack = m_hWnd;
		tme.dwHoverTime = 1;
		TrackMouseEvent(&tme);
		m_trackingMouse = true;
	}

	CRect clientRect;
	GetClientRect(&clientRect);
	bool wasMouseOver = m_isMouseOver;
	m_isMouseOver = (clientRect.PtInRect(point) != FALSE);

	if (m_isMouseOver || m_isDragging)
	{
		KillTimer(TIMER_AUTO_HIDE);
	}

	if (wasMouseOver != m_isMouseOver)
	{
		if (CGetSetOptions::m_Theme.IsModernStyle())
		{
			Invalidate(FALSE);
		}
		else
		{
			UpdateScrollBar();
		}
	}

	if (m_isDragging && m_pListCtrl)
	{
		if (m_orientation == ScrollBarOrientation::Vertical)
		{
			int deltaY = point.y - m_dragStartPos;
			ScrollToPosition(m_dragStartScrollPos + deltaY);
		}
		else
		{
			int deltaX = point.x - m_dragStartPos;
			ScrollToPosition(m_dragStartScrollPos + deltaX);
		}
	}

	CWnd::OnMouseMove(nFlags, point);
}

void CModernScrollBar::OnMouseLeave()
{
	m_trackingMouse = false;

	if (m_isMouseOver)
	{
		m_isMouseOver = false;
		if (CGetSetOptions::m_Theme.IsModernStyle())
		{
			Invalidate(FALSE);
		}
		else
		{
			UpdateScrollBar();
		}

		if (m_isVisible && !CGetSetOptions::m_showScrollBar && !m_isDragging)
		{
			SetTimer(TIMER_AUTO_HIDE, 1000, NULL);
		}
	}

	CWnd::OnMouseLeave();
}

LRESULT CModernScrollBar::OnMouseHover(WPARAM wParam, LPARAM lParam)
{
	return 0;
}

void CModernScrollBar::OnLButtonDown(UINT nFlags, CPoint point)
{
	KillTimer(TIMER_AUTO_HIDE);
	CRect thumbRect = GetThumbRect();

	if (thumbRect.PtInRect(point))
	{
		m_isDragging = true;
		m_dragStartPos = (m_orientation == ScrollBarOrientation::Vertical) ? point.y : point.x;
		m_dragStartScrollPos = (m_orientation == ScrollBarOrientation::Vertical) ? thumbRect.top : thumbRect.left;

		SetCapture();
		Invalidate(FALSE);
	}
	else if (m_pListCtrl && m_pListCtrl->m_hWnd)
	{
		if (m_orientation == ScrollBarOrientation::Vertical)
		{
			if (point.y < thumbRect.top)
			{
				m_pListCtrl->SendMessage(WM_VSCROLL, SB_PAGEUP, 0);
			}
			else if (point.y >= thumbRect.bottom)
			{
				m_pListCtrl->SendMessage(WM_VSCROLL, SB_PAGEDOWN, 0);
			}
		}
		else
		{
			CRect clientRect;
			m_pListCtrl->GetClientRect(&clientRect);
			int pageWidth = clientRect.Width();

			if (point.x < thumbRect.left)
			{
				m_pListCtrl->Scroll(CSize(-pageWidth, 0));
			}
			else if (point.x >= thumbRect.right)
			{
				m_pListCtrl->Scroll(CSize(pageWidth, 0));
			}
		}

		UpdateScrollBar();
	}

	CWnd::OnLButtonDown(nFlags, point);
}

void CModernScrollBar::OnLButtonUp(UINT nFlags, CPoint point)
{
	if (m_isDragging)
	{
		m_isDragging = false;
		if (::GetCapture() == m_hWnd)
		{
			ReleaseCapture();
		}

		CRect clientRect;
		GetClientRect(&clientRect);
		m_isMouseOver = (clientRect.PtInRect(point) != FALSE);

		if (!m_isMouseOver && !CGetSetOptions::m_showScrollBar && m_isVisible)
		{
			SetTimer(TIMER_AUTO_HIDE, 1000, NULL);
		}

		Invalidate(FALSE);
	}

	CWnd::OnLButtonUp(nFlags, point);
}

void CModernScrollBar::OnCaptureChanged(CWnd* pWnd)
{
	if (m_isDragging && pWnd != this)
	{
		m_isDragging = false;
		if (!m_isMouseOver && !CGetSetOptions::m_showScrollBar && m_isVisible)
		{
			SetTimer(TIMER_AUTO_HIDE, 1000, NULL);
		}
		Invalidate(FALSE);
	}

	CWnd::OnCaptureChanged(pWnd);
}

void CModernScrollBar::ScrollToPosition(int thumbPos)
{
	if (!m_pListCtrl || !m_pListCtrl->m_hWnd)
		return;

	CRect clientRect;
	GetClientRect(&clientRect);

	int scrollBarType = (m_orientation == ScrollBarOrientation::Vertical) ? SB_VERT : SB_HORZ;

	SCROLLINFO si = { sizeof(SCROLLINFO) };
	si.fMask = SIF_ALL;
	m_pListCtrl->GetScrollInfo(scrollBarType, &si);

	if (si.nMax <= 0 || si.nPage <= 0)
		return;

	int trackSize = (m_orientation == ScrollBarOrientation::Vertical) ? clientRect.Height() : clientRect.Width();
	if (trackSize <= 0)
		return;

	int totalRange = si.nMax - si.nMin + 1;
	if (totalRange <= 0)
		return;

	int thumbSize = static_cast<int>(static_cast<double>(si.nPage) / totalRange * trackSize);
	int minSize = m_minThumbSize;
	if (m_pDPI)
		minSize = m_pDPI->Scale(m_minThumbSize);
	if (thumbSize < minSize)
		thumbSize = minSize;
	if (thumbSize > trackSize)
		thumbSize = trackSize;

	if (thumbPos < 0) thumbPos = 0;
	if (thumbPos > trackSize - thumbSize)
		thumbPos = trackSize - thumbSize;

	int scrollableTrack = trackSize - thumbSize;
	int scrollableRange = totalRange - static_cast<int>(si.nPage);

	int newPos = si.nMin;
	if (scrollableTrack > 0 && scrollableRange > 0)
	{
		newPos = si.nMin + static_cast<int>(static_cast<double>(thumbPos) / scrollableTrack * scrollableRange + 0.5);
	}
	if (newPos < si.nMin) newPos = si.nMin;
	if (newPos > si.nMin + scrollableRange) newPos = si.nMin + scrollableRange;

	if (m_orientation == ScrollBarOrientation::Vertical)
	{
		CQListCtrl* pQListCtrl = static_cast<CQListCtrl*>(m_pListCtrl);
		int rowHeight = pQListCtrl->GetRowHeight();
		CRect rcFirstItem;
		if (m_pListCtrl->GetItemCount() > 0 && m_pListCtrl->GetItemRect(0, &rcFirstItem, LVIR_BOUNDS) && rcFirstItem.Height() > 0)
		{
			rowHeight = rcFirstItem.Height();
		}

		int currentTop = m_pListCtrl->GetTopIndex();
		if (rowHeight > 0)
		{
			int deltaRows = newPos - currentTop;
			int deltaPixels = deltaRows * rowHeight;

			if (deltaPixels != 0)
			{
				m_pListCtrl->Scroll(CSize(0, deltaPixels));
				m_pListCtrl->UpdateWindow();
			}
		}
		else
		{
			si.fMask = SIF_POS;
			si.nPos = newPos;
			m_pListCtrl->SetScrollInfo(SB_VERT, &si);
			m_pListCtrl->SendMessage(WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, newPos), 0);
		}
	}
	else
	{
		int currentScrollPos = m_pListCtrl->GetScrollPos(SB_HORZ);
		int deltaPixels = newPos - currentScrollPos;

		if (deltaPixels != 0)
		{
			m_pListCtrl->Scroll(CSize(deltaPixels, 0));
			m_pListCtrl->UpdateWindow();
		}
	}

	Invalidate(FALSE);
	UpdateWindow();
}

void CModernScrollBar::Show(bool animate)
{
	if (!m_pListCtrl || !m_pListCtrl->m_hWnd || !m_hWnd)
		return;

	if (CGetSetOptions::m_Theme.IsModernStyle() && m_orientation == ScrollBarOrientation::Horizontal)
	{
		Hide(false);
		return;
	}

	int scrollBarType = (m_orientation == ScrollBarOrientation::Vertical) ? SB_VERT : SB_HORZ;
	SCROLLINFO si = { sizeof(SCROLLINFO) };
	si.fMask = SIF_ALL;
	m_pListCtrl->GetScrollInfo(scrollBarType, &si);
	bool needsScrollBar = (si.nMax > 0 && si.nPage > 0 && static_cast<int>(si.nPage) <= si.nMax);

	if (!needsScrollBar)
	{
		Hide(false);
		return;
	}

	m_isVisible = true;
	KillTimer(TIMER_AUTO_HIDE);

	if (!CGetSetOptions::m_showScrollBar && !m_isMouseOver && !m_isDragging)
	{
		SetTimer(TIMER_AUTO_HIDE, 1200, NULL);
	}

	UpdateScrollBar();
}

void CModernScrollBar::Hide(bool animate)
{
	m_isVisible = false;
	if (m_hWnd)
	{
		// A resize or filter can remove the scroll range before button-up.
		m_isDragging = false;
		m_isMouseOver = false;
		m_trackingMouse = false;
		if (::GetCapture() == m_hWnd)
			ReleaseCapture();
		if (IsWindowVisible())
			ShowWindow(SW_HIDE);
		KillTimer(TIMER_AUTO_HIDE);
	}
}

void CModernScrollBar::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == TIMER_AUTO_HIDE)
	{
		if (!m_isMouseOver && !m_isDragging)
		{
			if (!CGetSetOptions::m_showScrollBar)
			{
				Hide(true);
			}
		}
		KillTimer(TIMER_AUTO_HIDE);
	}

	CWnd::OnTimer(nIDEvent);
}
