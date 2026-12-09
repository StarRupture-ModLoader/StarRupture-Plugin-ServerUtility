// Unit tests of the kick op as the admin panel sends it (AdminOps::Apply with a panel caller).
// No project file: from a Visual Studio developer prompt, in the repo root:
//   cl /nologo /EHsc /std:c++17 /Isrc tests\admin_ops_kick_tests.cpp src\host_rules\admin_ops.cpp src\host_rules\rules_model.cpp src\host_rules\ini_file.cpp src\server_settings\stack_size_model.cpp /Fe:admin_ops_kick_tests.exe
//   admin_ops_kick_tests.exe
#include "host_rules/admin_ops.h"

#include <cstdio>
#include <string>
#include <vector>

static int g_checks = 0, g_failed = 0;

#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failed; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

int main()
{
	std::vector<PlayerList::Entry> list;
	PlayerList::Entry admin;  admin.id = "A1"; admin.admin = true;
	list.push_back(admin);

	std::vector<std::string> kicked, audits;
	AdminOps::Backend be;
	be.getModel  = [] { return RulesModel::Model(); };
	be.players   = [&] { return list; };
	be.connected = [](const std::string& id) { return id == "A1" || id == "P2"; };
	be.kick      = [&](const std::string& id, const std::string& reason, std::string&) { kicked.push_back(id + "|" + reason); return true; };
	be.audit     = [&](const std::string& line) { audits.push_back(line); };

	const uint64_t before = AdminOps::Revision();

	// A panel kick of a connected player: applied, logged, and counted as a change.
	AdminOps::Result r = AdminOps::Apply(be, AdminOps::Caller::FromPanel(), { AdminOps::Op{ "player.kick", { "P2", "" } } });
	CHECK(r.ok);
	CHECK(kicked.size() == 1 && kicked[0] == "P2|");
	CHECK(audits.size() == 1 && audits[0] == "[Admin] (panel) player.kick P2");

	// A player who is not connected is refused and nothing is kicked.
	r = AdminOps::Apply(be, AdminOps::Caller::FromPanel(), { AdminOps::Op{ "player.kick", { "P9", "" } } });
	CHECK(!r.ok && r.text == "player not found");
	CHECK(kicked.size() == 1);

	// The panel (like RCON) may kick an Admin; the in-game admin guard does not apply to it.
	r = AdminOps::Apply(be, AdminOps::Caller::FromPanel(), { AdminOps::Op{ "player.kick", { "A1", "" } } });
	CHECK(r.ok && kicked.size() == 2);

	// The same refusals as every other op: wrong argument count.
	r = AdminOps::Apply(be, AdminOps::Caller::FromPanel(), { AdminOps::Op{ "player.kick", { "P2" } } });
	CHECK(!r.ok && kicked.size() == 2);

	CHECK(AdminOps::Revision() >= before);

	std::printf("%d checks, %d failed\n", g_checks, g_failed);
	return g_failed ? 1 : 0;
}
