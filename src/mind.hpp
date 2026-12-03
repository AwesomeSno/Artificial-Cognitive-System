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

struct Fact {
    uint64_t subjectId = 0;
    uint64_t relationId = 0;
    uint64_t objectId = 0;
    float strength = 0.0f;
    uint64_t order = 0;
};

struct FactView {
    std::string subject;
    std::string relation;
    std::string object;
    float strength = 0.0f;
};

enum class CueSlot : uint32_t {
    First = 0,
    Last = 1
};

struct CueCounts {
    uint32_t s = 0;
    uint32_t q = 0;
};

struct CueView {
    CueSlot slot = CueSlot::First;
    uint64_t conceptId = 0;
    std::string word;
    uint32_t s = 0;
    uint32_t q = 0;
    float lean = 0.0f;
};

struct LastSentenceRecord {
    bool valid = false;
    uint64_t firstConceptId = 0;
    uint64_t lastConceptId = 0;
    std::vector<uint64_t> wordConceptIds;
    bool classifiedAsAsking = false;
};

struct UndoInfo {
    enum class State {
        None,
        Valid,
        Invalidated
    };

    State state = State::None;
    uint64_t subjectId = 0;
    uint64_t relationId = 0;
    uint64_t objectId = 0;
    bool factExistedBefore = false;
    float prevFactStrength = 0.0f;
    bool linkExistedBefore = false;
    float prevLinkStrength = 0.0f;
};

struct UndoReport {
    enum class Status {
        NothingToUndo,
        Undone,
        Invalidated
    };

    Status status = Status::NothingToUndo;
    std::string subject;
    std::string relation;
    std::string object;
};

struct StatementActionResult {
    enum class Status {
        NotThreeWords,
        SameSubjectAndObject,
        Taught,
        Strengthened
    };

    Status status = Status::NotThreeWords;
    std::string subject;
    std::string relation;
    std::string object;
    float strength = 0.0f;
};

struct QuestionReply {
    enum class Kind {
        TooManyRelations,
        TooManyThings,
        NoThingsWithTopic,
        NoThingsNoTopic,
        OneThingNoMatch,
        OneThingMatches,
        TwoThingsDirect,
        TwoThingsReverse,
        TwoThingsNoMatch
    };

    Kind kind = Kind::NoThingsNoTopic;
    std::string topicOrFirstThing;
    std::vector<FactView> shownFacts;
    std::size_t extraCount = 0;
};

struct CorrectionResult {
    bool corrected = false;
    bool nowAsking = false;
    UndoReport undo;
    StatementActionResult statementAction;
    QuestionReply questionReply;
};

struct ObserveResult {
    uint64_t conceptId = 0;
    std::string normalizedWord;
    bool created = false;
    std::size_t totalConcepts = 0;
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

struct TeachResult {
    enum class Status {
        Taught,
        Strengthened,
        SameSubjectAndObject,
        InvalidArgs
    };

    Status status = Status::InvalidArgs;
    std::string subject;
    std::string relation;
    std::string object;
    float strength = 0.0f;
};

struct UnteachResult {
    enum class Status {
        Removed,
        NotFound,
        InvalidArgs
    };

    Status status = Status::InvalidArgs;
    std::string subject;
    std::string relation;
    std::string object;
};

struct FactsQueryResult {
    bool found = true;
    std::string filterWord;
    std::vector<FactView> facts;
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

struct ForgottenFact {
    std::string subject;
    std::string relation;
    std::string object;
};

struct TickResult {
    int ticksAdvanced = 0;
    uint64_t currentTick = 0;
    std::vector<ForgottenLink> forgottenLinks;
    std::vector<ForgottenFact> forgottenFacts;
};

struct LearnResult {
    uint64_t currentTick = 0;
    std::vector<ForgottenLink> forgottenLinks;
    std::vector<ForgottenFact> forgottenFacts;
    std::vector<ObserveResult> observed;
    bool ranLinkLearning = false;
    int newLinks = 0;
    int strengthenedLinks = 0;
    bool classified = false;
    bool isAsking = false;
    float intentScore = 0.0f;
    StatementActionResult statementAction;
    QuestionReply questionReply;
};

struct SaveResult {
    bool ok = false;
    std::string absolutePath;
    std::string errorMessage;
};

struct LoadResult {
    enum class Status {
        Loaded,
        NotFound,
        InvalidFile
    };

    Status status = Status::NotFound;
    std::string absolutePath;
    std::string renamedPath;
    std::string errorMessage;
};

class Mind {
public:
    explicit Mind(const MindSettings& settings = MindSettings{});

    // Splits raw text on ASCII whitespace, lowercases ASCII, and separates leading/trailing ASCII punctuation.
    // Non-ASCII bytes (>= 0x80) are preserved untouched as ordinary word bytes.
    static std::vector<std::string> tokenize(const std::string& text);

    // Lowercases ASCII characters only; non-ASCII bytes are untouched.
    static std::string normalizeWord(const std::string& word);

    // Returns true if `token` is a single ASCII punctuation character.
    static bool isPunctuationToken(const std::string& token);

    // Looks up `word` in the label table; creates a new Concept if unseen.
    ObserveResult observeWord(const std::string& word);

    // Creates or updates a two-way link between two words.
    // Preserves stronger existing links using max(existing, initialLinkStrength).
    LinkResult linkWords(const std::string& rawWord1, const std::string& rawWord2);

    // Teaches a directional fact (subject, relation, object) from tokenized words.
    TeachResult teachFact(const std::string& rawArgs);

    // Removes a directional fact without touching links or concepts.
    UnteachResult unteachFact(const std::string& rawArgs);

    // Read-only query of all facts or facts where `rawWord` is subject or object.
    FactsQueryResult queryFacts(const std::string& rawWord) const;

    // Advances time by `count` ticks, applying one decay step per tick (no learning).
    TickResult advanceTicks(int count);

    // Processes a normal typed line: 1 tick + decay, observeWord, optional link learning, intent, and reply.
    LearnResult learnFromLine(const std::string& line);

    // Undoes last stored fact (if valid), flips class of last sentence, and re-acts under new class.
    CorrectionResult flipAndReapplyLastSentence();

    // Returns all cues sorted by |lean| descending, then First before Last, then conceptId.
    std::vector<CueView> listCues() const;

    // Runs read-only spreading activation from `rawWord` without modifying the mind.
    ActivateResult activate(const std::string& rawWord) const;

    // Atomically saves the complete mind state to `path` via a temporary file.
    SaveResult saveToFile(const std::string& path) const;

    // Loads and strictly validates a saved mind file; renames invalid files to .unreadable[.N].
    LoadResult loadFromFile(const std::string& path);

    uint64_t currentTick() const;
    int maxTickAmount() const;
    std::size_t conceptCount() const;
    std::size_t linkCount() const;
    std::size_t factCount() const;
    std::size_t cueCount() const;
    const Concept* findConceptByWord(const std::string& word) const;

    // Prints all current concepts, their labels, and their links in readable form.
    void printMind(std::ostream& out) const;

private:
    static std::vector<std::string> extractWordTokens(const std::string& text);
    static float computeCueLean(const CueCounts& counts);

    float cueLeanFor(CueSlot slot, uint64_t conceptId) const;
    std::vector<float> generateRandomPattern();
    std::string primaryLabelFor(uint64_t conceptId) const;
    void strengthenLink(uint64_t a, uint64_t b, int* newLinksCount, int* strengthenedLinksCount);
    void applyDecayStep(std::vector<ForgottenLink>& forgottenLinksOut,
                        std::vector<ForgottenFact>& forgottenFactsOut);
    void invalidateUndoIfValid();
    StatementActionResult storeFactFromIds(uint64_t subjectId,
                                           uint64_t relationId,
                                           uint64_t objectId,
                                           bool recordUndo);
    StatementActionResult actOnStatement(const std::vector<uint64_t>& wordConceptIds);
    QuestionReply answerQuestion(const std::vector<uint64_t>& wordConceptIds) const;
    UndoReport applyUndoIfValid();

    MindSettings settings_;
    std::mt19937 rng_;
    uint64_t nextConceptId_ = 1;
    uint64_t nextFactOrder_ = 1;
    uint64_t tick_ = 0;

    // Separate lookup table: words are only labels pointing to concept IDs.
    std::unordered_map<std::string, uint64_t> wordToConcept_;
    std::unordered_map<uint64_t, Concept> concepts_;

    // Two-way adjacency map: conceptId -> (neighborId -> strength in [0, 1]).
    std::unordered_map<uint64_t, std::unordered_map<uint64_t, float>> links_;

    // Directional facts: (subjectId, relationId, objectId) -> strength in (0, 1].
    std::vector<Fact> facts_;

    struct CueKey {
        CueSlot slot = CueSlot::First;
        uint64_t conceptId = 0;
        bool operator==(const CueKey& other) const {
            return slot == other.slot && conceptId == other.conceptId;
        }
    };
    struct CueKeyHash {
        std::size_t operator()(const CueKey& k) const {
            const std::size_t h1 = std::hash<uint64_t>{}(k.conceptId);
            const std::size_t h2 = std::hash<uint32_t>{}(static_cast<uint32_t>(k.slot));
            return h1 ^ (h2 + 0x9e3779b9U + (h1 << 6) + (h1 >> 2));
        }
    };
    std::unordered_map<CueKey, CueCounts, CueKeyHash> cues_;
    LastSentenceRecord lastSentence_;
    UndoInfo undo_;
};
