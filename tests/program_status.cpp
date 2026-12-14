#include "../libs/bgfx/src/program_status.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(_condition) do { if (!(_condition)) { fprintf(stderr, "line %d: %s\n", __LINE__, #_condition); abort(); } } while (0)

typedef bgfx::ProgramStatusTable<8> Table;
static Table table;

int main()
{
	// A slot nothing has created yet reads Pending.
	CHECK(table.get(0) == Table::Pending);

	// Renderers that never report a failure: the create resolves to Ok.
	uint32_t gen1 = table.reset(1);
	CHECK(table.get(1) == Table::Pending);
	table.resolve(1, gen1);
	CHECK(table.get(1) == Table::Ok);

	// A renderer that failed: resolve must not turn Failed back into Ok.
	uint32_t gen2 = table.reset(2);
	table.fail(2, gen2);
	table.resolve(2, gen2);
	CHECK(table.get(2) == Table::Failed);

	// A recycled handle starts again from Pending, so a new program never
	// inherits the previous owner's Failed (or Ok) before the renderer has
	// processed it.
	uint32_t gen2b = table.reset(2);
	CHECK(gen2b != gen2);
	CHECK(table.get(2) == Table::Pending);
	table.resolve(2, gen2b);
	CHECK(table.get(2) == Table::Ok);
	table.reset(1);
	CHECK(table.get(1) == Table::Pending);

	// Multithreaded race (labelle-bgfx#241): frame N's swap frees a destroyed
	// program's handle before the render thread runs frame N's create for it,
	// and frame N+1 reuses the handle. The stale create's fail and resolve
	// must not touch the replacement's status.
	{
		const uint32_t stale = table.reset(5);
		const uint32_t fresh = table.reset(5); // handle reused before the render thread ran
		CHECK(table.get(5) == Table::Pending);

		table.fail(5, stale);     // the old (broken) program's create
		table.resolve(5, stale);
		CHECK(table.get(5) == Table::Pending);

		table.resolve(5, fresh);  // the valid replacement's create
		CHECK(table.get(5) == Table::Ok);

		// A stale fail arriving after the replacement resolved changes nothing.
		table.fail(5, stale);
		CHECK(table.get(5) == Table::Ok);
	}

	// The reverse: a stale Ok must not hide the replacement's failure.
	{
		const uint32_t stale = table.reset(6);
		const uint32_t fresh = table.reset(6);
		table.resolve(6, stale);
		CHECK(table.get(6) == Table::Pending);
		table.fail(6, fresh);
		table.resolve(6, fresh);
		CHECK(table.get(6) == Table::Failed);
	}

	// Each reset advances the generation; the status bits stay separate.
	{
		uint32_t gen = 0;
		for (uint32_t ii = 0; ii < 1000; ++ii)
		{
			gen = table.reset(7);
		}
		CHECK(gen == 1000);
		table.resolve(7, gen);
		CHECK(table.get(7) == Table::Ok);
	}

	// Slots are independent.
	uint32_t gen3 = table.reset(3);
	table.fail(3, gen3);
	CHECK(table.get(3) == Table::Failed && table.get(4) == Table::Pending);

	// Out of range (e.g. bgfx's invalid handle 0xffff) reads Failed, and writes
	// to it are ignored rather than corrupting memory.
	CHECK(table.get(8) == Table::Failed);
	CHECK(table.get(0xffff) == Table::Failed);
	table.reset(0xffff);
	table.fail(8, 0);
	table.resolve(0xffff, 0);

	puts("program status tests passed");
	return 0;
}
