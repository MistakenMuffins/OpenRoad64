#include "core/json.hpp"

#include <random>

#include "../check_test.hpp"

void expectError(const std::string& text, const char* wanted) {
    std::string error;
    const bool is_right = !parseJson(text, error) && error.find(wanted) != std::string::npos;
    std::printf("      %s\n", error.c_str());
    expect(is_right, wanted);
}

int main() {
    std::string error;
    const auto json = parseJson("\xEF\xBB\xBF{ \"id\": \"fast_fists\", \"version\": 2, \"on\": true, \"none\": null,\n"
                                " \"list\": [1, -2.5, 3e2], \"text\": \"a\\n\\\"b\\\" \\u00e4 \\ud83d\\ude00\", \"empty\": {} }", error);
    expect(json.has_value(), "reads every kind of value");
    expect(json && *json->find("version")->as<double>() == 2 && *json->find("on")->as<bool>(), "numbers and true");
    expect(json && json->find("list")->as<Json::List>()->size() == 3, "lists");
    expect(json && *json->find("text")->as<std::string>() == "a\n\"b\" \xC3\xA4 \xF0\x9F\x98\x80", "escapes and other alphabets");
    expect(json && json->find("missing") == nullptr && json->find("id")->as<double>() == nullptr, "missing or of another type: null");

    std::string control = "a\"\\\n\x01";
    const Json written{Json::Object{{control, Json{Json::List{Json{1.0}, Json{-0.25}, Json{1e12}, Json{true}, Json{}, Json{Json::Object{}}}}}, {"b", Json{std::string("\xC3\xA4")}}}};
    const auto again = parseJson(writeJson(written), error);
    expect(again && writeJson(*again) == writeJson(written) && again->find(control) != nullptr && *(*again->find(control)->as<Json::List>())[2].as<double>() == 1e12, "what is written can be read again");

    expectError("{\n \"a\": 1\n \"b\": 2 }", "line 3: expected ',' or '}'");
    expectError("{ \"a\": 1, \"a\": 2 }", "'a' is there twice");
    expectError("{ \"a\": \"no end }", "quotes that don't end");
    expectError("[1, 2] 3", "text after the end");
    expectError("[nan]", "expected a value");
    expectError("[-inf]", "expected a value");
    expectError("\"\\ud83d\"", "half a character");
    expectError("", "ends too early");
    expectError(std::string(100'000, '['), "too many levels");

    // Damaged files mustn't crash it; the memory check build finds reading past the end.
    std::mt19937 random(64);
    const std::string good = "{ \"a\": [1, true, \"x\\u00e4\"], \"b\": { \"c\": -1.5e3 } }";
    for (int i = 0; i < 200'000; i++) {
        std::string bad = good.substr(0, random() % (good.size() + 1));
        for (unsigned change = random() % 4; change > 0 && !bad.empty(); change--) {
            bad[random() % bad.size()] = static_cast<char>(random());
        }
        parseJson(bad, error);
    }
    expect(true, "200000 damaged texts");
    return finishTest("json_test");
}
