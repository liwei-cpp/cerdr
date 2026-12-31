#include "common/say.h"

#include <atomic>
#include <fstream>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>

#include "common/language.h"
#include "common/paths.h"

namespace cerdr {
namespace {

struct Texts {
    std::string language;
    std::map<std::string, std::string, std::less<>> of;  // 原文 → 译文
};

std::atomic<std::shared_ptr<const Texts>> used;

}  // namespace

void setLanguage(const std::string& language) {
    if (!isLanguage(language)) return;
    auto texts = std::make_shared<Texts>();
    texts->language = language;
    for (const std::string& name : translationsFor(language)) {
        std::ifstream in(bundledDir() + "/i18n/programs/" + name + ".json");
        const auto found = nlohmann::json::parse(in, nullptr, false, true);
        if (!found.is_object()) continue;
        for (const auto& [from, to] : found.items())
            if (to.is_string()) texts->of[from] = to.get<std::string>();
    }
    used = std::move(texts);
}

std::string currentLanguage() {
    const auto texts = used.load();
    return texts ? texts->language : "zh";
}

std::string sayText(std::string_view text) {
    if (const auto texts = used.load())
        if (const auto it = texts->of.find(text); it != texts->of.end()) return it->second;
    return std::string(text);
}

std::string sayWith(std::string_view text, std::format_args values) {
    try {
        return std::vformat(sayText(text), values);
    } catch (const std::format_error&) {  // 译文写错了
        return std::vformat(text, values);
    }
}

}  // namespace cerdr
