#pragma once

#include "mind_settings.hpp"

#include <cstdint>
#include <iosfwd>
#include <random>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

struct Concept {
    uint64_t id = 0;
    std::vector<float> pattern;
};

struct ObserveResult {
    uint64_t conceptId = 0;
    std::string normalizedWord;
    bool created = false;
};

struct LinkResult {
    enum class Status {
        Created,
        Updated,
        SelfLink,
        EmptyInput
    };

    Status status = Status::EmptyInput;
    uint64_t conceptId1 = 0;
    uint64_t conceptId2 = 0;
    std::string word1;
    std::string word2;
    float strength = 0.0f;
};

struct ActivatedConcept {
    uint64_t conceptId = 0;
    std::string word;
    float energy = 0.0f;
};

struct ActivateResult {
    bool found = false;
    std::string startWord;
    std::vector<ActivatedConcept> activated;
};

struct ForgottenLink {
    std::string word1;
    std::string word2;
};

struct TickResult {
    int ticksAdvanced = 0;
    uint64_t currentTick = 0;
    std::vector<ForgottenLink> forgottenLinks;
};

struct LearnResult {
    uint64_t currentTick = 0;
    std::vector<ForgottenLink> forgottenLinks;
    std::vector<ObserveResult> observed;
    int newLinks = 0;
    int strengthenedLinks = 0;
};

class Mind {
public:
    explicit Mind(const MindSettings& settings = MindSettings{});

    // Splits raw text on whitespace, lowercases ASCII, and separates leading/trailing punctuation.
    static std::vector<std::string> tokenize(const std::string& text);

    // Normalizes a single word to lowercase ASCII.
    static std::string normalizeWord(const std::string& word);

    // Looks up `word` in the label table; creates a new Concept if unseen.
    ObserveResult observeWord(const std::string& word);

    // Creates or updates a two-way link between two words.
    // Preserves stronger existing links using max(existing, initialLinkStrength).
    LinkResult linkWords(const std::string& rawWord1, const std::string& rawWord2);

    // Advances time by `count` ticks, applying one decay step per tick (no learning).
    TickResult advanceTicks(int count);

    // Processes a normal typed line: 1 tick + decay, tokenize/observe, and co-occurrence learning.
    LearnResult learnFromLine(const std::string& line);

    // Runs read-only spreading activation from `rawWord` without modifying the mind.
    ActivateResult activate(const std::string& rawWord) const;

    uint64_t currentTick() const;
    int maxTickAmount() const;
    std::size_t conceptCount() const;
    std::size_t linkCount() const;
    const Concept* findConceptByWord(const std::string& word) const;

    // Prints all current concepts, their labels, and their links in readable form.
    void printMind(std::ostream& out) const;

private:
    std::vector<float> generateRandomPattern();
    std::string primaryLabelFor(uint64_t conceptId) const;
    void applyDecayStep(std::vector<ForgottenLink>& forgottenOut);
    static bool isPunctuationToken(const std::string& token);

    MindSettings settings_;
    std::mt19937 rng_;
    uint64_t nextConceptId_ = 1;
    uint64_t tick_ = 0;

    // Separate lookup table: words are only labels pointing to concept IDs.
    std::unordered_map<std::string, uint64_t> wordToConcept_;
    std::unordered_map<uint64_t, Concept> concepts_;

    // Two-way adjacency map: conceptId -> (neighborId -> strength in [0, 1]).
    std::unordered_map<uint64_t, std::unordered_map<uint64_t, float>> links_;
};
