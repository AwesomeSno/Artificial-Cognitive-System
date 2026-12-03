#include "mind.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <ostream>
#include <queue>
#include <unordered_set>

namespace {

bool isAsciiWhitespace(unsigned char uc) {
    return uc < 0x80 && std::isspace(uc) != 0;
}

bool isAsciiPunct(unsigned char uc) {
    return uc < 0x80 && std::ispunct(uc) != 0;
}

unsigned char toAsciiLower(unsigned char uc) {
    return uc < 0x80 ? static_cast<unsigned char>(std::tolower(uc)) : uc;
}

} // namespace

Mind::Mind(const MindSettings& settings)
    : settings_(settings),
      rng_(std::random_device{}()) {}

std::string Mind::normalizeWord(const std::string& word) {
    std::string result;
    result.reserve(word.size());
    for (char ch : word) {
        const auto uc = static_cast<unsigned char>(ch);
        result.push_back(static_cast<char>(toAsciiLower(uc)));
    }
    return result;
}

bool Mind::isPunctuationToken(const std::string& token) {
    return token.size() == 1 && isAsciiPunct(static_cast<unsigned char>(token[0]));
}

std::vector<std::string> Mind::tokenize(const std::string& text) {
    std::vector<std::string> tokens;
    std::size_t idx = 0;
    const std::size_t n = text.size();

    while (idx < n) {
        while (idx < n && isAsciiWhitespace(static_cast<unsigned char>(text[idx]))) {
            ++idx;
        }
        if (idx >= n) {
            break;
        }

        const std::size_t chunkStart = idx;
        while (idx < n && !isAsciiWhitespace(static_cast<unsigned char>(text[idx]))) {
            ++idx;
        }

        const std::string normalized = normalizeWord(text.substr(chunkStart, idx - chunkStart));
        std::size_t start = 0;

        // Peel leading ASCII punctuation characters in original order.
        while (start < normalized.size() &&
               isAsciiPunct(static_cast<unsigned char>(normalized[start]))) {
            tokens.emplace_back(1, normalized[start]);
            ++start;
        }

        if (start == normalized.size()) {
            continue;
        }

        // Peel trailing ASCII punctuation characters while preserving internal punctuation.
        std::size_t end = normalized.size();
        while (end > start &&
               isAsciiPunct(static_cast<unsigned char>(normalized[end - 1]))) {
            --end;
        }

        if (end > start) {
            tokens.push_back(normalized.substr(start, end - start));
        }

        for (std::size_t i = end; i < normalized.size(); ++i) {
            tokens.emplace_back(1, normalized[i]);
        }
    }

    return tokens;
}

std::vector<std::string> Mind::extractWordTokens(const std::string& text) {
    std::vector<std::string> words;
    for (const std::string& token : tokenize(text)) {
        if (!isPunctuationToken(token)) {
            words.push_back(token);
        }
    }
    return words;
}

std::vector<float> Mind::generateRandomPattern() {
    std::uniform_real_distribution<float> dist(settings_.patternMin, settings_.patternMax);
    std::vector<float> pattern(settings_.patternSize);
    for (float& val : pattern) {
        val = dist(rng_);
    }
    return pattern;
}

ObserveResult Mind::observeWord(const std::string& word) {
    const std::string key = normalizeWord(word);
    auto it = wordToConcept_.find(key);
    if (it != wordToConcept_.end()) {
        return ObserveResult{it->second, key, false, concepts_.size()};
    }

    const uint64_t id = nextConceptId_++;
    Concept concept;
    concept.id = id;
    concept.pattern = generateRandomPattern();

    concepts_.emplace(id, std::move(concept));
    wordToConcept_.emplace(key, id);

    return ObserveResult{id, key, true, concepts_.size()};
}

void Mind::invalidateUndoIfValid() {
    if (undo_.state == UndoInfo::State::Valid) {
        undo_.state = UndoInfo::State::Invalidated;
    }
}

void Mind::strengthenLink(uint64_t a,
                          uint64_t b,
                          int* newLinksCount,
                          int* strengthenedLinksCount) {
    auto& neighborsA = links_[a];
    auto it = neighborsA.find(b);
    float strength = 0.0f;
    if (it == neighborsA.end()) {
        if (newLinksCount != nullptr) {
            ++(*newLinksCount);
        }
    } else {
        strength = it->second;
        if (strengthenedLinksCount != nullptr) {
            ++(*strengthenedLinksCount);
        }
    }

    strength = std::clamp(
        strength + settings_.learningRate * (1.0f - strength), 0.0f, 1.0f);
    neighborsA[b] = strength;
    links_[b][a] = strength;
}

LinkResult Mind::linkWords(const std::string& rawWord1, const std::string& rawWord2) {
    const std::string w1 = normalizeWord(rawWord1);
    const std::string w2 = normalizeWord(rawWord2);

    if (w1.empty() || w2.empty()) {
        return LinkResult{LinkResult::Status::EmptyInput, 0, 0, w1, w2, 0.0f};
    }

    invalidateUndoIfValid();

    const ObserveResult obs1 = observeWord(w1);
    const ObserveResult obs2 = observeWord(w2);

    if (obs1.conceptId == obs2.conceptId) {
        return LinkResult{LinkResult::Status::SelfLink, obs1.conceptId, obs2.conceptId, w1, w2, 0.0f};
    }

    const float initial = std::clamp(settings_.initialLinkStrength, 0.0f, 1.0f);
    auto& neighbors1 = links_[obs1.conceptId];
    auto existingIt = neighbors1.find(obs2.conceptId);
    const bool alreadyLinked = (existingIt != neighbors1.end());
    const float strength = alreadyLinked ? std::max(existingIt->second, initial) : initial;

    neighbors1[obs2.conceptId] = strength;
    links_[obs2.conceptId][obs1.conceptId] = strength;

    LinkResult res;
    res.status = alreadyLinked ? LinkResult::Status::Updated : LinkResult::Status::Created;
    res.conceptId1 = obs1.conceptId;
    res.conceptId2 = obs2.conceptId;
    res.word1 = w1;
    res.word2 = w2;
    res.strength = strength;
    return res;
}

StatementActionResult Mind::storeFactFromIds(uint64_t subjectId,
                                             uint64_t relationId,
                                             uint64_t objectId,
                                             bool recordUndo) {
    StatementActionResult res;
    res.subject = primaryLabelFor(subjectId);
    res.relation = primaryLabelFor(relationId);
    res.object = primaryLabelFor(objectId);

    if (subjectId == objectId) {
        if (recordUndo) {
            undo_.state = UndoInfo::State::None;
        }
        res.status = StatementActionResult::Status::SameSubjectAndObject;
        return res;
    }

    Fact* existing = nullptr;
    for (Fact& fact : facts_) {
        if (fact.subjectId == subjectId &&
            fact.relationId == relationId &&
            fact.objectId == objectId) {
            existing = &fact;
            break;
        }
    }

    if (recordUndo) {
        undo_.state = UndoInfo::State::Valid;
        undo_.subjectId = subjectId;
        undo_.relationId = relationId;
        undo_.objectId = objectId;
        undo_.factExistedBefore = (existing != nullptr);
        undo_.prevFactStrength = (existing != nullptr) ? existing->strength : 0.0f;

        auto linkMapIt = links_.find(subjectId);
        if (linkMapIt != links_.end()) {
            auto neighborIt = linkMapIt->second.find(objectId);
            if (neighborIt != linkMapIt->second.end()) {
                undo_.linkExistedBefore = true;
                undo_.prevLinkStrength = neighborIt->second;
            } else {
                undo_.linkExistedBefore = false;
                undo_.prevLinkStrength = 0.0f;
            }
        } else {
            undo_.linkExistedBefore = false;
            undo_.prevLinkStrength = 0.0f;
        }
    }

    if (existing != nullptr) {
        existing->strength = std::clamp(
            existing->strength + settings_.learningRate * (1.0f - existing->strength),
            0.0f,
            1.0f);
        res.status = StatementActionResult::Status::Strengthened;
        res.strength = existing->strength;
    } else {
        const float initialStrength = std::clamp(settings_.taughtFactStrength, 0.0f, 1.0f);
        facts_.push_back(Fact{subjectId, relationId, objectId, initialStrength, nextFactOrder_++});
        res.status = StatementActionResult::Status::Taught;
        res.strength = initialStrength;
    }

    // Nudge only the association link between subject and object, never the relation word.
    strengthenLink(subjectId, objectId, nullptr, nullptr);
    return res;
}

TeachResult Mind::teachFact(const std::string& rawArgs) {
    TeachResult res;
    const std::vector<std::string> words = extractWordTokens(rawArgs);
    if (words.size() != 3) {
        res.status = TeachResult::Status::InvalidArgs;
        return res;
    }

    res.subject = words[0];
    res.relation = words[1];
    res.object = words[2];

    // Refuse self-referential facts before creating any concept.
    if (res.subject == res.object) {
        res.status = TeachResult::Status::SameSubjectAndObject;
        return res;
    }

    invalidateUndoIfValid();

    const uint64_t subjectId = observeWord(res.subject).conceptId;
    const uint64_t relationId = observeWord(res.relation).conceptId;
    const uint64_t objectId = observeWord(res.object).conceptId;

    const StatementActionResult stored = storeFactFromIds(subjectId, relationId, objectId, false);
    res.status = (stored.status == StatementActionResult::Status::Strengthened)
                     ? TeachResult::Status::Strengthened
                     : TeachResult::Status::Taught;
    res.strength = stored.strength;
    return res;
}

UnteachResult Mind::unteachFact(const std::string& rawArgs) {
    UnteachResult res;
    const std::vector<std::string> words = extractWordTokens(rawArgs);
    if (words.size() != 3) {
        res.status = UnteachResult::Status::InvalidArgs;
        return res;
    }

    invalidateUndoIfValid();

    res.subject = words[0];
    res.relation = words[1];
    res.object = words[2];

    const Concept* subjectConcept = findConceptByWord(res.subject);
    const Concept* relationConcept = findConceptByWord(res.relation);
    const Concept* objectConcept = findConceptByWord(res.object);

    if (subjectConcept == nullptr || relationConcept == nullptr || objectConcept == nullptr) {
        res.status = UnteachResult::Status::NotFound;
        return res;
    }

    for (auto it = facts_.begin(); it != facts_.end(); ++it) {
        if (it->subjectId == subjectConcept->id &&
            it->relationId == relationConcept->id &&
            it->objectId == objectConcept->id) {
            facts_.erase(it);
            res.status = UnteachResult::Status::Removed;
            return res;
        }
    }

    res.status = UnteachResult::Status::NotFound;
    return res;
}

FactsQueryResult Mind::queryFacts(const std::string& rawWord) const {
    FactsQueryResult res;
    const bool hasFilter = !rawWord.empty();
    uint64_t filterId = 0;

    if (hasFilter) {
        res.filterWord = normalizeWord(rawWord);
        const Concept* concept = findConceptByWord(res.filterWord);
        if (concept == nullptr) {
            res.found = false;
            return res;
        }
        filterId = concept->id;
    }

    std::vector<const Fact*> matching;
    for (const Fact& fact : facts_) {
        if (!hasFilter || fact.subjectId == filterId || fact.objectId == filterId) {
            matching.push_back(&fact);
        }
    }

    std::sort(matching.begin(), matching.end(), [](const Fact* a, const Fact* b) {
        if (a->strength != b->strength) {
            return a->strength > b->strength;
        }
        return a->order < b->order;
    });

    res.facts.reserve(matching.size());
    for (const Fact* fact : matching) {
        res.facts.push_back(FactView{
            primaryLabelFor(fact->subjectId),
            primaryLabelFor(fact->relationId),
            primaryLabelFor(fact->objectId),
            fact->strength
        });
    }

    return res;
}

StatementActionResult Mind::actOnStatement(const std::vector<uint64_t>& wordConceptIds) {
    if (wordConceptIds.size() != 3) {
        undo_.state = UndoInfo::State::None;
        return StatementActionResult{StatementActionResult::Status::NotThreeWords, {}, {}, {}, 0.0f};
    }

    return storeFactFromIds(wordConceptIds[0], wordConceptIds[1], wordConceptIds[2], true);
}

QuestionReply Mind::answerQuestion(const std::vector<uint64_t>& wordConceptIds) const {
    QuestionReply reply;

    enum class TokenRole {
        Relation,
        Thing,
        Unknown
    };

    auto roleFor = [&](uint64_t id) {
        bool usedAsRelation = false;
        bool usedAsThing = false;
        for (const Fact& fact : facts_) {
            if (fact.relationId == id) {
                usedAsRelation = true;
            }
            if (fact.subjectId == id || fact.objectId == id) {
                usedAsThing = true;
            }
        }
        if (usedAsRelation) {
            return TokenRole::Relation;
        }
        if (usedAsThing) {
            return TokenRole::Thing;
        }
        return TokenRole::Unknown;
    };

    std::vector<uint64_t> distinctIds;
    std::unordered_set<uint64_t> seen;
    for (uint64_t id : wordConceptIds) {
        if (seen.insert(id).second) {
            distinctIds.push_back(id);
        }
    }

    std::vector<uint64_t> relations;
    std::vector<uint64_t> things;
    for (uint64_t id : distinctIds) {
        const TokenRole role = roleFor(id);
        if (role == TokenRole::Relation) {
            relations.push_back(id);
        } else if (role == TokenRole::Thing) {
            things.push_back(id);
        }
    }

    if (relations.size() > 1) {
        reply.kind = QuestionReply::Kind::TooManyRelations;
        return reply;
    }

    if (things.size() >= 3) {
        reply.kind = QuestionReply::Kind::TooManyThings;
        return reply;
    }

    if (things.empty()) {
        for (auto it = wordConceptIds.rbegin(); it != wordConceptIds.rend(); ++it) {
            if (roleFor(*it) != TokenRole::Relation) {
                reply.kind = QuestionReply::Kind::NoThingsWithTopic;
                reply.topicOrFirstThing = primaryLabelFor(*it);
                return reply;
            }
        }
        reply.kind = QuestionReply::Kind::NoThingsNoTopic;
        return reply;
    }

    const bool hasRelation = (relations.size() == 1);
    const uint64_t relationId = hasRelation ? relations[0] : 0;

    auto sortAndCap = [&](std::vector<const Fact*>& matches) {
        std::sort(matches.begin(), matches.end(), [](const Fact* a, const Fact* b) {
            if (a->strength != b->strength) {
                return a->strength > b->strength;
            }
            return a->order < b->order;
        });

        const std::size_t cap = settings_.maxAnswerFacts;
        const std::size_t toShow = std::min(matches.size(), cap);
        reply.shownFacts.reserve(toShow);
        for (std::size_t i = 0; i < toShow; ++i) {
            const Fact* f = matches[i];
            reply.shownFacts.push_back(FactView{
                primaryLabelFor(f->subjectId),
                primaryLabelFor(f->relationId),
                primaryLabelFor(f->objectId),
                f->strength
            });
        }
        reply.extraCount = (matches.size() > cap) ? (matches.size() - cap) : 0;
    };

    if (things.size() == 1) {
        const uint64_t x = things[0];
        reply.topicOrFirstThing = primaryLabelFor(x);

        std::vector<const Fact*> matches;
        for (const Fact& fact : facts_) {
            if ((fact.subjectId == x || fact.objectId == x) &&
                (!hasRelation || fact.relationId == relationId)) {
                matches.push_back(&fact);
            }
        }

        if (matches.empty()) {
            reply.kind = QuestionReply::Kind::OneThingNoMatch;
            return reply;
        }

        reply.kind = QuestionReply::Kind::OneThingMatches;
        sortAndCap(matches);
        return reply;
    }

    // Two things X1, X2 in typed order
    const uint64_t x1 = things[0];
    const uint64_t x2 = things[1];
    reply.topicOrFirstThing = primaryLabelFor(x1);

    std::vector<const Fact*> directMatches;
    for (const Fact& fact : facts_) {
        if (fact.subjectId == x1 && fact.objectId == x2 &&
            (!hasRelation || fact.relationId == relationId)) {
            directMatches.push_back(&fact);
        }
    }
    if (!directMatches.empty()) {
        reply.kind = QuestionReply::Kind::TwoThingsDirect;
        sortAndCap(directMatches);
        return reply;
    }

    std::vector<const Fact*> reverseMatches;
    for (const Fact& fact : facts_) {
        if (fact.subjectId == x2 && fact.objectId == x1 &&
            (!hasRelation || fact.relationId == relationId)) {
            reverseMatches.push_back(&fact);
        }
    }
    if (!reverseMatches.empty()) {
        reply.kind = QuestionReply::Kind::TwoThingsReverse;
        sortAndCap(reverseMatches);
        return reply;
    }

    reply.kind = QuestionReply::Kind::TwoThingsNoMatch;
    return reply;
}

UndoReport Mind::applyUndoIfValid() {
    UndoReport report;
    if (undo_.state == UndoInfo::State::None) {
        report.status = UndoReport::Status::NothingToUndo;
        return report;
    }
    if (undo_.state == UndoInfo::State::Invalidated) {
        report.status = UndoReport::Status::Invalidated;
        return report;
    }

    // Restore fact
    if (undo_.factExistedBefore) {
        for (Fact& fact : facts_) {
            if (fact.subjectId == undo_.subjectId &&
                fact.relationId == undo_.relationId &&
                fact.objectId == undo_.objectId) {
                fact.strength = undo_.prevFactStrength;
                break;
            }
        }
    } else {
        for (auto it = facts_.begin(); it != facts_.end(); ++it) {
            if (it->subjectId == undo_.subjectId &&
                it->relationId == undo_.relationId &&
                it->objectId == undo_.objectId) {
                facts_.erase(it);
                break;
            }
        }
    }

    // Restore association link between subject and object
    if (undo_.linkExistedBefore) {
        links_[undo_.subjectId][undo_.objectId] = undo_.prevLinkStrength;
        links_[undo_.objectId][undo_.subjectId] = undo_.prevLinkStrength;
    } else {
        auto it1 = links_.find(undo_.subjectId);
        if (it1 != links_.end()) {
            it1->second.erase(undo_.objectId);
        }
        auto it2 = links_.find(undo_.objectId);
        if (it2 != links_.end()) {
            it2->second.erase(undo_.subjectId);
        }
    }

    report.status = UndoReport::Status::Undone;
    report.subject = primaryLabelFor(undo_.subjectId);
    report.relation = primaryLabelFor(undo_.relationId);
    report.object = primaryLabelFor(undo_.objectId);

    undo_.state = UndoInfo::State::None;
    return report;
}

float Mind::computeCueLean(const CueCounts& counts) {
    const float q = static_cast<float>(counts.q);
    const float s = static_cast<float>(counts.s);
    return (q - s) / (q + s + 1.0f);
}

float Mind::cueLeanFor(CueSlot slot, uint64_t conceptId) const {
    auto it = cues_.find(CueKey{slot, conceptId});
    if (it == cues_.end()) {
        return 0.0f;
    }
    return computeCueLean(it->second);
}

// One typed line equals one tick. Each tick applies one multiplicative decay step to links and facts.
void Mind::applyDecayStep(std::vector<ForgottenLink>& forgottenLinksOut,
                          std::vector<ForgottenFact>& forgottenFactsOut) {
    struct LinkPair {
        uint64_t a;
        uint64_t b;
        float strength;
    };

    std::vector<LinkPair> pairs;
    for (const auto& [idA, neighbors] : links_) {
        for (const auto& [idB, strength] : neighbors) {
            if (idA < idB) {
                pairs.push_back(LinkPair{idA, idB, strength});
            }
        }
    }

    std::sort(pairs.begin(), pairs.end(), [](const LinkPair& lhs, const LinkPair& rhs) {
        if (lhs.a != rhs.a) {
            return lhs.a < rhs.a;
        }
        return lhs.b < rhs.b;
    });

    const float linkFactor = 1.0f - settings_.decayRate;
    for (const LinkPair& pair : pairs) {
        const float decayed = pair.strength * linkFactor;
        if (decayed < settings_.forgetThreshold) {
            links_[pair.a].erase(pair.b);
            links_[pair.b].erase(pair.a);
            forgottenLinksOut.push_back(
                ForgottenLink{primaryLabelFor(pair.a), primaryLabelFor(pair.b)});
        } else {
            links_[pair.a][pair.b] = decayed;
            links_[pair.b][pair.a] = decayed;
        }
    }

    const float factFactor = 1.0f - settings_.factDecayRate;
    std::vector<Fact> remainingFacts;
    remainingFacts.reserve(facts_.size());
    for (Fact& fact : facts_) {
        fact.strength *= factFactor;
        if (fact.strength < settings_.forgetThreshold) {
            forgottenFactsOut.push_back(ForgottenFact{
                primaryLabelFor(fact.subjectId),
                primaryLabelFor(fact.relationId),
                primaryLabelFor(fact.objectId)
            });
        } else {
            remainingFacts.push_back(fact);
        }
    }
    facts_ = std::move(remainingFacts);
}

TickResult Mind::advanceTicks(int count) {
    invalidateUndoIfValid();

    TickResult result;
    result.ticksAdvanced = count;
    for (int i = 0; i < count; ++i) {
        ++tick_;
        applyDecayStep(result.forgottenLinks, result.forgottenFacts);
    }
    result.currentTick = tick_;
    return result;
}

LearnResult Mind::learnFromLine(const std::string& line) {
    LearnResult result;
    const std::vector<std::string> tokens = tokenize(line);
    if (tokens.empty()) {
        result.currentTick = tick_;
        return result;
    }

    // 1. One typed line equals one tick: advance time and decay existing links and facts.
    ++tick_;
    applyDecayStep(result.forgottenLinks, result.forgottenFacts);
    result.currentTick = tick_;

    // 2. Observe every token (including punctuation).
    std::vector<uint64_t> allTokenConceptIds;
    allTokenConceptIds.reserve(tokens.size());
    std::vector<uint64_t> wordConceptIds;
    std::vector<uint64_t> uniqueWordConceptIds;
    std::unordered_set<uint64_t> seenIds;

    for (const std::string& token : tokens) {
        const ObserveResult obs = observeWord(token);
        result.observed.push_back(obs);
        allTokenConceptIds.push_back(obs.conceptId);

        if (!isPunctuationToken(token)) {
            wordConceptIds.push_back(obs.conceptId);
        }
        if (!settings_.learnFromPunctuation && isPunctuationToken(token)) {
            continue;
        }
        if (seenIds.insert(obs.conceptId).second) {
            uniqueWordConceptIds.push_back(obs.conceptId);
        }
    }

    // 3. Word-pair co-occurrence link learning runs only when typedLinesLearnLinks is enabled.
    if (settings_.typedLinesLearnLinks) {
        result.ranLinkLearning = true;
        for (std::size_t i = 0; i < uniqueWordConceptIds.size(); ++i) {
            for (std::size_t j = i + 1; j < uniqueWordConceptIds.size(); ++j) {
                strengthenLink(
                    uniqueWordConceptIds[i],
                    uniqueWordConceptIds[j],
                    &result.newLinks,
                    &result.strengthenedLinks);
            }
        }
    }

    // 4. Classify using first and last token concepts, then update cue counts and last sentence.
    const uint64_t firstId = allTokenConceptIds.front();
    const uint64_t lastId = allTokenConceptIds.back();
    const float score = cueLeanFor(CueSlot::First, firstId) + cueLeanFor(CueSlot::Last, lastId);
    const bool isAsking = (score >= settings_.intentMargin);

    CueCounts& firstCounts = cues_[CueKey{CueSlot::First, firstId}];
    CueCounts& lastCounts = cues_[CueKey{CueSlot::Last, lastId}];
    if (isAsking) {
        ++firstCounts.q;
        ++lastCounts.q;
    } else {
        ++firstCounts.s;
        ++lastCounts.s;
    }

    lastSentence_ = LastSentenceRecord{true, firstId, lastId, wordConceptIds, isAsking};
    result.classified = true;
    result.isAsking = isAsking;
    result.intentScore = score;

    // 5. Act on the decision.
    if (isAsking) {
        undo_.state = UndoInfo::State::None;
        result.questionReply = answerQuestion(wordConceptIds);
    } else {
        result.statementAction = actOnStatement(wordConceptIds);
    }

    return result;
}

CorrectionResult Mind::flipAndReapplyLastSentence() {
    CorrectionResult res;
    if (!lastSentence_.valid) {
        return res;
    }

    // (a) Undo previous stored fact if valid.
    res.undo = applyUndoIfValid();

    // (b) Flip class in cue counts.
    CueCounts& firstCounts = cues_[CueKey{CueSlot::First, lastSentence_.firstConceptId}];
    CueCounts& lastCounts = cues_[CueKey{CueSlot::Last, lastSentence_.lastConceptId}];

    if (lastSentence_.classifiedAsAsking) {
        if (firstCounts.q > 0) {
            --firstCounts.q;
        }
        if (lastCounts.q > 0) {
            --lastCounts.q;
        }
        ++firstCounts.s;
        ++lastCounts.s;
        lastSentence_.classifiedAsAsking = false;
    } else {
        if (firstCounts.s > 0) {
            --firstCounts.s;
        }
        if (lastCounts.s > 0) {
            --lastCounts.s;
        }
        ++firstCounts.q;
        ++lastCounts.q;
        lastSentence_.classifiedAsAsking = true;
    }

    res.corrected = true;
    res.nowAsking = lastSentence_.classifiedAsAsking;

    // (c) Act on the sentence again under its new class.
    if (res.nowAsking) {
        res.questionReply = answerQuestion(lastSentence_.wordConceptIds);
    } else {
        res.statementAction = actOnStatement(lastSentence_.wordConceptIds);
    }

    return res;
}

std::vector<CueView> Mind::listCues() const {
    std::vector<CueView> views;
    views.reserve(cues_.size());
    for (const auto& [key, counts] : cues_) {
        views.push_back(CueView{
            key.slot,
            key.conceptId,
            primaryLabelFor(key.conceptId),
            counts.s,
            counts.q,
            computeCueLean(counts)
        });
    }

    std::sort(views.begin(), views.end(), [](const CueView& a, const CueView& b) {
        const float absA = std::fabs(a.lean);
        const float absB = std::fabs(b.lean);
        if (absA != absB) {
            return absA > absB;
        }
        if (a.slot != b.slot) {
            return static_cast<uint32_t>(a.slot) < static_cast<uint32_t>(b.slot);
        }
        return a.conceptId < b.conceptId;
    });

    return views;
}

ActivateResult Mind::activate(const std::string& rawWord) const {
    ActivateResult result;
    result.startWord = normalizeWord(rawWord);

    const Concept* startConcept = findConceptByWord(result.startWord);
    if (startConcept == nullptr) {
        return result;
    }

    result.found = true;
    const uint64_t startId = startConcept->id;

    struct QueueEntry {
        uint64_t conceptId;
        float energy;
        int hops;
    };

    std::unordered_map<uint64_t, float> bestEnergy;
    bestEnergy[startId] = 1.0f;

    std::queue<QueueEntry> frontier;
    frontier.push(QueueEntry{startId, 1.0f, 0});

    while (!frontier.empty()) {
        const QueueEntry current = frontier.front();
        frontier.pop();

        // Skip stale entries if a higher-energy path already superseded this one.
        if (current.energy < bestEnergy[current.conceptId]) {
            continue;
        }
        if (current.hops >= settings_.maxHops) {
            continue;
        }

        auto linkIt = links_.find(current.conceptId);
        if (linkIt == links_.end()) {
            continue;
        }

        for (const auto& [neighborId, strength] : linkIt->second) {
            const float nextEnergy = current.energy * strength * settings_.spreadFactor;
            if (nextEnergy < settings_.activationThreshold) {
                continue;
            }

            auto bestIt = bestEnergy.find(neighborId);
            if (bestIt == bestEnergy.end() || nextEnergy > bestIt->second) {
                bestEnergy[neighborId] = nextEnergy;
                frontier.push(QueueEntry{neighborId, nextEnergy, current.hops + 1});
            }
        }
    }

    for (const auto& [id, energy] : bestEnergy) {
        if (id == startId) {
            continue;
        }
        result.activated.push_back(ActivatedConcept{id, primaryLabelFor(id), energy});
    }

    std::sort(result.activated.begin(), result.activated.end(),
              [](const ActivatedConcept& a, const ActivatedConcept& b) {
                  if (a.energy != b.energy) {
                      return a.energy > b.energy;
                  }
                  return a.word < b.word;
              });

    return result;
}

uint64_t Mind::currentTick() const {
    return tick_;
}

int Mind::maxTickAmount() const {
    return settings_.maxTickAmount;
}

std::size_t Mind::conceptCount() const {
    return concepts_.size();
}

std::size_t Mind::linkCount() const {
    std::size_t directedCount = 0;
    for (const auto& [_, neighbors] : links_) {
        directedCount += neighbors.size();
    }
    return directedCount / 2;
}

std::size_t Mind::factCount() const {
    return facts_.size();
}

std::size_t Mind::cueCount() const {
    return cues_.size();
}

const Concept* Mind::findConceptByWord(const std::string& word) const {
    const std::string key = normalizeWord(word);
    auto wordIt = wordToConcept_.find(key);
    if (wordIt == wordToConcept_.end()) {
        return nullptr;
    }
    auto conceptIt = concepts_.find(wordIt->second);
    if (conceptIt == concepts_.end()) {
        return nullptr;
    }
    return &conceptIt->second;
}

std::string Mind::primaryLabelFor(uint64_t conceptId) const {
    std::string best;
    bool found = false;
    for (const auto& [word, id] : wordToConcept_) {
        if (id == conceptId) {
            if (!found || word < best) {
                best = word;
                found = true;
            }
        }
    }
    return found ? best : ("#" + std::to_string(conceptId));
}

void Mind::printMind(std::ostream& out) const {
    out << "=== Mind State ===\n";
    out << "Concepts: " << concepts_.size()
        << " | Labels: " << wordToConcept_.size()
        << " | Links: " << linkCount()
        << " | Tick: " << tick_
        << " | Facts: " << facts_.size()
        << " | Cues: " << cues_.size() << "\n";

    if (concepts_.empty()) {
        out << "(Mind is empty)\n";
        return;
    }

    std::unordered_map<uint64_t, std::vector<std::string>> labelsByConcept;
    for (const auto& [word, id] : wordToConcept_) {
        labelsByConcept[id].push_back(word);
    }

    std::vector<uint64_t> ids;
    ids.reserve(concepts_.size());
    for (const auto& [id, _] : concepts_) {
        ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());

    out << std::fixed << std::setprecision(2);
    for (uint64_t id : ids) {
        const Concept& c = concepts_.at(id);
        out << "  Concept #" << id << " | labels: [";
        auto& labels = labelsByConcept[id];
        std::sort(labels.begin(), labels.end());
        for (std::size_t i = 0; i < labels.size(); ++i) {
            if (i > 0) {
                out << ", ";
            }
            out << "\"" << labels[i] << "\"";
        }
        out << "] | pattern(" << c.pattern.size() << "): [";
        const std::size_t previewCount = std::min<std::size_t>(3, c.pattern.size());
        for (std::size_t i = 0; i < previewCount; ++i) {
            if (i > 0) {
                out << ", ";
            }
            out << c.pattern[i];
        }
        if (c.pattern.size() > previewCount) {
            out << ", ...";
        }
        out << "]\n";

        auto linkIt = links_.find(id);
        if (linkIt == links_.end() || linkIt->second.empty()) {
            out << "    links: (none)\n";
        } else {
            std::vector<std::pair<uint64_t, float>> sortedLinks(
                linkIt->second.begin(), linkIt->second.end());
            std::sort(sortedLinks.begin(), sortedLinks.end(),
                      [](const auto& a, const auto& b) { return a.first < b.first; });

            out << "    links: ";
            for (std::size_t i = 0; i < sortedLinks.size(); ++i) {
                if (i > 0) {
                    out << ", ";
                }
                const uint64_t neighborId = sortedLinks[i].first;
                const float strength = sortedLinks[i].second;
                out << "\"" << primaryLabelFor(neighborId) << "\" (" << strength << ")";
            }
            out << "\n";
        }
    }
}
