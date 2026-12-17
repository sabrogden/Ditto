// RetentionRulesDlg.h: the list of retention rules together with a preview of what the
// rules will do with the clips that are currently in the database.

#pragma once

#include "DialogResizer.h"
#include "Retention.h"

#include <atomic>
#include <thread>
#include <vector>

class CRetentionRulesDlg : public CDialog
{
public:
	CRetentionRulesDlg(CWnd* pParent = NULL);
	virtual ~CRetentionRulesDlg();

	enum { IDD = IDD_RETENTION_RULES };

protected:
	struct PreviewResult
	{
		int generation;
		Retention::RuleSet rules;
		std::vector<Retention::ClipFacts> clips;
		Retention::Plan plan;
		std::string error;
	};

	Retention::RuleSet m_rules;
	bool m_dirty;
	bool m_readOnly;
	bool m_populating;
	int m_dragRow;

	CDialogResizer m_Resize;
	CListCtrl m_ruleList;
	CListCtrl m_previewList;
	CSize m_minSize;

	std::thread m_worker;
	std::atomic<bool> m_cancel;
	int m_generation;
	std::unique_ptr<PreviewResult> m_preview;
	std::vector<int> m_rows;	// indexes into m_preview->plan.decisions
	int m_sortColumn;
	bool m_sortAscending;

	static void Compute(const CString& dbPath, PreviewResult& result, const std::atomic<bool>* cancel);

	virtual BOOL OnInitDialog();
	virtual void OnOK();
	virtual void OnCancel();

	void ApplyTexts();
	void InitColumns();
	void FillRuleList(int select);
	void UpdateRuleCounters();
	void UpdateButtons();
	int SelectedRow();
	int SelectedRule();		// index into m_rules.rules, or -1
	void RulesChanged(int select);
	void MoveRule(int from, int to);
	void EditRow(int row);

	void SchedulePreview();
	void StartPreview();
	void StopPreview();
	void RebuildPreviewRows();
	CString PreviewCell(const Retention::Decision& decision, int column);
	bool CountDeletions(int& count, __int64& bytes);
	bool Save(bool alwaysRunNow);
	void NotifyMainWindow(bool runNow);

	afx_msg void OnDestroy();
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnGetMinMaxInfo(MINMAXINFO* info);
	afx_msg void OnTimer(UINT_PTR id);
	afx_msg void OnMouseMove(UINT flags, CPoint point);
	afx_msg void OnLButtonUp(UINT flags, CPoint point);
	afx_msg void OnCaptureChanged(CWnd* pWnd);
	afx_msg LRESULT OnPreviewReady(WPARAM wParam, LPARAM lParam);
	afx_msg void OnAdd();
	afx_msg void OnEdit();
	afx_msg void OnDuplicate();
	afx_msg void OnDelete();
	afx_msg void OnUp();
	afx_msg void OnDown();
	afx_msg void OnImport();
	afx_msg void OnExport();
	afx_msg void OnTestClipboard();
	afx_msg void OnRunNow();
	afx_msg void OnApply();
	afx_msg void OnFilterChanged();
	afx_msg void OnSearchChanged();
	afx_msg void OnRuleItemChanging(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnRuleItemChanged(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnRuleDoubleClick(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnRuleBeginDrag(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnPreviewGetDispInfo(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnPreviewColumnClick(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnPreviewInfoTip(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnPreviewDoubleClick(NMHDR* pNMHDR, LRESULT* pResult);
	DECLARE_MESSAGE_MAP()
};
