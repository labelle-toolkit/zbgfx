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
	table.reset(1);
	CHECK(table.get(1) == Table::Pending);
	table.resolve(1);
	CHECK(table.get(1) == Table::Ok);

	// A renderer that failed: resolve must not turn Failed back into Ok.
	table.reset(2);
	table.fail(2);
	table.resolve(2);
	CHECK(table.get(2) == Table::Failed);

	// A recycled handle starts again from Pending, so a new program never
	// inherits the previous owner's Failed (or Ok) before the renderer has
	// processed it.
	table.reset(2);
	CHECK(table.get(2) == Table::Pending);
	table.resolve(2);
	CHECK(table.get(2) == Table::Ok);
	table.reset(1);
	CHECK(table.get(1) == Table::Pending);

	// Slots are independent.
	table.fail(3);
	CHECK(table.get(3) == Table::Failed && table.get(4) == Table::Pending);

	// Out of range (e.g. bgfx's invalid handle 0xffff) reads Failed, and writes
	// to it are ignored rather than corrupting memory.
	CHECK(table.get(8) == Table::Failed);
	CHECK(table.get(0xffff) == Table::Failed);
	table.reset(0xffff);
	table.fail(8);
	table.resolve(0xffff);

	puts("program status tests passed");
	return 0;
}
