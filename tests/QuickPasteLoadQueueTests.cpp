// g++ -std=c++17 tests/QuickPasteLoadQueueTests.cpp -o queue-tests
#undef NDEBUG // Keep the checks active in release builds.
#include <cassert>
#include <climits>
#include <vector>
#include "../src/QuickPasteLoadQueue.h"

using Queue = QuickPasteLoadQueue;

static Queue::Request Front(const Queue& queue, int offset, int count, bool first = false)
{
	Queue::Request request{};
	assert(queue.Next(request));
	assert(request.offset == offset && request.count == count);
	assert((request.kind == Queue::Kind::FirstPage) == first);
	return request;
}

static void TestRanges()
{
	Queue queue;
	assert(!queue.QueueRow(-1, 0, 7, 1000));
	assert(!queue.QueueRow(1000, 0, 7, 1000));
	assert(!queue.QueueRow(0, 0, 7, 0));
	assert(queue.QueueRow(10, 0, 7, 1000));
	auto visible = Front(queue, 10, 4);
	assert(!queue.QueueRow(13, 0, 7, 1000));
	assert(queue.QueueRow(14, 0, 7, 1000)); // Exclusive end of [10, 14).
	assert(!queue.QueueRow(161, 0, 7, 1000));
	assert(queue.Finish(visible));
	assert(queue.Finish(Front(queue, 0, 200)));
	assert(queue.QueueRow(201, 990, 7, 1000)); // Above the viewport.
	assert(queue.Finish(Front(queue, 200, 200)));
	assert(queue.QueueRow(998, 0, 0, 999));
	assert(queue.Finish(Front(queue, 800, 199)));
	assert(queue.QueueRow(INT_MAX - 1, INT_MAX - 2, INT_MAX, INT_MAX));
	assert(queue.Finish(Front(queue, INT_MAX - 1, 1)));
	queue.StartSearch(INT_MAX);
	assert(queue.Finish(Front(queue, 0, INT_MAX, true)));
}

static void TestReplacementAndHide()
{
	Queue queue;
	queue.StartSearch(0);
	auto old = Front(queue, 0, 3, true);
	assert(queue.QueueRow(240, 0, 0, 500));
	queue.StartSearch(0);
	assert(!queue.IsCurrent(old.generation) && !queue.Finish(old));
	auto current = Front(queue, 0, 3, true);
	assert(queue.QueueRow(240, 0, 0, 500));
	queue.DiscardPrefetch(); // Hiding a retained search must keep the count query.
	assert(queue.IsCurrent(current.generation));
	assert(queue.Finish(Front(queue, 0, 3, true)));
	queue.QueueAll(0);
	assert(!queue.Next(old));
	assert(queue.QueueRow(400, 0, 7, 500));
	auto pending = Front(queue, 400, 100);
	queue.QueueAll(500);
	assert(!queue.Finish(pending));
	queue.DiscardPrefetch();
	assert(Front(queue, 0, 500).kind == Queue::Kind::SelectAll);
	assert(!queue.QueueRow(499, 0, 7, 500));
	assert(queue.Finish(Front(queue, 0, 500)));
	assert(queue.QueueRow(400, 0, 7, 500));
	old = Front(queue, 400, 100);
	queue.DiscardPrefetch();
	assert(!queue.Finish(old) && !queue.Next(current));
	queue.StartSearch(7);
	old = Front(queue, 0, 10, true);
	queue.Clear();
	assert(!queue.Finish(old) && !queue.Next(current));
}

static void TestWalk(bool reverse)
{
	const int rows = 25000;
	Queue queue;
	queue.StartSearch(7);
	for (int i = 0; i < rows; ++i)
		queue.QueueRow(reverse ? rows - 1 - i : i, 0, 7, rows);

	std::vector<bool> covered(rows);
	Queue::Request request{};
	int requests = 0;
	while (queue.Next(request))
	{
		assert(request.count > 0 && request.count <= 200);
		assert(request.offset >= 0 && request.offset <= rows - request.count);
		for (int i = 0; i < request.count; ++i)
			covered[request.offset + i] = true;
		assert(queue.Finish(request));
		++requests;
	}
	assert(requests <= rows / 200 + 2); // First page, viewport tail and aligned batches.
	for (bool loaded : covered)
		assert(loaded);
}

int main()
{
	TestRanges();
	TestReplacementAndHide();
	TestWalk(false);
	TestWalk(true);
}
