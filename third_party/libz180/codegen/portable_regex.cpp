#include "portable_regex.h"
#include <regex>

// The opcode specifications use POSIX extended regular expressions.
int regcomp(regex_t* pattern, const char* expression, int)
{
    try {
        pattern->implementation = new std::regex(expression, std::regex::extended);
        return 0;
    } catch (const std::regex_error&) {
        return 1;
    }
}

int regexec(const regex_t* pattern, const char* text, size_t count,
            regmatch_t* matches, int)
{
    std::cmatch result;
    const auto& regex = *static_cast<const std::regex*>(pattern->implementation);
    if (!std::regex_search(text, result, regex, std::regex_constants::match_continuous))
        return 1;

    for (size_t i = 0; i < count; ++i) {
        if (i < result.size() && result[i].matched)
            matches[i] = {static_cast<int>(result.position(i)),
                          static_cast<int>(result.position(i) + result.length(i))};
        else
            matches[i] = {-1, -1};
    }
    return 0;
}

void regfree(regex_t* pattern)
{
    delete static_cast<std::regex*>(pattern->implementation);
}
