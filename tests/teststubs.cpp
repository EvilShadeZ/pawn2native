// Test-only component: natives starting with DBR_ (Discord bridge) and exec return 0.
#include <sdk.hpp>
#include <Server/Components/Pawn/pawn.hpp>
#include <cstring>

static cell AMX_NATIVE_CALL zero(AMX *, cell *) { return 0; }
struct TestStubs final : IComponent, PawnEventHandler {
	PROVIDE_UID(0x616d787374756273);
	StringView componentName() const override { return "Test stubs"; }
	SemanticVersion componentVersion() const override { return SemanticVersion(0, 1, 0, 0); }
	void onLoad(ICore *) override {}
	void onInit(IComponentList *list) override { list->queryComponent<IPawnComponent>()->getEventDispatcher().addEventHandler(this); }
	void onAmxLoad(IPawnScript &script) override {
		int n = 0;
		char name[64];
		script.NumNatives(&n);
		for (int i = 0; i < n; i++)
			if (script.GetNative(i, name) == AMX_ERR_NONE && (!strncmp(name, "DBR_", 4) || !strcmp(name, "exec"))) {
				script.Register(name, zero);
			}
	}
	void onAmxUnload(IPawnScript &) override {}
	void free() override {}
	void reset() override {}
};
COMPONENT_ENTRY_POINT() {
	static TestStubs *component = new TestStubs;
	return component;
}
