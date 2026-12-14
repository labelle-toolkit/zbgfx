/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

// zbgfx (labelle-toolkit fork, labelle-bgfx#171): the render-thread outcome of
// creating each program, readable from the API thread.
//
// `createProgram` returns a handle before the renderer has compiled or linked
// anything. On GL/GLES that happens later, on the render thread, and a program
// that fails there only gets a zero GL id, which `submit` silently skips. This
// table records the outcome so the caller can learn it a frame or two later:
//
//   * API thread: `reset` when `createProgram` allocates a NEW handle
//     (`Pending`). A handle that is reused because the same shader pair already
//     has a program keeps its status.
//   * Render thread: `fail` from a renderer that could not build the program,
//     then `resolve` once the renderer's `createProgram` returns, which turns a
//     still-`Pending` entry into `Ok`. Renderers that never call `fail` (every
//     non-GL one today) therefore always report `Ok`.
//
// Every access is atomic. The API thread only ever writes `Pending` for a handle
// it has just allocated, and the render thread only ever writes while it
// processes that handle's create command, which `bgfx::frame` hands over after
// the reset. So, in multithreaded builds, the status of a program created
// before frame N's `bgfx::frame()` is final once frame N+1's `bgfx::frame()` has
// returned; in single-threaded builds (emscripten), once frame N's has.

#ifndef BGFX_PROGRAM_STATUS_H_HEADER_GUARD
#define BGFX_PROGRAM_STATUS_H_HEADER_GUARD

#include <bx/cpu.h>

namespace bgfx
{
	template<uint16_t MaxProgramsT>
	struct ProgramStatusTable
	{
		/// Same values as `bgfx::ProgramStatus::Enum`.
		enum Enum : int32_t
		{
			Pending = 0,
			Ok      = 1,
			Failed  = 2,
		};

		ProgramStatusTable()
		{
			for (uint32_t ii = 0; ii < MaxProgramsT; ++ii)
			{
				m_status[ii] = Pending;
			}
		}

		/// API thread: a new program was allocated at `_idx`.
		void reset(uint16_t _idx)
		{
			store(_idx, Pending);
		}

		/// Render thread: the renderer could not build the program at `_idx`.
		void fail(uint16_t _idx)
		{
			store(_idx, Failed);
		}

		/// Render thread: the renderer's `createProgram` for `_idx` returned.
		void resolve(uint16_t _idx)
		{
			if (_idx < MaxProgramsT)
			{
				bx::atomicCompareAndSwap<int32_t>(&m_status[_idx], Pending, Ok);
			}
		}

		/// Any thread. An out-of-range index (e.g. an invalid handle) is `Failed`.
		Enum get(uint16_t _idx) const
		{
			if (_idx >= MaxProgramsT)
			{
				return Failed;
			}

			// An atomic read: bx has no plain atomic load.
			return Enum(bx::atomicFetchAndAdd<int32_t>(const_cast<volatile int32_t*>(&m_status[_idx]), 0) );
		}

	private:
		void store(uint16_t _idx, int32_t _value)
		{
			if (_idx >= MaxProgramsT)
			{
				return;
			}

			int32_t old;
			do
			{
				old = m_status[_idx];
			}
			while (old != bx::atomicCompareAndSwap<int32_t>(&m_status[_idx], old, _value) );
		}

		volatile int32_t m_status[MaxProgramsT];
	};

} // namespace bgfx

#endif // BGFX_PROGRAM_STATUS_H_HEADER_GUARD
