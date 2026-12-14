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
//     (`Pending`). It bumps the entry's generation and returns it; the
//     `CreateProgram` command carries that generation to the render thread. A
//     handle that is reused because the same shader pair already has a
//     program keeps its status.
//   * Render thread: `fail` from a renderer that could not build the program,
//     then `resolve` once the renderer's `createProgram` returns, which turns a
//     still-`Pending` entry into `Ok`. Renderers that never call `fail` (every
//     non-GL one today) therefore always report `Ok`.
//
// Both render-thread writes name the generation of the create they belong to,
// and do nothing if the entry has moved on. That matters in multithreaded
// builds: frame N's `Context::swap()` frees a destroyed program's handle before
// the render thread runs frame N's `CreateProgram` for it, so frame N+1 can
// already have reused the handle (and reset it to `Pending`) when that stale
// create reports its outcome. Without the generation, a stale `fail` would
// leave the valid replacement `Failed` for good, since `resolve` only moves
// `Pending` to `Ok`.
//
// Each entry is one atomic word, `generation << 2 | status`. So, in
// multithreaded builds, the status of a program created before frame N's
// `bgfx::frame()` is final once frame N+1's `bgfx::frame()` has returned; in
// single-threaded builds (emscripten), once frame N's has.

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

		/// Generations are 30 bits and wrap around.
		static constexpr uint32_t kGenerationMask = 0x3fffffff;

		ProgramStatusTable()
		{
			for (uint32_t ii = 0; ii < MaxProgramsT; ++ii)
			{
				m_entry[ii] = Pending;
			}
		}

		/// API thread: a new program was allocated at `_idx`. Returns the
		/// generation that the render thread must pass to `fail` and `resolve`.
		uint32_t reset(uint16_t _idx)
		{
			if (_idx >= MaxProgramsT)
			{
				return 0;
			}

			int32_t  old;
			uint32_t generation;
			do
			{
				old        = m_entry[_idx];
				generation = (generationOf(old) + 1) & kGenerationMask;
			}
			while (old != bx::atomicCompareAndSwap<int32_t>(&m_entry[_idx], old, pack(generation, Pending) ) );

			return generation;
		}

		/// Render thread: the renderer could not build the program created
		/// with `_generation` at `_idx`. Ignored if the handle was reset since.
		void fail(uint16_t _idx, uint32_t _generation)
		{
			if (_idx >= MaxProgramsT)
			{
				return;
			}

			bx::atomicCompareAndSwap<int32_t>(&m_entry[_idx], pack(_generation, Pending), pack(_generation, Failed) );
		}

		/// Render thread: the renderer's `createProgram` for the program
		/// created with `_generation` at `_idx` returned. Ignored if the handle
		/// was reset since.
		void resolve(uint16_t _idx, uint32_t _generation)
		{
			if (_idx >= MaxProgramsT)
			{
				return;
			}

			bx::atomicCompareAndSwap<int32_t>(&m_entry[_idx], pack(_generation, Pending), pack(_generation, Ok) );
		}

		/// Any thread. An out-of-range index (e.g. an invalid handle) is `Failed`.
		Enum get(uint16_t _idx) const
		{
			if (_idx >= MaxProgramsT)
			{
				return Failed;
			}

			// An atomic read: bx has no plain atomic load.
			const int32_t entry = bx::atomicFetchAndAdd<int32_t>(const_cast<volatile int32_t*>(&m_entry[_idx]), 0);
			return Enum(entry & 3);
		}

	private:
		static uint32_t generationOf(int32_t _entry)
		{
			return (uint32_t(_entry) >> 2) & kGenerationMask;
		}

		static int32_t pack(uint32_t _generation, Enum _status)
		{
			return int32_t( ( (_generation & kGenerationMask) << 2) | uint32_t(_status) );
		}

		volatile int32_t m_entry[MaxProgramsT];
	};

} // namespace bgfx

#endif // BGFX_PROGRAM_STATUS_H_HEADER_GUARD
