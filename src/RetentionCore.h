// RetentionCore.h: rule model and evaluation engine for clip retention rules.
//
// This file has no dependency on MFC or on the rest of Ditto (only the STL, TinyXml and sqlite),
// so the same code is used for capture time checks, the periodic cleanup and the preview in the
// options dialog.

#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

struct sqlite3;

namespace Retention
{
	typedef long long Int64;

	// largest values a rule may contain, for the rule editor and for stored or imported rules
	const Int64 MaxConditionValue = 1000000000;	// text length, lines, size
	const Int64 MaxAgeValue = 99999;
	const Int64 MaxLimitValue = 10000000;		// count, total MB

	enum Kind
	{
		KindText = 1,
		KindRichText = 2,
		KindImage = 4,
		KindFiles = 8,
		KindOther = 16
	};

	enum class Action
	{
		KeepForever = 0,
		KeepWithLimits = 1,
		Delete = 2,
		DontStore = 3
	};

	enum class Compare
	{
		Greater = 0,
		Less = 1,
		Between = 2
	};

	enum class TimeUnit
	{
		Minutes = 0,
		Hours = 1,
		Days = 2,
		Weeks = 3
	};

	enum class AgeBasis
	{
		Copied = 0,
		LastUsed = 1
	};

	enum class TextMode
	{
		Contains = 0,
		Wildcard = 1,
		Regex = 2
	};

	enum class SizeUnit
	{
		KB = 0,
		MB = 1
	};

	Int64 UnitSeconds(TimeUnit unit);
	Int64 UnitBytes(SizeUnit unit);

	struct Conditions
	{
		bool useKind = false;
		int kinds = 0;

		bool useHasImage = false;
		bool hasImage = true;

		bool useHasFiles = false;
		bool hasFiles = true;

		bool useFormat = false;
		bool formatExact = false;
		std::wstring format;

		bool useTextLength = false;
		Compare textLengthOp = Compare::Greater;
		Int64 textLengthA = 0;
		Int64 textLengthB = 0;

		bool useLines = false;
		Compare linesOp = Compare::Greater;
		Int64 linesA = 0;
		Int64 linesB = 0;

		bool useSize = false;
		Compare sizeOp = Compare::Greater;
		Int64 sizeA = 0;
		Int64 sizeB = 0;
		SizeUnit sizeUnit = SizeUnit::MB;

		bool useText = false;
		TextMode textMode = TextMode::Contains;
		bool caseSensitive = false;
		std::wstring text;

		bool useApp = false;
		std::wstring apps;

		bool useAge = false;
		bool olderThan = true;
		Int64 age = 1;
		TimeUnit ageUnit = TimeUnit::Days;
		AgeBasis ageBasis = AgeBasis::Copied;

		bool useNetwork = false;
		bool fromNetwork = true;

		int Count() const;
	};

	struct Limits
	{
		bool useCount = false;
		Int64 count = 500;

		bool useAge = false;
		Int64 age = 7;
		TimeUnit ageUnit = TimeUnit::Days;
		AgeBasis ageBasis = AgeBasis::LastUsed;

		bool useSize = false;
		Int64 sizeMB = 500;
		// what goes first when the total size is exceeded: the oldest clips or the largest ones
		bool largestFirst = false;
	};

	struct Rule
	{
		std::wstring name;
		bool enabled = true;
		bool matchAll = true;
		Conditions cond;
		Action action = Action::KeepWithLimits;
		bool removeExisting = false;
		// "Keep with limits" and "Delete" only take the image out of a clip that contains something else
		// too. Count and size limits then look at nothing but images
		bool imagesOnly = false;
		Limits limits;

		bool RemovesOnlyImages() const
		{
			return imagesOnly && (action == Action::KeepWithLimits || action == Action::Delete);
		}
	};

	struct RuleSet
	{
		std::vector<Rule> rules;
		Rule defaultRule;

		bool HasEnabledRules() const;
		// false if no rule can ever delete a stored clip, there is nothing for a cleanup to do then
		bool CanDeleteClips() const;
		// true if a cleanup should follow a new copy: a rule can delete stored clips for a reason
		// other than their age
		bool NeedsCleanupAfterCopy() const;
		// true if evaluating the set needs formats/sizes/text statistics of the clips
		bool NeedsStats() const;
		// shortest age (seconds) used by anything that can delete a clip, 0 if there is none
		Int64 ShortestAgeSeconds() const;
	};

	// The rule set that behaves like the old "max entries" / "expire after" options.
	RuleSet LegacyRules(bool checkMax, long maxEntries, bool checkExpire, long expireDays);

	std::string SerializeRules(const RuleSet& set);
	bool ParseRules(const std::string& utf8Xml, RuleSet& out, std::string& error);

	std::string ToUtf8(const std::wstring& s);
	std::wstring FromUtf8(const char* s);

	bool IsValidRegex(const std::wstring& pattern);
	// false if the text contains characters that can't be saved as part of a rule
	bool IsStorableText(const std::wstring& text);

	enum class Protection
	{
		None = 0,
		Group,
		Shortcut,
		Sticky,
		NeverAutoDelete,
		CopyBuffer
	};

	struct ClipFacts
	{
		int id = 0;
		double order = 0;
		Int64 created = 0;
		Int64 copied = 0;
		Int64 used = 0;
		Protection protection = Protection::None;

		// false if the formats of the clip could not be determined, such a clip is never deleted
		bool statsValid = false;
		int kind = KindOther;
		bool hasText = false;
		bool hasImage = false;
		bool hasFiles = false;
		bool onlyImage = false;	// nothing is left of the clip without its image
		Int64 textLength = 0;
		Int64 lines = 0;
		Int64 size = 0;
		Int64 imageSize = 0;	// the part of size that is used by image formats
		std::wstring formats;	// format names separated by \n

		std::wstring app;
		// false for clips that were stored before the origin was recorded, they match neither origin
		bool originKnown = true;
		bool fromNetwork = false;
		std::wstring description;
	};

	// The formats that count as the image of a clip, and that are removed by a rule for images only.
	bool IsImageFormat(const std::wstring& name);
	// Fills kind / hasText / hasImage / hasFiles / onlyImage / formats from a list of clipboard format names.
	void ClassifyFormats(const std::vector<std::wstring>& names, ClipFacts& facts);
	void MeasureText(const wchar_t* text, size_t maxChars, ClipFacts& facts);
	void MeasureAnsiText(const char* text, size_t maxChars, ClipFacts& facts);

	// Returns the plain text of a clip, false if it could not be read.
	typedef std::function<bool(const ClipFacts&, std::wstring&)> TextLoader;

	enum class Match
	{
		No,
		Yes,
		Error
	};

	Match MatchRule(const Rule& rule, const ClipFacts& clip, Int64 now, const TextLoader& loadText, bool capture);

	// Index of the first enabled rule matching a new copy, or -1.
	// An age condition is false for a new copy. If it can't be decided whether a "Don't store"
	// rule matches, that rule is returned: such a copy is not stored.
	int FirstCaptureMatch(const RuleSet& set, const ClipFacts& clip, const TextLoader& loadText);

	// Largest total size a new copy may have before the first rule is guaranteed to drop it, 0 if none.
	Int64 EarlyDropSize(const RuleSet& set);

	enum class Verdict
	{
		Keep,
		Delete,
		Protected,
		BlocksNewOnly,
		Unknown,
		RemoveImages	// the clip stays without its image
	};

	enum class Reason
	{
		KeepForever,
		WithinLimits,
		NoLimits,
		CountLimit,		// value = position, limit = max count
		AgeLimit,		// value = age in seconds, limit = max age in seconds
		SizeLimit,		// value = running total in bytes, limit = max bytes
		LargestFirst,	// value = total in bytes before this clip was removed, limit = max bytes
		DeleteRule,
		RemoveExisting,
		BlocksNewOnly,
		ProtectedGroup,
		ProtectedShortcut,
		ProtectedSticky,
		ProtectedNever,
		ProtectedCopyBuffer,
		NoImage,		// the rule only removes images and the clip has none
		NotEvaluated,	// value = index of the rule that could not be evaluated
		NoData
	};

	struct Decision
	{
		int clip = 0;			// index into the facts vector
		int rule = -1;			// index into RuleSet::rules, rules.size() = default rule, -1 = none
		Verdict verdict = Verdict::Keep;
		Reason reason = Reason::NoLimits;
		Int64 value = 0;
		Int64 limit = 0;
	};

	struct RuleStats
	{
		int matches = 0;
		int deletes = 0;
		int imageRemovals = 0;
		// clips that match the rule but were taken by an earlier rule
		int shadowed = 0;
		int firstShadowingRule = -1;
	};

	struct Plan
	{
		std::vector<Decision> decisions;	// same order as the facts
		std::vector<RuleStats> perRule;		// rules.size() + 1, last one is the default rule
		int protectedCount = 0;
		int deleteCount = 0;
		Int64 deleteBytes = 0;
		int imageRemovalCount = 0;	// clips that only lose their image, not part of deleteCount
		Int64 imageRemovalBytes = 0;
		Int64 totalBytes = 0;
		bool cancelled = false;
	};

	// facts must be ordered newest first (clipOrder DESC).
	Plan ComputePlan(const RuleSet& set, const std::vector<ClipFacts>& facts, Int64 now, const TextLoader& loadText,
		bool withShadowing, const std::atomic<bool>* cancel = nullptr);

	// Database access.
	bool EnsureSchema(sqlite3* db, std::string& error);
	bool RefreshStats(sqlite3* db, std::string& error, const std::atomic<bool>* cancel = nullptr);
	// Loads all clips that are not groups, newest first.
	bool LoadClips(sqlite3* db, bool withStats, std::vector<ClipFacts>& out, std::string& error);
	bool LoadClipText(sqlite3* db, int clipId, std::wstring& out);
	TextLoader MakeDbTextLoader(sqlite3* db);
	// Removes the ids of clips that are protected, don't exist or may still be in the middle of being saved.
	bool KeepOnlyDeletable(sqlite3* db, std::vector<int>& ids, std::string& error);

	// Marks that this process is writing the data of a clip. A clip is saved in several steps
	// (its row, then its formats), so while any of these exists DeleteClips deletes nothing:
	// a half written clip would be judged on the wrong facts, and data written after its row
	// was deleted would belong to no clip.
	class ClipWriteScope
	{
	public:
		ClipWriteScope();
		~ClipWriteScope();
		ClipWriteScope(const ClipWriteScope&) = delete;
		ClipWriteScope& operator=(const ClipWriteScope&) = delete;
	};

	bool ClipWritesInProgress();

	// A number that changes whenever another connection commits something to the database.
	bool DataVersion(sqlite3* db, Int64& out, std::string& error);

	enum class DeleteResult
	{
		Done,
		Changed,	// the plan is out of date, nothing was deleted
		Failed		// nothing was deleted
	};

	// Deletes the clips of a plan, and the images of the clips in imageIds. dataVersion must have been
	// read with DataVersion() on the same connection before the clips of the plan were loaded. The check
	// that nothing has changed since (a paste, a pin, a new copy that shifts a count limit, a clip still
	// being written, ...) and the deletion happen in one transaction. On return ids and imageIds hold the
	// clips that were deleted or changed.
	DeleteResult DeleteClips(sqlite3* db, Int64 dataVersion, std::vector<int>& ids, std::vector<int>& imageIds,
		const std::function<bool()>& rulesUnchanged, std::string& error);

	// Makes waiting for locks and long running statements on this connection stop as soon as cancel is set.
	void MakeCancellable(sqlite3* db, const std::atomic<bool>* cancel);
}
