#pragma once

#include "sqlite/sqlite3mc_amalgamation.h"
#include <memory>
#include <string>
#include <vector>

namespace ImageBudget
{
	struct Change
	{
		int clipId;
		bool removed;
	};

	namespace detail
	{
		// Use the same predicate for ranking and deletion. Unknown formats stay.
		constexpr char imageFilter[] =
			"strClipBoardFormat COLLATE NOCASE IN ('CF_DIB','CF_DIBV5','CF_BITMAP','PNG')";

		struct SqlError { int code; };

		inline void Check(int rc)
		{
			if (rc != SQLITE_OK)
				throw SqlError{ rc };
		}

		class Statement
		{
		public:
			Statement(sqlite3* db, const std::string& sql)
			{
				sqlite3_stmt* stmt = nullptr;
				Check(sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr));
				m_stmt.reset(stmt);
			}

			void Bind(int index, int value) { Check(sqlite3_bind_int(m_stmt.get(), index, value)); }
			sqlite3_int64 Value(int column) const { return sqlite3_column_int64(m_stmt.get(), column); }

			bool Next()
			{
				const int rc = sqlite3_step(m_stmt.get());
				if (rc != SQLITE_ROW && rc != SQLITE_DONE)
					throw SqlError{ rc };
				return rc == SQLITE_ROW;
			}

			void Run(int id)
			{
				Bind(1, id);
				if (Next())
					throw SqlError{ SQLITE_ERROR };
				Check(sqlite3_reset(m_stmt.get()));
			}

		private:
			std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> m_stmt{ nullptr, sqlite3_finalize };
		};

		inline std::vector<int> Select(sqlite3* db, sqlite3_int64 budget, int maxClips, int lastAddedId)
		{
			// Use the live payload size. MainDeletes can still own large, unreachable
			// blobs, and the file may contain free pages even after cleanup.
			Statement total(db, "SELECT COALESCE(SUM(length(d.ooData)), 0) "
				"FROM Data d JOIN Main m ON m.lID = d.lParentID");
			if (!total.Next() || total.Value(0) <= budget)
				return {};

			const sqlite3_int64 excess = total.Value(0) - budget;
			// Main and its formats are saved separately. Leave the newest and
			// recently changed clips alone, including the duplicate-check cache.
			Statement candidates(db, std::string(
				"SELECT m.lID, SUM(length(d.ooData)) AS imageBytes "
				"FROM Main m JOIN Data d ON d.lParentID = m.lID "
				"WHERE m.bIsGroup = 0 AND m.lParentID <= 0 AND m.lDontAutoDelete = 0 "
				"AND m.lShortCut = 0 AND COALESCE(m.globalShortCut, 0) = 0 "
				"AND COALESCE(m.MoveToGroupShortCut, 0) = 0 AND COALESCE(m.GlobalMoveToGroupShortCut, 0) = 0 "
				"AND COALESCE(m.QuickPasteText, '') = '' "
				"AND m.stickyClipOrder = -2147483647 AND m.stickyClipGroupOrder = -2147483647 "
				"AND m.lID BETWEEN 1 AND 2147483647 AND m.lID <> ?1 "
				"AND m.lID <> (SELECT MAX(lID) FROM Main) "
				"AND m.lID <> (SELECT lID FROM Main WHERE bIsGroup = 0 ORDER BY clipOrder DESC, lID DESC LIMIT 1) "
				"AND m.lDate < unixepoch() - 60 AND m.lastPasteDate < unixepoch() - 60 "
				"AND NOT EXISTS (SELECT 1 FROM CopyBuffers b WHERE b.lClipID = m.lID) "
				"AND d.") + imageFilter +
				" GROUP BY m.lID HAVING imageBytes > 0 "
				"ORDER BY imageBytes DESC, m.lastPasteDate, m.lID LIMIT ?2");
			candidates.Bind(1, lastAddedId);
			candidates.Bind(2, maxClips);

			std::vector<int> ids;
			sqlite3_int64 bytes = 0;
			// Bound write transactions, but allow a single oversized screenshot.
			constexpr sqlite3_int64 batchBytes = 64LL * 1024 * 1024;
			while (bytes < excess && candidates.Next())
			{
				if (!ids.empty() && candidates.Value(1) > batchBytes - bytes)
					break;
				ids.push_back(static_cast<int>(candidates.Value(0)));
				bytes += candidates.Value(1);
			}
			return ids;
		}
	}

	// A deferred transaction keeps the ranking and writes on the same snapshot.
	// If another writer wins the race, roll back and retry on the next idle pass.
	inline int Trim(sqlite3* db, sqlite3_int64 budgetBytes, int maxClips, int lastAddedId,
		std::vector<Change>& changes)
	{
		using namespace detail;
		changes.clear();
		if (budgetBytes <= 0 || maxClips <= 0)
			return SQLITE_OK;

		int rc = sqlite3_exec(db, "BEGIN", nullptr, nullptr, nullptr);
		if (rc != SQLITE_OK)
			return rc;

		try
		{
			const auto ids = Select(db, budgetBytes, maxClips, lastAddedId);
			if (!ids.empty())
			{
				Statement strip(db, std::string("DELETE FROM Data WHERE lParentID = ? AND ") + imageFilter);
				Statement removeEmpty(db, "DELETE FROM Main WHERE lID = ?1 "
					"AND NOT EXISTS (SELECT 1 FROM Data WHERE lParentID = ?1)");
				// A fresh copy of the original must not match the stripped clip.
				Statement invalidate(db, "UPDATE Main SET CRC = NULL WHERE lID = ?");
				for (int id : ids)
				{
					strip.Run(id);
					removeEmpty.Run(id);
					const bool removed = sqlite3_changes(db) != 0;
					if (!removed)
						invalidate.Run(id);
					changes.push_back({ id, removed });
				}
			}
			Check(sqlite3_exec(db, "COMMIT", nullptr, nullptr, nullptr));
			return SQLITE_OK;
		}
		catch (const SqlError& error)
		{
			rc = error.code;
		}
		catch (const std::bad_alloc&)
		{
			rc = SQLITE_NOMEM;
		}

		sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
		changes.clear();
		return rc;
	}
}
