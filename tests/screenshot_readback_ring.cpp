#include "../libs/bgfx/src/screenshot_readback.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(_condition) do { if (!(_condition)) { fprintf(stderr, "line %d: %s\n", __LINE__, #_condition); abort(); } } while (0)

// A backend slot: the buffer survives reuse, `done` stands in for the fence.
struct Slot
{
	bgfx::ScreenShotRequest request;
	int  buffer = 0;
	bool done   = false;
	int  id     = -1;
};

typedef bgfx::ScreenShotReadbackRingT<Slot, 3> Ring;

static void push(Ring& _ring, int _id)
{
	CHECK(!_ring.full() );
	Slot& slot = _ring.back();
	if (0 == slot.buffer) slot.buffer = 100 + _id; // allocated once per slot
	slot.id   = _id;
	slot.done = false;
	_ring.push();
}

int main()
{
	Ring ring;
	int delivered[16];
	int numDelivered = 0;
	auto isDone  = [](Slot& _slot) { return _slot.done; };
	auto deliver = [&](Slot& _slot) { delivered[numDelivered++] = _slot.id; };

	CHECK(ring.empty() && 0 == ring.count() );
	CHECK(0 == ring.drain(isDone, deliver) );

	push(ring, 0);
	push(ring, 1);
	push(ring, 2);
	CHECK(ring.full() && 3 == ring.count() );

	// Nothing finished: nothing delivered, nothing retired.
	CHECK(0 == ring.drain(isDone, deliver) );
	CHECK(3 == ring.count() );

	// A later request finishing first must not overtake the oldest: screenShot
	// sees requests in order.
	ring.slot(1).done = true;
	CHECK(0 == ring.drain(isDone, deliver) );

	ring.front().done = true;
	CHECK(2 == ring.drain(isDone, deliver) );
	CHECK(2 == numDelivered && 0 == delivered[0] && 1 == delivered[1]);
	CHECK(1 == ring.count() && 2 == ring.front().id);

	// Wrap around: slots are reused in place and keep their buffers.
	push(ring, 3);
	push(ring, 4);
	CHECK(ring.full() );
	CHECK(100 == ring.slot(0).buffer && 101 == ring.slot(1).buffer && 102 == ring.slot(2).buffer);
	CHECK(3 == ring.slot(0).id && 4 == ring.slot(1).id);

	for (uint32_t ii = 0; ii < Ring::kMax; ++ii) ring.slot(ii).done = true;
	CHECK(3 == ring.drain(isDone, deliver) );
	CHECK(5 == numDelivered && 2 == delivered[2] && 3 == delivered[3] && 4 == delivered[4]);
	CHECK(ring.empty() );

	// The request path is copied and always terminated, even when too long.
	bgfx::ScreenShotRequest req;
	req.setPath("shot");
	CHECK(0 == strcmp(req.filePath, "shot") );
	static char longPath[bgfx::ScreenShotRequest::kMaxPath + 10];
	memset(longPath, 'a', sizeof(longPath) - 1);
	longPath[sizeof(longPath) - 1] = '\0';
	req.setPath(longPath);
	CHECK(bgfx::ScreenShotRequest::kMaxPath - 1 == strlen(req.filePath) );
	req.setPath(NULL);
	CHECK('\0' == req.filePath[0]);

	puts("PASS screenshot readback ring: in-order drain, no overtaking, wrap-around slot reuse, path copy");
	return 0;
}
