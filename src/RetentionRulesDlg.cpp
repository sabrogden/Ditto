// RetentionRulesDlg.cpp: see RetentionRulesDlg.h

#include "stdafx.h"
#include "CP_Main.h"
#include "RetentionRulesDlg.h"
#include "RetentionRuleEditDlg.h"
#include "Clip.h"
#include "CopyProperties.h"
#include "MainFrm.h"
#include "Misc.h"
#include "Options.h"
#include "sqlite\sqlite3mc_amalgamation.h"

#include <algorithm>

using namespace Retention;
using RetentionManager::Str;

namespace
{
	const UINT WM_PREVIEW_READY = WM_APP + 71;
	const UINT_PTR PREVIEW_TIMER = 1;
	const int MAX_RULES = 64;

	enum RuleColumn
	{
		RuleColNumber,
		RuleColName,
		RuleColConditions,
		RuleColAction,
		RuleColMatches,
		RuleColDelete,
		RuleColNote
	};

	enum PreviewColumn
	{
		ColResult,
		ColRule,
		ColTitle,
		ColKind,
		ColTextLength,
		ColSize,
		ColCopied,
		ColUsed,
		ColApp,
		ColReason
	};
}

BEGIN_MESSAGE_MAP(CRetentionRulesDlg, CDialog)
	ON_WM_DESTROY()
	ON_WM_SIZE()
	ON_WM_GETMINMAXINFO()
	ON_WM_TIMER()
	ON_WM_MOUSEMOVE()
	ON_WM_LBUTTONUP()
	ON_WM_CAPTURECHANGED()
	ON_MESSAGE(WM_PREVIEW_READY, &CRetentionRulesDlg::OnPreviewReady)
	ON_BN_CLICKED(IDC_RR_ADD, &CRetentionRulesDlg::OnAdd)
	ON_BN_CLICKED(IDC_RR_EDIT, &CRetentionRulesDlg::OnEdit)
	ON_BN_CLICKED(IDC_RR_DUPLICATE, &CRetentionRulesDlg::OnDuplicate)
	ON_BN_CLICKED(IDC_RR_DELETE, &CRetentionRulesDlg::OnDelete)
	ON_BN_CLICKED(IDC_RR_UP, &CRetentionRulesDlg::OnUp)
	ON_BN_CLICKED(IDC_RR_DOWN, &CRetentionRulesDlg::OnDown)
	ON_BN_CLICKED(IDC_RR_IMPORT, &CRetentionRulesDlg::OnImport)
	ON_BN_CLICKED(IDC_RR_EXPORT, &CRetentionRulesDlg::OnExport)
	ON_BN_CLICKED(IDC_RR_TEST, &CRetentionRulesDlg::OnTestClipboard)
	ON_BN_CLICKED(IDC_RR_RUN_NOW, &CRetentionRulesDlg::OnRunNow)
	ON_BN_CLICKED(IDC_RR_APPLY, &CRetentionRulesDlg::OnApply)
	ON_BN_CLICKED(IDC_RR_SHOW_ALL, &CRetentionRulesDlg::OnFilterChanged)
	ON_BN_CLICKED(IDC_RR_SHOW_DELETE, &CRetentionRulesDlg::OnFilterChanged)
	ON_BN_CLICKED(IDC_RR_SHOW_RULE, &CRetentionRulesDlg::OnFilterChanged)
	ON_EN_CHANGE(IDC_RR_SEARCH, &CRetentionRulesDlg::OnSearchChanged)
	ON_NOTIFY(LVN_ITEMCHANGING, IDC_RR_RULES, &CRetentionRulesDlg::OnRuleItemChanging)
	ON_NOTIFY(LVN_ITEMCHANGED, IDC_RR_RULES, &CRetentionRulesDlg::OnRuleItemChanged)
	ON_NOTIFY(NM_DBLCLK, IDC_RR_RULES, &CRetentionRulesDlg::OnRuleDoubleClick)
	ON_NOTIFY(LVN_BEGINDRAG, IDC_RR_RULES, &CRetentionRulesDlg::OnRuleBeginDrag)
	ON_NOTIFY(LVN_GETDISPINFO, IDC_RR_PREVIEW, &CRetentionRulesDlg::OnPreviewGetDispInfo)
	ON_NOTIFY(LVN_COLUMNCLICK, IDC_RR_PREVIEW, &CRetentionRulesDlg::OnPreviewColumnClick)
	ON_NOTIFY(LVN_GETINFOTIP, IDC_RR_PREVIEW, &CRetentionRulesDlg::OnPreviewInfoTip)
	ON_NOTIFY(NM_DBLCLK, IDC_RR_PREVIEW, &CRetentionRulesDlg::OnPreviewDoubleClick)
END_MESSAGE_MAP()

CRetentionRulesDlg::CRetentionRulesDlg(CWnd* pParent)
	: CDialog(IDD, pParent),
	m_dirty(false), m_readOnly(false), m_populating(false), m_dragRow(-1),
	m_minSize(0, 0), m_cancel(false), m_generation(0), m_sortColumn(-1), m_sortAscending(true)
{
}

CRetentionRulesDlg::~CRetentionRulesDlg()
{
	StopPreview();
}

BOOL CRetentionRulesDlg::OnInitDialog()
{
	CDialog::OnInitDialog();

	m_ruleList.SubclassDlgItem(IDC_RR_RULES, this);
	m_previewList.SubclassDlgItem(IDC_RR_PREVIEW, this);
	m_ruleList.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES | LVS_EX_LABELTIP | LVS_EX_DOUBLEBUFFER);
	m_previewList.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_INFOTIP | LVS_EX_DOUBLEBUFFER);

	ApplyTexts();
	InitColumns();

	CRect rect;
	GetWindowRect(rect);
	m_minSize = CSize(rect.Width() * 3 / 4, rect.Height() * 3 / 4);

	m_Resize.SetParent(m_hWnd);
	m_Resize.AddControl(IDC_RR_INFO, DR_SizeWidth);
	m_Resize.AddControl(IDC_RR_RULES, DR_SizeWidth);
	m_Resize.AddControl(IDC_RR_TEST, DR_MoveLeft);
	m_Resize.AddControl(IDC_RR_SEARCH, DR_SizeWidth);
	m_Resize.AddControl(IDC_RR_PREVIEW, DR_SizeWidth | DR_SizeHeight);
	m_Resize.AddControl(IDC_RR_SUMMARY, DR_MoveTop | DR_SizeWidth);
	m_Resize.AddControl(IDC_RR_RUN_NOW, DR_MoveTop);
	m_Resize.AddControl(IDOK, DR_MoveTop | DR_MoveLeft);
	m_Resize.AddControl(IDCANCEL, DR_MoveTop | DR_MoveLeft);
	m_Resize.AddControl(IDC_RR_APPLY, DR_MoveTop | DR_MoveLeft);

	m_readOnly = CGetSetOptions::GetDisableExpireClipsConfig() != FALSE;

	CString error;
	if (!RetentionManager::GetRules(m_rules, &error))
	{
		m_rules = RuleSet();
		m_rules.defaultRule.action = Action::KeepForever;
		CString message = Str(_T("RetentionLoadError"), _T("The saved retention rules can't be read, so no clips are deleted automatically at the moment.\n\nIf you save from this window, the saved rules are replaced."));
		MessageBox(message + _T("\n\n") + error, _T("Ditto"), MB_OK | MB_ICONWARNING);
		m_dirty = !m_readOnly;
	}

	CheckRadioButton(IDC_RR_SHOW_ALL, IDC_RR_SHOW_RULE, IDC_RR_SHOW_ALL);
	FillRuleList(-1);
	StartPreview();

	CenterWindow();
	return TRUE;
}

void CRetentionRulesDlg::ApplyTexts()
{
	SetWindowText(Str(_T("RetentionTitle"), _T("Clip Retention Rules")));

	struct { int id; LPCTSTR key; LPCTSTR text; } texts[] =
	{
		{ IDC_RR_INFO, _T("RetentionInfo"), _T("Rules are checked from top to bottom, the first rule that matches a clip decides what happens to it. Put specific rules above general ones. Clips in groups, clips with a hot key, sticky clips, clips in a copy buffer and clips marked \"Never auto delete\" are never touched.") },
		{ IDC_RR_ADD, _T("RetentionAdd"), _T("Add...") },
		{ IDC_RR_EDIT, _T("RetentionEdit"), _T("Edit...") },
		{ IDC_RR_DUPLICATE, _T("RetentionDuplicate"), _T("Duplicate") },
		{ IDC_RR_DELETE, _T("RetentionDelete"), _T("Delete") },
		{ IDC_RR_UP, _T("RetentionUp"), _T("Move up") },
		{ IDC_RR_DOWN, _T("RetentionDown"), _T("Move down") },
		{ IDC_RR_IMPORT, _T("RetentionImport"), _T("Import...") },
		{ IDC_RR_EXPORT, _T("RetentionExport"), _T("Export...") },
		{ IDC_RR_TEST, _T("RetentionTest"), _T("Test clipboard") },
		{ IDC_RR_PREVIEW_LABEL, _T("RetentionPreviewLabel"), _T("Preview: what these rules do with the clips that are stored now") },
		{ IDC_RR_SHOW_ALL, _T("RetentionShowAll"), _T("All") },
		{ IDC_RR_SHOW_DELETE, _T("RetentionShowDelete"), _T("To be deleted") },
		{ IDC_RR_SHOW_RULE, _T("RetentionShowRule"), _T("Selected rule only") },
		{ IDC_RR_SEARCH_LABEL, _T("RetentionSearch"), _T("Search") },
		{ IDC_RR_RUN_NOW, _T("RetentionRunNow"), _T("Run cleanup now") },
		{ IDC_RR_APPLY, _T("RetentionApply"), _T("Apply") },
		{ IDOK, _T("RetentionOK"), _T("OK") },
		{ IDCANCEL, _T("RetentionCancel"), _T("Cancel") },
	};

	for (auto& t : texts)
		SetDlgItemText(t.id, Str(t.key, t.text));
}

void CRetentionRulesDlg::InitColumns()
{
	CClientDC dc(this);
	const int dpi = dc.GetDeviceCaps(LOGPIXELSX);
	auto scale = [dpi](int px) { return MulDiv(px, dpi, 96); };

	m_ruleList.InsertColumn(RuleColNumber, _T("#"), LVCFMT_LEFT, scale(48));
	m_ruleList.InsertColumn(RuleColName, Str(_T("RetentionName"), _T("Name")), LVCFMT_LEFT, scale(130));
	m_ruleList.InsertColumn(RuleColConditions, Str(_T("RetentionConditions"), _T("Conditions")), LVCFMT_LEFT, scale(280));
	m_ruleList.InsertColumn(RuleColAction, Str(_T("RetentionAction"), _T("Action")), LVCFMT_LEFT, scale(230));
	m_ruleList.InsertColumn(RuleColMatches, Str(_T("RetentionColMatches"), _T("Clips")), LVCFMT_RIGHT, scale(58));
	m_ruleList.InsertColumn(RuleColDelete, Str(_T("RetentionColDelete"), _T("Delete")), LVCFMT_RIGHT, scale(58));
	m_ruleList.InsertColumn(RuleColNote, Str(_T("RetentionColNote"), _T("Note")), LVCFMT_LEFT, scale(300));

	m_previewList.InsertColumn(ColResult, Str(_T("RetentionColResult"), _T("Result")), LVCFMT_LEFT, scale(90));
	m_previewList.InsertColumn(ColRule, Str(_T("RetentionRule"), _T("Rule")), LVCFMT_LEFT, scale(120));
	m_previewList.InsertColumn(ColTitle, Str(_T("RetentionColTitle"), _T("Clip")), LVCFMT_LEFT, scale(260));
	m_previewList.InsertColumn(ColKind, Str(_T("RetentionColKind"), _T("Kind")), LVCFMT_LEFT, scale(70));
	m_previewList.InsertColumn(ColTextLength, Str(_T("RetentionColLength"), _T("Text length")), LVCFMT_RIGHT, scale(75));
	m_previewList.InsertColumn(ColSize, Str(_T("RetentionColSize"), _T("Size")), LVCFMT_RIGHT, scale(70));
	m_previewList.InsertColumn(ColCopied, Str(_T("RetentionColCopied"), _T("Copied")), LVCFMT_LEFT, scale(115));
	m_previewList.InsertColumn(ColUsed, Str(_T("RetentionColUsed"), _T("Last used")), LVCFMT_LEFT, scale(115));
	m_previewList.InsertColumn(ColApp, Str(_T("RetentionColApp"), _T("App")), LVCFMT_LEFT, scale(100));
	m_previewList.InsertColumn(ColReason, Str(_T("RetentionColReason"), _T("Reason")), LVCFMT_LEFT, scale(240));
}

void CRetentionRulesDlg::FillRuleList(int select)
{
	m_populating = true;
	m_ruleList.SetRedraw(FALSE);
	m_ruleList.DeleteAllItems();

	// first row: what is never touched
	m_ruleList.InsertItem(0, _T(""));
	m_ruleList.SetItemText(0, RuleColName, Str(_T("RetentionProtectedRow"), _T("Protected clips")));
	m_ruleList.SetItemText(0, RuleColConditions, Str(_T("RetentionProtectedDesc"), _T("in a group, hot key, sticky, in a copy buffer, or never auto delete")));
	m_ruleList.SetItemText(0, RuleColAction, Str(_T("RetentionActionForever"), _T("Keep forever")));

	const int count = (int)m_rules.rules.size();
	for (int i = 0; i < count; i++)
	{
		const Rule& rule = m_rules.rules[i];
		CString number;
		number.Format(_T("%d"), i + 1);
		const int row = m_ruleList.InsertItem(i + 1, number);
		m_ruleList.SetItemText(row, RuleColName, RetentionManager::RuleName(m_rules, i));
		m_ruleList.SetItemText(row, RuleColConditions, RetentionManager::DescribeConditions(rule));
		m_ruleList.SetItemText(row, RuleColAction, RetentionManager::DescribeAction(rule));
		m_ruleList.SetCheck(row, rule.enabled);
	}

	const int last = m_ruleList.InsertItem(count + 1, _T(""));
	m_ruleList.SetItemText(last, RuleColName, Str(_T("RetentionDefaultRule"), _T("Default")));
	m_ruleList.SetItemText(last, RuleColConditions, Str(_T("RetentionEverythingElse"), _T("everything else")));
	m_ruleList.SetItemText(last, RuleColAction, RetentionManager::DescribeAction(m_rules.defaultRule));

	// the fixed rows have no checkbox
	m_ruleList.SetItemState(0, INDEXTOSTATEIMAGEMASK(0), LVIS_STATEIMAGEMASK);
	m_ruleList.SetItemState(last, INDEXTOSTATEIMAGEMASK(0), LVIS_STATEIMAGEMASK);

	if (select >= 0 && select <= last)
	{
		m_ruleList.SetItemState(select, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
		m_ruleList.EnsureVisible(select, FALSE);
	}

	m_ruleList.SetRedraw(TRUE);
	m_ruleList.Invalidate();
	m_populating = false;

	UpdateRuleCounters();
	UpdateButtons();
}

void CRetentionRulesDlg::UpdateRuleCounters()
{
	const bool wasPopulating = m_populating;
	m_populating = true;

	const int count = (int)m_rules.rules.size();
	const bool valid = m_preview != nullptr && m_preview->generation == m_generation && m_preview->error.empty() &&
		(int)m_preview->plan.perRule.size() == count + 1;

	auto set = [this](int row, int column, const CString& text)
	{
		if (m_ruleList.GetItemText(row, column) != text)
			m_ruleList.SetItemText(row, column, text);
	};

	for (int row = 0; row <= count + 1; row++)
	{
		CString matches, deletes, note;
		if (valid && row == 0)
		{
			matches = RetentionManager::FormatCount(m_preview->plan.protectedCount);
			deletes = _T("0");
		}
		else if (valid)
		{
			const RuleStats& stats = m_preview->plan.perRule[row - 1];
			matches = RetentionManager::FormatCount(stats.matches);
			deletes = RetentionManager::FormatCount(stats.deletes);
			if (stats.shadowed > 0)
			{
				const CString by = RetentionManager::RuleName(m_rules, stats.firstShadowingRule);
				if (stats.matches == 0)
					note.Format(_T("%s %s '%s'"), RetentionManager::FormatCount(stats.shadowed),
						Str(_T("RetentionShadowedAll"), _T("matching clips are all taken by rules above, first:")), by);
				else
					note.Format(_T("%s %s '%s'"), RetentionManager::FormatCount(stats.shadowed),
						Str(_T("RetentionShadowedSome"), _T("more matching clips are taken by rules above, first:")), by);
			}
			if (stats.imageRemovals > 0)
			{
				const CString images = RetentionManager::FormatCount(stats.imageRemovals) + _T(" ") + Str(_T("RetentionNoteImages"), _T("clips only lose their image"));
				note = note.IsEmpty() ? images : images + _T("; ") + note;
			}
		}

		set(row, RuleColMatches, matches);
		set(row, RuleColDelete, deletes);
		set(row, RuleColNote, note);
	}

	m_populating = wasPopulating;
}

int CRetentionRulesDlg::SelectedRow()
{
	return m_ruleList.GetNextItem(-1, LVNI_SELECTED);
}

int CRetentionRulesDlg::SelectedRule()
{
	const int row = SelectedRow();
	if (row >= 1 && row <= (int)m_rules.rules.size())
		return row - 1;
	return -1;
}

void CRetentionRulesDlg::UpdateButtons()
{
	const int row = SelectedRow();
	const int rule = SelectedRule();
	const int count = (int)m_rules.rules.size();
	const bool edit = !m_readOnly;

	auto enable = [this](int id, bool on)
	{
		CWnd* button = GetDlgItem(id);
		if (!on && ::GetFocus() == button->m_hWnd)
			m_ruleList.SetFocus();
		button->EnableWindow(on);
	};

	enable(IDC_RR_ADD, edit && count < MAX_RULES);
	enable(IDC_RR_EDIT, edit && row >= 1);
	enable(IDC_RR_DUPLICATE, edit && rule >= 0 && count < MAX_RULES);
	enable(IDC_RR_DELETE, edit && rule >= 0);
	enable(IDC_RR_UP, edit && rule > 0);
	enable(IDC_RR_DOWN, edit && rule >= 0 && rule < count - 1);
	enable(IDC_RR_IMPORT, edit);
	enable(IDC_RR_APPLY, edit && m_dirty);
}

void CRetentionRulesDlg::RulesChanged(int select)
{
	m_dirty = true;
	// counters of the old rules must not be shown next to the new ones
	m_generation++;
	FillRuleList(select);
	SchedulePreview();
}

void CRetentionRulesDlg::MoveRule(int from, int to)
{
	const int count = (int)m_rules.rules.size();
	if (m_readOnly || from < 0 || from >= count || to < 0 || to >= count || from == to)
		return;

	Rule rule = m_rules.rules[from];
	m_rules.rules.erase(m_rules.rules.begin() + from);
	m_rules.rules.insert(m_rules.rules.begin() + to, rule);
	RulesChanged(to + 1);
}

void CRetentionRulesDlg::EditRow(int row)
{
	if (m_readOnly || row < 1)
		return;

	const int count = (int)m_rules.rules.size();
	const bool isDefault = row == count + 1;
	CRetentionRuleEditDlg dlg(isDefault ? m_rules.defaultRule : m_rules.rules[row - 1], isDefault, this);
	if (dlg.DoModal() != IDOK)
		return;

	if (isDefault)
		m_rules.defaultRule = dlg.m_rule;
	else
		m_rules.rules[row - 1] = dlg.m_rule;
	RulesChanged(row);
}

void CRetentionRulesDlg::OnAdd()
{
	if (m_readOnly || (int)m_rules.rules.size() >= MAX_RULES)
		return;

	Rule rule;
	rule.cond.useKind = true;
	rule.cond.kinds = KindImage;
	rule.limits.useCount = true;
	rule.limits.count = 15;

	CRetentionRuleEditDlg dlg(rule, false, this);
	if (dlg.DoModal() != IDOK)
		return;

	m_rules.rules.push_back(dlg.m_rule);
	RulesChanged((int)m_rules.rules.size());
}

void CRetentionRulesDlg::OnEdit()
{
	EditRow(SelectedRow());
}

void CRetentionRulesDlg::OnDuplicate()
{
	const int rule = SelectedRule();
	if (m_readOnly || rule < 0 || (int)m_rules.rules.size() >= MAX_RULES)
		return;

	Rule copy = m_rules.rules[rule];
	m_rules.rules.insert(m_rules.rules.begin() + rule + 1, copy);
	RulesChanged(rule + 2);
}

void CRetentionRulesDlg::OnDelete()
{
	const int rule = SelectedRule();
	if (m_readOnly || rule < 0)
		return;

	m_rules.rules.erase(m_rules.rules.begin() + rule);
	RulesChanged(rule + 1);
}

void CRetentionRulesDlg::OnUp()
{
	const int rule = SelectedRule();
	MoveRule(rule, rule - 1);
}

void CRetentionRulesDlg::OnDown()
{
	const int rule = SelectedRule();
	MoveRule(rule, rule + 1);
}

void CRetentionRulesDlg::OnRuleItemChanging(NMHDR* pNMHDR, LRESULT* pResult)
{
	NMLISTVIEW* info = (NMLISTVIEW*)pNMHDR;
	*pResult = FALSE;

	if (m_populating || !(info->uChanged & LVIF_STATE))
		return;

	const UINT oldImage = info->uOldState & LVIS_STATEIMAGEMASK;
	const UINT newImage = info->uNewState & LVIS_STATEIMAGEMASK;
	if (oldImage == newImage || newImage == 0)
		return;

	// no checkboxes on the fixed rows, no changes when read only
	if (m_readOnly || info->iItem < 1 || info->iItem > (int)m_rules.rules.size())
		*pResult = TRUE;
}

void CRetentionRulesDlg::OnRuleItemChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
	NMLISTVIEW* info = (NMLISTVIEW*)pNMHDR;
	*pResult = 0;

	if (m_populating || !(info->uChanged & LVIF_STATE))
		return;

	const UINT oldImage = info->uOldState & LVIS_STATEIMAGEMASK;
	const UINT newImage = info->uNewState & LVIS_STATEIMAGEMASK;
	if (oldImage != newImage && oldImage != 0 && newImage != 0)
	{
		const int rule = info->iItem - 1;
		if (rule >= 0 && rule < (int)m_rules.rules.size())
		{
			const bool enabled = m_ruleList.GetCheck(info->iItem) != FALSE;
			if (m_rules.rules[rule].enabled != enabled)
			{
				m_rules.rules[rule].enabled = enabled;
				m_dirty = true;
				m_generation++;
				UpdateRuleCounters();
				UpdateButtons();
				SchedulePreview();
			}
		}
	}

	if ((info->uOldState ^ info->uNewState) & LVIS_SELECTED)
	{
		UpdateButtons();
		if (IsDlgButtonChecked(IDC_RR_SHOW_RULE) == BST_CHECKED)
			RebuildPreviewRows();
	}
}

void CRetentionRulesDlg::OnRuleDoubleClick(NMHDR* pNMHDR, LRESULT* pResult)
{
	NMITEMACTIVATE* info = (NMITEMACTIVATE*)pNMHDR;
	*pResult = 0;

	LVHITTESTINFO hit = {};
	hit.pt = info->ptAction;
	m_ruleList.SubItemHitTest(&hit);
	if (hit.flags & LVHT_ONITEMSTATEICON)
		return;

	EditRow(info->iItem);
}

void CRetentionRulesDlg::OnRuleBeginDrag(NMHDR* pNMHDR, LRESULT* pResult)
{
	NMLISTVIEW* info = (NMLISTVIEW*)pNMHDR;
	*pResult = 0;

	if (m_readOnly || info->iItem < 1 || info->iItem > (int)m_rules.rules.size())
		return;

	m_dragRow = info->iItem;
	SetCapture();
}

void CRetentionRulesDlg::OnMouseMove(UINT flags, CPoint point)
{
	if (m_dragRow >= 0)
	{
		CPoint inList = point;
		ClientToScreen(&inList);
		m_ruleList.ScreenToClient(&inList);
		const int target = m_ruleList.HitTest(inList);

		m_ruleList.SetItemState(-1, 0, LVIS_DROPHILITED);
		if (target >= 1 && target <= (int)m_rules.rules.size())
			m_ruleList.SetItemState(target, LVIS_DROPHILITED, LVIS_DROPHILITED);
		::SetCursor(AfxGetApp()->LoadStandardCursor(target >= 1 && target <= (int)m_rules.rules.size() ? IDC_SIZENS : IDC_NO));
	}

	CDialog::OnMouseMove(flags, point);
}

void CRetentionRulesDlg::OnLButtonUp(UINT flags, CPoint point)
{
	if (m_dragRow >= 0)
	{
		const int from = m_dragRow;
		m_dragRow = -1;
		ReleaseCapture();
		m_ruleList.SetItemState(-1, 0, LVIS_DROPHILITED);

		CPoint inList = point;
		ClientToScreen(&inList);
		m_ruleList.ScreenToClient(&inList);
		const int target = m_ruleList.HitTest(inList);
		if (target >= 1 && target <= (int)m_rules.rules.size())
			MoveRule(from - 1, target - 1);
	}

	CDialog::OnLButtonUp(flags, point);
}

void CRetentionRulesDlg::OnCaptureChanged(CWnd* pWnd)
{
	if (m_dragRow >= 0 && pWnd != this)
	{
		m_dragRow = -1;
		m_ruleList.SetItemState(-1, 0, LVIS_DROPHILITED);
	}
	CDialog::OnCaptureChanged(pWnd);
}

//////////////////////////////////////////////////////////////////////
// preview

void CRetentionRulesDlg::Compute(const CString& dbPath, PreviewResult& result, const std::atomic<bool>* cancel)
{
	sqlite3* db = NULL;
	if (sqlite3_open16((LPCWSTR)dbPath, &db) != SQLITE_OK)
	{
		result.error = "can't open the database";
		sqlite3_close(db);
		return;
	}
	sqlite3_busy_timeout(db, 60000);
	MakeCancellable(db, cancel);

	std::string error;
	if (EnsureSchema(db, error) &&
		RefreshStats(db, error, cancel) &&
		LoadClips(db, true, result.clips, error))
	{
		result.plan = ComputePlan(result.rules, result.clips, (Retention::Int64)CTime::GetCurrentTime().GetTime(), MakeDbTextLoader(db), true, cancel);
	}
	else
	{
		result.error = error.empty() ? "unknown error" : error;
	}

	sqlite3_close(db);
}

void CRetentionRulesDlg::SchedulePreview()
{
	SetDlgItemText(IDC_RR_SUMMARY, Str(_T("RetentionCalculating"), _T("Calculating...")));
	SetTimer(PREVIEW_TIMER, 300, NULL);
}

void CRetentionRulesDlg::StopPreview()
{
	m_cancel = true;
	if (m_worker.joinable())
		m_worker.join();
	m_cancel = false;
}

void CRetentionRulesDlg::StartPreview()
{
	StopPreview();

	auto* result = new PreviewResult();
	result->generation = ++m_generation;
	result->rules = m_rules;

	SetDlgItemText(IDC_RR_SUMMARY, Str(_T("RetentionCalculating"), _T("Calculating...")));

	const HWND hWnd = m_hWnd;
	const CString dbPath = CGetSetOptions::GetDBPath();
	const std::atomic<bool>* cancel = &m_cancel;
	m_worker = std::thread([result, hWnd, dbPath, cancel]()
	{
		Compute(dbPath, *result, cancel);
		if (cancel->load() || !::PostMessage(hWnd, WM_PREVIEW_READY, 0, (LPARAM)result))
			delete result;
	});
}

void CRetentionRulesDlg::OnTimer(UINT_PTR id)
{
	if (id == PREVIEW_TIMER)
	{
		KillTimer(PREVIEW_TIMER);
		StartPreview();
		return;
	}
	CDialog::OnTimer(id);
}

LRESULT CRetentionRulesDlg::OnPreviewReady(WPARAM, LPARAM lParam)
{
	std::unique_ptr<PreviewResult> result((PreviewResult*)lParam);
	if (result->generation != m_generation)
		return 0;

	m_preview = std::move(result);
	UpdateRuleCounters();
	RebuildPreviewRows();
	return 0;
}

CString CRetentionRulesDlg::PreviewCell(const Decision& d, int column)
{
	const ClipFacts& clip = m_preview->clips[d.clip];
	switch (column)
	{
	case ColResult:
		return RetentionManager::DescribeVerdict(d.verdict);
	case ColRule:
		return RetentionManager::RuleName(m_preview->rules, d.rule);
	case ColTitle:
	{
		CString title(clip.description.c_str());
		title.Replace(_T('\r'), _T(' '));
		title.Replace(_T('\n'), _T(' '));
		title.Replace(_T('\t'), _T(' '));
		return title;
	}
	case ColKind:
		return clip.statsValid ? RetentionManager::DescribeKind(clip.kind) : CString();
	case ColTextLength:
		return clip.hasText ? RetentionManager::FormatCount(clip.textLength) : CString();
	case ColSize:
		return clip.statsValid ? RetentionManager::FormatBytes(clip.size) : CString();
	case ColCopied:
		return RetentionManager::FormatTime(clip.copied);
	case ColUsed:
		return RetentionManager::FormatTime(clip.used);
	case ColApp:
		return CString(clip.app.c_str());
	default:
		return RetentionManager::DescribeReason(m_preview->rules, d);
	}
}

void CRetentionRulesDlg::RebuildPreviewRows()
{
	m_rows.clear();

	CString summary;
	if (m_preview == nullptr)
	{
		summary = Str(_T("RetentionCalculating"), _T("Calculating..."));
	}
	else if (!m_preview->error.empty())
	{
		summary = Str(_T("RetentionPreviewError"), _T("The database could not be read:")) + _T(" ") + CString(m_preview->error.c_str());
	}
	else
	{
		const bool onlyDeletes = IsDlgButtonChecked(IDC_RR_SHOW_DELETE) == BST_CHECKED;
		const bool onlyRule = IsDlgButtonChecked(IDC_RR_SHOW_RULE) == BST_CHECKED;
		const int selectedRow = SelectedRow();

		CString search;
		GetDlgItemText(IDC_RR_SEARCH, search);
		search.MakeLower();

		const Plan& plan = m_preview->plan;
		for (int i = 0; i < (int)plan.decisions.size(); i++)
		{
			const Decision& d = plan.decisions[i];
			if (onlyDeletes && d.verdict != Verdict::Delete && d.verdict != Verdict::RemoveImages)
				continue;
			if (onlyRule && selectedRow >= 0)
			{
				if (selectedRow == 0 ? d.verdict != Verdict::Protected : d.rule != selectedRow - 1)
					continue;
			}
			if (!search.IsEmpty())
			{
				CString haystack = PreviewCell(d, ColTitle) + _T('\n') + PreviewCell(d, ColApp) + _T('\n') +
					PreviewCell(d, ColRule) + _T('\n') + PreviewCell(d, ColReason);
				haystack.MakeLower();
				if (haystack.Find(search) < 0)
					continue;
			}
			m_rows.push_back(i);
		}

		if (m_sortColumn >= 0)
		{
			const int column = m_sortColumn;
			auto numeric = [this, column](int index) -> __int64
			{
				const ClipFacts& clip = m_preview->clips[m_preview->plan.decisions[index].clip];
				switch (column)
				{
				case ColTextLength: return clip.textLength;
				case ColSize: return clip.size;
				case ColCopied: return clip.copied;
				default: return clip.used;
				}
			};
			const bool isNumeric = column == ColTextLength || column == ColSize || column == ColCopied || column == ColUsed;
			const bool ascending = m_sortAscending;
			std::stable_sort(m_rows.begin(), m_rows.end(), [this, column, numeric, isNumeric, ascending](int a, int b)
			{
				if (!ascending)
					std::swap(a, b);
				if (isNumeric)
					return numeric(a) < numeric(b);
				const Plan& p = m_preview->plan;
				return PreviewCell(p.decisions[a], column).CompareNoCase(PreviewCell(p.decisions[b], column)) < 0;
			});
		}

		summary.Format(_T("%s: %s (%s)     %s: %s (%s)     %s: %s"),
			Str(_T("RetentionSummaryTotal"), _T("Clips")), RetentionManager::FormatCount((__int64)plan.decisions.size()), RetentionManager::FormatBytes(plan.totalBytes),
			Str(_T("RetentionSummaryDelete"), _T("Will be deleted")), RetentionManager::FormatCount(plan.deleteCount), RetentionManager::FormatBytes(plan.deleteBytes),
			Str(_T("RetentionSummaryKeep"), _T("Will be kept")), RetentionManager::FormatCount((__int64)plan.decisions.size() - plan.deleteCount - plan.imageRemovalCount));
		if (plan.imageRemovalCount > 0)
		{
			CString images;
			images.Format(_T("     %s: %s (%s)"), Str(_T("RetentionSummaryImages"), _T("Only the image is removed")),
				RetentionManager::FormatCount(plan.imageRemovalCount), RetentionManager::FormatBytes(plan.imageRemovalBytes));
			summary += images;
		}
	}

	SetDlgItemText(IDC_RR_SUMMARY, summary);
	m_previewList.SetItemCountEx((int)m_rows.size(), LVSICF_NOSCROLL);
	m_previewList.Invalidate();
}

void CRetentionRulesDlg::OnFilterChanged()
{
	RebuildPreviewRows();
}

void CRetentionRulesDlg::OnSearchChanged()
{
	RebuildPreviewRows();
}

void CRetentionRulesDlg::OnPreviewGetDispInfo(NMHDR* pNMHDR, LRESULT* pResult)
{
	NMLVDISPINFO* info = (NMLVDISPINFO*)pNMHDR;
	*pResult = 0;

	if (m_preview == nullptr || info->item.iItem < 0 || info->item.iItem >= (int)m_rows.size())
		return;

	if (info->item.mask & LVIF_TEXT)
	{
		CString text = PreviewCell(m_preview->plan.decisions[m_rows[info->item.iItem]], info->item.iSubItem);
		lstrcpyn(info->item.pszText, text, info->item.cchTextMax);
	}
}

void CRetentionRulesDlg::OnPreviewColumnClick(NMHDR* pNMHDR, LRESULT* pResult)
{
	NMLISTVIEW* info = (NMLISTVIEW*)pNMHDR;
	*pResult = 0;

	if (m_sortColumn == info->iSubItem)
		m_sortAscending = !m_sortAscending;
	else
	{
		m_sortColumn = info->iSubItem;
		m_sortAscending = true;
	}
	RebuildPreviewRows();
}

void CRetentionRulesDlg::OnPreviewInfoTip(NMHDR* pNMHDR, LRESULT* pResult)
{
	NMLVGETINFOTIP* info = (NMLVGETINFOTIP*)pNMHDR;
	*pResult = 0;

	if (m_preview == nullptr || info->iItem < 0 || info->iItem >= (int)m_rows.size())
		return;

	const ClipFacts& clip = m_preview->clips[m_preview->plan.decisions[m_rows[info->iItem]].clip];
	CString text(clip.description.c_str());
	CString formats(clip.formats.c_str());
	formats.Replace(_T("\n"), _T(", "));
	if (!formats.IsEmpty())
		text += _T("\n\n") + formats;
	lstrcpyn(info->pszText, text, info->cchTextMax);
}

void CRetentionRulesDlg::OnPreviewDoubleClick(NMHDR* pNMHDR, LRESULT* pResult)
{
	NMITEMACTIVATE* info = (NMITEMACTIVATE*)pNMHDR;
	*pResult = 0;

	if (m_preview == nullptr || info->iItem < 0 || info->iItem >= (int)m_rows.size())
		return;

	const int id = m_preview->clips[m_preview->plan.decisions[m_rows[info->iItem]].clip].id;
	CCopyProperties props(id, this);
	props.SetToTopMost(false);
	if (props.DoModal() == IDOK)
	{
		m_generation++;
		SchedulePreview();
	}
}

//////////////////////////////////////////////////////////////////////
// saving

bool CRetentionRulesDlg::ComputeCurrentPlan(Plan& plan)
{
	CWaitCursor wait;
	StopPreview();

	PreviewResult result;
	result.generation = 0;
	result.rules = m_rules;
	Compute(CGetSetOptions::GetDBPath(), result, nullptr);
	if (!result.error.empty())
		return false;

	plan = std::move(result.plan);
	return true;
}

static CString DescribeRemovals(const Plan& plan, const CString& deleteText)
{
	CString text;
	if (plan.deleteCount > 0)
		text.Format(_T("%s %s (%s).\n"), deleteText, RetentionManager::FormatCount(plan.deleteCount), RetentionManager::FormatBytes(plan.deleteBytes));
	if (plan.imageRemovalCount > 0)
	{
		CString images;
		images.Format(_T("%s %s (%s).\n"), Str(_T("RetentionConfirmImages"), _T("Clips that only lose their image:")),
			RetentionManager::FormatCount(plan.imageRemovalCount), RetentionManager::FormatBytes(plan.imageRemovalBytes));
		text += images;
	}
	return text;
}

void CRetentionRulesDlg::NotifyMainWindow(bool runNow)
{
	::PostMessage(theApp.m_MainhWnd, WM_RETENTION_CLIP_SAVED, runNow ? 2 : 1, 0);
}

// Asks before anything can be deleted by the new rules. Returns false if the user went back.
bool CRetentionRulesDlg::Save(bool alwaysRunNow)
{
	if (m_readOnly)
		return false;

	bool runNow = alwaysRunNow;
	Plan plan;
	if (!ComputeCurrentPlan(plan))
	{
		if (MessageBox(Str(_T("RetentionSaveUnchecked"), _T("The stored clips could not be checked against these rules, so it is unknown how many clips the rules will delete.\n\nSave anyway?")),
			_T("Ditto"), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
		{
			SchedulePreview();
			return false;
		}
	}
	else if (plan.deleteCount > 0 || plan.imageRemovalCount > 0)
	{
		CString message;
		if (alwaysRunNow)
		{
			message = DescribeRemovals(plan, Str(_T("RetentionConfirmNow"), _T("These rules delete now:"))) + _T("\n") +
				Str(_T("RetentionConfirmNowQuestion"), _T("Deleted clips and images can't be restored. Save the rules and run the cleanup?"));
			if (MessageBox(message, _T("Ditto"), MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK)
			{
				SchedulePreview();
				return false;
			}
		}
		else
		{
			message = DescribeRemovals(plan, Str(_T("RetentionConfirm"), _T("Clips that these rules will delete:"))) + _T("\n") +
				Str(_T("RetentionConfirmQuestion"), _T("Deleted clips and images can't be restored.\n\nYes: save and clean up now\nNo: save, this happens at the next automatic cleanup\nCancel: don't save"));
			const int answer = MessageBox(message, _T("Ditto"), MB_YESNOCANCEL | MB_ICONWARNING | MB_DEFBUTTON3);
			if (answer == IDCANCEL)
			{
				SchedulePreview();
				return false;
			}
			runNow = answer == IDYES;
		}
	}

	if (!RetentionManager::SaveRules(m_rules))
	{
		MessageBox(Str(_T("RetentionSaveError"), _T("The rules could not be saved, nothing was changed or deleted. Check that Ditto can write its settings.")),
			_T("Ditto"), MB_OK | MB_ICONERROR);
		SchedulePreview();
		return false;
	}
	m_dirty = false;
	NotifyMainWindow(runNow);
	return true;
}

void CRetentionRulesDlg::OnApply()
{
	if (Save(false))
	{
		UpdateButtons();
		SchedulePreview();
	}
}

void CRetentionRulesDlg::OnRunNow()
{
	// administrator managed rules can't be edited, but running them is confirmed like any other cleanup
	if (m_dirty && !m_readOnly)
	{
		if (!Save(true))
			return;
	}
	else
	{
		Plan plan;
		if (!ComputeCurrentPlan(plan))
		{
			SchedulePreview();
			return;
		}
		if (plan.deleteCount == 0 && plan.imageRemovalCount == 0)
		{
			MessageBox(Str(_T("RetentionNothingToDelete"), _T("There is nothing to delete.")), _T("Ditto"), MB_OK | MB_ICONINFORMATION);
			SchedulePreview();
			return;
		}

		CString message;
		message = DescribeRemovals(plan, Str(_T("RetentionConfirmNow"), _T("These rules delete now:"))) + _T("\n") +
			Str(_T("RetentionConfirmRunQuestion"), _T("Deleted clips and images can't be restored. Run the cleanup?"));
		if (MessageBox(message, _T("Ditto"), MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK)
		{
			SchedulePreview();
			return;
		}
		NotifyMainWindow(true);
	}

	UpdateButtons();
	// give the cleanup thread a moment before showing the new state
	SetDlgItemText(IDC_RR_SUMMARY, Str(_T("RetentionCalculating"), _T("Calculating...")));
	SetTimer(PREVIEW_TIMER, 2500, NULL);
}

void CRetentionRulesDlg::OnOK()
{
	if (m_dirty && !m_readOnly && !Save(false))
		return;

	CDialog::OnOK();
}

void CRetentionRulesDlg::OnCancel()
{
	if (m_dirty && !m_readOnly &&
		MessageBox(Str(_T("RetentionDiscard"), _T("Discard the changes to the retention rules?")), _T("Ditto"), MB_YESNO | MB_ICONQUESTION) != IDYES)
	{
		return;
	}

	CDialog::OnCancel();
}

void CRetentionRulesDlg::OnDestroy()
{
	KillTimer(PREVIEW_TIMER);
	StopPreview();

	// results that were posted but not handled yet
	MSG msg;
	while (::PeekMessage(&msg, m_hWnd, WM_PREVIEW_READY, WM_PREVIEW_READY, PM_REMOVE))
		delete (PreviewResult*)msg.lParam;

	CDialog::OnDestroy();
}

void CRetentionRulesDlg::OnSize(UINT nType, int cx, int cy)
{
	CDialog::OnSize(nType, cx, cy);
	m_Resize.MoveControls(CSize(cx, cy));
}

void CRetentionRulesDlg::OnGetMinMaxInfo(MINMAXINFO* info)
{
	if (m_minSize.cx > 0)
	{
		info->ptMinTrackSize.x = m_minSize.cx;
		info->ptMinTrackSize.y = m_minSize.cy;
	}
	CDialog::OnGetMinMaxInfo(info);
}

//////////////////////////////////////////////////////////////////////
// import, export, test

void CRetentionRulesDlg::OnImport()
{
	if (m_readOnly)
		return;

	CFileDialog dlg(TRUE, _T("xml"), NULL, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY, _T("XML (*.xml)|*.xml|*.*|*.*||"), this);
	if (dlg.DoModal() != IDOK)
		return;

	std::string xml;
	bool read = false;
	CFile file;
	if (file.Open(dlg.GetPathName(), CFile::modeRead | CFile::typeBinary | CFile::shareDenyNone))
	{
		const ULONGLONG length = file.GetLength();
		if (length > 0 && length < 4 * 1024 * 1024)
		{
			xml.resize((size_t)length);
			read = file.Read(&xml[0], (UINT)length) == (UINT)length;
		}
		file.Close();
	}

	RuleSet imported;
	std::string error = "can't read the file";
	if (!read || !ParseRules(xml, imported, error) || (int)imported.rules.size() > MAX_RULES)
	{
		MessageBox(Str(_T("RetentionImportError"), _T("The rules could not be imported:")) + _T("\n\n") + CString(error.c_str()), _T("Ditto"), MB_OK | MB_ICONWARNING);
		return;
	}

	m_rules = imported;
	RulesChanged(-1);
}

void CRetentionRulesDlg::OnExport()
{
	CFileDialog dlg(FALSE, _T("xml"), _T("DittoRetentionRules.xml"), OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY, _T("XML (*.xml)|*.xml|*.*|*.*||"), this);
	if (dlg.DoModal() != IDOK)
		return;

	const std::string xml = SerializeRules(m_rules);
	CFile file;
	if (!file.Open(dlg.GetPathName(), CFile::modeCreate | CFile::modeWrite | CFile::typeBinary))
	{
		MessageBox(Str(_T("RetentionExportError"), _T("The file could not be written.")), _T("Ditto"), MB_OK | MB_ICONWARNING);
		return;
	}
	file.Write(xml.data(), (UINT)xml.size());
	file.Close();
}

void CRetentionRulesDlg::OnTestClipboard()
{
	CClip clip;
	int loaded = FALSE;

	// The same app and types as a real copy. The app has to be known before loading, format
	// exclusions, copy scripts and regex filters depend on it
	CString app, appTitle;
	DWORD ownerProcess = 0;
	HWND owner = ::GetClipboardOwner();
	if (owner != NULL)
		::GetWindowThreadProcessId(owner, &ownerProcess);
	if (ownerProcess != 0)
	{
		app = GetProcessName(NULL, ownerProcess).MakeLower();
		appTitle = TopLevelWindowText(ownerProcess);
	}
	{
		CWaitCursor wait;
		std::shared_ptr<CClipTypes> types;
		if (CGetSetOptions::GetSupportAllTypes())
		{
			COleDataObjectEx oleData;
			types = oleData.GetAvailableTypes();
		}
		else
		{
			types.reset(theApp.LoadTypesFromDB());
		}

		if (types)
			loaded = clip.LoadFromClipboard(types.get(), false, app, appTitle);
	}

	if (loaded != TRUE)
	{
		MessageBox(Str(_T("RetentionTestNothing"), _T("There is nothing on the clipboard that Ditto would save (no supported format, or a copy script or filter rejects it).")), _T("Ditto"), MB_OK | MB_ICONINFORMATION);
		return;
	}

	clip.m_sourceApp = app;
	clip.m_originKnown = true;

	const ClipFacts facts = RetentionManager::FactsFromClip(clip);
	const TextLoader loader = RetentionManager::TextLoaderFromClip(clip);
	const int match = FirstCaptureMatch(m_rules, facts, loader);

	CString details;
	CString formats(facts.formats.c_str());
	formats.Replace(_T("\n"), _T(", "));
	details.Format(_T("%s: %s\n%s: %s\n%s: %s\n%s: %s\n%s: %s\n\n"),
		Str(_T("RetentionColApp"), _T("App")), clip.m_sourceApp.IsEmpty() ? Str(_T("RetentionTestUnknownApp"), _T("unknown")) : clip.m_sourceApp,
		Str(_T("RetentionColKind"), _T("Kind")), RetentionManager::DescribeKind(facts.kind),
		Str(_T("RetentionColSize"), _T("Size")), RetentionManager::FormatBytes(facts.size),
		Str(_T("RetentionColLength"), _T("Text length")), facts.hasText ? RetentionManager::FormatCount(facts.textLength) : CString(_T("-")),
		Str(_T("RetentionFormats"), _T("Formats")), formats);

	// one line per rule, so it is visible why the earlier rules did not apply
	for (int i = 0; i < (int)m_rules.rules.size(); i++)
	{
		const Rule& rule = m_rules.rules[i];
		CString state;
		if (!rule.enabled)
			state = Str(_T("RetentionTestDisabled"), _T("disabled"));
		else if (rule.cond.useAge && (rule.matchAll || rule.cond.Count() == 1))
			state = Str(_T("RetentionTestAge"), _T("has an age condition, checked later by the cleanup"));
		else
		{
			Match m = MatchRule(rule, facts, 0, loader, true);
			state = m == Match::Yes ? Str(_T("RetentionTestMatches"), _T("matches")) :
				m == Match::No ? Str(_T("RetentionTestNoMatch"), _T("does not match")) :
				Str(_T("RetentionTestError"), _T("could not be checked"));
		}

		CString line;
		line.Format(_T("%d. %s: %s\n"), i + 1, RetentionManager::RuleName(m_rules, i), state);
		details += line;
	}

	// copies into the active group and copies that a script pinned or grouped are stored whatever the rules say
	const bool exempt = RetentionManager::IsExemptFromRules(clip) || theApp.PeekActiveGroupId() > -1;

	CString result;
	if (exempt)
	{
		result = Str(_T("RetentionTestExempt"), _T("This would be stored. The rules don't apply to it, because it is pinned, goes into a group or is set to never be deleted automatically."));
	}
	else if (match >= 0 && m_rules.rules[match].action == Action::DontStore)
	{
		result.Format(_T("%s '%s'."), Str(_T("RetentionTestNotStored"), _T("This would NOT be stored. Rule:")), RetentionManager::RuleName(m_rules, match));
	}
	else
	{
		const int index = match >= 0 ? match : (int)m_rules.rules.size();
		const Rule& rule = match >= 0 ? m_rules.rules[match] : m_rules.defaultRule;
		result.Format(_T("%s '%s' (%s)."), Str(_T("RetentionTestStored"), _T("This would be stored. Rule:")), RetentionManager::RuleName(m_rules, index), RetentionManager::DescribeAction(rule));
	}

	MessageBox(result + _T("\n\n") + details, _T("Ditto"), MB_OK | MB_ICONINFORMATION);
}
