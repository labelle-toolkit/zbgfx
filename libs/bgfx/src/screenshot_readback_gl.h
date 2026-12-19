/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#ifndef BGFX_SCREENSHOT_READBACK_GL_H_HEADER_GUARD
#define BGFX_SCREENSHOT_READBACK_GL_H_HEADER_GUARD

#include "screenshot_readback.h"

// OpenGL side of the async screenshot readback (see screenshot_readback.h).
// Included by renderer_gl.cpp after renderer_gl.h.
//
// Upstream calls glReadPixels into client memory, which makes the driver wait
// for the GPU to finish the frame. Here glReadPixels writes into a pixel pack
// buffer instead, which only queues the copy, and a fence is inserted after
// it; `poll` maps the buffer once the fence has signalled, checked with a zero
// timeout. Used only for the main back buffer, on a context whose version
// (checked at init) has pixel pack buffers, fences and glMapBufferRange: GL
// 3.2+ or ES 3.0+. Anything else, and WebGL, keeps the blocking path.

#ifndef GL_PIXEL_PACK_BUFFER
#	define GL_PIXEL_PACK_BUFFER 0x88EB
#endif // GL_PIXEL_PACK_BUFFER

#ifndef GL_STREAM_READ
#	define GL_STREAM_READ 0x88E1
#endif // GL_STREAM_READ

#ifndef GL_SYNC_GPU_COMMANDS_COMPLETE
#	define GL_SYNC_GPU_COMMANDS_COMPLETE 0x9117
#endif // GL_SYNC_GPU_COMMANDS_COMPLETE

#ifndef GL_SYNC_FLUSH_COMMANDS_BIT
#	define GL_SYNC_FLUSH_COMMANDS_BIT 0x00000001
#endif // GL_SYNC_FLUSH_COMMANDS_BIT

#ifndef GL_ALREADY_SIGNALED
#	define GL_ALREADY_SIGNALED 0x911A
#endif // GL_ALREADY_SIGNALED

#ifndef GL_TIMEOUT_EXPIRED
#	define GL_TIMEOUT_EXPIRED 0x911B
#endif // GL_TIMEOUT_EXPIRED

#ifndef GL_CONDITION_SATISFIED
#	define GL_CONDITION_SATISFIED 0x911C
#endif // GL_CONDITION_SATISFIED

#ifndef GL_MAJOR_VERSION
#	define GL_MAJOR_VERSION 0x821B
#endif // GL_MAJOR_VERSION

#ifndef GL_MINOR_VERSION
#	define GL_MINOR_VERSION 0x821C
#endif // GL_MINOR_VERSION

#ifndef GL_MAP_READ_BIT
#	define GL_MAP_READ_BIT 0x0001
#endif // GL_MAP_READ_BIT

namespace bgfx { namespace gl
{
	struct ScreenShotSlotGL
	{
		ScreenShotSlotGL()
			: pbo(0)
			, capacity(0)
			, sync(NULL)
			, swizzle(false)
		{
		}

		ScreenShotRequest request;
		GLuint            pbo;
		uint32_t          capacity;
		GLsync            sync;
		bool              swizzle; // deliver BGRA<->RGBA swapped, as upstream does
	};

	struct ScreenShotReadbackGL
	{
		using Ring = ScreenShotReadbackRingT<ScreenShotSlotGL, 3>;

		// Called once the context is current, at renderer init: the async path
		// needs fences (core in GL 3.2 and ES 3.0). A non-NULL entry point
		// alone does not prove the context supports them.
		void init()
		{
			GLint major = 0;
			GLint minor = 0;
			// GL_MAJOR_VERSION exists from GL 3.0 / ES 3.0; older contexts
			// report an error and leave the values at 0, so clear it.
			glGetIntegerv(GL_MAJOR_VERSION, &major);
			glGetIntegerv(GL_MINOR_VERSION, &minor);
			while (GL_NO_ERROR != glGetError() ) {}

			m_contextSupported = BX_ENABLED(BGFX_CONFIG_RENDERER_OPENGLES)
				? 3 <= major
				: 3 < major || (3 == major && 2 <= minor)
				;
		}

		bool supported() const
		{
			return true
				&& m_contextSupported
				&& BGFX_CONFIG_SCREENSHOT_ASYNC_READBACK
				&& !BX_ENABLED(BX_PLATFORM_EMSCRIPTEN)
				&& (BX_ENABLED(BGFX_CONFIG_RENDERER_OPENGL) || BX_ENABLED(BGFX_CONFIG_RENDERER_OPENGLES >= 30) )
				&& NULL != glFenceSync
				&& NULL != glClientWaitSync
				&& NULL != glDeleteSync
				&& NULL != glMapBufferRange
				&& NULL != glUnmapBuffer
				;
		}

		// Queue the readback of the currently bound read framebuffer (the main
		// back buffer). False when the async path cannot be used, and the caller
		// falls back to the blocking glReadPixels.
		bool request(const char* _filePath, uint32_t _width, uint32_t _height, GLenum _readFormat, TextureFormat::Enum _format, bool _swizzle)
		{
			if (!supported() )
			{
				return false;
			}

			if (m_ring.full() )
			{
				waitAndDeliverOldest();
			}

			const uint32_t length = _width*_height*4;
			ScreenShotSlotGL& slot = m_ring.back();

			if (slot.capacity < length)
			{
				if (0 == slot.pbo)
				{
					GL_CHECK(glGenBuffers(1, &slot.pbo) );
				}

				GL_CHECK(glBindBuffer(GL_PIXEL_PACK_BUFFER, slot.pbo) );

				// glBufferData can fail (GL_OUT_OF_MEMORY): then the buffer has no
				// usable storage, so keep the capacity unknown and take the
				// blocking path. Errors left by earlier calls are cleared first
				// so they are not mistaken for this one.
				while (GL_NO_ERROR != glGetError() ) {}
				glBufferData(GL_PIXEL_PACK_BUFFER, length, NULL, GL_STREAM_READ);

				if (GL_NO_ERROR != glGetError() )
				{
					while (GL_NO_ERROR != glGetError() ) {}
					slot.capacity = 0;
					GL_CHECK(glBindBuffer(GL_PIXEL_PACK_BUFFER, 0) );
					BX_TRACE("Screenshot readback %s: unable to allocate the pixel pack buffer.", _filePath);
					return false;
				}

				slot.capacity = length;
			}
			else
			{
				GL_CHECK(glBindBuffer(GL_PIXEL_PACK_BUFFER, slot.pbo) );
			}

			// With a pack buffer bound the last argument is an offset into it.
			GL_CHECK(glReadPixels(0
				, 0
				, _width
				, _height
				, _readFormat
				, GL_UNSIGNED_BYTE
				, NULL
				) );
			GL_CHECK(glBindBuffer(GL_PIXEL_PACK_BUFFER, 0) );

			slot.sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);

			if (NULL == slot.sync)
			{
				return false;
			}

			// Submit the copy and the fence now (no wait): a frame that does
			// not present, e.g. on a pbuffer, would otherwise leave them queued
			// in the driver and the capture pending.
			GL_CHECK(glFlush() );

			slot.swizzle = _swizzle;
			slot.request.setPath(_filePath);
			slot.request.width  = _width;
			slot.request.height = _height;
			slot.request.pitch  = _width*4;
			slot.request.format = uint32_t(_format);
			m_ring.push();

			return true;
		}

		// Called once per frame on the render thread, with the main context
		// current: deliver every finished readback, oldest first, without
		// waiting for the GPU.
		void poll()
		{
			m_ring.drain(
				  [](ScreenShotSlotGL& _slot) { return isDone(_slot); }
				, [&](ScreenShotSlotGL& _slot) { deliver(_slot); }
				);
		}

		// Wait for and deliver everything still pending, with the main context
		// current. Called before a blocking readback so that it cannot overtake
		// earlier async requests.
		void flush()
		{
			while (!m_ring.empty() )
			{
				waitAndDeliverOldest();
			}
		}

		// Wait for and deliver everything still pending, then free the buffers.
		void shutdown()
		{
			flush();

			for (uint32_t ii = 0; ii < Ring::kMax; ++ii)
			{
				ScreenShotSlotGL& slot = m_ring.slot(ii);

				if (0 != slot.pbo)
				{
					GL_CHECK(glDeleteBuffers(1, &slot.pbo) );
					slot.pbo      = 0;
					slot.capacity = 0;
				}
			}

			bx::free(g_allocator, m_pixels);
			m_pixels         = NULL;
			m_pixelsCapacity = 0;
		}

		static bool isDone(const ScreenShotSlotGL& _slot)
		{
			// GL_WAIT_FAILED counts as done: deliver() then drops the capture.
			return GL_TIMEOUT_EXPIRED != glClientWaitSync(_slot.sync, 0, 0);
		}

		void deliver(ScreenShotSlotGL& _slot)
		{
			const ScreenShotRequest& req = _slot.request;
			const uint32_t length = req.height*req.pitch;

			const GLenum syncStatus = glClientWaitSync(_slot.sync, 0, 0);
			glDeleteSync(_slot.sync);
			_slot.sync = NULL;

			if (GL_ALREADY_SIGNALED != syncStatus
			&&  GL_CONDITION_SATISFIED != syncStatus)
			{
				// Never hand over pixels the GPU may not have written.
				BX_TRACE("Screenshot readback %s: waiting for the copy failed.", req.filePath);
				return;
			}

			GL_CHECK(glBindBuffer(GL_PIXEL_PACK_BUFFER, _slot.pbo) );
			const void* data = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, length, GL_MAP_READ_BIT);

			if (NULL != data)
			{
				// The mapping is read-only, and CallbackI::screenShot may write
				// into the pixels (bgfx's default callback swizzles RGBA8 in
				// place), so the callback always gets writable CPU memory, kept
				// between captures, like the blocking path's allocation.
				if (m_pixelsCapacity < length)
				{
					bx::free(g_allocator, m_pixels);
					m_pixels         = static_cast<uint8_t*>(bx::alloc(g_allocator, length) );
					m_pixelsCapacity = NULL != m_pixels ? length : 0;
				}

				if (NULL != m_pixels)
				{
					if (_slot.swizzle)
					{
						bimg::imageSwizzleBgra8(m_pixels, req.pitch, req.width, req.height, data, req.pitch);
					}
					else
					{
						bx::memCopy(m_pixels, data, length);
					}
				}
				else
				{
					BX_TRACE("Screenshot readback %s: out of memory.", req.filePath);
				}

				GL_CHECK(glUnmapBuffer(GL_PIXEL_PACK_BUFFER) );

				if (NULL != m_pixels)
				{
					g_callback->screenShot(
						  req.filePath
						, req.width
						, req.height
						, req.pitch
						, TextureFormat::Enum(req.format)
						, m_pixels
						, length
						, true
						);
				}
			}
			else
			{
				BX_TRACE("Screenshot readback %s: unable to map the pixel pack buffer.", req.filePath);
			}

			GL_CHECK(glBindBuffer(GL_PIXEL_PACK_BUFFER, 0) );
		}

		void waitAndDeliverOldest()
		{
			ScreenShotSlotGL& slot = m_ring.front();
			glClientWaitSync(slot.sync, GL_SYNC_FLUSH_COMMANDS_BIT, UINT64_MAX);
			deliver(slot);
			m_ring.pop();
		}

		Ring     m_ring;
		bool     m_contextSupported = false;
		uint8_t* m_pixels = NULL; // writable copy handed to the callback, reused
		uint32_t m_pixelsCapacity = 0;
	};

} /* namespace gl */ } // namespace bgfx

#endif // BGFX_SCREENSHOT_READBACK_GL_H_HEADER_GUARD
