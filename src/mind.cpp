#include "mind.hpp"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <ostream>
#include <queue>
#include <sstream>
#include <unordered_set>

Mind::Mind(const MindSettings& settings)
    : settings_(settings),
      rng_(std::random_device{}()) {}

std::string Mind::normalizeWord(const std::string& word) {
    std::string result;
    result.reserve(word.size());
    for (unsigned char c : word) {
        result.push_back(static_cast<char>(std::tolower(c)));
    }
    return result;
}

bool Mind::isPunctuationToken(const std::string& token) {
    return token.size() == 1 &&
           std::ispunct(static_cast<unsigned char>(token[0])) != 0;
}

std::vector<std::string> Mind::tokenize(const std::string& text) {
    std::vector<std::string> tokens;
    std::istringstream iss(text);
    std::string raw;

    while (iss >> raw) {
        const std::string normalized = normalizeWord(raw);
        std::size_t start = 0;

        // Peel leading punctuation characters in original order.
        while (start < normalized.size() &&
               std::ispunct(static_cast<unsigned char>(normalized[start])) != 0) {
            tokens.emplace_back(1, normalized[start]);
            ++start;
        }

        if (start == normalized.size()) {
            continue;
        }

        // Peel trailing punctuation characters while preserving internal punctuation.
        std::size_t end = normalized.size();
        while (end > start &&
               std::ispunct(static_cast<unsigned char>(normalized[end - 1])) != 0) {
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
        return ObserveResult{it->second, key, false};
    }

    const uint64_t id = nextConceptId_++;
    Concept concept;
    concept.id = id;
    concept.pattern = generateRandomPattern();

    concepts_.emplace(id, std::move(concept));
    wordToConcept_.emplace(key, id);

    return ObserveResult{id, key, true};
}

LinkResult Mind::linkWords(const std::string& rawWord1, const std::string& rawWord2) {
    const std::string w1 = normalizeWord(rawWord1);
    const std::string w2 = normalizeWord(rawWord2);

    if (w1.empty() || w2.empty()) {
        return LinkResult{LinkResult::Status::EmptyInput, 0, 0, w1, w2, 0.0f};
    }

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

// One typed line equals one tick. Each tick applies one multiplicative decay step to all links.
void Mind::applyDecayStep(std::vector<ForgottenLink>& forgottenOut) {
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

    const float factor = 1.0f - settings_.decayRate;
    for (const LinkPair& pair : pairs) {
        const float decayed = pair.strength * factor;
        if (decayed < settings_.forgetThreshold) {
            links_[pair.a].erase(pair.b);
            links_[pair.b].erase(pair.a);
            forgottenOut.push_back(ForgottenLink{primaryLabelFor(pair.a), primaryLabelFor(pair.b)});
        } else {
            links_[pair.a][pair.b] = decayed;
            links_[pair.b][pair.a] = decayed;
        }
    }
}

TickResult Mind::advanceTicks(int count) {
    TickResult result;
    result.ticksAdvanced = count;
    for (int i = 0; i < count; ++i) {
        ++tick_;
        applyDecayStep(result.forgottenLinks);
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

    // One typed line equals one tick: advance time and decay existing links before learning.
    ++tick_;
    applyDecayStep(result.forgottenLinks);
    result.currentTick = tick_;

    std::vector<uint64_t> uniqueConceptIds;
    std::unordered_set<uint64_t> seenIds;

    for (const std::string& token : tokens) {
        const ObserveResult obs = observeWord(token);
        result.observed.push_back(obs);

        if (!settings_.learnFromPunctuation && isPunctuationToken(token)) {
            continue;
        }

        if (seenIds.insert(obs.conceptId).second) {
            uniqueConceptIds.push_back(obs.conceptId);
        }
    }

    for (std::size_t i = 0; i < uniqueConceptIds.size(); ++i) {
        for (std::size_t j = i + 1; j < uniqueConceptIds.size(); ++j) {
            const uint64_t a = uniqueConceptIds[i];
            const uint64_t b = uniqueConceptIds[j];

            auto& neighborsA = links_[a];
            auto it = neighborsA.find(b);
            float strength = 0.0f;
            if (it == neighborsA.end()) {
                ++result.newLinks;
            } else {
                strength = it->second;
                ++result.strengthenedLinks;
            }

            strength = std::clamp(
                strength + settings_.learningRate * (1.0f - strength), 0.0f, 1.0f);
            neighborsA[b] = strength;
            links_[b][a] = strength;
        }
    }

    return result;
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
    for (const auto& [word, id] : wordToConcept_) {
        if (id == conceptId) {
            return word;
        }
    }
    return "#" + std::to_string(conceptId);
}

void Mind::printMind(std::ostream& out) const {
    out << "=== Mind State ===\n";
    out << "Concepts: " << concepts_.size()
        << " | Labels: " << wordToConcept_.size()
        << " | Links: " << linkCount()
        << " | Tick: " << tick_ << "\n";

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
