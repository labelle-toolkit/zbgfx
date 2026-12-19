/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#ifndef BGFX_SCREENSHOT_READBACK_H_HEADER_GUARD
#define BGFX_SCREENSHOT_READBACK_H_HEADER_GUARD

#include <stdint.h>
#include <string.h>

// Asynchronous `requestScreenShot` readback (labelle-toolkit fork).
//
// Upstream fulfils a screenshot request by recording a GPU copy of the
// backbuffer and then WAITING for the GPU before it calls
// `CallbackI::screenShot`, so every capture stalls the render thread for the
// whole GPU frame. With async readback the request only records the copy into
// a persistent CPU-visible buffer; the renderer then polls once per frame and
// hands the pixels to `screenShot` once the GPU has finished. `screenShot` is
// still called on the render thread, once per request and in request order;
// it just arrives one or two frames later.
//
// This header holds the backend-neutral part, the fixed FIFO of in-flight
// readbacks, so it can be unit tested on the host. Each renderer keeps its own
// slot type (the buffer and whatever it needs to know the copy is done) and
// the few lines that record, poll and drain it. Kept in its own file so that
// syncing the renderers with upstream stays a small merge.

#ifndef BGFX_CONFIG_SCREENSHOT_ASYNC_READBACK
#	define BGFX_CONFIG_SCREENSHOT_ASYNC_READBACK 1
#endif // BGFX_CONFIG_SCREENSHOT_ASYNC_READBACK

namespace bgfx
{
	// What every pending readback has to remember to call `screenShot` later:
	// the request's path (copied, the caller's string is gone by then) and the
	// layout of the pixels in the readback buffer.
	struct ScreenShotRequest
	{
		static constexpr uint32_t kMaxPath = 1024; // bx::kMaxFilePath

		void setPath(const char* _filePath)
		{
			const size_t len = NULL != _filePath ? strlen(_filePath) : 0;
			const size_t num = len < kMaxPath - 1 ? len : kMaxPath - 1;
			if (0 != num)
			{
				// memcpy with a NULL source is undefined even for zero bytes.
				memcpy(filePath, _filePath, num);
			}
			filePath[num] = '\0';
		}

		char     filePath[kMaxPath];
		uint32_t width;
		uint32_t height;
		uint32_t pitch;
		uint32_t format; // TextureFormat::Enum
	};

	// Fixed ring of in-flight readbacks, oldest first. Slots are reused in
	// place, so a backend's slot keeps its readback buffer between requests and
	// only reallocates it when a larger frame needs more room.
	template<typename SlotT, uint32_t MaxT>
	struct ScreenShotReadbackRingT
	{
		static constexpr uint32_t kMax = MaxT;

		ScreenShotReadbackRingT()
			: m_head(0)
			, m_count(0)
		{
		}

		uint32_t count() const { return m_count; }
		bool empty() const { return 0 == m_count; }
		bool full() const { return MaxT == m_count; }

		// The slot the next request goes into. Only valid while !full().
		SlotT& back() { return m_slot[(m_head + m_count) % MaxT]; }

		// Commit the slot `back()` returned as the newest pending readback.
		void push() { ++m_count; }

		// The oldest pending readback. Only valid while !empty().
		SlotT& front() { return m_slot[m_head]; }

		// Retire the oldest pending readback; its slot (and buffer) is reused.
		void pop()
		{
			m_head = (m_head + 1) % MaxT;
			--m_count;
		}

		// Hand every finished readback to `_deliver`, oldest first, and stop at
		// the first one the GPU has not finished: requests complete in order, and
		// `screenShot` must see them in order. Returns how many were delivered.
		template<typename IsDoneFn, typename DeliverFn>
		uint32_t drain(IsDoneFn _isDone, DeliverFn _deliver)
		{
			uint32_t num = 0;

			while (!empty()
			&&     _isDone(front() ) )
			{
				_deliver(front() );
				pop();
				++num;
			}

			return num;
		}

		// Every slot, pending or not, e.g. to release the buffers at shutdown.
		SlotT& slot(uint32_t _idx) { return m_slot[_idx]; }

		SlotT    m_slot[MaxT];
		uint32_t m_head;
		uint32_t m_count;
	};

} // namespace bgfx

#endif // BGFX_SCREENSHOT_READBACK_H_HEADER_GUARD
