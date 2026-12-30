// Retention.h: connects the retention rule engine (RetentionCore) to the rest of Ditto:
// settings, the periodic cleanup, new copies and the texts shown in the UI.

#pragma once

#include "RetentionCore.h"

class CClip;

namespace RetentionManager
{
	// Returns false if rules are stored but can't be read. Nothing may be deleted in that case.
	// Without stored rules this returns the equivalent of the old max entries / expire options.
	bool GetRules(Retention::RuleSet& rules, CString* error = NULL);
	// Returns false if the rules could not be stored, the previous rules are still active then.
	bool SaveRules(const Retention::RuleSet& rules);

	// Adds the columns, the stats table and the triggers used by the rules to a database.
	bool EnsureSchema(const CString& dbPath);

	// Applies the rules to the database, used by RemoveOldEntries.
	void RunCleanup(const CString& dbPath);

	// Interval for the timer that runs the cleanup.
	UINT CleanupTimerMs();

	// Facts about a clip that only exists in memory.
	Retention::ClipFacts FactsFromClip(CClip& clip);
	Retention::TextLoader TextLoaderFromClip(CClip& clip);

	// False if a "Don't store" rule applies to this new copy.
	bool ShouldStore(CClip& clip);
	// Size in bytes after which reading a new copy can be abandoned, 0 if there is no such limit.
	__int64 EarlyDropSize();

	// True for a new copy the rules don't apply to: pinned, put into a group or marked as
	// never auto delete, for example by a copy script.
	bool IsExemptFromRules(CClip& clip);

	// True if the settings of an older version say "keep at most 0 clips". That limit is not
	// migrated, the user has to be told.
	bool IgnoresLegacyZeroLimit();

	// Stores when a clip was copied and, if known, where it came from. Also used when the copy
	// turned out to be a duplicate of a stored clip, the latest copy wins.
	void SaveCopyInfo(int clipId, const CClip& clip);

	// Texts for the UI, translated through the language file.
	CString Str(LPCTSTR key, LPCTSTR english);
	CString RuleName(const Retention::RuleSet& rules, int index);
	CString DescribeConditions(const Retention::Rule& rule);
	CString DescribeAction(const Retention::Rule& rule);
	CString DescribeSummary(const Retention::RuleSet& rules);
	CString DescribeVerdict(Retention::Verdict verdict);
	CString DescribeReason(const Retention::RuleSet& rules, const Retention::Decision& decision);
	CString DescribeKind(int kind);
	CString FormatBytes(__int64 bytes);
	CString FormatCount(__int64 value);
	CString FormatTime(__int64 time);
	CString TimeUnitName(Retention::TimeUnit unit);
	CString BasisName(Retention::AgeBasis basis);

	// What the rules will do with a stored clip. FindClipDecision has to look at all clips and is
	// meant to run on a worker thread, it returns false if there is no answer or cancel was set.
	bool FindClipDecision(const Retention::RuleSet& rules, const CString& dbPath, int clipId,
		const std::atomic<bool>* cancel, Retention::Decision& out);
	CString DescribeClipDecision(const Retention::RuleSet& rules, const Retention::Decision& decision);
}
