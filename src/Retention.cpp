// Retention.cpp: see Retention.h

#include "stdafx.h"
#include "CP_Main.h"
#include "Retention.h"
#include "Clip.h"
#include "Misc.h"
#include "Options.h"
#include "sqlite\sqlite3mc_amalgamation.h"

using namespace Retention;

namespace
{
	// a separate connection, the engine works on the plain sqlite api
	class CConnection
	{
	public:
		CConnection() : m_db(NULL) {}
		~CConnection() { sqlite3_close(m_db); }

		bool Open(const CString& path)
		{
			if (sqlite3_open16((LPCWSTR)path, &m_db) != SQLITE_OK)
				return false;
			sqlite3_busy_timeout(m_db, 60000);
			return true;
		}

		sqlite3* m_db;
	};

	CString FromStd(const std::wstring& s)
	{
		return CString(s.c_str(), (int)s.size());
	}

	// Copying the same thing twice in a row is recognized without looking at the database. That must not
	// lead to a clip that is gone or has lost its image
	void ForgetLastCopy(int id)
	{
		if (id == CClip::m_lastAddedID)
			CClip::m_LastAddedCRC = 0;
	}
}

namespace RetentionManager
{
	bool GetRules(RuleSet& rules, CString* error)
	{
		CString xml = CGetSetOptions::GetRetentionRulesXml();
		if (xml.IsEmpty())
		{
			rules = LegacyRules(CGetSetOptions::GetCheckForMaxEntries() != FALSE, CGetSetOptions::GetMaxEntries(),
				CGetSetOptions::GetCheckForExpiredEntries() != FALSE, CGetSetOptions::GetExpiredEntries());
			return true;
		}

		std::string parseError;
		if (ParseRules(ToUtf8((LPCWSTR)xml), rules, parseError))
			return true;

		CString msg = CString(parseError.c_str());
		Log(StrF(_T("Retention: the stored rules can't be read (%s), no clips will be deleted"), msg));
		if (error != NULL)
			*error = msg;
		return false;
	}

	bool SaveRules(const RuleSet& rules)
	{
		// never store something that would be rejected when it is read back
		const std::string xml = SerializeRules(rules);
		RuleSet check;
		std::string error;
		if (!ParseRules(xml, check, error))
		{
			Log(StrF(_T("Retention: not saving invalid rules: %s"), CString(error.c_str())));
			return false;
		}

		if (!CGetSetOptions::SetRetentionRulesXml(FromStd(FromUtf8(xml.c_str()))))
		{
			Log(_T("Retention: failed to save the rules"));
			return false;
		}

		// Keep the old options in sync in case an older version of Ditto is started again.
		// An older version doesn't know about rules, so with rules it must not delete anything.
		const Rule& d = rules.defaultRule;
		const bool limits = !rules.HasEnabledRules() && d.action == Action::KeepWithLimits && !d.RemovesOnlyImages();
		const Retention::Int64 day = 24 * 60 * 60;

		CGetSetOptions::SetCheckForMaxEntries(limits && d.limits.useCount);
		if (limits && d.limits.useCount)
			CGetSetOptions::SetMaxEntries((long)d.limits.count);

		CGetSetOptions::SetCheckForExpiredEntries(limits && d.limits.useAge);
		if (limits && d.limits.useAge)
			CGetSetOptions::SetExpiredEntries((long)((d.limits.age * UnitSeconds(d.limits.ageUnit) + day - 1) / day));

		return true;
	}

	bool EnsureSchema(const CString& dbPath)
	{
		CConnection c;
		if (!c.Open(dbPath))
			return false;

		std::string error;
		if (!Retention::EnsureSchema(c.m_db, error))
		{
			Log(StrF(_T("Retention: failed to update the database schema: %s"), CString(error.c_str())));
			return false;
		}
		return true;
	}

	void RunCleanup(const CString& dbPath)
	{
		const CString storedRules = CGetSetOptions::GetRetentionRulesXml();
		RuleSet rules;
		if (!GetRules(rules))
			return;

		if (!rules.CanDeleteClips())
			return;

		CConnection c;
		if (!c.Open(dbPath))
		{
			Log(_T("Retention: failed to open the database"));
			return;
		}

		std::string error;
		const bool needStats = rules.NeedsStats();
		if (!Retention::EnsureSchema(c.m_db, error))
		{
			Log(StrF(_T("Retention: failed to prepare the database, nothing deleted: %s"), CString(error.c_str())));
			return;
		}

		// if the database changes while the plan is made, the plan is made again
		const int attempts = 3;
		for (int attempt = 0; attempt < attempts; attempt++)
		{
			// a plan made while a clip is half written would be thrown away anyway
			for (int waited = 0; ClipWritesInProgress() && waited < 5000; waited += 20)
				Sleep(20);

			if (needStats && !RefreshStats(c.m_db, error))
			{
				Log(StrF(_T("Retention: failed to prepare the database, nothing deleted: %s"), CString(error.c_str())));
				return;
			}

			// has to be read before the clips are loaded
			Retention::Int64 version = 0;
			std::vector<ClipFacts> clips;
			if (!DataVersion(c.m_db, version, error) || !LoadClips(c.m_db, needStats, clips, error))
			{
				Log(StrF(_T("Retention: failed to read the clips, nothing deleted: %s"), CString(error.c_str())));
				return;
			}

			const Plan plan = ComputePlan(rules, clips, (Retention::Int64)CTime::GetCurrentTime().GetTime(), MakeDbTextLoader(c.m_db), false);

			// Images are removed right here and not by the idle cleanup that empties deleted clips later on.
			// That can be a lot of data, so the database is only locked for a limited amount at a time
			const Retention::Int64 maxImageBytes = 64 * 1024 * 1024;
			Retention::Int64 imageBytes = 0;
			bool moreImages = false;

			// oldest first, and not more than the configured amount in one run
			const long maxPerRun = CGetSetOptions::GetRetentionMaxDeletesPerRun();
			std::vector<int> ids, imageIds;
			for (auto it = plan.decisions.rbegin(); it != plan.decisions.rend(); ++it)
			{
				if (it->verdict == Verdict::RemoveImages)
				{
					const ClipFacts& clip = clips[it->clip];
					if (moreImages || (!imageIds.empty() && imageBytes + clip.imageSize > maxImageBytes))
					{
						moreImages = true;
						continue;
					}
					Log(StrF(_T("Retention: rule '%s' removes the image of id %d (%s)"), RuleName(rules, it->rule), clip.id, DescribeReason(rules, *it)));
					imageIds.push_back(clip.id);
					imageBytes += clip.imageSize;
					continue;
				}
				if (it->verdict != Verdict::Delete)
					continue;
				if (maxPerRun > 0 && (long)ids.size() >= maxPerRun)
					continue;

				const ClipFacts& clip = clips[it->clip];
				Log(StrF(_T("Retention: rule '%s' selected id %d (%s)"), RuleName(rules, it->rule), clip.id, DescribeReason(rules, *it)));
				ids.push_back(clip.id);
			}

			if (ids.empty() && imageIds.empty())
				return;
			if ((int)ids.size() < plan.deleteCount)
				Log(StrF(_T("Retention: %d clips to delete, deleting %d in this run, the rest follows in later runs"), plan.deleteCount, (int)ids.size()));

			const DeleteResult result = DeleteClips(c.m_db, version, ids, imageIds,
				[&storedRules]() { return CGetSetOptions::GetRetentionRulesXml() == storedRules; }, error);

			if (result == DeleteResult::Done)
			{
				Log(StrF(_T("Retention: deleted %d clips and the images of %d clips"), (int)ids.size(), (int)imageIds.size()));
				for (int id : ids)
				{
					theApp.OnDeleteID(id);
					ForgetLastCopy(id);
				}
				for (int id : imageIds)
				{
					theApp.RefreshClipInUI(id, UPDATE_CLIP_FORMATS);
					ForgetLastCopy(id);
				}

				// continue soon, but let new copies be saved in between. Only after some progress, so that
				// clips that can't be changed right now don't keep this going forever
				if (moreImages && !imageIds.empty())
					::PostMessage(theApp.m_MainhWnd, WM_RETENTION_CLIP_SAVED, 0, 0);
				return;
			}
			if (result == DeleteResult::Failed)
			{
				Log(StrF(_T("Retention: failed to delete, nothing deleted: %s"), CString(error.c_str())));
				return;
			}

			Log(_T("Retention: the clips or the rules changed while the cleanup was being prepared, nothing deleted"));
			if (CGetSetOptions::GetRetentionRulesXml() != storedRules)
				return;
		}
	}

	UINT CleanupTimerMs()
	{
		const Retention::Int64 minute = 60 * 1000;
		const Retention::Int64 longest = 15 * minute;

		RuleSet rules;
		if (!GetRules(rules))
			return (UINT)longest;

		const Retention::Int64 shortest = rules.ShortestAgeSeconds();
		if (shortest <= 0)
			return (UINT)longest;

		return (UINT)max(minute, min(longest, shortest * 1000 / 4));
	}

	ClipFacts FactsFromClip(CClip& clip)
	{
		ClipFacts facts;
		facts.statsValid = true;

		std::vector<std::wstring> names;
		for (INT_PTR i = 0; i < clip.m_Formats.GetSize(); i++)
		{
			CClipFormat& format = clip.m_Formats.ElementAt(i);
			names.push_back((LPCWSTR)GetFormatName(format.m_cfType));
			if (format.m_hgData)
			{
				const Retention::Int64 bytes = (Retention::Int64)GlobalSize(format.m_hgData);
				facts.size += bytes;
				if (IsImageFormat(names.back()))
					facts.imageSize += bytes;
			}
		}
		ClassifyFormats(names, facts);

		CClipFormat* text = clip.m_Formats.FindFormat(CF_UNICODETEXT);
		const bool unicode = text != NULL;
		if (text == NULL)
			text = clip.m_Formats.FindFormat(CF_TEXT);
		if (text != NULL && text->m_hgData)
		{
			const void* data = GlobalLock(text->m_hgData);
			const size_t bytes = GlobalSize(text->m_hgData);
			if (unicode)
				MeasureText((const wchar_t*)data, bytes / sizeof(wchar_t), facts);
			else
				MeasureAnsiText((const char*)data, bytes, facts);
			GlobalUnlock(text->m_hgData);
		}

		facts.app = (LPCWSTR)clip.m_sourceApp;
		facts.fromNetwork = clip.m_fromNetwork;
		facts.description = (LPCWSTR)clip.m_Desc;
		return facts;
	}

	TextLoader TextLoaderFromClip(CClip& clip)
	{
		CClip* p = &clip;
		return [p](const ClipFacts&, std::wstring& out)
		{
			out.clear();
			CClipFormat* format = p->m_Formats.FindFormat(CF_UNICODETEXT);
			const bool unicode = format != NULL;
			if (format == NULL)
				format = p->m_Formats.FindFormat(CF_TEXT);
			if (format == NULL || !format->m_hgData)
				return false;

			const void* data = GlobalLock(format->m_hgData);
			if (data == NULL)
				return false;

			const size_t bytes = GlobalSize(format->m_hgData);
			if (unicode)
			{
				out.assign((const wchar_t*)data, wcsnlen((const wchar_t*)data, bytes / sizeof(wchar_t)));
			}
			else
			{
				CString converted(CStringA((const char*)data, (int)strnlen((const char*)data, bytes)));
				out = (LPCWSTR)converted;
			}
			GlobalUnlock(format->m_hgData);
			return true;
		};
	}

	bool IsExemptFromRules(CClip& clip)
	{
		return clip.m_parentId > 0 || clip.m_dontAutoDelete || clip.m_shortCut != 0 || clip.IsSavedSticky();
	}

	bool IgnoresLegacyZeroLimit()
	{
		return CGetSetOptions::GetRetentionRulesXml().IsEmpty() &&
			CGetSetOptions::GetCheckForMaxEntries() && CGetSetOptions::GetMaxEntries() == 0;
	}

	bool ShouldStore(CClip& clip)
	{
		if (IsExemptFromRules(clip))
			return true;

		RuleSet rules;
		if (!GetRules(rules) || !rules.HasEnabledRules())
			return true;

		const ClipFacts facts = FactsFromClip(clip);
		const int match = FirstCaptureMatch(rules, facts, TextLoaderFromClip(clip));
		if (match >= 0 && rules.rules[match].action == Action::DontStore)
		{
			Log(StrF(_T("Retention: not storing this copy, rule '%s', size: %I64d, app: %s"), RuleName(rules, match), facts.size, clip.m_sourceApp));
			return false;
		}
		return true;
	}

	__int64 EarlyDropSize()
	{
		// copy scripts may shrink or pin a copy, they have to see it first
		for (auto& script : CGetSetOptions::m_copyScripts.m_list)
		{
			if (script.m_active)
				return 0;
		}

		RuleSet rules;
		if (!GetRules(rules))
			return 0;
		return Retention::EarlyDropSize(rules);
	}

	void SaveCopyInfo(int clipId, const CClip& clip)
	{
		// separate from saving the clip itself so a problem here can never prevent saving a copy
		try
		{
			const int now = (int)CTime::GetCurrentTime().GetTime();
			if (clip.m_originKnown)
			{
				CppSQLite3Statement stmt = theApp.m_db.compileStatement(_T("UPDATE Main SET lastCopyDate = ?, sourceApp = ?, fromNetwork = ? WHERE lID = ?"));
				stmt.bind(1, now);
				stmt.bind(2, clip.m_sourceApp);
				stmt.bind(3, clip.m_fromNetwork ? 1 : 0);
				stmt.bind(4, clipId);
				stmt.execDML();
			}
			else
			{
				theApp.m_db.execDMLEx(_T("UPDATE Main SET lastCopyDate = %d WHERE lID = %d"), now, clipId);
			}
		}
		catch (CppSQLite3Exception& e)
		{
			Log(StrF(_T("Retention: failed to save the copy info of clip %d: %s"), clipId, e.errorMessage()));
		}
	}

	//////////////////////////////////////////////////////////////////////
	// UI texts

	CString Str(LPCTSTR key, LPCTSTR english)
	{
		return theApp.m_Language.GetString(key, english);
	}

	CString FormatCount(__int64 value)
	{
		CString digits;
		digits.Format(_T("%I64d"), value);

		TCHAR separator[8] = _T(",");
		GetLocaleInfo(LOCALE_USER_DEFAULT, LOCALE_STHOUSAND, separator, _countof(separator));

		CString out;
		const int len = digits.GetLength();
		for (int i = 0; i < len; i++)
		{
			if (i > 0 && (len - i) % 3 == 0 && digits[i - 1] != _T('-'))
				out += separator;
			out += digits[i];
		}
		return out;
	}

	CString FormatBytes(__int64 bytes)
	{
		CString s;
		if (bytes >= 1024LL * 1024 * 1024)
			s.Format(_T("%.1f GB"), bytes / (1024.0 * 1024 * 1024));
		else if (bytes >= 1024 * 1024)
			s.Format(_T("%.1f MB"), bytes / (1024.0 * 1024));
		else if (bytes >= 1024)
			s.Format(_T("%.1f KB"), bytes / 1024.0);
		else
			s.Format(_T("%I64d B"), bytes);
		return s;
	}

	CString FormatTime(__int64 time)
	{
		if (time <= 0)
			return _T("");
		return CTime((__time64_t)time).Format(_T("%Y-%m-%d %H:%M"));
	}

	CString TimeUnitName(TimeUnit unit)
	{
		switch (unit)
		{
		case TimeUnit::Minutes: return Str(_T("RetentionMinutes"), _T("minutes"));
		case TimeUnit::Hours: return Str(_T("RetentionHours"), _T("hours"));
		case TimeUnit::Weeks: return Str(_T("RetentionWeeks"), _T("weeks"));
		default: return Str(_T("RetentionDays"), _T("days"));
		}
	}

	CString BasisName(AgeBasis basis)
	{
		return basis == AgeBasis::Copied ?
			Str(_T("RetentionSinceCopied"), _T("since copied")) :
			Str(_T("RetentionSinceUsed"), _T("since last used"));
	}

	CString DescribeKind(int kind)
	{
		switch (kind)
		{
		case KindText: return Str(_T("RetentionKindText"), _T("Text"));
		case KindRichText: return Str(_T("RetentionKindRichText"), _T("Rich text"));
		case KindImage: return Str(_T("RetentionKindImage"), _T("Image"));
		case KindFiles: return Str(_T("RetentionKindFiles"), _T("Files"));
		default: return Str(_T("RetentionKindOther"), _T("Other"));
		}
	}

	namespace
	{
		CString DescribeRange(Compare op, Retention::Int64 a, Retention::Int64 b)
		{
			CString s;
			if (op == Compare::Greater)
				s.Format(_T("> %s"), FormatCount(a));
			else if (op == Compare::Less)
				s.Format(_T("< %s"), FormatCount(a));
			else
				s.Format(_T("%s - %s"), FormatCount(min(a, b)), FormatCount(max(a, b)));
			return s;
		}
	}

	CString DescribeConditions(const Rule& rule)
	{
		const Conditions& c = rule.cond;
		CStringArray parts;

		if (c.useKind)
		{
			CString kinds;
			for (int kind = KindText; kind <= KindOther; kind <<= 1)
			{
				if (c.kinds & kind)
				{
					if (!kinds.IsEmpty())
						kinds += _T(", ");
					kinds += DescribeKind(kind);
				}
			}
			parts.Add(Str(_T("RetentionCondKind"), _T("Kind is")) + _T(" ") + kinds);
		}
		if (c.useHasImage)
			parts.Add(c.hasImage ? Str(_T("RetentionCondHasImage"), _T("contains an image")) : Str(_T("RetentionCondNoImage"), _T("contains no image")));
		if (c.useHasFiles)
			parts.Add(c.hasFiles ? Str(_T("RetentionCondHasFiles"), _T("contains files")) : Str(_T("RetentionCondNoFiles"), _T("contains no files")));
		if (c.useFormat)
			parts.Add(Str(_T("RetentionCondFormat"), _T("format")) + (c.formatExact ? _T(" = ") : _T(" ~ ")) + FromStd(c.format));
		if (c.useTextLength)
			parts.Add(Str(_T("RetentionCondTextLength"), _T("text length")) + _T(" ") + DescribeRange(c.textLengthOp, c.textLengthA, c.textLengthB));
		if (c.useLines)
			parts.Add(Str(_T("RetentionCondLines"), _T("lines")) + _T(" ") + DescribeRange(c.linesOp, c.linesA, c.linesB));
		if (c.useSize)
			parts.Add(Str(_T("RetentionCondSize"), _T("size")) + _T(" ") + DescribeRange(c.sizeOp, c.sizeA, c.sizeB) + (c.sizeUnit == SizeUnit::KB ? _T(" KB") : _T(" MB")));
		if (c.useText)
		{
			CString mode = c.textMode == TextMode::Regex ? Str(_T("RetentionCondRegex"), _T("text matches regex")) :
				c.textMode == TextMode::Wildcard ? Str(_T("RetentionCondWildcard"), _T("text matches")) :
				Str(_T("RetentionCondContains"), _T("text contains"));
			parts.Add(mode + _T(" \"") + FromStd(c.text) + _T("\""));
		}
		if (c.useApp)
			parts.Add(Str(_T("RetentionCondApp"), _T("copied from")) + _T(" ") + FromStd(c.apps));
		if (c.useAge)
		{
			CString s;
			s.Format(_T("%s %s %s %s"), c.olderThan ? Str(_T("RetentionCondOlder"), _T("older than")) : Str(_T("RetentionCondNewer"), _T("newer than")),
				FormatCount(c.age), TimeUnitName(c.ageUnit), BasisName(c.ageBasis));
			parts.Add(s);
		}
		if (c.useNetwork)
			parts.Add(c.fromNetwork ? Str(_T("RetentionCondNetwork"), _T("received from network")) : Str(_T("RetentionCondLocal"), _T("copied locally")));

		const CString joiner = rule.matchAll ? Str(_T("RetentionAnd"), _T(" and ")) : Str(_T("RetentionOr"), _T(" or "));
		CString out;
		for (INT_PTR i = 0; i < parts.GetSize(); i++)
		{
			if (i > 0)
				out += joiner;
			out += parts[i];
		}
		return out;
	}

	CString DescribeAction(const Rule& rule)
	{
		switch (rule.action)
		{
		case Action::KeepForever:
			return Str(_T("RetentionActionForever"), _T("Keep forever"));
		case Action::Delete:
			return rule.imagesOnly ?
				Str(_T("RetentionActionDeleteImages"), _T("Remove only the image at next cleanup")) :
				Str(_T("RetentionActionDelete"), _T("Delete at next cleanup"));
		case Action::DontStore:
			return rule.removeExisting ?
				Str(_T("RetentionActionDontStoreRemove"), _T("Don't store, remove existing")) :
				Str(_T("RetentionActionDontStore"), _T("Don't store"));
		default:
			break;
		}

		const Limits& l = rule.limits;
		CString out;
		auto add = [&out](const CString& part)
		{
			if (!out.IsEmpty())
				out += _T(", ");
			out += part;
		};

		if (l.useCount)
			add(Str(_T("RetentionActionNewest"), _T("Keep newest")) + _T(" ") + FormatCount(l.count));
		if (l.useAge)
			add(Str(_T("RetentionActionKeepFor"), _T("Keep for")) + _T(" ") + FormatCount(l.age) + _T(" ") + TimeUnitName(l.ageUnit) + _T(" ") + BasisName(l.ageBasis));
		if (l.useSize)
		{
			CString size = Str(_T("RetentionActionMaxTotal"), _T("Max total")) + _T(" ") + FormatCount(l.sizeMB) + _T(" MB");
			if (l.largestFirst)
				size += _T(" (") + Str(_T("RetentionLargestFirst"), _T("largest go first")) + _T(")");
			add(size);
		}
		if (rule.imagesOnly)
			add(Str(_T("RetentionActionImagesOnly"), _T("then remove only the image")));
		return out;
	}

	CString RuleName(const RuleSet& rules, int index)
	{
		if (index < 0)
			return _T("");
		if (index >= (int)rules.rules.size())
			return Str(_T("RetentionDefaultRule"), _T("Default"));

		CString name = FromStd(rules.rules[index].name);
		if (name.IsEmpty())
			name.Format(_T("%s %d"), Str(_T("RetentionRule"), _T("Rule")), index + 1);
		return name;
	}

	CString DescribeSummary(const RuleSet& rules)
	{
		int enabled = 0;
		for (const Rule& r : rules.rules)
		{
			if (r.enabled)
				enabled++;
		}

		CString s;
		if (rules.rules.empty())
			s.Format(_T("%s: %s"), Str(_T("RetentionNoRules"), _T("No rules")), DescribeAction(rules.defaultRule));
		else
			s.Format(_T("%d %s + %s: %s"), enabled, enabled == 1 ? Str(_T("RetentionOneRule"), _T("rule")) : Str(_T("RetentionManyRules"), _T("rules")),
				Str(_T("RetentionDefaultRule"), _T("Default")), DescribeAction(rules.defaultRule));
		return s;
	}

	CString DescribeVerdict(Verdict verdict)
	{
		switch (verdict)
		{
		case Verdict::Delete: return Str(_T("RetentionVerdictDelete"), _T("Delete"));
		case Verdict::Protected: return Str(_T("RetentionVerdictProtected"), _T("Protected"));
		case Verdict::BlocksNewOnly: return Str(_T("RetentionVerdictBlocks"), _T("Keep"));
		case Verdict::Unknown: return Str(_T("RetentionVerdictUnknown"), _T("Keep (unknown)"));
		case Verdict::RemoveImages: return Str(_T("RetentionVerdictRemoveImages"), _T("Remove image"));
		default: return Str(_T("RetentionVerdictKeep"), _T("Keep"));
		}
	}

	CString DescribeReason(const RuleSet& rules, const Decision& d)
	{
		const Retention::Int64 day = 24 * 60 * 60;
		auto duration = [day](Retention::Int64 seconds)
		{
			CString s;
			if (seconds >= 2 * day)
				s.Format(_T("%I64d %s"), seconds / day, TimeUnitName(TimeUnit::Days));
			else if (seconds >= 2 * 3600)
				s.Format(_T("%I64d %s"), seconds / 3600, TimeUnitName(TimeUnit::Hours));
			else
				s.Format(_T("%I64d %s"), seconds / 60, TimeUnitName(TimeUnit::Minutes));
			return s;
		};

		CString s;
		switch (d.reason)
		{
		case Reason::KeepForever:
			return Str(_T("RetentionReasonForever"), _T("keep forever"));
		case Reason::WithinLimits:
			return Str(_T("RetentionReasonWithin"), _T("within the limits"));
		case Reason::NoLimits:
			return Str(_T("RetentionReasonNoLimits"), _T("no limits"));
		case Reason::CountLimit:
			s.Format(_T("%s: %s > %s"), Str(_T("RetentionReasonCount"), _T("count, position")), FormatCount(d.value), FormatCount(d.limit));
			return s;
		case Reason::AgeLimit:
			s.Format(_T("%s: %s > %s"), Str(_T("RetentionReasonAge"), _T("age")), duration(d.value), duration(d.limit));
			return s;
		case Reason::SizeLimit:
			s.Format(_T("%s: %s > %s"), Str(_T("RetentionReasonSize"), _T("total size")), FormatBytes(d.value), FormatBytes(d.limit));
			return s;
		case Reason::LargestFirst:
			s.Format(_T("%s: %s > %s"), Str(_T("RetentionReasonLargest"), _T("largest first, total size")), FormatBytes(d.value), FormatBytes(d.limit));
			return s;
		case Reason::DeleteRule:
			return Str(_T("RetentionReasonDeleteRule"), _T("delete rule"));
		case Reason::RemoveExisting:
			return Str(_T("RetentionReasonRemoveExisting"), _T("don't store rule, existing clips are removed"));
		case Reason::BlocksNewOnly:
			return Str(_T("RetentionReasonBlocksNew"), _T("rule only blocks new copies"));
		case Reason::ProtectedGroup:
			return Str(_T("RetentionReasonGroup"), _T("in a group"));
		case Reason::ProtectedShortcut:
			return Str(_T("RetentionReasonShortcut"), _T("has a shortcut"));
		case Reason::ProtectedSticky:
			return Str(_T("RetentionReasonSticky"), _T("sticky"));
		case Reason::ProtectedNever:
			return Str(_T("RetentionReasonNever"), _T("never auto delete"));
		case Reason::ProtectedCopyBuffer:
			return Str(_T("RetentionReasonCopyBuffer"), _T("in a copy buffer"));
		case Reason::NoImage:
			return Str(_T("RetentionReasonNoImage"), _T("rule only removes images, the clip has none"));
		case Reason::NotEvaluated:
			return Str(_T("RetentionReasonNotEvaluated"), _T("could not be checked against")) + _T(" '") + RuleName(rules, (int)d.value) + _T("'");
		default:
			return Str(_T("RetentionReasonNoData"), _T("clip data could not be read"));
		}
	}

	bool FindClipDecision(const RuleSet& rules, const CString& dbPath, int clipId,
		const std::atomic<bool>* cancel, Decision& out)
	{
		CConnection c;
		if (!c.Open(dbPath))
			return false;
		MakeCancellable(c.m_db, cancel);

		std::string error;
		std::vector<ClipFacts> clips;
		const bool needStats = rules.NeedsStats();
		if (!Retention::EnsureSchema(c.m_db, error) ||
			(needStats && !RefreshStats(c.m_db, error, cancel)) ||
			!LoadClips(c.m_db, needStats, clips, error))
		{
			return false;
		}

		const Plan plan = ComputePlan(rules, clips, (Retention::Int64)CTime::GetCurrentTime().GetTime(), MakeDbTextLoader(c.m_db), false, cancel);
		if (plan.cancelled)
			return false;

		for (const Decision& d : plan.decisions)
		{
			if (clips[d.clip].id == clipId)
			{
				out = d;
				return true;
			}
		}
		return false;
	}

	CString DescribeClipDecision(const RuleSet& rules, const Decision& d)
	{
		CString prefix = Str(_T("RetentionLabel"), _T("Retention")) + _T(": ");
		if (d.verdict == Verdict::Protected || d.verdict == Verdict::Unknown)
			return prefix + DescribeVerdict(d.verdict) + _T(" (") + DescribeReason(rules, d) + _T(")");

		const Rule& rule = d.rule < (int)rules.rules.size() ? rules.rules[d.rule] : rules.defaultRule;
		CString line = prefix + _T("'") + RuleName(rules, d.rule) + _T("' - ");
		if (d.verdict == Verdict::Delete)
			return line + Str(_T("RetentionDeletedNextRun"), _T("will be deleted at the next cleanup")) + _T(" (") + DescribeReason(rules, d) + _T(")");
		if (d.verdict == Verdict::RemoveImages)
			return line + Str(_T("RetentionImageRemovedNextRun"), _T("its image will be removed at the next cleanup")) + _T(" (") + DescribeReason(rules, d) + _T(")");
		return line + DescribeAction(rule);
	}
}
