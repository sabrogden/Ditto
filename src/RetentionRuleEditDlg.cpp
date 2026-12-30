// RetentionRuleEditDlg.cpp: see RetentionRuleEditDlg.h

#include "stdafx.h"
#include "CP_Main.h"
#include "RetentionRuleEditDlg.h"

using namespace Retention;
using RetentionManager::Str;

BEGIN_MESSAGE_MAP(CRetentionRuleEditDlg, CDialog)
	ON_CONTROL_RANGE(BN_CLICKED, IDC_RE_NAME_LABEL, IDC_RE_REMOVE_EXISTING, &CRetentionRuleEditDlg::OnControlChanged)
	ON_CONTROL_RANGE(CBN_SELCHANGE, IDC_RE_NAME_LABEL, IDC_RE_REMOVE_EXISTING, &CRetentionRuleEditDlg::OnComboChanged)
END_MESSAGE_MAP()

CRetentionRuleEditDlg::CRetentionRuleEditDlg(const Rule& rule, bool isDefault, CWnd* pParent)
	: CDialog(IDD, pParent), m_rule(rule), m_isDefault(isDefault)
{
}

bool CRetentionRuleEditDlg::Checked(int id)
{
	return IsDlgButtonChecked(id) == BST_CHECKED;
}

void CRetentionRuleEditDlg::Check(int id, bool checked)
{
	CheckDlgButton(id, checked ? BST_CHECKED : BST_UNCHECKED);
}

void CRetentionRuleEditDlg::FillCombo(int id, const CStringArray& items, int selected)
{
	CComboBox* combo = (CComboBox*)GetDlgItem(id);
	combo->ResetContent();
	for (INT_PTR i = 0; i < items.GetSize(); i++)
		combo->AddString(items[i]);
	combo->SetCurSel(selected);
}

int CRetentionRuleEditDlg::ComboValue(int id)
{
	int sel = ((CComboBox*)GetDlgItem(id))->GetCurSel();
	return sel < 0 ? 0 : sel;
}

void CRetentionRuleEditDlg::SetNumber(int id, Retention::Int64 value)
{
	CString s;
	s.Format(_T("%I64d"), value);
	SetDlgItemText(id, s);
}

bool CRetentionRuleEditDlg::Fail(int id, const CString& message)
{
	MessageBox(message, _T("Ditto"), MB_OK | MB_ICONINFORMATION);
	CWnd* control = GetDlgItem(id);
	if (control != NULL)
		GotoDlgCtrl(control);
	return false;
}

bool CRetentionRuleEditDlg::ReadNumber(int id, Retention::Int64 minValue, Retention::Int64 maxValue, const CString& what, Retention::Int64& out)
{
	CString text;
	GetDlgItemText(id, text);
	text.Trim();

	bool valid = !text.IsEmpty() && text.GetLength() < 16;
	for (int i = 0; valid && i < text.GetLength(); i++)
	{
		if (text[i] < _T('0') || text[i] > _T('9'))
			valid = false;
	}

	if (valid)
	{
		Retention::Int64 value = _ttoi64(text);
		if (value >= minValue && value <= maxValue)
		{
			out = value;
			return true;
		}
	}

	CString message;
	message.Format(_T("%s: %s %I64d - %I64d"), what, Str(_T("RetentionEnterNumber"), _T("please enter a whole number in the range")), minValue, maxValue);
	return Fail(id, message);
}

void CRetentionRuleEditDlg::ApplyTexts()
{
	SetWindowText(m_isDefault ? Str(_T("RetentionEditDefaultTitle"), _T("Edit Default Rule")) : Str(_T("RetentionEditTitle"), _T("Edit Rule")));

	struct { int id; LPCTSTR key; LPCTSTR text; } texts[] =
	{
		{ IDC_RE_NAME_LABEL, _T("RetentionName"), _T("Name") },
		{ IDC_RE_ENABLED, _T("RetentionEnabled"), _T("Enabled") },
		{ IDC_RE_COND_GROUP, _T("RetentionConditions"), _T("Conditions") },
		{ IDC_RE_MATCH_LABEL, _T("RetentionMatch"), _T("The rule applies if") },
		{ IDC_RE_MATCH_ALL, _T("RetentionMatchAll"), _T("all checked conditions match") },
		{ IDC_RE_MATCH_ANY, _T("RetentionMatchAny"), _T("any checked condition matches") },
		{ IDC_RE_USE_KIND, _T("RetentionFieldKind"), _T("Kind is") },
		{ IDC_RE_KIND_TEXT, _T("RetentionKindText"), _T("Text") },
		{ IDC_RE_KIND_RICH, _T("RetentionKindRichText"), _T("Rich text") },
		{ IDC_RE_KIND_IMAGE, _T("RetentionKindImage"), _T("Image") },
		{ IDC_RE_KIND_FILES, _T("RetentionKindFiles"), _T("Files") },
		{ IDC_RE_KIND_OTHER, _T("RetentionKindOther"), _T("Other") },
		{ IDC_RE_KIND_HINT, _T("RetentionKindHint"), _T("Text = plain text only. Rich text = text with RTF or HTML formatting. Image = a picture without any text. Files = copied files.") },
		{ IDC_RE_USE_IMAGE, _T("RetentionFieldImage"), _T("Contains an image") },
		{ IDC_RE_USE_FILES, _T("RetentionFieldFiles"), _T("Contains files") },
		{ IDC_RE_USE_FORMAT, _T("RetentionFieldFormat"), _T("Clipboard format") },
		{ IDC_RE_USE_LENGTH, _T("RetentionFieldLength"), _T("Text length") },
		{ IDC_RE_LENGTH_UNIT, _T("RetentionCharacters"), _T("characters") },
		{ IDC_RE_USE_LINES, _T("RetentionFieldLines"), _T("Number of lines") },
		{ IDC_RE_LINES_UNIT, _T("RetentionLinesUnit"), _T("lines") },
		{ IDC_RE_USE_SIZE, _T("RetentionFieldSize"), _T("Total size") },
		{ IDC_RE_USE_TEXT, _T("RetentionFieldText"), _T("Text") },
		{ IDC_RE_CASE, _T("RetentionMatchCase"), _T("Match case") },
		{ IDC_RE_USE_APP, _T("RetentionFieldApp"), _T("Copied from app") },
		{ IDC_RE_USE_AGE, _T("RetentionFieldAge"), _T("Age") },
		{ IDC_RE_USE_NETWORK, _T("RetentionFieldNetwork"), _T("Origin") },
		{ IDC_RE_ACTION_GROUP, _T("RetentionAction"), _T("Action") },
		{ IDC_RE_ACT_FOREVER, _T("RetentionActionForever"), _T("Keep forever") },
		{ IDC_RE_ACT_LIMITS, _T("RetentionActionLimits"), _T("Keep with limits (a clip is deleted as soon as it exceeds one of them)") },
		{ IDC_RE_USE_COUNT, _T("RetentionActionNewest"), _T("Keep newest") },
		{ IDC_RE_COUNT_UNIT, _T("RetentionClips"), _T("clips") },
		{ IDC_RE_USE_MAXAGE, _T("RetentionActionKeepFor"), _T("Keep for") },
		{ IDC_RE_USE_MAXSIZE, _T("RetentionActionMaxTotal"), _T("Max total") },
		{ IDC_RE_IMAGES_ONLY, _T("RetentionImagesOnly"), _T("Remove only the image and keep the rest of the clip (limits then count only images)") },
		{ IDC_RE_ACT_DELETE, _T("RetentionActionDelete"), _T("Delete at next cleanup") },
		{ IDC_RE_ACT_DONTSTORE, _T("RetentionActionDontStoreNew"), _T("Don't store new copies") },
		{ IDC_RE_REMOVE_EXISTING, _T("RetentionRemoveExisting"), _T("Also delete existing clips that match") },
		{ IDOK, _T("RetentionOK"), _T("OK") },
		{ IDCANCEL, _T("RetentionCancel"), _T("Cancel") },
	};

	for (auto& t : texts)
		SetDlgItemText(t.id, Str(t.key, t.text));
}

void CRetentionRuleEditDlg::LoadRule()
{
	const Conditions& c = m_rule.cond;

	CStringArray yesNo;
	yesNo.Add(Str(_T("RetentionYes"), _T("yes")));
	yesNo.Add(Str(_T("RetentionNo"), _T("no")));

	CStringArray compare;
	compare.Add(Str(_T("RetentionGreater"), _T("greater than")));
	compare.Add(Str(_T("RetentionLess"), _T("less than")));
	compare.Add(Str(_T("RetentionBetween"), _T("between")));

	CStringArray units;
	for (int u = 0; u <= (int)TimeUnit::Weeks; u++)
		units.Add(RetentionManager::TimeUnitName((TimeUnit)u));

	CStringArray basis;
	basis.Add(RetentionManager::BasisName(AgeBasis::Copied));
	basis.Add(RetentionManager::BasisName(AgeBasis::LastUsed));

	CStringArray formatModes;
	formatModes.Add(Str(_T("RetentionFormatContains"), _T("name contains")));
	formatModes.Add(Str(_T("RetentionFormatEquals"), _T("name is")));

	CStringArray textModes;
	textModes.Add(Str(_T("RetentionTextContains"), _T("contains")));
	textModes.Add(Str(_T("RetentionTextWildcard"), _T("wildcard (* ?)")));
	textModes.Add(Str(_T("RetentionTextRegex"), _T("regex")));

	CStringArray sizeUnits;
	sizeUnits.Add(_T("KB"));
	sizeUnits.Add(_T("MB"));

	CStringArray ageOps;
	ageOps.Add(Str(_T("RetentionCondOlder"), _T("older than")));
	ageOps.Add(Str(_T("RetentionCondNewer"), _T("newer than")));

	CStringArray origins;
	origins.Add(Str(_T("RetentionCondNetwork"), _T("received from network")));
	origins.Add(Str(_T("RetentionCondLocal"), _T("copied locally")));

	SetDlgItemText(IDC_RE_NAME, m_isDefault ? RetentionManager::Str(_T("RetentionDefaultRule"), _T("Default")) : CString(m_rule.name.c_str()));
	Check(IDC_RE_ENABLED, m_isDefault || m_rule.enabled);
	CheckRadioButton(IDC_RE_MATCH_ALL, IDC_RE_MATCH_ANY, m_rule.matchAll ? IDC_RE_MATCH_ALL : IDC_RE_MATCH_ANY);

	Check(IDC_RE_USE_KIND, c.useKind);
	Check(IDC_RE_KIND_TEXT, (c.kinds & KindText) != 0);
	Check(IDC_RE_KIND_RICH, (c.kinds & KindRichText) != 0);
	Check(IDC_RE_KIND_IMAGE, (c.kinds & KindImage) != 0);
	Check(IDC_RE_KIND_FILES, (c.kinds & KindFiles) != 0);
	Check(IDC_RE_KIND_OTHER, (c.kinds & KindOther) != 0);

	Check(IDC_RE_USE_IMAGE, c.useHasImage);
	FillCombo(IDC_RE_IMAGE_VALUE, yesNo, c.hasImage ? 0 : 1);
	Check(IDC_RE_USE_FILES, c.useHasFiles);
	FillCombo(IDC_RE_FILES_VALUE, yesNo, c.hasFiles ? 0 : 1);

	Check(IDC_RE_USE_FORMAT, c.useFormat);
	FillCombo(IDC_RE_FORMAT_MODE, formatModes, c.formatExact ? 1 : 0);
	SetDlgItemText(IDC_RE_FORMAT, c.format.c_str());

	Check(IDC_RE_USE_LENGTH, c.useTextLength);
	FillCombo(IDC_RE_LENGTH_OP, compare, (int)c.textLengthOp);
	SetNumber(IDC_RE_LENGTH_A, c.useTextLength ? c.textLengthA : 200);
	SetNumber(IDC_RE_LENGTH_B, c.useTextLength ? c.textLengthB : 1000);

	Check(IDC_RE_USE_LINES, c.useLines);
	FillCombo(IDC_RE_LINES_OP, compare, (int)c.linesOp);
	SetNumber(IDC_RE_LINES_A, c.useLines ? c.linesA : 10);
	SetNumber(IDC_RE_LINES_B, c.useLines ? c.linesB : 100);

	Check(IDC_RE_USE_SIZE, c.useSize);
	FillCombo(IDC_RE_SIZE_OP, compare, (int)c.sizeOp);
	SetNumber(IDC_RE_SIZE_A, c.useSize ? c.sizeA : 20);
	SetNumber(IDC_RE_SIZE_B, c.useSize ? c.sizeB : 100);
	FillCombo(IDC_RE_SIZE_UNIT, sizeUnits, (int)c.sizeUnit);

	Check(IDC_RE_USE_TEXT, c.useText);
	FillCombo(IDC_RE_TEXT_MODE, textModes, (int)c.textMode);
	SetDlgItemText(IDC_RE_TEXT, c.text.c_str());
	Check(IDC_RE_CASE, c.caseSensitive);

	Check(IDC_RE_USE_APP, c.useApp);
	SetDlgItemText(IDC_RE_APP, c.apps.c_str());
	SendDlgItemMessage(IDC_RE_APP, EM_SETCUEBANNER, TRUE, (LPARAM)L"keepass*.exe;excel.exe");

	Check(IDC_RE_USE_AGE, c.useAge);
	FillCombo(IDC_RE_AGE_OP, ageOps, c.olderThan ? 0 : 1);
	SetNumber(IDC_RE_AGE, c.age);
	FillCombo(IDC_RE_AGE_UNIT, units, (int)c.ageUnit);
	FillCombo(IDC_RE_AGE_BASIS, basis, (int)c.ageBasis);

	Check(IDC_RE_USE_NETWORK, c.useNetwork);
	FillCombo(IDC_RE_NETWORK_VALUE, origins, c.fromNetwork ? 0 : 1);

	int action = IDC_RE_ACT_LIMITS;
	switch (m_rule.action)
	{
	case Action::KeepForever: action = IDC_RE_ACT_FOREVER; break;
	case Action::Delete: action = IDC_RE_ACT_DELETE; break;
	case Action::DontStore: action = IDC_RE_ACT_DONTSTORE; break;
	default: break;
	}
	Check(IDC_RE_ACT_FOREVER, action == IDC_RE_ACT_FOREVER);
	Check(IDC_RE_ACT_LIMITS, action == IDC_RE_ACT_LIMITS);
	Check(IDC_RE_ACT_DELETE, action == IDC_RE_ACT_DELETE);
	Check(IDC_RE_ACT_DONTSTORE, action == IDC_RE_ACT_DONTSTORE);
	Check(IDC_RE_REMOVE_EXISTING, m_rule.removeExisting);
	Check(IDC_RE_IMAGES_ONLY, m_rule.imagesOnly);

	const Limits& l = m_rule.limits;
	Check(IDC_RE_USE_COUNT, l.useCount);
	SetNumber(IDC_RE_COUNT, l.count);
	Check(IDC_RE_USE_MAXAGE, l.useAge);
	SetNumber(IDC_RE_MAXAGE, l.age);
	FillCombo(IDC_RE_MAXAGE_UNIT, units, (int)l.ageUnit);
	FillCombo(IDC_RE_MAXAGE_BASIS, basis, (int)l.ageBasis);
	Check(IDC_RE_USE_MAXSIZE, l.useSize);
	SetNumber(IDC_RE_MAXSIZE, l.sizeMB);

	CStringArray sizeOrders;
	sizeOrders.Add(Str(_T("RetentionOldestFirst"), _T("oldest go first")));
	sizeOrders.Add(Str(_T("RetentionLargestFirst"), _T("largest go first")));
	FillCombo(IDC_RE_MAXSIZE_ORDER, sizeOrders, l.largestFirst ? 1 : 0);
}

void CRetentionRuleEditDlg::UpdateEnabledState()
{
	const bool cond = !m_isDefault;
	auto enable = [this](int id, bool on) { GetDlgItem(id)->EnableWindow(on); };

	enable(IDC_RE_NAME, cond);
	enable(IDC_RE_ENABLED, cond);
	enable(IDC_RE_MATCH_ALL, cond);
	enable(IDC_RE_MATCH_ANY, cond);

	const int useBoxes[] = { IDC_RE_USE_KIND, IDC_RE_USE_IMAGE, IDC_RE_USE_FILES, IDC_RE_USE_FORMAT, IDC_RE_USE_LENGTH,
		IDC_RE_USE_LINES, IDC_RE_USE_SIZE, IDC_RE_USE_TEXT, IDC_RE_USE_APP, IDC_RE_USE_AGE, IDC_RE_USE_NETWORK };
	for (int id : useBoxes)
		enable(id, cond);

	const bool kind = cond && Checked(IDC_RE_USE_KIND);
	enable(IDC_RE_KIND_TEXT, kind);
	enable(IDC_RE_KIND_RICH, kind);
	enable(IDC_RE_KIND_IMAGE, kind);
	enable(IDC_RE_KIND_FILES, kind);
	enable(IDC_RE_KIND_OTHER, kind);

	enable(IDC_RE_IMAGE_VALUE, cond && Checked(IDC_RE_USE_IMAGE));
	enable(IDC_RE_FILES_VALUE, cond && Checked(IDC_RE_USE_FILES));

	enable(IDC_RE_FORMAT_MODE, cond && Checked(IDC_RE_USE_FORMAT));
	enable(IDC_RE_FORMAT, cond && Checked(IDC_RE_USE_FORMAT));

	struct { int use, op, a, b; } ranges[] =
	{
		{ IDC_RE_USE_LENGTH, IDC_RE_LENGTH_OP, IDC_RE_LENGTH_A, IDC_RE_LENGTH_B },
		{ IDC_RE_USE_LINES, IDC_RE_LINES_OP, IDC_RE_LINES_A, IDC_RE_LINES_B },
		{ IDC_RE_USE_SIZE, IDC_RE_SIZE_OP, IDC_RE_SIZE_A, IDC_RE_SIZE_B },
	};
	for (auto& r : ranges)
	{
		const bool on = cond && Checked(r.use);
		enable(r.op, on);
		enable(r.a, on);
		const bool between = ComboValue(r.op) == (int)Compare::Between;
		enable(r.b, on && between);
		GetDlgItem(r.b)->ShowWindow(between ? SW_SHOW : SW_HIDE);
	}
	enable(IDC_RE_SIZE_UNIT, cond && Checked(IDC_RE_USE_SIZE));

	const bool text = cond && Checked(IDC_RE_USE_TEXT);
	enable(IDC_RE_TEXT_MODE, text);
	enable(IDC_RE_TEXT, text);
	enable(IDC_RE_CASE, text);

	enable(IDC_RE_APP, cond && Checked(IDC_RE_USE_APP));

	const bool age = cond && Checked(IDC_RE_USE_AGE);
	enable(IDC_RE_AGE_OP, age);
	enable(IDC_RE_AGE, age);
	enable(IDC_RE_AGE_UNIT, age);
	enable(IDC_RE_AGE_BASIS, age);

	enable(IDC_RE_NETWORK_VALUE, cond && Checked(IDC_RE_USE_NETWORK));

	enable(IDC_RE_ACT_DELETE, cond);
	enable(IDC_RE_ACT_DONTSTORE, cond);
	enable(IDC_RE_REMOVE_EXISTING, cond && Checked(IDC_RE_ACT_DONTSTORE));

	const bool limits = Checked(IDC_RE_ACT_LIMITS);
	enable(IDC_RE_USE_COUNT, limits);
	enable(IDC_RE_COUNT, limits && Checked(IDC_RE_USE_COUNT));
	enable(IDC_RE_USE_MAXAGE, limits);
	const bool maxAge = limits && Checked(IDC_RE_USE_MAXAGE);
	enable(IDC_RE_MAXAGE, maxAge);
	enable(IDC_RE_MAXAGE_UNIT, maxAge);
	enable(IDC_RE_MAXAGE_BASIS, maxAge);
	enable(IDC_RE_USE_MAXSIZE, limits);
	enable(IDC_RE_MAXSIZE, limits && Checked(IDC_RE_USE_MAXSIZE));
	enable(IDC_RE_MAXSIZE_ORDER, limits && Checked(IDC_RE_USE_MAXSIZE));
	enable(IDC_RE_IMAGES_ONLY, limits || Checked(IDC_RE_ACT_DELETE));
}

BOOL CRetentionRuleEditDlg::OnInitDialog()
{
	CDialog::OnInitDialog();

	ApplyTexts();
	LoadRule();
	UpdateEnabledState();
	CenterWindow();
	return TRUE;
}

void CRetentionRuleEditDlg::OnControlChanged(UINT)
{
	UpdateEnabledState();
}

void CRetentionRuleEditDlg::OnComboChanged(UINT)
{
	UpdateEnabledState();
}

bool CRetentionRuleEditDlg::ReadRule(Rule& rule)
{
	const Retention::Int64 huge = Retention::MaxConditionValue;
	rule = m_rule;
	rule.cond = Conditions();
	rule.limits = Limits();
	rule.removeExisting = false;
	rule.imagesOnly = false;

	Conditions& c = rule.cond;
	if (!m_isDefault)
	{
		CString name;
		GetDlgItemText(IDC_RE_NAME, name);
		name.Trim();
		rule.name = (LPCWSTR)name;
		rule.enabled = Checked(IDC_RE_ENABLED);
		rule.matchAll = Checked(IDC_RE_MATCH_ALL);

		if (Checked(IDC_RE_USE_KIND))
		{
			c.useKind = true;
			c.kinds = (Checked(IDC_RE_KIND_TEXT) ? KindText : 0) | (Checked(IDC_RE_KIND_RICH) ? KindRichText : 0) |
				(Checked(IDC_RE_KIND_IMAGE) ? KindImage : 0) | (Checked(IDC_RE_KIND_FILES) ? KindFiles : 0) |
				(Checked(IDC_RE_KIND_OTHER) ? KindOther : 0);
			if (c.kinds == 0)
				return Fail(IDC_RE_KIND_TEXT, Str(_T("RetentionSelectKind"), _T("Please select at least one kind.")));
		}
		if (Checked(IDC_RE_USE_IMAGE))
		{
			c.useHasImage = true;
			c.hasImage = ComboValue(IDC_RE_IMAGE_VALUE) == 0;
		}
		if (Checked(IDC_RE_USE_FILES))
		{
			c.useHasFiles = true;
			c.hasFiles = ComboValue(IDC_RE_FILES_VALUE) == 0;
		}
		if (Checked(IDC_RE_USE_FORMAT))
		{
			c.useFormat = true;
			c.formatExact = ComboValue(IDC_RE_FORMAT_MODE) == 1;
			CString format;
			GetDlgItemText(IDC_RE_FORMAT, format);
			format.Trim();
			if (format.IsEmpty())
				return Fail(IDC_RE_FORMAT, Str(_T("RetentionEnterFormat"), _T("Please enter a clipboard format name, for example HTML Format.")));
			c.format = (LPCWSTR)format;
		}
		if (Checked(IDC_RE_USE_LENGTH))
		{
			c.useTextLength = true;
			c.textLengthOp = (Compare)ComboValue(IDC_RE_LENGTH_OP);
			if (!ReadNumber(IDC_RE_LENGTH_A, 0, huge, Str(_T("RetentionFieldLength"), _T("Text length")), c.textLengthA))
				return false;
			if (c.textLengthOp == Compare::Between && !ReadNumber(IDC_RE_LENGTH_B, 0, huge, Str(_T("RetentionFieldLength"), _T("Text length")), c.textLengthB))
				return false;
		}
		if (Checked(IDC_RE_USE_LINES))
		{
			c.useLines = true;
			c.linesOp = (Compare)ComboValue(IDC_RE_LINES_OP);
			if (!ReadNumber(IDC_RE_LINES_A, 0, huge, Str(_T("RetentionFieldLines"), _T("Number of lines")), c.linesA))
				return false;
			if (c.linesOp == Compare::Between && !ReadNumber(IDC_RE_LINES_B, 0, huge, Str(_T("RetentionFieldLines"), _T("Number of lines")), c.linesB))
				return false;
		}
		if (Checked(IDC_RE_USE_SIZE))
		{
			c.useSize = true;
			c.sizeOp = (Compare)ComboValue(IDC_RE_SIZE_OP);
			c.sizeUnit = (SizeUnit)ComboValue(IDC_RE_SIZE_UNIT);
			if (!ReadNumber(IDC_RE_SIZE_A, 1, huge, Str(_T("RetentionFieldSize"), _T("Total size")), c.sizeA))
				return false;
			if (c.sizeOp == Compare::Between && !ReadNumber(IDC_RE_SIZE_B, 1, huge, Str(_T("RetentionFieldSize"), _T("Total size")), c.sizeB))
				return false;
		}
		if (Checked(IDC_RE_USE_TEXT))
		{
			c.useText = true;
			c.textMode = (TextMode)ComboValue(IDC_RE_TEXT_MODE);
			c.caseSensitive = Checked(IDC_RE_CASE);
			CString text;
			GetDlgItemText(IDC_RE_TEXT, text);
			if (text.IsEmpty())
				return Fail(IDC_RE_TEXT, Str(_T("RetentionEnterText"), _T("Please enter the text to look for.")));
			c.text = (LPCWSTR)text;
			if (c.textMode == TextMode::Regex && !IsValidRegex(c.text))
				return Fail(IDC_RE_TEXT, Str(_T("RetentionInvalidRegex"), _T("This is not a valid regular expression.")));
		}
		if (Checked(IDC_RE_USE_APP))
		{
			c.useApp = true;
			CString apps;
			GetDlgItemText(IDC_RE_APP, apps);
			apps.Trim();
			if (apps.IsEmpty())
				return Fail(IDC_RE_APP, Str(_T("RetentionEnterApp"), _T("Please enter one or more application names, separated by ;")));
			c.apps = (LPCWSTR)apps;
		}
		if (Checked(IDC_RE_USE_AGE))
		{
			c.useAge = true;
			c.olderThan = ComboValue(IDC_RE_AGE_OP) == 0;
			c.ageUnit = (TimeUnit)ComboValue(IDC_RE_AGE_UNIT);
			c.ageBasis = (AgeBasis)ComboValue(IDC_RE_AGE_BASIS);
			if (!ReadNumber(IDC_RE_AGE, 1, MaxAgeValue, Str(_T("RetentionFieldAge"), _T("Age")), c.age))
				return false;
		}
		if (Checked(IDC_RE_USE_NETWORK))
		{
			c.useNetwork = true;
			c.fromNetwork = ComboValue(IDC_RE_NETWORK_VALUE) == 0;
		}

		const struct { int control; const std::wstring& value; } texts[] = {
			{ IDC_RE_NAME, rule.name },
			{ IDC_RE_FORMAT, c.format },
			{ IDC_RE_TEXT, c.text },
			{ IDC_RE_APP, c.apps },
		};
		for (const auto& t : texts)
		{
			if (!IsStorableText(t.value))
				return Fail(t.control, Str(_T("RetentionInvalidCharacter"), _T("This contains a character that can't be saved in a rule, for example a control character.")));
		}

		if (c.Count() == 0)
			return Fail(IDC_RE_USE_KIND, Str(_T("RetentionNeedCondition"), _T("Please check at least one condition. Clips that no rule applies to are handled by the Default rule.")));
	}

	if (Checked(IDC_RE_ACT_FOREVER))
	{
		rule.action = Action::KeepForever;
	}
	else if (Checked(IDC_RE_ACT_DELETE))
	{
		rule.action = Action::Delete;
		rule.imagesOnly = Checked(IDC_RE_IMAGES_ONLY);
	}
	else if (Checked(IDC_RE_ACT_DONTSTORE))
	{
		rule.action = Action::DontStore;
		rule.removeExisting = Checked(IDC_RE_REMOVE_EXISTING);
		if (c.useAge && !rule.removeExisting && (rule.matchAll || c.Count() == 1))
			return Fail(IDC_RE_REMOVE_EXISTING, Str(_T("RetentionAgeDontStore"), _T("A new copy has no age, so a rule with an age condition can't block new copies. Remove the age condition or check \"Also delete existing clips that match\".")));
	}
	else
	{
		rule.action = Action::KeepWithLimits;
		rule.imagesOnly = Checked(IDC_RE_IMAGES_ONLY);
		Limits& l = rule.limits;
		l.useCount = Checked(IDC_RE_USE_COUNT);
		l.useAge = Checked(IDC_RE_USE_MAXAGE);
		l.useSize = Checked(IDC_RE_USE_MAXSIZE);
		if (!l.useCount && !l.useAge && !l.useSize)
			return Fail(IDC_RE_USE_COUNT, Str(_T("RetentionNeedLimit"), _T("Please check at least one limit, or choose \"Keep forever\".")));

		if (l.useCount && !ReadNumber(IDC_RE_COUNT, 1, MaxLimitValue, Str(_T("RetentionActionNewest"), _T("Keep newest")), l.count))
			return false;
		if (l.useAge)
		{
			l.ageUnit = (TimeUnit)ComboValue(IDC_RE_MAXAGE_UNIT);
			l.ageBasis = (AgeBasis)ComboValue(IDC_RE_MAXAGE_BASIS);
			if (!ReadNumber(IDC_RE_MAXAGE, 1, MaxAgeValue, Str(_T("RetentionActionKeepFor"), _T("Keep for")), l.age))
				return false;
		}
		if (l.useSize)
		{
			l.largestFirst = ComboValue(IDC_RE_MAXSIZE_ORDER) == 1;
			if (!ReadNumber(IDC_RE_MAXSIZE, 1, MaxLimitValue, Str(_T("RetentionActionMaxTotal"), _T("Max total")), l.sizeMB))
				return false;
		}
	}

	return true;
}

void CRetentionRuleEditDlg::OnOK()
{
	Rule rule;
	if (!ReadRule(rule))
		return;

	m_rule = rule;
	CDialog::OnOK();
}
