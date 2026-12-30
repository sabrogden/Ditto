// RetentionRuleEditDlg.h: editor for a single retention rule (or the default rule).

#pragma once

#include "Retention.h"

class CRetentionRuleEditDlg : public CDialog
{
public:
	CRetentionRuleEditDlg(const Retention::Rule& rule, bool isDefault, CWnd* pParent = NULL);

	enum { IDD = IDD_RETENTION_RULE_EDIT };

	// valid after DoModal returned IDOK
	Retention::Rule m_rule;

protected:
	bool m_isDefault;

	virtual BOOL OnInitDialog();
	virtual void OnOK();

	void ApplyTexts();
	void LoadRule();
	bool ReadRule(Retention::Rule& rule);
	void UpdateEnabledState();

	void FillCombo(int id, const CStringArray& items, int selected);
	int ComboValue(int id);
	bool Checked(int id);
	void Check(int id, bool checked);
	void SetNumber(int id, Retention::Int64 value);
	bool ReadNumber(int id, Retention::Int64 minValue, Retention::Int64 maxValue, const CString& what, Retention::Int64& out);
	bool Fail(int id, const CString& message);

	afx_msg void OnControlChanged(UINT id);
	afx_msg void OnComboChanged(UINT id);
	DECLARE_MESSAGE_MAP()
};
