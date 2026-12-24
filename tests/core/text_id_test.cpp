#include "core/text_id.hpp"

#include "../check_test.hpp"

int main() {
    const auto chain = TextId::parse("base:chain");
    expect(chain && chain->text() == "base:chain" && chain->mod() == "base", "base:chain");
    bool all_refused = true;
    for (const char* text : {":", "chain", "base:", ":chain", "Base:chain", "base:chain:2", "base:../chain", "base:a/b",
                             "base:a.b", "base:a b", "a\\b:c", "base:ch\xC3\xA4in", "base:abcdefghijklmnopqrstuvwxyz0123456789"}) {
        all_refused = all_refused && !TextId::parse(text);
    }
    all_refused = all_refused && !TextId::parse({});
    expect(all_refused, "unsafe names are refused");

    ContentList<int> list;
    expect(list.add(*chain, 1) && !list.add(*chain, 2) && *list.find(*chain) == 1, "a name can only be taken once");
    list.add(*TextId::parse("my_mod:chain"), 3);
    expect(list.size() == 2 && list[*list.numberOf(*TextId::parse("my_mod:chain"))].value == 3, "two mods can use the same name");
    expect(list.find(*TextId::parse("base:club")) == nullptr && !list.numberOf(TextId()), "an unknown name finds nothing");
    return finishTest("text_id_test");
}
