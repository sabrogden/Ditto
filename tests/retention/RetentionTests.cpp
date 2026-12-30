#include "RetentionCore.h"
#include "sqlite/sqlite3mc_amalgamation.h"
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
using namespace Retention;

static int failures = 0, checks = 0;
static std::vector<int> noImages;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

const Int64 NOW = 1800000000;
const Int64 DAY = 86400;

static ClipFacts Clip(int id, std::vector<std::wstring> formats, Int64 ageSec, Int64 size = 1000, Int64 textLen = 10)
{
	ClipFacts f;
	f.id = id; f.order = 100000 - id; f.created = f.copied = f.used = NOW - ageSec;
	f.statsValid = true;
	ClassifyFormats(formats, f);
	f.size = size;
	if (f.hasImage) f.imageSize = f.onlyImage ? size : size - 100;
	if (f.hasText) { f.textLength = textLen; f.lines = 1; }
	return f;
}
static TextLoader Text(const std::wstring& t)
{
	return [t](const ClipFacts&, std::wstring& out) { out = t; return true; };
}
static RuleSet Example()
{
	RuleSet s;
	Rule img; img.name = L"Images"; img.cond.useKind = true; img.cond.kinds = KindImage;
	img.limits.useCount = true; img.limits.count = 15;
	Rule txt; txt.name = L"Long texts"; txt.cond.useKind = true; txt.cond.kinds = KindText;
	txt.cond.useTextLength = true; txt.cond.textLengthA = 200;
	txt.limits.useAge = true; txt.limits.age = 2; txt.limits.ageUnit = TimeUnit::Days; txt.limits.ageBasis = AgeBasis::Copied;
	s.rules = { img, txt };
	s.defaultRule.limits.useCount = true; s.defaultRule.limits.count = 5000;
	return s;
}

static void TestClassify()
{
	auto kind = [](std::vector<std::wstring> n) { ClipFacts f; ClassifyFormats(n, f); return f.kind; };
	CHECK(kind({ L"CF_UNICODETEXT" }) == KindText);
	CHECK(kind({ L"CF_TEXT", L"Rich Text Format" }) == KindRichText);
	CHECK(kind({ L"CF_UNICODETEXT", L"HTML Format" }) == KindRichText);
	CHECK(kind({ L"PNG" }) == KindImage);
	CHECK(kind({ L"CF_DIB" }) == KindImage);
	CHECK(kind({ L"CF_DIB", L"HTML Format" }) == KindImage);
	CHECK(kind({ L"CF_UNICODETEXT", L"Rich Text Format", L"HTML Format", L"CF_DIB" }) == KindRichText);
	CHECK(kind({ L"CF_HDROP", L"CF_UNICODETEXT" }) == KindFiles);
	CHECK(kind({ L"Some Custom" }) == KindOther);
	CHECK(kind({ L"HTML Format" }) == KindRichText);
}

static void TestMeasure()
{
	ClipFacts f;
	MeasureText(L"ab\ncd", 100, f); CHECK(f.textLength == 5); CHECK(f.lines == 2);
	MeasureText(L"", 100, f); CHECK(f.textLength == 0); CHECK(f.lines == 0);
	MeasureText(L"\xD83D\xDE00", 100, f); CHECK(f.textLength == 1);
	MeasureAnsiText("abc", 2, f); CHECK(f.textLength == 2);
}

static void TestXml()
{
	RuleSet s = Example();
	Rule all;
	all.name = L"Alles <&\"' \u00e4\u00f6\u00fc \u65e5\u672c"; all.enabled = false; all.matchAll = false; all.action = Action::DontStore; all.removeExisting = true;
	Conditions& c = all.cond;
	c.useHasImage = true; c.hasImage = false;
	c.useHasFiles = true;
	c.useFormat = true; c.format = L"PNG"; c.formatExact = true;
	c.useLines = true; c.linesOp = Compare::Between; c.linesA = 2; c.linesB = 9;
	c.useSize = true; c.sizeOp = Compare::Less; c.sizeA = 7; c.sizeUnit = SizeUnit::KB;
	c.useText = true; c.textMode = TextMode::Regex; c.caseSensitive = true; c.text = L"^a  b\\s+\"x\"\n$";
	c.useApp = true; c.apps = L"keepass*.exe; excel.exe";
	c.useAge = true; c.olderThan = false; c.age = 30; c.ageUnit = TimeUnit::Minutes; c.ageBasis = AgeBasis::LastUsed;
	c.useNetwork = true; c.fromNetwork = false;
	s.rules.push_back(all);
	Rule del; del.name = L"del"; del.action = Action::Delete; del.cond.useKind = true; del.cond.kinds = KindFiles | KindOther;
	s.rules.push_back(del);

	std::string xml = SerializeRules(s);
	CHECK(xml.find('\n') == std::string::npos);
	CHECK(xml.find('\r') == std::string::npos);
	RuleSet r; std::string err;
	CHECK(ParseRules(xml, r, err));
	CHECK(r.rules.size() == 4);
	CHECK(SerializeRules(r) == xml);
	CHECK(r.rules[2].name == all.name);
	CHECK(r.rules[2].cond.text == c.text);
	CHECK(r.rules[2].cond.apps == c.apps);
	CHECK(!r.rules[2].enabled); CHECK(!r.rules[2].matchAll); CHECK(r.rules[2].removeExisting);
	CHECK(r.defaultRule.limits.count == 5000);

	// anything doubtful must be rejected, not guessed
	const char* bad[] = {
		"", "garbage", "<RetentionRules version=\"1\">", "<RetentionRules version=\"1\"></RetentionRules>",
		"<RetentionRules version=\"2\"><Default action=\"keepForever\"/></RetentionRules>",
		"<RetentionRules version=\"1\"><Default action=\"delete\"/></RetentionRules>",
		"<RetentionRules version=\"1\"><Default action=\"bogus\"/></RetentionRules>",
		"<RetentionRules version=\"1\"><Default action=\"keepWithLimits\"/></RetentionRules>",
		"<RetentionRules version=\"1\"><Default action=\"keepWithLimits\"><Limits maxCount=\"abc\"/></Default></RetentionRules>",
		"<RetentionRules version=\"1\"><Default action=\"keepWithLimits\"><Limits maxCount=\"-5\"/></Default></RetentionRules>",
		"<RetentionRules version=\"1\"><Rule action=\"delete\"><Unknown/></Rule><Default action=\"keepForever\"/></RetentionRules>",
		"<RetentionRules version=\"1\"><Rule action=\"delete\"><TextLength op=\"wat\" a=\"1\" b=\"2\"/></Rule><Default action=\"keepForever\"/></RetentionRules>",
	};
	for (const char* b : bad)
	{
		RuleSet x; std::string e;
		bool ok = ParseRules(b, x, e);
		if (ok) printf("  accepted: %s\n", b);
		CHECK(!ok);
	}
}

static void TestXmlCharacters()
{
	// stored in ini files that may be ANSI: anything outside ASCII would come back as '?'
	const wchar_t* values[] = {
		L"*\u043f\u0430\u0440\u043e\u043b\u044c*", L"\u00e4\u00f6\u00fc", L"\u65e5\u672c \xD83D\xDE00",
		L"&#x41; literal", L"&amp; &lt; <a b=\"c\"> 'd'", L"  spaces  ", L"tab\there" };
	for (const wchar_t* v : values)
	{
		RuleSet s; s.defaultRule.action = Action::KeepForever;
		Rule r; r.name = v; r.action = Action::Delete;
		r.cond.useText = true; r.cond.textMode = TextMode::Wildcard; r.cond.text = v;
		s.rules.push_back(r);
		std::string xml = SerializeRules(s);
		bool ascii = true;
		for (unsigned char ch : xml)
			if (ch < 0x20 || ch > 0x7e) ascii = false;
		CHECK(ascii);
		RuleSet back; std::string err;
		CHECK(ParseRules(xml, back, err));
		CHECK(back.rules.size() == 1 && back.rules[0].cond.text == v);
		CHECK(back.rules.size() == 1 && back.rules[0].name == v);
	}
}

static void TestLegacy()
{
	RuleSet a = LegacyRules(false, 500, false, 5);
	CHECK(a.defaultRule.action == Action::KeepForever); CHECK(a.rules.empty()); CHECK(!a.NeedsStats());
	RuleSet b = LegacyRules(true, 100, false, 5);
	CHECK(b.defaultRule.action == Action::KeepWithLimits); CHECK(b.defaultRule.limits.count == 100); CHECK(!b.defaultRule.limits.useAge);
	RuleSet c = LegacyRules(false, 500, true, 5);
	CHECK(c.defaultRule.limits.useAge); CHECK(c.defaultRule.limits.age == 5); CHECK(c.ShortestAgeSeconds() == 5 * DAY);
	RuleSet d = LegacyRules(false, 500, true, 0);
	CHECK(d.defaultRule.action == Action::KeepForever);
	RuleSet e = LegacyRules(true, -1, true, -3);
	CHECK(e.defaultRule.action == Action::KeepForever);
}

static void TestExample()
{
	RuleSet s = Example();
	std::vector<ClipFacts> clips;
	int id = 1;
	for (int i = 0; i < 40; i++) clips.push_back(Clip(id++, { L"PNG" }, 100, 2000000, 0));
	for (int i = 0; i < 180; i++) clips.push_back(Clip(id++, { L"CF_UNICODETEXT" }, DAY, 900, 300));
	for (int i = 0; i < 120; i++) clips.push_back(Clip(id++, { L"CF_UNICODETEXT" }, 3 * DAY, 900, 300));
	for (int i = 0; i < 5850; i++) clips.push_back(Clip(id++, { L"CF_UNICODETEXT" }, 10 * DAY, 100, 20));
	for (int i = 0; i < 10; i++) { ClipFacts g = Clip(id++, { L"PNG" }, 999 * DAY); g.protection = Protection::Group; clips.push_back(g); }

	Plan p = ComputePlan(s, clips, NOW, nullptr, true);
	CHECK(p.protectedCount == 10);
	CHECK(p.perRule[0].matches == 40); CHECK(p.perRule[0].deletes == 25);
	CHECK(p.perRule[1].matches == 300); CHECK(p.perRule[1].deletes == 120);
	CHECK(p.perRule[2].matches == 5850); CHECK(p.perRule[2].deletes == 850);
	CHECK(p.deleteCount == 995);
	CHECK(p.decisions[14].verdict == Verdict::Keep);
	CHECK(p.decisions[15].verdict == Verdict::Delete);
	CHECK(p.decisions[15].reason == Reason::CountLimit);
	CHECK(p.decisions[15].value == 16);
}

static void TestLimits()
{
	RuleSet s;
	s.defaultRule.limits.useSize = true; s.defaultRule.limits.sizeMB = 10;
	const Int64 MB = 1024 * 1024;
	std::vector<ClipFacts> clips = { Clip(1, {L"PNG"}, 1, 4 * MB), Clip(2, {L"PNG"}, 2, 20 * MB), Clip(3, {L"PNG"}, 3, 6 * MB), Clip(4, {L"PNG"}, 4, 1) };
	Plan p = ComputePlan(s, clips, NOW, nullptr, false);
	CHECK(p.decisions[0].verdict == Verdict::Keep);
	CHECK(p.decisions[1].verdict == Verdict::Delete);
	CHECK(p.decisions[1].reason == Reason::SizeLimit);
	CHECK(p.decisions[2].verdict == Verdict::Keep);		// exactly at the limit
	CHECK(p.decisions[3].verdict == Verdict::Delete);

	// age is applied before count
	RuleSet t;
	t.defaultRule.limits.useCount = true; t.defaultRule.limits.count = 2;
	t.defaultRule.limits.useAge = true; t.defaultRule.limits.age = 7; t.defaultRule.limits.ageBasis = AgeBasis::Copied;
	clips = { Clip(1, {L"CF_TEXT"}, 30 * DAY), Clip(2, {L"CF_TEXT"}, DAY), Clip(3, {L"CF_TEXT"}, DAY), Clip(4, {L"CF_TEXT"}, DAY) };
	p = ComputePlan(t, clips, NOW, nullptr, false);
	CHECK(p.decisions[0].reason == Reason::AgeLimit);
	CHECK(p.decisions[1].verdict == Verdict::Keep);
	CHECK(p.decisions[2].verdict == Verdict::Keep);
	CHECK(p.decisions[3].reason == Reason::CountLimit);

	// last used basis: a recent paste keeps the clip
	t.defaultRule.limits.useCount = false; t.defaultRule.limits.ageBasis = AgeBasis::LastUsed;
	clips = { Clip(1, {L"CF_TEXT"}, 30 * DAY) };
	clips[0].used = NOW - DAY;
	CHECK(ComputePlan(t, clips, NOW, nullptr, false).deleteCount == 0);
	t.defaultRule.limits.ageBasis = AgeBasis::Copied;
	CHECK(ComputePlan(t, clips, NOW, nullptr, false).deleteCount == 1);

	// exactly at the age limit is kept
	clips = { Clip(1, {L"CF_TEXT"}, 7 * DAY) };
	CHECK(ComputePlan(t, clips, NOW, nullptr, false).deleteCount == 0);
}

static void TestMatching()
{
	ClipFacts txt = Clip(1, { L"CF_UNICODETEXT" }, 10, 100, 200);
	ClipFacts png = Clip(2, { L"PNG" }, 10);
	Rule r;
	CHECK(MatchRule(r, txt, NOW, nullptr, false) == Match::No);		// no conditions

	r.cond.useTextLength = true; r.cond.textLengthA = 200;
	CHECK(MatchRule(r, txt, NOW, nullptr, false) == Match::No);		// > is exclusive
	r.cond.textLengthA = 199;
	CHECK(MatchRule(r, txt, NOW, nullptr, false) == Match::Yes);
	r.cond.textLengthOp = Compare::Between; r.cond.textLengthA = 200; r.cond.textLengthB = 300;
	CHECK(MatchRule(r, txt, NOW, nullptr, false) == Match::Yes);	// between is inclusive
	r.cond.textLengthOp = Compare::Less; r.cond.textLengthA = 5000;
	CHECK(MatchRule(r, png, NOW, nullptr, false) == Match::No);		// no text, no length

	Rule t; t.cond.useText = true; t.cond.text = L"TODO";
	CHECK(MatchRule(t, txt, NOW, Text(L"a todo item"), false) == Match::Yes);
	t.cond.caseSensitive = true;
	CHECK(MatchRule(t, txt, NOW, Text(L"a todo item"), false) == Match::No);
	t.cond.caseSensitive = false; t.cond.textMode = TextMode::Wildcard; t.cond.text = L"http*://*";
	CHECK(MatchRule(t, txt, NOW, Text(L"HTTPS://example.com/x"), false) == Match::Yes);
	CHECK(MatchRule(t, txt, NOW, Text(L"see https://x"), false) == Match::No);
	t.cond.textMode = TextMode::Regex; t.cond.text = L"\\b\\d{4}\\b";
	CHECK(MatchRule(t, txt, NOW, Text(L"pin 1234 ok"), false) == Match::Yes);
	t.cond.text = L"([";
	CHECK(MatchRule(t, txt, NOW, Text(L"x"), false) == Match::Error);
	TextLoader broken = [](const ClipFacts&, std::wstring&) { return false; };
	t.cond.textMode = TextMode::Contains;
	CHECK(MatchRule(t, txt, NOW, broken, false) == Match::Error);
	// AND with a condition that is already false never needs the text
	t.cond.useKind = true; t.cond.kinds = KindImage;
	CHECK(MatchRule(t, txt, NOW, broken, false) == Match::No);
	t.matchAll = false; t.cond.kinds = KindText;
	CHECK(MatchRule(t, txt, NOW, broken, false) == Match::Yes);

	Rule a; a.cond.useApp = true; a.cond.apps = L"keepass*.exe; excel.exe";
	txt.app = L"keepassxc.exe";
	CHECK(MatchRule(a, txt, NOW, nullptr, false) == Match::Yes);
	txt.app = L"EXCEL.EXE";
	CHECK(MatchRule(a, txt, NOW, nullptr, false) == Match::Yes);
	txt.app = L"";
	CHECK(MatchRule(a, txt, NOW, nullptr, false) == Match::No);

	Rule f; f.cond.useFormat = true; f.cond.format = L"unicode";
	CHECK(MatchRule(f, txt, NOW, nullptr, false) == Match::Yes);
	f.cond.formatExact = true;
	CHECK(MatchRule(f, txt, NOW, nullptr, false) == Match::No);

	// a rule that can't be evaluated protects the clip instead of letting it fall through
	RuleSet set;
	Rule keep; keep.action = Action::KeepForever; keep.cond.useText = true; keep.cond.text = L"x";
	set.rules = { keep };
	set.defaultRule.limits.useCount = true; set.defaultRule.limits.count = 0;
	Plan p = ComputePlan(set, { txt }, NOW, broken, false);
	CHECK(p.deleteCount == 0);
	CHECK(p.decisions[0].verdict == Verdict::Unknown);

	// clips without stats are not deleted when rules need stats
	ClipFacts nostats = txt; nostats.statsValid = false;
	p = ComputePlan(Example(), { nostats }, NOW, nullptr, false);
	CHECK(p.deleteCount == 0);
}

static void TestCapture()
{
	RuleSet s;
	Rule big; big.action = Action::DontStore; big.cond.useSize = true; big.cond.sizeA = 20;
	s.rules = { big };
	s.defaultRule.action = Action::KeepForever;
	const Int64 MB = 1024 * 1024;
	CHECK(FirstCaptureMatch(s, Clip(1, { L"PNG" }, 0, 25 * MB), nullptr) == 0);
	CHECK(FirstCaptureMatch(s, Clip(1, { L"PNG" }, 0, 20 * MB), nullptr) == -1);
	CHECK(EarlyDropSize(s) == 20 * MB);
	Rule keep; keep.action = Action::KeepForever; keep.cond.useKind = true; keep.cond.kinds = KindImage;
	s.rules.insert(s.rules.begin(), keep);
	CHECK(FirstCaptureMatch(s, Clip(1, { L"PNG" }, 0, 25 * MB), nullptr) == 0);	// shadowed
	CHECK(EarlyDropSize(s) == 0);
	Plan p = ComputePlan(s, { Clip(1, { L"PNG" }, 0, 25 * MB) }, NOW, nullptr, true);
	CHECK(p.perRule[1].shadowed == 1); CHECK(p.perRule[1].firstShadowingRule == 0);
	s.rules[0].enabled = false;
	CHECK(FirstCaptureMatch(s, Clip(1, { L"PNG" }, 0, 25 * MB), nullptr) == 1);

	// age conditions never match a new copy
	RuleSet y;
	Rule young; young.action = Action::DontStore; young.cond.useAge = true; young.cond.olderThan = false; young.cond.age = 5;
	y.rules = { young };
	CHECK(FirstCaptureMatch(y, Clip(1, { L"PNG" }, 0), nullptr) == -1);

	// don't store: existing clips only go when asked for
	RuleSet d; Rule ds; ds.action = Action::DontStore; ds.cond.useKind = true; ds.cond.kinds = KindFiles;
	d.rules = { ds }; d.defaultRule.action = Action::KeepForever;
	CHECK(ComputePlan(d, { Clip(1, { L"CF_HDROP" }, 5) }, NOW, nullptr, false).deleteCount == 0);
	d.rules[0].removeExisting = true;
	CHECK(ComputePlan(d, { Clip(1, { L"CF_HDROP" }, 5) }, NOW, nullptr, false).deleteCount == 1);
}

static void Sql(sqlite3* db, const char* sql)
{
	char* e = NULL;
	if (sqlite3_exec(db, sql, 0, 0, &e) != SQLITE_OK) { printf("SQL error: %s\n  %s\n", e, sql); failures++; }
}
static void AddClip(sqlite3* db, int id, Int64 date, const char* format, const void* data, int bytes, const char* extra = "0, -1, 0, -2147483647, -2147483647")
{
	char sql[512];
	snprintf(sql, sizeof(sql), "INSERT INTO Main(lID, lDate, mText, bIsGroup, clipOrder, lastPasteDate, lShortCut, lParentID, lDontAutoDelete, stickyClipOrder, stickyClipGroupOrder) VALUES(%d, %lld, 'clip %d', 0, %d, %lld, %s)", id, date, id, id, date, extra);
	Sql(db, sql);
	sqlite3_stmt* s;
	sqlite3_prepare_v2(db, "INSERT INTO Data(lParentID, strClipBoardFormat, ooData) VALUES(?,?,?)", -1, &s, 0);
	sqlite3_bind_int(s, 1, id);
	sqlite3_bind_text(s, 2, format, -1, SQLITE_STATIC);
	sqlite3_bind_blob(s, 3, data, bytes, SQLITE_STATIC);
	sqlite3_step(s);
	sqlite3_finalize(s);
}

static void TestDb()
{
	sqlite3* db;
	sqlite3_open(":memory:", &db);
	Sql(db, "CREATE TABLE Main(lID INTEGER PRIMARY KEY AUTOINCREMENT, lDate INTEGER, mText TEXT, lShortCut INTEGER, lDontAutoDelete INTEGER, CRC INTEGER, bIsGroup INTEGER, lParentID INTEGER, QuickPasteText TEXT, clipOrder REAL, clipGroupOrder REAL, globalShortCut INTEGER, lastPasteDate INTEGER, stickyClipOrder REAL, stickyClipGroupOrder REAL, MoveToGroupShortCut INTEGER, GlobalMoveToGroupShortCut INTEGER);");
	Sql(db, "CREATE TABLE CopyBuffers(lID INTEGER PRIMARY KEY AUTOINCREMENT, lClipID INTEGER, lCopyBuffer INTEGER);CREATE TABLE Data(lID INTEGER PRIMARY KEY AUTOINCREMENT, lParentID INTEGER, strClipBoardFormat TEXT, ooData BLOB);");
	std::string err;
	CHECK(EnsureSchema(db, err));
	CHECK(EnsureSchema(db, err));	// idempotent

	std::wstring longText(300, L'x');
	AddClip(db, 1, NOW - 3 * DAY, "CF_UNICODETEXT", longText.c_str(), 602);
	AddClip(db, 2, NOW - 3 * DAY, "CF_UNICODETEXT", L"short\nsecond", 26);
	AddClip(db, 3, NOW - 3 * DAY, "PNG", "xxxx", 4);
	AddClip(db, 4, NOW - 3 * DAY, "CF_TEXT", "ansi secret", 12);
	AddClip(db, 5, NOW - 3 * DAY, "CF_UNICODETEXT", longText.c_str(), 602, "0, 7, 0, -2147483647, -2147483647");
	AddClip(db, 6, NOW - 3 * DAY, "CF_UNICODETEXT", longText.c_str(), 602, "3, -1, 0, -2147483647, -2147483647");
	AddClip(db, 7, NOW - 3 * DAY, "CF_UNICODETEXT", longText.c_str(), 602, "0, -1, 1, -2147483647, -2147483647");
	AddClip(db, 8, NOW - 3 * DAY, "CF_UNICODETEXT", longText.c_str(), 602, "0, -1, 0, 5, -2147483647");
	AddClip(db, 9, NOW - 3 * DAY, "CF_UNICODETEXT", longText.c_str(), 602, "0, -1, 0, NULL, -2147483647");
	Sql(db, "INSERT INTO Main(lID, bIsGroup, mText) VALUES(10, 1, 'a group')");

	CHECK(RefreshStats(db, err));
	std::vector<ClipFacts> clips;
	CHECK(LoadClips(db, true, clips, err));
	CHECK(clips.size() == 9);
	CHECK(clips.front().id == 9); CHECK(clips.back().id == 1);
	auto get = [&](int id) -> ClipFacts& { for (auto& c : clips) if (c.id == id) return c; return clips[0]; };
	CHECK(get(1).statsValid); CHECK(get(1).textLength == 300); CHECK(get(1).size == 602);
	CHECK(get(2).lines == 2);
	CHECK(get(3).kind == KindImage); CHECK(get(3).size == 4);
	CHECK(get(4).textLength == 11);
	CHECK(get(5).protection == Protection::Group);
	CHECK(get(6).protection == Protection::Shortcut);
	CHECK(get(7).protection == Protection::NeverAutoDelete);
	CHECK(get(8).protection == Protection::Sticky);
	CHECK(get(9).protection == Protection::Sticky);
	CHECK(get(1).description == L"clip 1");

	RuleSet s = Example();
	Plan p = ComputePlan(s, clips, NOW, MakeDbTextLoader(db), false);
	CHECK(p.deleteCount == 1);	// only the unprotected long text is older than 2 days

	// re-copying a clip resets the "copied" age
	Sql(db, "UPDATE Main SET lastCopyDate = 1799999000 WHERE lID = 1");
	CHECK(LoadClips(db, true, clips, err));
	CHECK(ComputePlan(s, clips, NOW, MakeDbTextLoader(db), false).deleteCount == 0);

	std::wstring t;
	CHECK(LoadClipText(db, 2, t)); CHECK(t == L"short\nsecond");
	CHECK(LoadClipText(db, 4, t)); CHECK(t == L"ansi secret");
	CHECK(!LoadClipText(db, 3, t));

	// triggers invalidate the cached stats
	Sql(db, "INSERT INTO Data(lParentID, strClipBoardFormat, ooData) VALUES(3, 'CF_TEXT', 'hi')");
	CHECK(LoadClips(db, true, clips, err));
	CHECK(!get(3).statsValid); CHECK(get(2).statsValid);
	CHECK(RefreshStats(db, err));
	CHECK(LoadClips(db, true, clips, err));
	CHECK(get(3).statsValid); CHECK(get(3).kind == KindText);
	Sql(db, "DELETE FROM Data WHERE lParentID = 3 AND strClipBoardFormat = 'CF_TEXT'");
	CHECK(RefreshStats(db, err));
	CHECK(LoadClips(db, true, clips, err));
	CHECK(get(3).kind == KindImage);
	Sql(db, "UPDATE Data SET ooData = zeroblob(5000) WHERE lParentID = 3");
	CHECK(RefreshStats(db, err));
	CHECK(LoadClips(db, true, clips, err));
	CHECK(get(3).size == 5000);

	// a clip that became protected after the plan was computed is not deleted
	std::vector<int> ids = { 1, 2, 5, 6, 7, 8, 9, 10, 999 };
	Sql(db, "UPDATE Main SET lDontAutoDelete = 1 WHERE lID = 2");
	Sql(db, "UPDATE Main SET lDate = 1000, lastCopyDate = 1000");
	CHECK(KeepOnlyDeletable(db, ids, err));
	CHECK(ids.size() == 1 && ids[0] == 1);

	// a clip that was inserted a moment ago may not have all of its data yet
	Sql(db, "UPDATE Main SET lastCopyDate = CAST(strftime('%s', 'now') AS INTEGER) WHERE lID = 1");
	CHECK(KeepOnlyDeletable(db, ids, err));
	CHECK(ids.empty());

	sqlite3_close(db);
}

static Rule TextRule(TextMode mode, const std::wstring& pattern, Action action)
{
	Rule r;
	r.action = action;
	r.cond.useText = true; r.cond.textMode = mode; r.cond.text = pattern;
	return r;
}

// a value that isn't understood must not silently turn into "false" and invert a condition
static void TestXmlBooleans()
{
	auto parses = [](const std::string& rule)
	{
		RuleSet x; std::string e;
		return ParseRules("<RetentionRules version=\"1\">" + rule + "<Default action=\"keepForever\"/></RetentionRules>", x, e);
	};
	auto rule = [](const std::string& attributes, const std::string& condition)
	{
		return "<Rule action=\"delete\" name=\"r\" " + attributes + " match=\"all\">" + condition + "</Rule>";
	};
	const std::string on = "enabled=\"1\"";
	const std::string kind = "<Kind values=\"1\"/>";

	CHECK(parses(rule(on, "<Network value=\"1\"/>")));
	CHECK(parses(rule(on, "<Network value=\"0\"/>")));
	const char* invalid[] = { "true", "false", "yes", "", "2", " 1" };
	for (const char* v : invalid)
	{
		const std::string q = std::string("\"") + v + "\"";
		CHECK(!parses(rule(on, "<Network value=" + q + "/>")));
		CHECK(!parses(rule(on, "<ContainsImage value=" + q + "/>")));
		CHECK(!parses(rule(on, "<ContainsFiles value=" + q + "/>")));
		CHECK(!parses(rule(on, "<Age olderThan=" + q + " value=\"1\" unit=\"days\" basis=\"copied\"/>")));
		CHECK(!parses(rule(on, "<Text mode=\"contains\" caseSensitive=" + q + " value=\"x\"/>")));
		CHECK(!parses(rule(on, "<Format exact=" + q + " value=\"PNG\"/>")));
		CHECK(!parses(rule("enabled=" + q, kind)));
		CHECK(!parses("<Rule action=\"dontStore\" removeExisting=" + q + " enabled=\"1\">" + kind + "</Rule>"));
	}
	CHECK(!parses(rule(on, "<Network/>")));
	CHECK(!parses(rule(on, "<ContainsImage/>")));
	CHECK(!parses(rule(on, "<ContainsFiles/>")));
	CHECK(!parses(rule(on, "<Age value=\"1\" unit=\"days\" basis=\"copied\"/>")));
}

// decisions must be made on the whole text, not on a prefix of it
static void TestLongText()
{
	ClipFacts clip = Clip(1, { L"CF_UNICODETEXT" }, DAY);

	const std::wstring late = std::wstring(20000, L'a') + L"SECRET";
	RuleSet block;
	block.rules.push_back(TextRule(TextMode::Regex, L"SECRET", Action::DontStore));
	CHECK(FirstCaptureMatch(block, clip, Text(late)) == 0);

	// "a$" must not match the artificial end of a shortened text
	const std::wstring endsInB = std::wstring(16 * 1024, L'a') + L"b";
	CHECK(MatchRule(TextRule(TextMode::Regex, L"a$", Action::Delete), clip, NOW, Text(endsInB), false) == Match::No);

	const std::wstring huge = std::wstring(1100000, L'x') + L"needle";
	CHECK(MatchRule(TextRule(TextMode::Contains, L"needle", Action::Delete), clip, NOW, Text(huge), false) == Match::Yes);
	CHECK(MatchRule(TextRule(TextMode::Wildcard, L"*needle", Action::Delete), clip, NOW, Text(huge), false) == Match::Yes);
	CHECK(MatchRule(TextRule(TextMode::Wildcard, L"*x", Action::Delete), clip, NOW, Text(huge), false) == Match::No);

	sqlite3* db = NULL;
	sqlite3_open(":memory:", &db);
	sqlite3_exec(db, "CREATE TABLE CopyBuffers(lID INTEGER PRIMARY KEY AUTOINCREMENT, lClipID INTEGER, lCopyBuffer INTEGER);CREATE TABLE Data(lID INTEGER PRIMARY KEY, lParentID INTEGER, strClipBoardFormat TEXT, ooData BLOB)", NULL, NULL, NULL);
	sqlite3_stmt* st = NULL;
	sqlite3_prepare_v2(db, "INSERT INTO Data VALUES(1, 7, 'CF_UNICODETEXT', ?)", -1, &st, NULL);
	sqlite3_bind_blob(st, 1, huge.c_str(), (int)((huge.size() + 1) * sizeof(wchar_t)), SQLITE_STATIC);
	sqlite3_step(st);
	sqlite3_finalize(st);
	std::wstring loaded;
	CHECK(LoadClipText(db, 7, loaded));
	CHECK(loaded == huge);
	sqlite3_close(db);
}

// if it can't be decided whether a "Don't store" rule applies, the copy is not stored
static void TestCaptureUndecidable()
{
	ClipFacts clip = Clip(1, { L"CF_UNICODETEXT" }, 0);
	// the ways to split up the text grow exponentially, that is too expensive for any std::regex. Merely
	// long texts are not, some versions of the library give up on them and others don't
	const std::wstring text(200, L'a');

	RuleSet block;
	block.rules.push_back(TextRule(TextMode::Regex, L"(a|aa)+SECRET", Action::DontStore));
	CHECK(MatchRule(block.rules[0], clip, 0, Text(text), true) == Match::Error);
	CHECK(FirstCaptureMatch(block, clip, Text(text)) == 0);

	TextLoader broken = [](const ClipFacts&, std::wstring&) { return false; };
	RuleSet contains;
	contains.rules.push_back(TextRule(TextMode::Contains, L"x", Action::DontStore));
	CHECK(FirstCaptureMatch(contains, clip, broken) == 0);

	// an undecidable rule that keeps clips doesn't hide a later "Don't store" rule
	RuleSet later;
	later.rules.push_back(TextRule(TextMode::Contains, L"x", Action::KeepForever));
	Rule all; all.action = Action::DontStore; all.cond.useKind = true; all.cond.kinds = KindText;
	later.rules.push_back(all);
	CHECK(FirstCaptureMatch(later, clip, broken) == 1);

	// ... and alone it doesn't block anything
	later.rules.pop_back();
	CHECK(FirstCaptureMatch(later, clip, broken) == -1);
}

// an age condition is false for a new copy, it doesn't switch off the other conditions of an OR rule
static void TestCaptureOrAge()
{
	RuleSet s;
	Rule r; r.action = Action::DontStore; r.matchAll = false;
	r.cond.useKind = true; r.cond.kinds = KindText;
	r.cond.useAge = true; r.cond.age = 1; r.cond.ageUnit = TimeUnit::Days;
	s.rules.push_back(r);
	CHECK(FirstCaptureMatch(s, Clip(1, { L"CF_UNICODETEXT" }, 0), Text(L"hi")) == 0);
	CHECK(FirstCaptureMatch(s, Clip(2, { L"PNG" }, 0), Text(L"")) == -1);

	s.rules[0].cond.olderThan = false;
	CHECK(FirstCaptureMatch(s, Clip(2, { L"PNG" }, 0), Text(L"")) == -1);

	s.rules[0].matchAll = true;
	CHECK(FirstCaptureMatch(s, Clip(1, { L"CF_UNICODETEXT" }, 0), Text(L"hi")) == -1);
}

// clips from before the update have no recorded origin, they are neither local nor remote
static void TestUnknownOrigin()
{
	sqlite3* db = NULL;
	sqlite3_open(":memory:", &db);
	sqlite3_exec(db,
		"CREATE TABLE Main(lID INTEGER PRIMARY KEY, lDate INTEGER, mText TEXT, lShortCut INTEGER, lDontAutoDelete INTEGER, CRC INTEGER, bIsGroup INTEGER, lParentID INTEGER,"
		" clipOrder REAL, lastPasteDate INTEGER, stickyClipOrder REAL, stickyClipGroupOrder REAL);"
		"CREATE TABLE CopyBuffers(lID INTEGER PRIMARY KEY AUTOINCREMENT, lClipID INTEGER, lCopyBuffer INTEGER);CREATE TABLE Data(lID INTEGER PRIMARY KEY, lParentID INTEGER, strClipBoardFormat TEXT, ooData BLOB);", NULL, NULL, NULL);
	std::string err;
	CHECK(EnsureSchema(db, err));
	sqlite3_exec(db,
		"INSERT INTO Main(lID, lDate, mText, lShortCut, lDontAutoDelete, bIsGroup, lParentID, clipOrder, lastPasteDate, stickyClipOrder, stickyClipGroupOrder, fromNetwork) VALUES"
		"(1, 1000, 'legacy', 0, 0, 0, -1, 1, 1000, -2147483647, -2147483647, NULL),"
		"(2, 1000, 'local', 0, 0, 0, -1, 2, 1000, -2147483647, -2147483647, 0),"
		"(3, 1000, 'remote', 0, 0, 0, -1, 3, 1000, -2147483647, -2147483647, 1);"
		"INSERT INTO Data(lParentID, strClipBoardFormat, ooData) VALUES (1, 'CF_TEXT', 'a'), (2, 'CF_TEXT', 'b'), (3, 'CF_TEXT', 'c');", NULL, NULL, NULL);
	CHECK(RefreshStats(db, err));
	std::vector<ClipFacts> clips;
	CHECK(LoadClips(db, true, clips, err));

	auto deleted = [&](bool fromNetwork)
	{
		RuleSet s; s.defaultRule.action = Action::KeepForever;
		Rule r; r.action = Action::Delete; r.cond.useNetwork = true; r.cond.fromNetwork = fromNetwork;
		s.rules.push_back(r);
		std::vector<int> ids;
		Plan p = ComputePlan(s, clips, NOW, MakeDbTextLoader(db), false);
		for (const Decision& d : p.decisions)
			if (d.verdict == Verdict::Delete)
				ids.push_back(clips[d.clip].id);
		return ids;
	};
	CHECK(deleted(false) == std::vector<int>{ 2 });
	CHECK(deleted(true) == std::vector<int>{ 3 });
	sqlite3_close(db);
}

struct TempDb
{
	sqlite3* a = NULL;
	sqlite3* b = NULL;
	TempDb()
	{
		remove("retention-test.db");
		sqlite3_open("retention-test.db", &a);
		sqlite3_open("retention-test.db", &b);
		sqlite3_busy_timeout(a, 2000);
		sqlite3_busy_timeout(b, 2000);
		Run(a,
			"CREATE TABLE Main(lID INTEGER PRIMARY KEY, lDate INTEGER, mText TEXT, lShortCut INTEGER, lDontAutoDelete INTEGER, CRC INTEGER, bIsGroup INTEGER, lParentID INTEGER,"
			" clipOrder REAL, lastPasteDate INTEGER, stickyClipOrder REAL, stickyClipGroupOrder REAL);"
			"CREATE TABLE CopyBuffers(lID INTEGER PRIMARY KEY AUTOINCREMENT, lClipID INTEGER, lCopyBuffer INTEGER);CREATE TABLE Data(lID INTEGER PRIMARY KEY, lParentID INTEGER, strClipBoardFormat TEXT, ooData BLOB);");
		std::string err;
		EnsureSchema(a, err);
		Run(a,
			"INSERT INTO Main(lID, lDate, mText, lShortCut, lDontAutoDelete, bIsGroup, lParentID, clipOrder, lastPasteDate, stickyClipOrder, stickyClipGroupOrder) VALUES"
			"(1, 1000, 'one', 0, 0, 0, -1, 1, 1000, -2147483647, -2147483647),"
			"(2, 1000, 'two', 0, 0, 0, -1, 2, 1000, -2147483647, -2147483647);");
	}
	~TempDb()
	{
		sqlite3_close(a);
		sqlite3_close(b);
		remove("retention-test.db");
	}
	static void Run(sqlite3* db, const char* sql)
	{
		char* msg = NULL;
		if (sqlite3_exec(db, sql, NULL, NULL, &msg) != SQLITE_OK)
		{
			failures++;
			printf("FAIL sql: %s\n", msg ? msg : "?");
			sqlite3_free(msg);
		}
	}
	int Count()
	{
		int n = -1;
		sqlite3_exec(b, "SELECT COUNT(*) FROM Main", [](void* p, int, char** v, char**) { *(int*)p = atoi(v[0]); return 0; }, &n, NULL);
		return n;
	}
};

// a plan is only carried out if the database is still in the state it was made for
static void TestDeleteClips()
{
	const char* changes[] = {
		"UPDATE Main SET lastPasteDate = 1799999999 WHERE lID = 1",	// pasted
		"UPDATE Main SET clipOrder = 99 WHERE lID = 1",				// moved to the top
		"UPDATE Main SET lDontAutoDelete = 1 WHERE lID = 1",		// pinned
		"DELETE FROM Main WHERE lID = 2",							// another clip gone, count limits shift
	};
	for (const char* change : changes)
	{
		TempDb db;
		std::string err;
		Int64 version = 0;
		CHECK(DataVersion(db.a, version, err));
		std::vector<ClipFacts> clips;
		CHECK(LoadClips(db.a, false, clips, err));

		TempDb::Run(db.b, change);
		const int before = db.Count();

		std::vector<int> ids = { 1 };
		CHECK(DeleteClips(db.a, version, ids, noImages, nullptr, err) == DeleteResult::Changed);
		CHECK(ids.empty());
		CHECK(db.Count() == before);
		CHECK(sqlite3_get_autocommit(db.a) != 0);
	}

	{
		TempDb db;
		std::string err;
		Int64 version = 0;
		CHECK(DataVersion(db.a, version, err));
		std::vector<int> ids = { 1, 999 };
		CHECK(DeleteClips(db.a, version, ids, noImages, [] { return true; }, err) == DeleteResult::Done);
		CHECK(ids == std::vector<int>{ 1 });
		CHECK(db.Count() == 1);
		CHECK(sqlite3_get_autocommit(db.a) != 0);
	}
	{
		TempDb db;
		std::string err;
		Int64 version = 0;
		CHECK(DataVersion(db.a, version, err));
		std::vector<int> ids = { 1 };
		CHECK(DeleteClips(db.a, version, ids, noImages, [] { return false; }, err) == DeleteResult::Changed);
		CHECK(db.Count() == 2);
	}
	{
		// all or nothing
		TempDb db;
		TempDb::Run(db.a, "CREATE TRIGGER no_delete_two BEFORE DELETE ON Main WHEN old.lID = 2 BEGIN SELECT RAISE(ABORT, 'no'); END");
		std::string err;
		Int64 version = 0;
		CHECK(DataVersion(db.a, version, err));
		std::vector<int> ids = { 1, 2 };
		CHECK(DeleteClips(db.a, version, ids, noImages, nullptr, err) == DeleteResult::Failed);
		CHECK(ids.empty());
		CHECK(db.Count() == 2);
		CHECK(sqlite3_get_autocommit(db.a) != 0);
	}
}

// a clip is saved in several steps and must not be deleted while it is half written
static void TestNoDeleteWhileClipIsWritten()
{
	TempDb db;
	std::string err;
	auto orphans = [&db]()
	{
		int n = -1;
		sqlite3_exec(db.b, "SELECT COUNT(*) FROM Data WHERE lParentID NOT IN (SELECT lID FROM Main)",
			[](void* p, int, char** v, char**) { *(int*)p = atoi(v[0]); return 0; }, &n, NULL);
		return n;
	};

	{
		// another thread saves a clip: first its row ...
		ClipWriteScope writing;
		CHECK(ClipWritesInProgress());
		TempDb::Run(db.b,
			"INSERT INTO Main(lID, lDate, mText, lShortCut, lDontAutoDelete, bIsGroup, lParentID, clipOrder, lastPasteDate, stickyClipOrder, stickyClipGroupOrder) VALUES"
			"(3, 1000, 'three', 0, 0, 0, -1, 3, 1000, -2147483647, -2147483647)");

		// ... the cleanup judges it without its data ...
		Int64 version = 0;
		CHECK(DataVersion(db.a, version, err));
		std::vector<int> ids = { 3 };
		CHECK(DeleteClips(db.a, version, ids, noImages, nullptr, err) == DeleteResult::Changed);
		CHECK(ids.empty());
		CHECK(db.Count() == 3);
		CHECK(sqlite3_get_autocommit(db.a) != 0);

		// ... then its data follows
		TempDb::Run(db.b, "INSERT INTO Data(lParentID, strClipBoardFormat, ooData) VALUES (3, 'CF_UNICODETEXT', x'74000000')");
	}
	CHECK(!ClipWritesInProgress());
	CHECK(orphans() == 0);

	// once it is complete it is judged again
	Int64 version = 0;
	CHECK(DataVersion(db.a, version, err));
	std::vector<int> ids = { 3 };
	CHECK(DeleteClips(db.a, version, ids, noImages, nullptr, err) == DeleteResult::Done);
	CHECK(db.Count() == 2);

	{
		ClipWriteScope outer;
		{
			ClipWriteScope inner;
		}
		CHECK(ClipWritesInProgress());
	}
	CHECK(!ClipWritesInProgress());
}

// closing a dialog must not wait for the 60 second busy timeout
static void TestCancelWhileLocked()
{
	TempDb db;
	TempDb::Run(db.b, "BEGIN EXCLUSIVE");
	std::atomic<bool> cancel(false);
	MakeCancellable(db.a, &cancel);

	const auto start = std::chrono::steady_clock::now();
	bool loaded = true;
	std::thread worker([&]
	{
		std::vector<ClipFacts> clips;
		std::string err;
		loaded = LoadClips(db.a, false, clips, err);
	});
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	cancel = true;
	worker.join();
	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	CHECK(!loaded);
	CHECK(ms < 3000);
	TempDb::Run(db.b, "ROLLBACK");
}

static sqlite3* StatsDb()
{
	sqlite3* db;
	sqlite3_open(":memory:", &db);
	Sql(db, "CREATE TABLE Main(lID INTEGER PRIMARY KEY AUTOINCREMENT, lDate INTEGER, mText TEXT, lShortCut INTEGER, lDontAutoDelete INTEGER, CRC INTEGER, bIsGroup INTEGER, lParentID INTEGER, QuickPasteText TEXT, clipOrder REAL, clipGroupOrder REAL, globalShortCut INTEGER, lastPasteDate INTEGER, stickyClipOrder REAL, stickyClipGroupOrder REAL, MoveToGroupShortCut INTEGER, GlobalMoveToGroupShortCut INTEGER);");
	Sql(db, "CREATE TABLE CopyBuffers(lID INTEGER PRIMARY KEY AUTOINCREMENT, lClipID INTEGER, lCopyBuffer INTEGER);CREATE TABLE Data(lID INTEGER PRIMARY KEY AUTOINCREMENT, lParentID INTEGER, strClipBoardFormat TEXT, ooData BLOB);");
	std::string err;
	CHECK(EnsureSchema(db, err));
	return db;
}

static RuleSet DeleteShortTexts()
{
	RuleSet s;
	Rule r;
	r.action = Action::Delete;
	r.cond.useTextLength = true;
	r.cond.textLengthOp = Compare::Less;
	r.cond.textLengthA = 10;
	s.rules.push_back(r);
	s.defaultRule.action = Action::KeepForever;
	return s;
}

static void TestUnreadableText()
{
	for (int ansi = 0; ansi < 2; ansi++)
	{
		sqlite3* db = StatsDb();
		std::wstring wide(20000, L'x');
		std::string narrow(40000, 'x');
		if (ansi)
			AddClip(db, 1, NOW - 3 * DAY, "CF_TEXT", narrow.c_str(), 40001);
		else
			AddClip(db, 1, NOW - 3 * DAY, "CF_UNICODETEXT", wide.c_str(), 40002);
		AddClip(db, 2, NOW - 3 * DAY, "CF_UNICODETEXT", L"tiny", 10);

		const int limit = sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 10000);
		std::string err;
		CHECK(RefreshStats(db, err));
		std::vector<ClipFacts> clips;
		CHECK(LoadClips(db, true, clips, err));
		CHECK(clips.size() == 2);
		CHECK(!clips.back().statsValid);	// clip 1: nothing may be cached for it
		CHECK(clips.front().statsValid);	// clip 2 is not held up by it
		Plan p = ComputePlan(DeleteShortTexts(), clips, NOW, MakeDbTextLoader(db), false);
		CHECK(p.deleteCount == 1);
		CHECK(p.decisions.back().verdict == Verdict::Unknown);

		// measured as soon as it can be read
		sqlite3_limit(db, SQLITE_LIMIT_LENGTH, limit);
		CHECK(RefreshStats(db, err));
		CHECK(LoadClips(db, true, clips, err));
		CHECK(clips.back().statsValid);
		CHECK(clips.back().textLength == (ansi ? 40000 : 20000));
		sqlite3_close(db);
	}

	// a text format without data is not an empty text
	sqlite3* db = StatsDb();
	AddClip(db, 1, NOW - 3 * DAY, "PNG", "xxxx", 4);
	Sql(db, "INSERT INTO Data(lParentID, strClipBoardFormat, ooData) VALUES(1, 'CF_UNICODETEXT', NULL)");
	std::string err;
	CHECK(RefreshStats(db, err));
	std::vector<ClipFacts> clips;
	CHECK(LoadClips(db, true, clips, err));
	CHECK(clips.size() == 1 && !clips[0].statsValid);
	std::wstring text;
	CHECK(!LoadClipText(db, 1, text));
	sqlite3_close(db);
}

// cancels exactly while the text of a clip is being read
static int CancelDuringTextRead(unsigned, void* context, void* statement, void*)
{
	const char* sql = sqlite3_sql((sqlite3_stmt*)statement);
	((std::atomic<bool>*)context)->store(sql != NULL && strcmp(sql, "SELECT ooData FROM Data WHERE lID = ?") == 0);
	return 0;
}

static void TestInterruptedTextRead()
{
	sqlite3* db = StatsDb();
	std::wstring text(500, L'x');
	Sql(db, "BEGIN");
	for (int id = 1; id <= 1000; id++)
		AddClip(db, id, NOW - 3 * DAY, "CF_UNICODETEXT", text.c_str(), 1002);
	Sql(db, "COMMIT");

	std::atomic<bool> cancel(false);
	MakeCancellable(db, &cancel);
	sqlite3_trace_v2(db, SQLITE_TRACE_STMT, CancelDuringTextRead, &cancel);
	std::string err;
	RefreshStats(db, err, &cancel);
	sqlite3_trace_v2(db, 0, NULL, NULL);
	cancel = false;

	int wrong = -1;
	sqlite3_stmt* s;
	sqlite3_prepare_v2(db, "SELECT count(*) FROM ClipStats WHERE textLength != 500", -1, &s, 0);
	if (sqlite3_step(s) == SQLITE_ROW)
		wrong = sqlite3_column_int(s, 0);
	sqlite3_finalize(s);
	if (wrong != 0) printf("  clips cached with a wrong text length: %d\n", wrong);
	CHECK(wrong == 0);
	sqlite3_close(db);
}

static void TestXmlValidation()
{
	auto rule = [](const std::string& action, const std::string& body)
	{
		return "<RetentionRules version=\"1\"><Rule action=\"" + action + "\">" + body + "</Rule><Default action=\"keepForever\"/></RetentionRules>";
	};
	auto def = [](const std::string& limits)
	{
		return "<RetentionRules version=\"1\"><Default action=\"keepWithLimits\">" + limits + "</Default></RetentionRules>";
	};
	const std::string kind = "<Kind values=\"1\"/>";
	const std::string bad[] = {
		def("<Limits maxSizeMB=\"0\"/>"),
		def("<Limits maxSizeMB=\"10000001\"/>"),
		def("<Limits maxCount=\"0\"/>"),
		def("<Limits maxCount=\"10000001\"/>"),
		def("<Limits maxAge=\"0\" ageUnit=\"days\" ageBasis=\"copied\"/>"),
		def("<Limits maxAge=\"100000\" ageUnit=\"days\" ageBasis=\"copied\"/>"),
		def("<Limits maxCount=\"5\"/><Limits maxCount=\"50\"/>"),
		rule("delete", "<Age olderThan=\"1\" value=\"0\" unit=\"days\" basis=\"copied\"/>"),
		rule("delete", "<Age olderThan=\"1\" value=\"100000\" unit=\"days\" basis=\"copied\"/>"),
		rule("dontStore", "<Text mode=\"regex\" caseSensitive=\"0\" value=\"[\"/>"),
		rule("delete", "<Kind values=\"1\"/><Kind values=\"31\"/>"),
		rule("delete", kind + "<App value=\"a.exe\"/><App value=\"*\"/>"),
		rule("delete", "<Size op=\"greater\" a=\"0\" b=\"0\" unit=\"MB\"/>"),
		rule("delete", "<Size op=\"between\" a=\"5\" b=\"0\" unit=\"MB\"/>"),
		rule("delete", "<TextLength op=\"less\" a=\"1000000001\" b=\"0\"/>"),
		rule("delete", "<Lines op=\"between\" a=\"1\" b=\"1000000001\"/>"),
		rule("delete", "<App value=\"   \"/>"),
		rule("delete", "<Format exact=\"0\" value=\"   \"/>"),
		rule("delete", ""),
		rule("delete", kind + "<Limits maxCount=\"5\"/>"),
		rule("dontStore", "<Age olderThan=\"1\" value=\"3\" unit=\"days\" basis=\"copied\"/>"),
	};
	for (const std::string& b : bad)
	{
		RuleSet x; std::string e;
		bool ok = ParseRules(b, x, e);
		if (ok) printf("  accepted: %s\n", b.c_str());
		CHECK(!ok);
	}

	// the edges of what the editor allows stay valid
	const std::string good[] = {
		def("<Limits maxSizeMB=\"1\"/>"),
		def("<Limits maxSizeMB=\"10000000\"/>"),
		def("<Limits maxCount=\"1\"/>"),
		def("<Limits maxCount=\"10000000\"/>"),
		def("<Limits maxAge=\"99999\" ageUnit=\"weeks\" ageBasis=\"lastUsed\"/>"),
		rule("delete", "<Age olderThan=\"1\" value=\"1\" unit=\"minutes\" basis=\"copied\"/>"),
		rule("delete", "<Size op=\"greater\" a=\"1\" b=\"0\" unit=\"KB\"/>"),
		rule("delete", "<TextLength op=\"less\" a=\"0\" b=\"0\"/>"),
		rule("delete", "<Text mode=\"contains\" caseSensitive=\"0\" value=\"[\"/>"),
		rule("dontStore", "<Text mode=\"regex\" caseSensitive=\"0\" value=\"[a]\"/>"),
	};
	for (const std::string& g : good)
	{
		RuleSet x; std::string e;
		bool ok = ParseRules(g, x, e);
		if (!ok) printf("  rejected (%s): %s\n", e.c_str(), g.c_str());
		CHECK(ok);
	}

	// whatever the old settings were, the migrated rules must survive being saved
	const long values[] = { -1, 0, 1, 500, 99999, 100000, 10000000, 10000001, 2147483647 };
	for (long max : values)
	{
		for (long days : values)
		{
			RuleSet back; std::string e;
			bool ok = ParseRules(SerializeRules(LegacyRules(true, max, true, days)), back, e);
			if (!ok) printf("  legacy max=%ld days=%ld: %s\n", max, days, e.c_str());
			CHECK(ok);
		}
	}
}

static void TestXmlStructure()
{
	auto doc = [](const std::string& inside)
	{
		return "<RetentionRules version=\"1\">" + inside + "<Default action=\"keepForever\"/></RetentionRules>";
	};
	auto rule = [&doc](const std::string& body)
	{
		return doc("<Rule action=\"delete\">" + body + "</Rule>");
	};
	const std::string kind = "<Kind values=\"1\"/>";
	const std::string app = "<App value=\"only.exe\"/>";
	const std::string whole = doc("");
	const std::string bad[] = {
		// conditions nested inside of something
		rule("<Kind values=\"1\">" + app + "</Kind>"),
		rule(kind + "<App value=\"a.exe\">" + kind + "</App>"),
		rule("<ContainsImage value=\"1\">" + app + "</ContainsImage>"),
		rule("<ContainsFiles value=\"1\">" + app + "</ContainsFiles>"),
		rule("<Format exact=\"0\" value=\"PNG\">" + app + "</Format>"),
		rule("<TextLength op=\"less\" a=\"10\" b=\"0\">" + app + "</TextLength>"),
		rule("<Lines op=\"less\" a=\"10\" b=\"0\">" + app + "</Lines>"),
		rule("<Size op=\"greater\" a=\"1\" b=\"0\" unit=\"KB\">" + app + "</Size>"),
		rule("<Text mode=\"contains\" caseSensitive=\"0\" value=\"x\">" + app + "</Text>"),
		rule("<Age olderThan=\"1\" value=\"1\" unit=\"days\" basis=\"copied\">" + app + "</Age>"),
		rule("<Network value=\"1\">" + app + "</Network>"),
		"<RetentionRules version=\"1\"><Default action=\"keepWithLimits\"><Limits maxCount=\"5\"><Limits maxAge=\"9\" ageUnit=\"days\" ageBasis=\"copied\"/></Limits></Default></RetentionRules>",
		// text where only elements belong
		rule(kind + "only.exe"),
		rule("<Kind values=\"1\">only.exe</Kind>"),
		rule(kind + "<![CDATA[<App value=\"only.exe\"/>]]>"),
		doc("stray"),
		// misspelled or misplaced attributes
		doc("<Rule action=\"delete\" enabeld=\"0\">" + kind + "</Rule>"),
		rule("<Kind values=\"1\" app=\"only.exe\"/>"),
		rule(kind + "<App value=\"a.exe\" except=\"b.exe\"/>"),
		"<RetentionRules version=\"1\"><Default action=\"keepWithLimits\"><Limits maxCount=\"5\" maxAgee=\"9\"/></Default></RetentionRules>",
		"<RetentionRules version=\"1\"><Default action=\"keepForever\" enabled=\"0\"/></RetentionRules>",
		"<RetentionRules version=\"1\" mode=\"off\"><Default action=\"keepForever\"/></RetentionRules>",
		// more than one root, or anything else next to it
		whole + whole,
		whole + "<Other/>",
		"<Other/>" + whole,
		whole + "trailing text",
		whole + "x" + whole,
		"leading text" + whole,
		whole + std::string(1, '\0') + whole,
	};
	int index = 0;
	for (const std::string& b : bad)
	{
		RuleSet x; std::string e;
		bool ok = ParseRules(b, x, e);
		if (ok) printf("  accepted #%d: %s\n", index, b.c_str());
		CHECK(!ok);
		index++;
	}

	const std::string good[] = {
		whole,
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n" + whole + "\r\n",
		"<!-- exported -->\n" + whole + "\n<!-- end -->\n",
		doc("<!-- a comment -->"),
		rule("\n\t<!-- only text -->\n\t" + kind + "\n"),
		"<RetentionRules version=\"1\"><Default action=\"keepWithLimits\"><Limits maxCount=\"5\" maxAge=\"9\" ageUnit=\"days\" ageBasis=\"copied\" maxSizeMB=\"3\"></Limits></Default></RetentionRules>",
	};
	for (const std::string& g : good)
	{
		RuleSet x; std::string e;
		bool ok = ParseRules(g, x, e);
		if (!ok) printf("  rejected (%s): %s\n", e.c_str(), g.c_str());
		CHECK(ok);
	}
}

static void TestSchemaKeepsStats()
{
	sqlite3* db = StatsDb();
	std::wstring text(20000, L'x');
	AddClip(db, 1, NOW - 3 * DAY, "CF_UNICODETEXT", text.c_str(), 40002);

	std::string err;
	CHECK(RefreshStats(db, err));
	CHECK(EnsureSchema(db, err));
	std::vector<ClipFacts> clips;
	CHECK(LoadClips(db, true, clips, err));
	CHECK(clips.size() == 1 && clips[0].statsValid && clips[0].textLength == 20000);
	sqlite3_close(db);
}

static void TestCleanupAfterCopy()
{
	RuleSet s;
	s.defaultRule.action = Action::KeepForever;
	CHECK(!s.NeedsCleanupAfterCopy());
	s.defaultRule.action = Action::KeepWithLimits;
	s.defaultRule.limits.useAge = true;
	CHECK(!s.NeedsCleanupAfterCopy());
	s.defaultRule.limits.useCount = true;
	CHECK(s.NeedsCleanupAfterCopy());
	s.defaultRule.limits.useCount = false;
	s.defaultRule.limits.useSize = true;
	CHECK(s.NeedsCleanupAfterCopy());

	s = RuleSet();
	s.defaultRule.action = Action::KeepForever;
	s.rules.push_back(DeleteShortTexts().rules[0]);
	CHECK(s.NeedsCleanupAfterCopy());
	s.rules[0].enabled = false;
	CHECK(!s.NeedsCleanupAfterCopy());
}

static void TestXmlAttributeValues()
{
	auto app = [](const std::string& value)
	{
		return "<RetentionRules version=\"1\"><Rule action=\"delete\"><App value=\"" + value + "\"/></Rule><Default action=\"keepForever\"/></RetentionRules>";
	};
	auto rule = [](const std::string& attributes, const std::string& body)
	{
		return "<RetentionRules version=\"1\"><Rule " + attributes + ">" + body + "</Rule><Default action=\"keepForever\"/></RetentionRules>";
	};
	const std::string kind = "<Kind values=\"1\"/>";
	const std::string bad[] = {
		// an ampersand that doesn't start a reference
		app("R&D"), app("R&D;"), app("R&amp D"), app("R&"), app("R&nbsp;D"), app("R&AMP;D"),
		// references to characters that can't be in XML, a null character ends the value early
		app("*&#0;only.exe"), app("*&#x0;only.exe"), app("*&#00;only.exe"), app("*&#x000;only.exe"),
		app("a&#1;b"), app("a&#xB;b"), app("a&#x1F;b"), app("a&#xD800;b"), app("a&#xDFFF;b"), app("a&#xFFFE;b"), app("a&#x110000;b"),
		// references that are not well formed, or only fit after an overflow
		app("a&#;b"), app("a&#x;b"), app("a&#65b"), app("a&#x41b"), app("a&#X41;b"), app("a&#6a;b"), app("a&#x4g;b"), app("a&#4294967361;b"), app("a&#x100000041;b"),
		// the same characters without a reference, and bytes that are not UTF-8
		app("a\x01" "b"), app("a\x1f" "b"), app("a\xff" "b"), app("a\xc0\x80" "b"), app("a\xed\xa0\x80" "b"), app("a\xe2\x82"), app("a<b"),
		// the same in attributes that are not free text
		rule("action=\"delete&#0;keepForever\"", kind),
		rule("action=\"delete\" enabled=\"1&#0;0\"", kind),
		rule("action=\"delete\" match=\"all&#0;any\"", kind),
		rule("action=\"delete\" name=\"a&#0;b\"", kind),
		rule("action=\"delete\"", "<Kind values=\"31&#0;1\"/>"),
		"<RetentionRules version=\"1&#0;2\"><Default action=\"keepForever\"/></RetentionRules>",
		// attribute syntax
		rule("action=delete", kind),
		rule("action=\"delete\"", "<App value=*&#0;only.exe />"),
		rule("action=\"delete\"", "<App value=a.exe />"),
		rule("action=\"delete\"", "<Kind values=\"1\" values=\"31\"/>"),
		rule("action=\"delete\"name=\"x\"", kind),
	};
	int index = 0;
	for (const std::string& b : bad)
	{
		RuleSet x; std::string e;
		bool ok = ParseRules(b, x, e);
		if (ok) printf("  accepted #%d: %s\n", index, b.c_str());
		CHECK(!ok);
		index++;
	}

	struct Good { std::string xml; std::wstring value; };
	const Good good[] = {
		{ app("R&amp;D"), L"R&D" },
		{ app("&lt;a&gt; &quot;b&quot; &apos;c&apos;"), L"<a> \"b\" 'c'" },
		{ app("&#65;&#x42;&#x0043;"), L"ABC" },
		{ app("a&#x9;b&#xA;c&#xD;d"), L"a\tb\nc\rd" },
		{ app("&#xE4;&#x65E5;&#x1F600;"), L"\u00e4\u65e5\U0001F600" },
		{ app("\xc3\xa4\xe6\x97\xa5\xf0\x9f\x98\x80"), L"\u00e4\u65e5\U0001F600" },
		{ app("a>b"), L"a>b" },
		{ app("&amp;#0;"), L"&#0;" },
		{ rule("action='delete'", "<App value='say \"hi\"'/>"), L"say \"hi\"" },
		{ rule("action = \"delete\"", "<App\n\tvalue = \"x.exe\" />"), L"x.exe" },
		{ "\xef\xbb\xbf<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<!-- R&D, &#0; and <App value=\"*\"/> in a comment -->\r\n" + app("x.exe"), L"x.exe" },
	};
	for (const Good& g : good)
	{
		RuleSet x; std::string e;
		bool ok = ParseRules(g.xml, x, e);
		if (!ok) printf("  rejected (%s): %s\n", e.c_str(), g.xml.c_str());
		CHECK(ok);
		if (ok)
		{
			CHECK(x.rules.size() == 1 && x.rules[0].cond.apps == g.value);
		}
	}
}

static void TestNoCleanupWithoutDeletingRules()
{
	Rule blocks = TextRule(TextMode::Contains, L"secret", Action::DontStore);
	RuleSet s;
	s.defaultRule.action = Action::KeepForever;
	s.rules = { blocks };
	CHECK(!s.NeedsCleanupAfterCopy());

	s.rules[0].removeExisting = true;
	CHECK(s.NeedsCleanupAfterCopy());

	Rule keep = TextRule(TextMode::Contains, L"x", Action::KeepForever);
	s.rules = { blocks, keep };
	CHECK(!s.NeedsCleanupAfterCopy());

	// an age limit can't be reached by copying something
	Rule aged = TextRule(TextMode::Contains, L"x", Action::KeepWithLimits);
	aged.limits.useAge = true;
	s.rules = { aged };
	CHECK(!s.NeedsCleanupAfterCopy());
	s.rules[0].limits.useCount = true;
	CHECK(s.NeedsCleanupAfterCopy());
	s.rules[0].enabled = false;
	CHECK(!s.NeedsCleanupAfterCopy());

	s.rules = { blocks };
	s.defaultRule.action = Action::KeepWithLimits;
	s.defaultRule.limits.useSize = true;
	CHECK(s.NeedsCleanupAfterCopy());
}

static void TestCanDeleteClips()
{
	RuleSet s;
	s.defaultRule.action = Action::KeepForever;
	CHECK(!s.CanDeleteClips());

	s.rules = { TextRule(TextMode::Contains, L"secret", Action::DontStore) };
	CHECK(!s.CanDeleteClips());
	s.rules[0].removeExisting = true;
	CHECK(s.CanDeleteClips());
	s.rules[0].enabled = false;
	CHECK(!s.CanDeleteClips());

	// the periodic cleanup is what enforces age limits
	s.rules = { TextRule(TextMode::Contains, L"x", Action::KeepWithLimits) };
	s.rules[0].limits.useAge = true;
	CHECK(s.CanDeleteClips());
	CHECK(!s.NeedsCleanupAfterCopy());

	s.rules.clear();
	s.defaultRule.action = Action::KeepWithLimits;
	s.defaultRule.limits.useAge = true;
	CHECK(s.CanDeleteClips());
}

static void TestStorableText()
{
	CHECK(IsStorableText(L""));
	CHECK(IsStorableText(L"R&D <tag> \"quoted\" \t\r\n \u00e4\u65e5\U0001F600"));
	CHECK(!IsStorableText(L"a\x01" L"b"));
	CHECK(!IsStorableText(std::wstring(1, (wchar_t)0xD800)));
	CHECK(!IsStorableText(std::wstring(1, (wchar_t)0xFFFE)));

	// what the editor lets through comes back unchanged
	RuleSet s;
	s.defaultRule.action = Action::KeepForever;
	Rule r = TextRule(TextMode::Contains, L"R&D &#0; <x> \"q\" 'a' \t\r\n \u00e4\U0001F600", Action::Delete);
	r.name = L"*&#x0;only.exe";
	s.rules = { r };
	RuleSet back; std::string e;
	CHECK(ParseRules(SerializeRules(s), back, e));
	CHECK(back.rules.size() == 1 && back.rules[0].name == r.name && back.rules[0].cond.text == r.cond.text);
}

static Rule ImageRule(bool imagesOnly, Int64 maxMB, bool largestFirst)
{
	Rule r;
	r.cond.useHasImage = true;
	r.imagesOnly = imagesOnly;
	r.limits.useSize = true;
	r.limits.sizeMB = maxMB;
	r.limits.largestFirst = largestFirst;
	return r;
}

static RuleSet OneRule(const Rule& r)
{
	RuleSet s;
	s.rules.push_back(r);
	s.defaultRule.action = Action::KeepForever;
	return s;
}

static void TestLargestFirst()
{
	const Int64 MB = 1024 * 1024;
	std::vector<ClipFacts> clips = {
		Clip(1, {L"PNG"}, 10, 9 * MB),			// the newest one, and the largest
		Clip(2, {L"PNG"}, 20, 2 * MB),
		Clip(3, {L"PNG"}, 30, 5 * MB),
		Clip(4, {L"CF_TEXT"}, 40, 50 * MB),		// not matched by the rule
		Clip(5, {L"PNG"}, 50, 2 * MB),
		Clip(6, {L"PNG"}, 60, 3 * MB),
	};

	Plan p = ComputePlan(OneRule(ImageRule(false, 13, true)), clips, NOW, nullptr, false);
	CHECK(p.decisions[0].verdict == Verdict::Keep);
	CHECK(p.decisions[1].verdict == Verdict::Keep);
	CHECK(p.decisions[2].verdict == Verdict::Delete && p.decisions[2].reason == Reason::LargestFirst);
	CHECK(p.decisions[2].value == 21 * MB && p.decisions[2].limit == 13 * MB);
	CHECK(p.decisions[3].reason == Reason::KeepForever);
	CHECK(p.decisions[4].verdict == Verdict::Keep);		// exactly at the limit after two clips
	CHECK(p.decisions[5].verdict == Verdict::Delete && p.decisions[5].value == 16 * MB);
	CHECK(p.deleteCount == 2 && p.deleteBytes == 8 * MB && p.perRule[0].deletes == 2 && p.perRule[0].matches == 5);

	// nothing happens at the limit
	CHECK(ComputePlan(OneRule(ImageRule(false, 21, true)), clips, NOW, nullptr, false).deleteCount == 0);

	// same size: the one that was not used for longest goes first
	p = ComputePlan(OneRule(ImageRule(false, 11, true)), clips, NOW, nullptr, false);
	CHECK(p.decisions[4].verdict == Verdict::Delete && p.decisions[1].verdict == Verdict::Keep);
	clips[4].used = NOW - 1;
	p = ComputePlan(OneRule(ImageRule(false, 11, true)), clips, NOW, nullptr, false);
	CHECK(p.decisions[4].verdict == Verdict::Keep && p.decisions[1].verdict == Verdict::Delete);

	// the newest clip only goes if it is too large on its own
	p = ComputePlan(OneRule(ImageRule(false, 9, true)), clips, NOW, nullptr, false);
	CHECK(p.decisions[0].verdict == Verdict::Keep && p.deleteCount == 4);
	p = ComputePlan(OneRule(ImageRule(false, 8, true)), clips, NOW, nullptr, false);
	CHECK(p.decisions[0].verdict == Verdict::Delete && p.deleteCount == 5);

	// clips removed by the other limits don't count for the total size
	Rule counted = ImageRule(false, 16, true);
	counted.limits.useCount = true; counted.limits.count = 3;
	p = ComputePlan(OneRule(counted), clips, NOW, nullptr, false);
	CHECK(p.decisions[4].reason == Reason::CountLimit && p.decisions[5].reason == Reason::CountLimit);
	CHECK(p.decisions[2].verdict == Verdict::Keep && p.deleteCount == 2);

	// protected clips are neither chosen nor counted
	clips[2].protection = Protection::CopyBuffer;
	p = ComputePlan(OneRule(ImageRule(false, 16, true)), clips, NOW, nullptr, false);
	CHECK(p.decisions[2].verdict == Verdict::Protected && p.decisions[2].reason == Reason::ProtectedCopyBuffer);
	CHECK(p.deleteCount == 0);

	// every rule has its own limit
	RuleSet two = OneRule(ImageRule(false, 9, true));
	two.rules[0].cond.useSize = true; two.rules[0].cond.sizeA = 4;
	two.rules.push_back(ImageRule(false, 5, true));
	p = ComputePlan(two, clips, NOW, nullptr, false);
	CHECK(p.perRule[0].deletes == 0 && p.perRule[1].deletes == 1 && p.decisions[5].verdict == Verdict::Delete);
}

static void TestImagesOnly()
{
	const Int64 MB = 1024 * 1024;
	std::vector<ClipFacts> clips = {
		Clip(1, {L"CF_UNICODETEXT", L"HTML Format", L"CF_DIB"}, 10 * DAY, 4 * MB + 100),
		Clip(2, {L"CF_DIB", L"PNG"}, 10 * DAY, 4 * MB),
		Clip(3, {L"CF_UNICODETEXT"}, 10 * DAY, 4 * MB),
		Clip(4, {L"CF_HDROP", L"CF_DIBV5"}, 10 * DAY, 4 * MB + 100),
	};
	CHECK(!clips[0].onlyImage && clips[1].onlyImage && !clips[2].onlyImage && !clips[3].onlyImage);
	CHECK(IsImageFormat(L"png") && IsImageFormat(L"CF_DIB") && !IsImageFormat(L"HTML Format"));

	Rule del;
	del.action = Action::Delete;
	del.imagesOnly = true;
	del.cond.useAge = true;
	Plan p = ComputePlan(OneRule(del), clips, NOW, nullptr, false);
	CHECK(p.decisions[0].verdict == Verdict::RemoveImages && p.decisions[0].reason == Reason::DeleteRule);
	CHECK(p.decisions[1].verdict == Verdict::Delete);		// nothing would be left of it
	CHECK(p.decisions[2].verdict == Verdict::Keep && p.decisions[2].reason == Reason::NoImage);
	CHECK(p.decisions[3].verdict == Verdict::RemoveImages);
	CHECK(p.deleteCount == 1 && p.deleteBytes == 4 * MB);
	CHECK(p.imageRemovalCount == 2 && p.imageRemovalBytes == 8 * MB);
	CHECK(p.perRule[0].matches == 4 && p.perRule[0].deletes == 1 && p.perRule[0].imageRemovals == 2);

	// without the option whole clips go
	del.imagesOnly = false;
	p = ComputePlan(OneRule(del), clips, NOW, nullptr, false);
	CHECK(p.deleteCount == 4 && p.imageRemovalCount == 0);

	// only image bytes count for the total size, 12 MB are exactly at the limit
	CHECK(ComputePlan(OneRule(ImageRule(true, 12, false)), clips, NOW, nullptr, false).imageRemovalCount == 0);
	CHECK(ComputePlan(OneRule(ImageRule(false, 12, false)), clips, NOW, nullptr, false).deleteCount == 1);

	// clips without an image don't use up a count limit
	RuleSet s;
	s.defaultRule.imagesOnly = true;
	s.defaultRule.limits.useCount = true; s.defaultRule.limits.count = 2;
	std::swap(clips[0], clips[2]);
	p = ComputePlan(s, clips, NOW, nullptr, false);
	CHECK(p.decisions[0].reason == Reason::NoImage);
	CHECK(p.decisions[1].verdict == Verdict::Keep && p.decisions[2].verdict == Verdict::Keep);
	CHECK(p.decisions[3].verdict == Verdict::RemoveImages);

	// the formats have to be known, without them nothing is touched
	CHECK(s.NeedsStats() && s.CanDeleteClips() && s.NeedsCleanupAfterCopy());
	Rule byApp;
	byApp.action = Action::Delete;
	byApp.cond.useApp = true; byApp.cond.apps = L"*";
	CHECK(!OneRule(byApp).NeedsStats());
	byApp.imagesOnly = true;
	CHECK(OneRule(byApp).NeedsStats());
	clips[3].statsValid = false;
	CHECK(ComputePlan(s, clips, NOW, nullptr, false).decisions[3].verdict == Verdict::Unknown);
}

static void TestImageXml()
{
	std::string e;
	RuleSet x;
	RuleSet s = OneRule(ImageRule(true, 1024, true));
	s.defaultRule.action = Action::KeepWithLimits;
	s.defaultRule.limits.useCount = true;
	s.defaultRule.imagesOnly = true;
	CHECK(ParseRules(SerializeRules(s), x, e));
	CHECK(x.rules.size() == 1 && x.rules[0].imagesOnly && x.rules[0].limits.largestFirst && x.rules[0].limits.sizeMB == 1024);
	CHECK(x.defaultRule.imagesOnly && !x.defaultRule.limits.largestFirst);
	CHECK(SerializeRules(x) == SerializeRules(s));

	// a leftover of another action is not written
	s.rules[0].action = Action::KeepForever;
	CHECK(ParseRules(SerializeRules(s), x, e) && !x.rules[0].imagesOnly);

	const char* cond = "<ContainsImage value=\"1\" />";
	auto parse = [&](const std::string& rule) { return ParseRules("<RetentionRules version=\"1\">" + rule + "<Default action=\"keepForever\" /></RetentionRules>", x, e); };
	const std::string limits = std::string("<Rule action=\"keepWithLimits\" imagesOnly=\"1\">") + cond + "<Limits ";
	CHECK(parse(limits + "maxSizeMB=\"5\" sizeOrder=\"largest\" /></Rule>") && x.rules[0].limits.largestFirst);
	CHECK(parse(limits + "maxSizeMB=\"5\" sizeOrder=\"oldest\" /></Rule>") && !x.rules[0].limits.largestFirst);
	CHECK(parse(limits + "maxSizeMB=\"5\" /></Rule>") && !x.rules[0].limits.largestFirst);
	CHECK(!parse(limits + "maxSizeMB=\"5\" sizeOrder=\"Largest\" /></Rule>"));
	CHECK(!parse(limits + "maxCount=\"5\" sizeOrder=\"largest\" /></Rule>"));		// without a size limit
	CHECK(parse(std::string("<Rule action=\"delete\" imagesOnly=\"0\">") + cond + "</Rule>") && !x.rules[0].imagesOnly);
	CHECK(!parse(std::string("<Rule action=\"delete\" imagesOnly=\"yes\">") + cond + "</Rule>"));
	CHECK(!parse(std::string("<Rule action=\"delete\" imagesonly=\"1\">") + cond + "</Rule>"));
	CHECK(!parse(std::string("<Rule action=\"dontStore\" removeExisting=\"1\" imagesOnly=\"1\">") + cond + "</Rule>"));
	CHECK(!parse(std::string("<Rule action=\"keepForever\" imagesOnly=\"1\">") + cond + "</Rule>"));
}

static int Number(sqlite3* db, const char* sql)
{
	int n = -1;
	sqlite3_exec(db, sql, [](void* p, int, char** v, char**) { *(int*)p = v[0] ? atoi(v[0]) : -2; return 0; }, &n, NULL);
	return n;
}

static void TestRemoveImagesFromDb()
{
	TempDb db;
	TempDb::Run(db.a,
		"INSERT INTO Main(lID, lDate, mText, lShortCut, lDontAutoDelete, bIsGroup, lParentID, clipOrder, lastPasteDate, stickyClipOrder, stickyClipGroupOrder) VALUES"
		"(3, 1000, 'three', 0, 0, 0, -1, 3, 1000, -2147483647, -2147483647),"
		"(4, 1000, 'four', 0, 0, 0, -1, 4, 1000, -2147483647, -2147483647);"
		"UPDATE Main SET CRC = 100 + lID;"
		"INSERT INTO Data(lParentID, strClipBoardFormat, ooData) VALUES"
		"(1, 'CF_TEXT', 'text'), (1, 'HTML Format', 'html'), (1, 'CF_DIB', zeroblob(500)), (1, 'cf_dibv5', zeroblob(300)), (1, 'PNG', zeroblob(200)), (1, 'CF_BITMAP', zeroblob(7)),"
		"(2, 'CF_DIB', zeroblob(400)), (3, 'CF_TEXT', 'text'), (3, 'PNG', zeroblob(50)), (4, 'CF_TEXT', 'text'), (4, 'PNG', zeroblob(60));"
		"INSERT INTO CopyBuffers(lClipID, lCopyBuffer) VALUES(4, 0), (-1, 1);");

	std::string err;
	CHECK(RefreshStats(db.a, err));
	Int64 version = 0;
	CHECK(DataVersion(db.a, version, err));
	std::vector<ClipFacts> clips;
	CHECK(LoadClips(db.a, true, clips, err));
	CHECK(clips.size() == 4);
	CHECK(clips[0].id == 4 && clips[0].protection == Protection::CopyBuffer);
	CHECK(clips[3].id == 1 && clips[3].imageSize == 1007 && clips[3].size == 1015 && !clips[3].onlyImage);
	CHECK(clips[2].id == 2 && clips[2].imageSize == 400 && clips[2].onlyImage);
	CHECK(clips[1].protection == Protection::None);

	Rule r;
	r.action = Action::Delete;
	r.imagesOnly = true;
	r.cond.useHasImage = true;
	const RuleSet rules = OneRule(r);
	const Plan p = ComputePlan(rules, clips, NOW, nullptr, false);
	std::vector<int> ids, imageIds;
	for (const Decision& d : p.decisions)
	{
		if (d.verdict == Verdict::Delete) ids.push_back(clips[d.clip].id);
		if (d.verdict == Verdict::RemoveImages) imageIds.push_back(clips[d.clip].id);
	}
	CHECK(ids == std::vector<int>{ 2 } && (imageIds == std::vector<int>{ 3, 1 }));

	// a clip that got into a copy buffer or was pinned is left alone, whatever the caller asks for
	imageIds.push_back(4);
	CHECK(DeleteClips(db.a, version, ids, imageIds, nullptr, err) == DeleteResult::Done);
	CHECK((imageIds == std::vector<int>{ 3, 1 }));
	CHECK(Number(db.b, "SELECT COUNT(*) FROM Main") == 3);
	CHECK(Number(db.b, "SELECT COUNT(*) FROM Data WHERE lParentID = 1") == 2);
	CHECK(Number(db.b, "SELECT COUNT(*) FROM Data WHERE lParentID = 1 AND strClipBoardFormat IN ('CF_TEXT', 'HTML Format')") == 2);
	CHECK(Number(db.b, "SELECT COUNT(*) FROM Data WHERE lParentID = 4") == 2);
	// the next copy of the same thing must be stored as a new clip
	CHECK(Number(db.b, "SELECT COUNT(*) FROM Main WHERE CRC IN (101, 103)") == 0);
	CHECK(Number(db.b, "SELECT CRC FROM Main WHERE lID = 4") == 104);

	// the changed clips are measured again and are not touched a second time
	CHECK(RefreshStats(db.a, err) && LoadClips(db.a, true, clips, err));
	CHECK(clips.size() == 3 && !clips[2].hasImage && clips[2].imageSize == 0 && clips[2].size == 8);
	const Plan again = ComputePlan(rules, clips, NOW, nullptr, false);
	CHECK(again.deleteCount == 0 && again.imageRemovalCount == 0);
}

static void TestRemoveImagesIsAtomic()
{
	TempDb db;
	TempDb::Run(db.a,
		"UPDATE Main SET CRC = 5;"
		"INSERT INTO Data(lParentID, strClipBoardFormat, ooData) VALUES(1, 'CF_TEXT', 'text'), (1, 'PNG', zeroblob(50)), (2, 'CF_TEXT', 'text');"
		"CREATE TRIGGER fail_crc BEFORE UPDATE OF CRC ON Main BEGIN SELECT RAISE(ABORT, 'no'); END;");
	std::string err;
	Int64 version = 0;
	CHECK(DataVersion(db.a, version, err));

	std::vector<int> ids = { 2 }, imageIds = { 1 };
	CHECK(DeleteClips(db.a, version, ids, imageIds, nullptr, err) == DeleteResult::Failed);
	CHECK(ids.empty() && imageIds.empty() && sqlite3_get_autocommit(db.a) != 0);
	CHECK(Number(db.b, "SELECT COUNT(*) FROM Main") == 2 && Number(db.b, "SELECT COUNT(*) FROM Data") == 3);

	TempDb::Run(db.b, "DROP TRIGGER fail_crc");
	ids = { 2 }; imageIds = { 1 };
	CHECK(DeleteClips(db.a, version, ids, imageIds, nullptr, err) == DeleteResult::Changed);
	CHECK(imageIds.empty() && Number(db.b, "SELECT COUNT(*) FROM Data") == 3);
}

int main()
{
	TestCanDeleteClips(); TestStorableText();
	TestLargestFirst(); TestImagesOnly(); TestImageXml(); TestRemoveImagesFromDb(); TestRemoveImagesIsAtomic();
	TestXmlAttributeValues(); TestNoCleanupWithoutDeletingRules();
	TestCleanupAfterCopy();
	TestXmlStructure(); TestSchemaKeepsStats();
	TestUnreadableText(); TestInterruptedTextRead(); TestXmlValidation();
	TestDeleteClips(); TestNoDeleteWhileClipIsWritten(); TestCancelWhileLocked();
	TestClassify(); TestMeasure(); TestXml(); TestXmlCharacters(); TestLegacy(); TestExample(); TestLimits(); TestMatching(); TestCapture(); TestDb();
	TestXmlBooleans(); TestLongText(); TestCaptureUndecidable(); TestCaptureOrAge(); TestUnknownOrigin();
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
