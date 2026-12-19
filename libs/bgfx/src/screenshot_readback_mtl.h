/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#ifndef BGFX_SCREENSHOT_READBACK_MTL_H_HEADER_GUARD
#define BGFX_SCREENSHOT_READBACK_MTL_H_HEADER_GUARD

#include "screenshot_readback.h"

// Metal side of the async screenshot readback (see screenshot_readback.h).
// Included by renderer_mtl.cpp after renderer_mtl.h. The functions are
// templates on the renderer context only so that this file can sit before
// RendererContextMtl's definition and touch nothing in it but a member.
//
// The request blits the screenshot target into a shared MTLBuffer on its own
// command buffer and commits it WITHOUT waiting (upstream waits with
// `kick(false, true)`). The queue runs command buffers in order, so the blit
// sees the frame that was just submitted. `poll` hands the buffer to
// `screenShot` once that command buffer reports completed.

namespace bgfx { namespace mtl
{
	struct ScreenShotSlotMtl
	{
		ScreenShotSlotMtl()
			: buffer(NULL)
			, capacity(0)
			, commandBuffer(NULL)
		{
		}

		ScreenShotRequest   request;
		MTL::Buffer*        buffer;
		uint32_t            capacity;
		MTL::CommandBuffer* commandBuffer;
	};

	struct ScreenShotReadbackMtl
	{
		// Three in flight cover the frame latency at one capture per frame; a
		// fourth request waits for the oldest instead of growing the ring.
		using Ring = ScreenShotReadbackRingT<ScreenShotSlotMtl, 3>;

		// Record the readback of `_swapChain`'s screenshot target. False when
		// the async path is off or cannot be used, and the caller falls back to
		// the blocking readback.
		template<typename CtxT>
		bool request(CtxT& _ctx, SwapChainMtl* _swapChain, const char* _filePath)
		{
			if (!BGFX_CONFIG_SCREENSHOT_ASYNC_READBACK)
			{
				return false;
			}

			MTL::Texture* target = _swapChain->m_screenshotTarget;

			if (m_ring.full() )
			{
				waitAndDeliverOldest();
			}

			const uint32_t width  = uint32_t(target->width() );
			const uint32_t height = uint32_t(target->height() );
			const TextureFormat::Enum format = _swapChain->m_colorFormat;
			const uint32_t bpp    = bimg::getBitsPerPixel(bimg::TextureFormat::Enum(format) );
			const uint32_t pitch  = width * bpp / 8;
			const uint32_t size   = height * pitch;

			ScreenShotSlotMtl& slot = m_ring.back();

			if (slot.capacity < size)
			{
				if (NULL != slot.buffer)
				{
					slot.buffer->release();
				}

				slot.buffer   = _ctx.m_device->newBuffer(size, MTL::ResourceStorageModeShared);
				slot.capacity = NULL != slot.buffer ? size : 0;

				if (NULL == slot.buffer)
				{
					return false;
				}
			}

			MTL::BlitCommandEncoder* bce = _ctx.getBlitCommandEncoder();
			bce->copyFromTexture(
				  target
				, 0
				, 0
				, MTL::Origin(0, 0, 0)
				, MTL::Size(width, height, 1)
				, slot.buffer
				, 0
				, pitch
				, size
				);
			_ctx.endBlitEncoding();

			// kick() drops the queue's reference; keep our own to poll status().
			slot.commandBuffer = _ctx.m_commandBuffer;
			slot.commandBuffer->retain();
			_ctx.m_cmd.kick(false, false);
			_ctx.m_commandBuffer = NULL;

			slot.request.setPath(_filePath);
			slot.request.width  = width;
			slot.request.height = height;
			slot.request.pitch  = pitch;
			slot.request.format = uint32_t(format);
			m_ring.push();

			return true;
		}

		// Called once per frame on the render thread: deliver every finished
		// readback, oldest first, without waiting for the GPU.
		void poll()
		{
			m_ring.drain(
				  [](ScreenShotSlotMtl& _slot) { return isDone(_slot); }
				, [](ScreenShotSlotMtl& _slot) { deliver(_slot); }
				);
		}

		// Wait for and deliver everything still pending. Called before a
		// blocking readback so that it cannot overtake earlier async requests.
		void flush()
		{
			while (!m_ring.empty() )
			{
				waitAndDeliverOldest();
			}
		}

		// Wait for and deliver everything still pending (shutdown), then free
		// the buffers.
		void shutdown()
		{
			flush();

			for (uint32_t ii = 0; ii < Ring::kMax; ++ii)
			{
				ScreenShotSlotMtl& slot = m_ring.slot(ii);

				if (NULL != slot.buffer)
				{
					slot.buffer->release();
					slot.buffer   = NULL;
					slot.capacity = 0;
				}
			}
		}

		static bool isDone(const ScreenShotSlotMtl& _slot)
		{
			const MTL::CommandBufferStatus status = _slot.commandBuffer->status();
			return MTL::CommandBufferStatusCompleted == status
				|| MTL::CommandBufferStatusError     == status
				;
		}

		static void deliver(ScreenShotSlotMtl& _slot)
		{
			const ScreenShotRequest& req = _slot.request;

			if (MTL::CommandBufferStatusCompleted == _slot.commandBuffer->status() )
			{
				g_callback->screenShot(
					  req.filePath
					, req.width
					, req.height
					, req.pitch
					, TextureFormat::Enum(req.format)
					, _slot.buffer->contents()
					, req.height * req.pitch
					, false
					);
			}
			else
			{
				BX_TRACE("Screenshot readback %s failed on the GPU.", req.filePath);
			}

			_slot.commandBuffer->release();
			_slot.commandBuffer = NULL;
		}

		void waitAndDeliverOldest()
		{
			ScreenShotSlotMtl& slot = m_ring.front();
			slot.commandBuffer->waitUntilCompleted();
			deliver(slot);
			m_ring.pop();
		}

		Ring m_ring;
	};

} /* namespace mtl */ } // namespace bgfx

#endif // BGFX_SCREENSHOT_READBACK_MTL_H_HEADER_GUARD
