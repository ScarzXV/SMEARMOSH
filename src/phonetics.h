#pragma once
// Splits words into sung syllables and tells which ones rhyme.
#include <string>
#include <vector>

namespace sm {

struct Phon {
    std::string text;      // letters of this syllable
    std::string tight;     // vowel + ending sound; "" = too weak to rhyme
    std::string loose;     // vowel only
    bool stress = false;
    float weight = 1;      // relative length
};
// Punctuation stays attached. A '|' inside the word forces a split there.
std::vector<Phon> syllabify(const std::string& word);
std::string plainWord(const std::string& w);              // lowercase, no punctuation
std::vector<std::string> splitWords(const std::string& line);
float wordLikeness(const std::string& a, const std::string& b);   // 0..1, on plainWord()s

}  // namespace sm
