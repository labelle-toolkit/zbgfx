/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#ifndef BGFX_SCREENSHOT_READBACK_VK_H_HEADER_GUARD
#define BGFX_SCREENSHOT_READBACK_VK_H_HEADER_GUARD

#include "screenshot_readback.h"

// Vulkan side of the async screenshot readback (see screenshot_readback.h).
// Included by renderer_vk.cpp before RendererContextVK; the functions are
// templates on the renderer context so this file needs nothing from it but a
// member and a few calls.
//
// Upstream records the swap chain image -> buffer copy in `requestScreenShot`,
// AFTER `submit` has kicked the frame, and then kicks again and waits on the
// fence (`kick(true)`): the render thread waits for the whole frame on the GPU.
//
// Here `submit` calls `record` just before it transitions the swap chain
// images to PRESENT and kicks the frame: the copy goes into the frame's own
// command buffer, into a persistent host-visible buffer, and is submitted with
// the frame. It cannot be recorded later: by then the image is queued for
// presentation, and the next command buffer belongs to the next frame.
// `requestScreenShot` then only `claim`s the request (or, when nothing was
// recorded for it, falls back to the blocking readback), and `poll` checks the
// frame's fence without waiting.
//
// Completion is tracked by submission number, not by a fence handle, because
// CommandQueueVK reuses its per-frame fences: submission S uses
// `m_commandList[S % maxFrameLatency].m_fence`, which is reset only when
// submission S + maxFrameLatency is kicked, and `alloc` waits for it before
// that. So while fewer than maxFrameLatency submissions followed S the fence
// is still S's, and from then on S is known to be done.

namespace bgfx { namespace vk
{
	struct ScreenShotSlotVK
	{
		ScreenShotSlotVK()
			: buffer(VK_NULL_HANDLE)
			, mapped(NULL)
			, capacity(0)
			, submission(0)
			, frameInFlight(0)
			, rotation(0, 0, SurfaceRotationVK::Identity)
		{
		}

		ScreenShotRequest        request;
		VkBuffer                 buffer;
		DeviceMemoryAllocationVK memory;
		void*                    mapped;        // mapped for the slot's lifetime
		uint32_t                 capacity;
		uint64_t                 submission;    // m_cmd.m_submitted when recorded
		uint32_t                 frameInFlight; // its m_commandList index
		SurfaceRotationVK        rotation;      // pre-rotated swap chain layout
	};

	struct ScreenShotReadbackVK
	{
		using Ring = ScreenShotReadbackRingT<ScreenShotSlotVK, 3>;

		// Called by `submit` before it transitions the swap chain images to
		// PRESENT and kicks the frame: record the readback of every window this
		// frame has a screenshot request for. Requests it cannot take stay
		// unrecorded, and `requestScreenShot` falls back to the blocking path.
		template<typename CtxT>
		void record(CtxT& _ctx, const Frame* _render)
		{
			m_numRecorded = 0;

			if (!BGFX_CONFIG_SCREENSHOT_ASYNC_READBACK
			||  _render->m_flush)
			{
				return;
			}

			for (uint8_t ii = 0, num = _render->m_numScreenShots; ii < num; ++ii)
			{
				const ScreenShot& screenShot = _render->m_screenShot[ii];
				FrameBufferVK& frameBuffer = _ctx.getFrameBuffer(screenShot.handle);

				if (!_ctx.isSwapChainReadable(frameBuffer.m_swapChain) )
				{
					continue;
				}

				frameBuffer.resolve();

				if (recordCopy(_ctx, frameBuffer.m_swapChain, screenShot.filePath.getCPtr() ) )
				{
					BX_ASSERT(m_numRecorded < BX_COUNTOF(m_recorded), "Too many screenshot requests in one frame.");
					m_recorded[m_numRecorded++] = screenShot.handle;
				}
			}
		}

		// `requestScreenShot`: true when `record` already took this request.
		bool claim(FrameBufferHandle _handle)
		{
			for (uint32_t ii = 0; ii < m_numRecorded; ++ii)
			{
				if (m_recorded[ii].idx == _handle.idx)
				{
					m_recorded[ii] = m_recorded[--m_numRecorded];
					return true;
				}
			}

			return false;
		}

		template<typename CtxT>
		bool recordCopy(CtxT& _ctx, const SwapChainVK& _swapChain, const char* _filePath)
		{
			if (m_ring.full() )
			{
				if (_ctx.m_cmd.m_submitted <= m_ring.front().submission)
				{
					// The oldest copy is in this very frame: nothing can be waited
					// on without kicking the frame half-built.
					return false;
				}

				waitAndDeliverOldest(_ctx);
			}

			const VkImage       image  = _swapChain.m_backBufferColorImage[_swapChain.m_backBufferColorIdx];
			const VkImageLayout layout = _swapChain.m_backBufferColorImageLayout[_swapChain.m_backBufferColorIdx];
			const uint32_t      width  = _swapChain.m_sci.imageExtent.width;
			const uint32_t      height = _swapChain.m_sci.imageExtent.height;

			ReadbackVK readback;
			readback.create(image, width, height, _swapChain.m_colorFormat);
			const uint32_t pitch = readback.pitch();
			const uint32_t size  = pitch * height;

			ScreenShotSlotVK& slot = m_ring.back();

			if (slot.capacity < size)
			{
				releaseSlot(_ctx, slot);

				// Mapped once and kept mapped: a fresh vkMapMemory per capture
				// page-faults the whole mapping in again on the first read (~31 ms
				// for 2000x1200 on an Adreno 610 tablet).
				if (VK_SUCCESS != _ctx.createReadbackBuffer(size, &slot.buffer, &slot.memory)
				||  VK_SUCCESS != _ctx.mapMemory(slot.memory, slot.memory.size, &slot.mapped) )
				{
					slot.mapped = NULL;
					releaseSlot(_ctx, slot);
					readback.destroy();
					return false;
				}

				slot.capacity = size;
			}

			// Leaves the image back in `layout`, which `submit` then moves to
			// PRESENT as usual.
			readback.copyImageToBuffer(_ctx.m_commandBuffer, slot.buffer, layout, VK_IMAGE_ASPECT_COLOR_BIT);
			readback.destroy();

			// Make the transfer write available to the host: the fence alone
			// does not, per the spec (same as bgfx's texture readback, which
			// sets a TRANSFER -> HOST memory barrier after its copy).
			{
				VkMemoryBarrier mb;
				mb.sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
				mb.pNext         = NULL;
				mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
				mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
				vkCmdPipelineBarrier(
					  _ctx.m_commandBuffer
					, VK_PIPELINE_STAGE_TRANSFER_BIT
					, VK_PIPELINE_STAGE_HOST_BIT
					, 0
					, 1
					, &mb
					, 0
					, NULL
					, 0
					, NULL
					);
			}

			slot.submission    = _ctx.m_cmd.m_submitted;
			slot.frameInFlight = _ctx.m_cmd.m_currentFrameInFlight;
			slot.rotation      = _swapChain.m_rotation;
			slot.request.setPath(_filePath);
			slot.request.width  = width;
			slot.request.height = height;
			slot.request.pitch  = pitch;
			slot.request.format = uint32_t(_swapChain.m_colorFormat);
			m_ring.push();

			return true;
		}

		// Called once per frame on the render thread: deliver every finished
		// readback, oldest first, without waiting for the GPU.
		template<typename CtxT>
		void poll(CtxT& _ctx)
		{
			m_ring.drain(
				  [&](ScreenShotSlotVK& _slot) { return isDone(_ctx, _slot); }
				, [&](ScreenShotSlotVK& _slot) { deliver(_ctx, _slot); }
				);
		}

		// Wait for and deliver everything still pending. `requestScreenShot`
		// calls it before a blocking readback so that one cannot overtake
		// earlier async requests (it runs after `submit` kicked the frame, so
		// nothing pending is in a half-built command buffer).
		template<typename CtxT>
		void flush(CtxT& _ctx)
		{
			while (!m_ring.empty() )
			{
				waitAndDeliverOldest(_ctx);
			}
		}

		// Wait for and deliver everything still pending, then free the buffers.
		// Call before the command queue shuts down (it releases them).
		template<typename CtxT>
		void shutdown(CtxT& _ctx)
		{
			flush(_ctx);

			for (uint32_t ii = 0; ii < Ring::kMax; ++ii)
			{
				releaseSlot(_ctx, m_ring.slot(ii) );
			}

			bx::free(g_allocator, m_upright);
			m_upright         = NULL;
			m_uprightCapacity = 0;
			bx::free(g_allocator, m_linear);
			m_linear         = NULL;
			m_linearCapacity = 0;
		}

		// Grow a CPU buffer kept between captures.
		static bool reserve(uint8_t*& _buffer, uint64_t& _capacity, uint64_t _size)
		{
			if (_capacity < _size)
			{
				bx::free(g_allocator, _buffer);
				_buffer   = static_cast<uint8_t*>(bx::alloc(g_allocator, _size) );
				_capacity = NULL != _buffer ? _size : 0;
			}

			return NULL != _buffer;
		}

		// Free a slot's buffer; only for a slot that is not pending.
		template<typename CtxT>
		static void releaseSlot(CtxT& _ctx, ScreenShotSlotVK& _slot)
		{
			if (NULL != _slot.mapped)
			{
				_ctx.unmapMemory(_slot.memory);
				_slot.mapped = NULL;
			}

			_ctx.release(_slot.buffer);
			_ctx.recycleMemory(_slot.memory);
			_slot.buffer   = VK_NULL_HANDLE;
			_slot.memory   = DeviceMemoryAllocationVK();
			_slot.capacity = 0;
		}

		// State of the submission that carries the copy, without waiting:
		// VK_SUCCESS once it finished, VK_TIMEOUT while pending (or still in
		// the command buffer being recorded), an error if the wait failed.
		template<typename CtxT>
		static VkResult status(CtxT& _ctx, const ScreenShotSlotVK& _slot)
		{
			const uint64_t submitted = _ctx.m_cmd.m_submitted;

			if (submitted <= _slot.submission)
			{
				return VK_TIMEOUT; // still in the command buffer being recorded
			}

			if (submitted - _slot.submission >= _ctx.m_maxFrameLatency)
			{
				return VK_SUCCESS; // its fence was waited on before being reused
			}

			// A zero timeout polls the fence (vkGetFenceStatus is not imported).
			return vkWaitForFences(_ctx.m_device, 1, &_ctx.m_cmd.m_commandList[_slot.frameInFlight].m_fence, VK_TRUE, 0);
		}

		// True once the copy finished on the GPU, or the wait failed (then
		// `deliver` drops it). Never waits.
		template<typename CtxT>
		static bool isDone(CtxT& _ctx, const ScreenShotSlotVK& _slot)
		{
			return VK_TIMEOUT != status(_ctx, _slot);
		}

		template<typename CtxT>
		void deliver(CtxT& _ctx, ScreenShotSlotVK& _slot)
		{
			const ScreenShotRequest& req = _slot.request;

			if (VK_SUCCESS != status(_ctx, _slot)
			||  NULL == _slot.mapped)
			{
				// Never hand over pixels the GPU may not have written.
				BX_TRACE("Screenshot readback %s failed on the GPU.", req.filePath);
				return;
			}

			const TextureFormat::Enum format = TextureFormat::Enum(req.format);
			const uint32_t size = req.height * req.pitch;
			const void* src = _slot.mapped;
			const SurfaceRotationVK& rotation = _slot.rotation;

			if (SurfaceRotationVK::Identity == rotation.rotation)
			{
				g_callback->screenShot(req.filePath, req.width, req.height, req.pitch, format, src, size, false);
				return;
			}

			// Pre-rotated swap chain: hand back upright logical pixels, as
			// readSwapChain does, into a buffer kept between captures.
			const uint32_t bytesPerPixel = bimg::getBitsPerPixel(bimg::TextureFormat::Enum(format) ) / 8;
			const uint64_t logicalPitch  = uint64_t(rotation.width)*bytesPerPixel;
			const uint64_t logicalSize   = logicalPitch*rotation.height;

			if (logicalSize > UINT32_MAX
			||  0 == bytesPerPixel)
			{
				BX_TRACE("Screenshot readback %s: unsupported capture size.", req.filePath);
				return;
			}

			// Read the readback memory once, linearly, then rotate from ordinary
			// memory. Host-visible readback memory can be effectively uncached
			// (Adreno 610: ~30 ms to read 2000x1200 linearly, whatever memory type
			// is chosen), and the rotation's scattered reads straight from it took
			// ~70 ms, against ~30 + ~8 ms this way (labelle-bgfx#300).
			if (!reserve(m_linear, m_linearCapacity, size)
			||  !reserve(m_upright, m_uprightCapacity, logicalSize) )
			{
				BX_TRACE("Screenshot readback %s: out of memory.", req.filePath);
				return;
			}

			memcpy(m_linear, src, size);

			if (rotation.readLogicalPixels(m_upright, uint32_t(logicalPitch), logicalSize, m_linear, req.pitch, size, bytesPerPixel) )
			{
				g_callback->screenShot(req.filePath, rotation.width, rotation.height, uint32_t(logicalPitch), format, m_upright, uint32_t(logicalSize), false);
			}
			else
			{
				BX_TRACE("Screenshot readback %s: unable to un-rotate the capture.", req.filePath);
			}
		}

		template<typename CtxT>
		void waitAndDeliverOldest(CtxT& _ctx)
		{
			ScreenShotSlotVK& slot = m_ring.front();

			if (_ctx.m_cmd.m_submitted <= slot.submission)
			{
				// The copy is still in the frame being recorded: submit it.
				_ctx.kick();
			}

			if (!isDone(_ctx, slot) )
			{
				vkWaitForFences(_ctx.m_device, 1, &_ctx.m_cmd.m_commandList[slot.frameInFlight].m_fence, VK_TRUE, UINT64_MAX);
			}

			deliver(_ctx, slot);
			m_ring.pop();
		}

		Ring              m_ring;
		FrameBufferHandle m_recorded[BGFX_CONFIG_MAX_SCREENSHOTS];
		uint32_t          m_numRecorded = 0;
		uint8_t*          m_linear = NULL;   // pre-rotated capture, reused
		uint64_t          m_linearCapacity = 0;
		uint8_t*          m_upright = NULL;  // upright capture, reused
		uint64_t          m_uprightCapacity = 0;
	};

} /* namespace vk */ } // namespace bgfx

#endif // BGFX_SCREENSHOT_READBACK_VK_H_HEADER_GUARD
