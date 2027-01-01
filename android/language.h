// The language of the phone, as the code that the Switch would give the game.
//
// The game only uses it until the player chooses another one in its options.
#pragma once
#include <string.h>

// `language` and `country` are the two letters of each, such as es and AR; the country can be empty.
inline const char *switch_language(const char *language, const char *country) {
    if (!strcmp(language, "es")) return strcmp(country, "ES") ? "es-419" : "es";
    constexpr struct {
        const char *language, *code;
    } kCodes[] = {{"fr", "fr"}, {"it", "it"}, {"de", "de"}, {"ru", "ru"}, {"pl", "pl"},
                  {"ja", "ja"}, {"ko", "ko"}, {"pt", "pt-BR"}, {"zh", "zh-CN"}};
    for (const auto &known : kCodes)
        if (!strcmp(language, known.language)) return known.code;
    return "en-US";  // what the game does not have
}
