#pragma once

#include <algorithm>
#include <climits>
#include <deque>

// Protected by CQPasteWnd::m_CritSection together with the SQL and row cache.
// The single loader keeps its request at the front until it finishes, so
// repeated display callbacks are covered even while SQLite is running.
class QuickPasteLoadQueue
{
public:
	enum class Kind { FirstPage, Prefetch, SelectAll };

	struct Request
	{
		int offset;
		int count;
		Kind kind;
		unsigned generation;
	};

	void Clear()
	{
		++m_generation;
		m_requests.clear();
	}

	void StartSearch(int pageSize)
	{
		Clear();
		// Preserve the old first-page LIMIT of (pageSize + 2) - (-1).
		const int rows = (std::min)((std::max)(pageSize, 0), INT_MAX - 3);
		m_requests.push_back({ 0, rows + 3, Kind::FirstPage, m_generation });
	}

	void DiscardPrefetch()
	{
		if (m_requests.empty())
			return;

		// Hiding a retained list must not interrupt its initial count or Ctrl+A.
		if (m_requests.front().kind == Kind::Prefetch)
			Clear();
		else
			m_requests.resize(1);
	}

	bool QueueRow(int row, int top, int pageSize, int itemCount)
	{
		if (row < 0 || row >= itemCount)
			return false;

		for (const auto& request : m_requests)
		{
			if (row >= request.offset && row - request.offset < request.count)
				return false;
		}

		// UI Automation can request any row, including rows before the viewport.
		// Never derive a zero or negative SQLite LIMIT from a distant top index.
		const long long end = top + 2LL * pageSize;
		const int batchSize = 200;
		int offset = row;
		int count;
		if (top >= 0 && row >= top && row < end)
		{
			count = static_cast<int>((std::min<long long>)(end, itemCount)) - row;
		}
		else
		{
			// Align off-screen requests so forward and reverse walks share batches.
			offset = row - row % batchSize;
			count = (std::min)(batchSize, itemCount - offset);
		}
		m_requests.push_back({ offset, count, Kind::Prefetch, m_generation });
		return true;
	}

	void QueueAll(int itemCount)
	{
		if (itemCount <= 0)
			return;

		// An explicit full load supersedes all queued display requests.
		Clear();
		m_requests.push_back({ 0, itemCount, Kind::SelectAll, m_generation });
	}

	bool Next(Request& request) const
	{
		if (m_requests.empty())
			return false;
		request = m_requests.front();
		return true;
	}

	bool IsCurrent(unsigned generation) const { return generation == m_generation; }

	bool Finish(const Request& request)
	{
		// A replacement search can have exactly the same first-page bounds.
		if (!IsCurrent(request.generation))
			return false;
		m_requests.pop_front();
		return true;
	}

private:
	unsigned m_generation = 0;
	std::deque<Request> m_requests;
};
