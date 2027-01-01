// std::regex inlined in the program, as in main, over the locale, the ctype and the collate
// of the runtime. The ctype masks are those of the game: see run.py.
#include "guest_libc.h"

#include <regex>
#include <string>

// The methods main does not import are instantiated here.
template class std::__1::basic_string<char>;

static bool matches(const char *text, const char *pattern,
                    std::regex::flag_type flags = std::regex::ECMAScript) {
    return std::regex_match(text, std::regex(pattern, flags));
}

EXPORT uint64_t check_regex() {
    Checks check;
    check(matches("abc123", "[a-c]+\\d+") && !matches("abcx", "[a-c]+\\d+"));
    check(matches("a_9", "\\w+") && !matches("a-9", "\\w+"));
    check(matches(" \t", "\\s+") && matches("ab", "\\S+") && !matches("5", "\\D"));
    check(matches("Zz", "[[:alpha:]]+") && !matches("Z1", "[[:alpha:]]+"));
    check(matches("Zz9", "[[:alnum:]]+") && matches("!?", "[[:punct:]]+"));
    check(matches("fF0", "[[:xdigit:]]+") && !matches("g", "[[:xdigit:]]+"));
    check(matches("A", "[[:upper:]]") && !matches("a", "[[:upper:]]"));
    check(matches("a_", "[[:w:]]+") && matches(" ", "[[:blank:]]"));
    check(matches("HeLp", "help", std::regex::ECMAScript | std::regex::icase));
    check(matches("a", "[[:upper:]]", std::regex::ECMAScript | std::regex::icase));
    check(matches("b", "[a-c]", std::regex::ECMAScript | std::regex::collate));
    check(matches("-", "[[.hyphen.]]") && matches("e", "[[=e=]]"));
    check(matches("x", ".") && !matches("\n", "."));
    {
        std::cmatch found;
        check(std::regex_search("value = 42;", found, std::regex("(\\w+) = (\\d+)")) &&
              found[1].str() == "value" && found[2].str() == "42");
    }
    bool caught = false;
    try {
        std::regex bad("(");
    } catch (const std::regex_error &e) {
        caught = e.code() == std::regex_constants::error_paren;
    }
    check(caught);
    check(heap_is(0));
    return check.failed;
}
