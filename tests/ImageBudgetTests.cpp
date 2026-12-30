// g++ -std=c++17 tests/ImageBudgetTests.cpp -lsqlite3 -o image-budget-tests
#undef NDEBUG
#include <cassert>
#include <string>
#include <vector>
#include "../src/ImageBudget.h"

struct History
{
	sqlite3* db = nullptr;
	std::vector<ImageBudget::Change> changes;

	void Exec(const std::string& sql)
	{
		assert(sqlite3_exec(db, sql.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK);
	}

	int Scalar(const char* sql)
	{
		sqlite3_stmt* stmt = nullptr;
		assert(sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK);
		assert(sqlite3_step(stmt) == SQLITE_ROW);
		const int value = sqlite3_column_int(stmt, 0);
		assert(sqlite3_finalize(stmt) == SQLITE_OK);
		return value;
	}

	explicit History(int clips)
	{
		assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
		Exec(R"(
			CREATE TABLE Main(lID INTEGER PRIMARY KEY AUTOINCREMENT, lDate INTEGER, mText TEXT,
				lShortCut INTEGER, lDontAutoDelete INTEGER, CRC INTEGER, bIsGroup INTEGER, lParentID INTEGER,
				QuickPasteText TEXT, clipOrder REAL, clipGroupOrder REAL, globalShortCut INTEGER,
				lastPasteDate INTEGER, stickyClipOrder REAL, stickyClipGroupOrder REAL,
				MoveToGroupShortCut INTEGER, GlobalMoveToGroupShortCut INTEGER);
			CREATE TABLE Data(lID INTEGER PRIMARY KEY AUTOINCREMENT, lParentID INTEGER, strClipBoardFormat TEXT, ooData BLOB);
			CREATE TABLE Types(lID INTEGER PRIMARY KEY AUTOINCREMENT, TypeText TEXT);
			CREATE TABLE CopyBuffers(lID INTEGER PRIMARY KEY AUTOINCREMENT, lClipID INTEGER, lCopyBuffer INTEGER);
			CREATE TABLE MainDeletes(clipID INTEGER, modifiedDate);
			CREATE TRIGGER delete_data_trigger BEFORE DELETE ON Main BEGIN
				INSERT INTO MainDeletes VALUES(old.lID, datetime('now'));
			END;
			CREATE TRIGGER MainDeletes_delete_data_trigger BEFORE DELETE ON MainDeletes BEGIN
				DELETE FROM CopyBuffers WHERE lClipID = old.clipID;
				DELETE FROM Data WHERE lParentID = old.clipID;
			END;
		)");
		for (int id = 1; id <= clips; ++id)
		{
			const auto n = std::to_string(id);
			Exec("INSERT INTO Main VALUES(" + n + ",1,'clip',0,0,123,0,-1,''," + n + ",0,0,1,-2147483647,-2147483647,0,0)");
		}
	}

	~History() { assert(sqlite3_close(db) == SQLITE_OK); }

	void Trim(sqlite3_int64 budget, int limit = 100, int lastAdded = -1)
	{
		changes.clear();
		assert(ImageBudget::Trim(db, budget, limit, lastAdded, changes) == SQLITE_OK);
		assert(sqlite3_get_autocommit(db));
	}
};

static void TestBudgetAndFormats()
{
	History h(4);
	h.Exec(R"(
		INSERT INTO Data VALUES
			(NULL,1,'CF_DIB',zeroblob(30)), (NULL,1,'PNG',zeroblob(30)),
			(NULL,1,'CF_UNICODETEXT',X'61006200'), (NULL,1,'HTML Format',X'3132'),
			(NULL,2,'CF_DIBV5',zeroblob(50)), (NULL,2,'Rich Text Format',zeroblob(80)),
			(NULL,3,'CF_BITMAP',zeroblob(40)), (NULL,4,'CF_TEXT',X'41'),
			(NULL,99,'PNG',zeroblob(500));
		INSERT INTO MainDeletes VALUES(99,datetime('now'));
	)");
	// Live payload is exactly 237 bytes. A truncated 64-bit budget would be 1.
	for (sqlite3_int64 budget : { -1LL, 0LL, 237LL, 238LL, 4294967297LL })
	{
		h.Trim(budget);
		assert(h.changes.empty());
	}
	h.Trim(1, 0);
	assert(h.changes.empty());
	h.Trim(1, -1);
	assert(h.changes.empty());
	assert(h.Scalar("SELECT COUNT(*) FROM Data") == 9);

	// Clip 1 has the largest combined image payload. Clip 2 has more total data.
	h.Trim(236);
	assert(h.changes.size() == 1 && h.changes[0].clipId == 1 && !h.changes[0].removed);
	assert(h.Scalar("SELECT CRC IS NULL FROM Main WHERE lID=1"));
	assert(h.Scalar("SELECT COUNT(*) FROM Data WHERE lParentID=1") == 2);
	assert(h.Scalar("SELECT ooData=X'61006200' FROM Data WHERE strClipBoardFormat='CF_UNICODETEXT'"));
	assert(h.Scalar("SELECT ooData=X'3132' FROM Data WHERE strClipBoardFormat='HTML Format'"));
	h.Trim(177);
	assert(h.changes.empty());
	h.Trim(1, 1);
	assert(h.changes.size() == 1 && h.changes[0].clipId == 2 && !h.changes[0].removed);
	h.Trim(1);
	assert(h.changes.size() == 1 && h.changes[0].clipId == 3 && h.changes[0].removed);
	assert(h.Scalar("SELECT COUNT(*) FROM Main WHERE lID=3") == 0);
	assert(h.Scalar("SELECT COUNT(*) FROM MainDeletes WHERE clipID=3") == 1);
	h.Exec("DELETE FROM MainDeletes");
	assert(h.Scalar("SELECT COUNT(*) FROM Data") == 4);
	h.Trim(1);
	assert(h.changes.empty()); // Only non-image payload remains.
}

static void TestTiesAndProtections()
{
	History h(20);
	h.Exec(R"(
		INSERT INTO Data SELECT NULL,lID,'PNG',zeroblob(10) FROM Main;
		UPDATE Main SET bIsGroup=1 WHERE lID=1;
		UPDATE Main SET lParentID=1 WHERE lID=2;
		UPDATE Main SET lShortCut=1 WHERE lID=3;
		UPDATE Main SET lDontAutoDelete=1 WHERE lID=4;
		UPDATE Main SET stickyClipOrder=1 WHERE lID=5;
		UPDATE Main SET stickyClipGroupOrder=1 WHERE lID=6;
		UPDATE Main SET QuickPasteText='saved' WHERE lID=7;
		INSERT INTO CopyBuffers VALUES(NULL,8,1);
		UPDATE Main SET clipOrder=100 WHERE lID=10;
		UPDATE Main SET lDate=strftime('%s','now') WHERE lID=11;
		UPDATE Main SET lastPasteDate=strftime('%s','now') WHERE lID=12;
		UPDATE Main SET lastPasteDate=5 WHERE lID=13;
		UPDATE Main SET lastPasteDate=3 WHERE lID IN (14,15);
		UPDATE Main SET lastPasteDate=8 WHERE lID=16;
		UPDATE Main SET globalShortCut=1 WHERE lID=17;
		UPDATE Main SET MoveToGroupShortCut=42 WHERE lID=18;
		UPDATE Main SET GlobalMoveToGroupShortCut=1 WHERE lID=19;
	)");
	// 9 is the last addition, 10 the top clip, 20 the highest ID.
	h.Trim(1, 100, 9);
	assert(h.changes.size() == 4);
	assert(h.changes[0].clipId == 14 && h.changes[1].clipId == 15);
	assert(h.changes[2].clipId == 13 && h.changes[3].clipId == 16);
	h.Trim(1, 100, 9);
	assert(h.changes.empty());
	assert(h.Scalar("SELECT COUNT(*) FROM Main") == 16);
	assert(h.Scalar("SELECT COUNT(*) FROM Data d JOIN Main m ON m.lID=d.lParentID") == 16);
}

static void TestBatchSize()
{
	History h(5);
	h.Exec(R"(
		INSERT INTO Data VALUES
			(NULL,1,'png',zeroblob(64*1024*1024+1)),
			(NULL,2,'CF_DIB',zeroblob(32*1024*1024)),
			(NULL,3,'PNG',zeroblob(32*1024*1024)),
			(NULL,4,'CF_BITMAP',zeroblob(2)),
			(NULL,5,'CF_TEXT',X'41');
	)");
	h.Trim(1);
	assert(h.changes.size() == 1 && h.changes[0].clipId == 1);
	h.Trim(1);
	assert(h.changes.size() == 2 && h.changes[0].clipId == 2 && h.changes[1].clipId == 3);
	h.Trim(1);
	assert(h.changes.size() == 1 && h.changes[0].clipId == 4);
}

static void TestRollback()
{
	History h(3);
	h.Exec(R"(
		INSERT INTO Data VALUES (NULL,1,'PNG',zeroblob(80)), (NULL,1,'CF_TEXT',X'41'), (NULL,2,'PNG',zeroblob(60));
		CREATE TRIGGER reject_delete BEFORE DELETE ON Main WHEN old.lID=2 BEGIN
			SELECT RAISE(ABORT,'simulated failure on second clip');
		END;
	)");
	assert(ImageBudget::Trim(h.db, 1, 100, -1, h.changes) != SQLITE_OK);
	assert(sqlite3_get_autocommit(h.db) && h.changes.empty());
	assert(h.Scalar("SELECT COUNT(*) FROM Main WHERE CRC=123") == 3);
	assert(h.Scalar("SELECT COUNT(*) FROM Data") == 3);
	assert(h.Scalar("SELECT COUNT(*) FROM MainDeletes") == 0);
	// A failed BEGIN must leave a transaction owned by the caller intact.
	h.Exec("BEGIN");
	assert(ImageBudget::Trim(h.db, 1, 100, -1, h.changes) != SQLITE_OK);
	assert(!sqlite3_get_autocommit(h.db) && h.changes.empty());
	h.Exec("ROLLBACK");
}

int main()
{
	TestBudgetAndFormats();
	TestTiesAndProtections();
	TestBatchSize();
	TestRollback();
}
