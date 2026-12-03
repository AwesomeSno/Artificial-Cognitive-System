#include "mind.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <tuple>

namespace {

constexpr char kMagic[4] = {'N', 'S', 'A', 'I'};
constexpr uint32_t kMinFormatVersion = 1;
constexpr uint32_t kCurrentFormatVersion = 3;
constexpr uint64_t kHeaderBytes = 44;
constexpr uint64_t kChecksumBytes = 8;
constexpr uint64_t kLinkBytes = 20;
constexpr uint64_t kFactBytes = 28;
constexpr uint64_t kCueBytes = 20;

constexpr uint64_t kMaxConcepts = 10'000'000ULL;
constexpr uint64_t kMaxLinks = 50'000'000ULL;
constexpr uint64_t kMaxFacts = 10'000'000ULL;
constexpr uint64_t kMaxCues = 20'000'000ULL;
constexpr uint32_t kMaxCueCountPerSlot = 1'000'000U;
constexpr uint32_t kMaxLabelsPerConcept = 100'000U;
constexpr uint32_t kMaxLabelLength = 1'000'000U;

constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
constexpr uint64_t kFnvPrime = 1099511628211ULL;

static_assert(sizeof(float) == 4, "float must be 32-bit IEEE-754");

void updateFnv1a(uint64_t& hash, const uint8_t* data, std::size_t len) {
    for (std::size_t i = 0; i < len; ++i) {
        hash ^= static_cast<uint64_t>(data[i]);
        hash *= kFnvPrime;
    }
}

class BinaryWriter {
public:
    explicit BinaryWriter(std::ostream& out) : out_(out) {}

    void writeBytes(const uint8_t* data, std::size_t len, bool includeInChecksum = true) {
        if (len == 0) {
            return;
        }
        out_.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(len));
        if (includeInChecksum) {
            updateFnv1a(checksum_, data, len);
        }
    }

    void writeU32(uint32_t v, bool includeInChecksum = true) {
        const uint8_t buf[4] = {
            static_cast<uint8_t>(v & 0xFFU),
            static_cast<uint8_t>((v >> 8) & 0xFFU),
            static_cast<uint8_t>((v >> 16) & 0xFFU),
            static_cast<uint8_t>((v >> 24) & 0xFFU)
        };
        writeBytes(buf, sizeof(buf), includeInChecksum);
    }

    void writeU64(uint64_t v, bool includeInChecksum = true) {
        const uint8_t buf[8] = {
            static_cast<uint8_t>(v & 0xFFULL),
            static_cast<uint8_t>((v >> 8) & 0xFFULL),
            static_cast<uint8_t>((v >> 16) & 0xFFULL),
            static_cast<uint8_t>((v >> 24) & 0xFFULL),
            static_cast<uint8_t>((v >> 32) & 0xFFULL),
            static_cast<uint8_t>((v >> 40) & 0xFFULL),
            static_cast<uint8_t>((v >> 48) & 0xFFULL),
            static_cast<uint8_t>((v >> 56) & 0xFFULL)
        };
        writeBytes(buf, sizeof(buf), includeInChecksum);
    }

    void writeF32(float f) {
        uint32_t bits = 0;
        std::memcpy(&bits, &f, sizeof(bits));
        writeU32(bits);
    }

    uint64_t checksum() const {
        return checksum_;
    }

private:
    std::ostream& out_;
    uint64_t checksum_ = kFnvOffsetBasis;
};

class BinaryReader {
public:
    BinaryReader(std::istream& in, uint64_t payloadBytes)
        : in_(in), payloadRemaining_(payloadBytes) {}

    bool readPayloadBytes(uint8_t* dst, std::size_t len, std::string& err) {
        if (len > payloadRemaining_) {
            err = "unexpected end of file (file is truncated)";
            return false;
        }
        if (len == 0) {
            return true;
        }
        if (!in_.read(reinterpret_cast<char*>(dst), static_cast<std::streamsize>(len))) {
            err = "failed while reading file bytes (file may be truncated)";
            return false;
        }
        payloadRemaining_ -= len;
        updateFnv1a(checksum_, dst, len);
        return true;
    }

    bool readU32(uint32_t& out, std::string& err) {
        uint8_t buf[4]{};
        if (!readPayloadBytes(buf, sizeof(buf), err)) {
            return false;
        }
        out = static_cast<uint32_t>(buf[0]) |
              (static_cast<uint32_t>(buf[1]) << 8) |
              (static_cast<uint32_t>(buf[2]) << 16) |
              (static_cast<uint32_t>(buf[3]) << 24);
        return true;
    }

    bool readU64(uint64_t& out, std::string& err) {
        uint8_t buf[8]{};
        if (!readPayloadBytes(buf, sizeof(buf), err)) {
            return false;
        }
        out = static_cast<uint64_t>(buf[0]) |
              (static_cast<uint64_t>(buf[1]) << 8) |
              (static_cast<uint64_t>(buf[2]) << 16) |
              (static_cast<uint64_t>(buf[3]) << 24) |
              (static_cast<uint64_t>(buf[4]) << 32) |
              (static_cast<uint64_t>(buf[5]) << 40) |
              (static_cast<uint64_t>(buf[6]) << 48) |
              (static_cast<uint64_t>(buf[7]) << 56);
        return true;
    }

    bool readF32(float& out, std::string& err) {
        uint32_t bits = 0;
        if (!readU32(bits, err)) {
            return false;
        }
        std::memcpy(&out, &bits, sizeof(out));
        return true;
    }

    bool readRawU64NoHash(uint64_t& out, std::string& err) {
        uint8_t buf[8]{};
        if (!in_.read(reinterpret_cast<char*>(buf), sizeof(buf))) {
            err = "failed while reading trailing checksum";
            return false;
        }
        out = static_cast<uint64_t>(buf[0]) |
              (static_cast<uint64_t>(buf[1]) << 8) |
              (static_cast<uint64_t>(buf[2]) << 16) |
              (static_cast<uint64_t>(buf[3]) << 24) |
              (static_cast<uint64_t>(buf[4]) << 32) |
              (static_cast<uint64_t>(buf[5]) << 40) |
              (static_cast<uint64_t>(buf[6]) << 48) |
              (static_cast<uint64_t>(buf[7]) << 56);
        return true;
    }

    uint64_t payloadRemaining() const {
        return payloadRemaining_;
    }

    uint64_t checksum() const {
        return checksum_;
    }

private:
    std::istream& in_;
    uint64_t payloadRemaining_ = 0;
    uint64_t checksum_ = kFnvOffsetBasis;
};

std::filesystem::path toAbsoluteNormalized(const std::string& path) {
    std::error_code ec;
    std::filesystem::path abs = std::filesystem::absolute(std::filesystem::path(path), ec);
    if (ec) {
        return std::filesystem::path(path);
    }
    return abs.lexically_normal();
}

std::filesystem::path chooseUnreadablePath(const std::filesystem::path& original) {
    const std::string base = original.string() + ".unreadable";
    std::error_code ec;
    if (!std::filesystem::exists(base, ec)) {
        return std::filesystem::path(base);
    }
    for (uint64_t idx = 1;; ++idx) {
        const std::filesystem::path candidate(base + "." + std::to_string(idx));
        if (!std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
    }
}

} // namespace

SaveResult Mind::saveToFile(const std::string& path) const {
    SaveResult result;
    const std::filesystem::path absPath = toAbsoluteNormalized(path);
    result.absolutePath = absPath.string();

    if (absPath.empty()) {
        result.errorMessage = "empty file path";
        return result;
    }

    const std::filesystem::path parentDir = absPath.parent_path();
    std::error_code ec;
    if (!parentDir.empty() && !std::filesystem::exists(parentDir, ec)) {
        result.errorMessage = "destination directory does not exist: " + parentDir.string();
        return result;
    }

    const std::filesystem::path tmpPath(absPath.string() + ".tmp");
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            result.errorMessage = "could not open temporary file for writing: " + tmpPath.string();
            return result;
        }

        std::unordered_map<uint64_t, std::vector<std::string>> labelsByConcept;
        for (const auto& [word, id] : wordToConcept_) {
            labelsByConcept[id].push_back(word);
        }

        std::vector<uint64_t> conceptIds;
        conceptIds.reserve(concepts_.size());
        for (const auto& [id, _] : concepts_) {
            conceptIds.push_back(id);
        }
        std::sort(conceptIds.begin(), conceptIds.end());

        struct SavedLink {
            uint64_t a;
            uint64_t b;
            float strength;
        };
        std::vector<SavedLink> savedLinks;
        for (const auto& [idA, neighbors] : links_) {
            for (const auto& [idB, strength] : neighbors) {
                if (idA < idB) {
                    savedLinks.push_back(SavedLink{idA, idB, strength});
                }
            }
        }
        std::sort(savedLinks.begin(), savedLinks.end(), [](const SavedLink& lhs, const SavedLink& rhs) {
            if (lhs.a != rhs.a) {
                return lhs.a < rhs.a;
            }
            return lhs.b < rhs.b;
        });

        BinaryWriter writer(out);
        writer.writeBytes(reinterpret_cast<const uint8_t*>(kMagic), sizeof(kMagic));
        writer.writeU32(kCurrentFormatVersion);
        writer.writeU32(static_cast<uint32_t>(settings_.patternSize));
        writer.writeU64(tick_);
        writer.writeU64(nextConceptId_);
        writer.writeU64(static_cast<uint64_t>(conceptIds.size()));
        writer.writeU64(static_cast<uint64_t>(savedLinks.size()));

        for (uint64_t id : conceptIds) {
            const Concept& concept = concepts_.at(id);
            writer.writeU64(concept.id);
            for (float val : concept.pattern) {
                writer.writeF32(val);
            }

            auto& labels = labelsByConcept[id];
            std::sort(labels.begin(), labels.end());
            writer.writeU32(static_cast<uint32_t>(labels.size()));
            for (const std::string& label : labels) {
                writer.writeU32(static_cast<uint32_t>(label.size()));
                writer.writeBytes(reinterpret_cast<const uint8_t*>(label.data()), label.size());
            }
        }

        for (const SavedLink& link : savedLinks) {
            writer.writeU64(link.a);
            writer.writeU64(link.b);
            writer.writeF32(link.strength);
        }

        writer.writeU64(static_cast<uint64_t>(facts_.size()));
        for (const Fact& fact : facts_) {
            writer.writeU64(fact.subjectId);
            writer.writeU64(fact.relationId);
            writer.writeU64(fact.objectId);
            writer.writeF32(fact.strength);
        }

        struct SavedCue {
            uint32_t slot;
            uint64_t conceptId;
            uint32_t s;
            uint32_t q;
        };
        std::vector<SavedCue> savedCues;
        savedCues.reserve(cues_.size());
        for (const auto& [key, counts] : cues_) {
            savedCues.push_back(SavedCue{
                static_cast<uint32_t>(key.slot),
                key.conceptId,
                counts.s,
                counts.q
            });
        }
        std::sort(savedCues.begin(), savedCues.end(), [](const SavedCue& a, const SavedCue& b) {
            if (a.slot != b.slot) {
                return a.slot < b.slot;
            }
            return a.conceptId < b.conceptId;
        });

        writer.writeU64(static_cast<uint64_t>(savedCues.size()));
        for (const SavedCue& cue : savedCues) {
            writer.writeU32(cue.slot);
            writer.writeU64(cue.conceptId);
            writer.writeU32(cue.s);
            writer.writeU32(cue.q);
        }

        writer.writeU64(writer.checksum(), false);
        out.flush();

        if (!out.good()) {
            out.close();
            std::filesystem::remove(tmpPath, ec);
            result.errorMessage = "write failed before completing file";
            return result;
        }
    }

    std::filesystem::rename(tmpPath, absPath, ec);
    if (ec) {
        std::error_code rmEc;
        std::filesystem::remove(tmpPath, rmEc);
        result.errorMessage = "failed to finalize save: " + ec.message();
        return result;
    }

    result.ok = true;
    return result;
}

LoadResult Mind::loadFromFile(const std::string& path) {
    LoadResult result;
    const std::filesystem::path absPath = toAbsoluteNormalized(path);
    result.absolutePath = absPath.string();

    std::error_code ec;
    if (!std::filesystem::exists(absPath, ec)) {
        if (ec) {
            result.status = LoadResult::Status::InvalidFile;
            result.errorMessage = "failed to inspect path: " + ec.message();
            return result;
        }
        result.status = LoadResult::Status::NotFound;
        return result;
    }

    auto failAndRename = [&](const std::string& reason) {
        result.status = LoadResult::Status::InvalidFile;
        result.errorMessage = reason;
        const std::filesystem::path unreadablePath = chooseUnreadablePath(absPath);
        std::error_code renameEc;
        std::filesystem::rename(absPath, unreadablePath, renameEc);
        if (!renameEc) {
            result.renamedPath = unreadablePath.string();
        } else {
            result.errorMessage += " (also failed to rename file: " + renameEc.message() + ")";
        }
        return result;
    };

    if (!std::filesystem::is_regular_file(absPath, ec) || ec) {
        return failAndRename("mind path is not a regular file");
    }

    const uint64_t fileSize = std::filesystem::file_size(absPath, ec);
    if (ec) {
        return failAndRename("cannot read file size: " + ec.message());
    }
    if (fileSize < kHeaderBytes + kChecksumBytes) {
        return failAndRename("file is smaller than minimum valid header and checksum");
    }

    std::ifstream in(absPath, std::ios::binary);
    if (!in.is_open()) {
        return failAndRename("cannot open file for reading");
    }

    const uint64_t payloadBytes = fileSize - kChecksumBytes;
    BinaryReader reader(in, payloadBytes);
    std::string err;

    uint8_t magic[4]{};
    if (!reader.readPayloadBytes(magic, sizeof(magic), err)) {
        in.close();
        return failAndRename(err);
    }
    if (std::memcmp(magic, kMagic, sizeof(kMagic)) != 0) {
        in.close();
        return failAndRename("invalid magic bytes (not an NSAI mind file)");
    }

    uint32_t version = 0;
    uint32_t filePatternSize = 0;
    uint64_t fileTick = 0;
    uint64_t fileNextConceptId = 0;
    uint64_t fileConceptCount = 0;
    uint64_t fileLinkCount = 0;

    if (!reader.readU32(version, err) ||
        !reader.readU32(filePatternSize, err) ||
        !reader.readU64(fileTick, err) ||
        !reader.readU64(fileNextConceptId, err) ||
        !reader.readU64(fileConceptCount, err) ||
        !reader.readU64(fileLinkCount, err)) {
        in.close();
        return failAndRename(err);
    }

    if (version < kMinFormatVersion || version > kCurrentFormatVersion) {
        in.close();
        return failAndRename("unsupported format version " + std::to_string(version) +
                             " (expected 1, 2, or 3)");
    }
    if (filePatternSize != settings_.patternSize) {
        in.close();
        return failAndRename("patternSize mismatch: file has " + std::to_string(filePatternSize) +
                             ", expected " + std::to_string(settings_.patternSize));
    }
    if (fileNextConceptId == 0) {
        in.close();
        return failAndRename("invalid nextConceptId (must be >= 1)");
    }
    if (fileConceptCount > kMaxConcepts) {
        in.close();
        return failAndRename("concept count exceeds sanity limit");
    }
    if (fileLinkCount > kMaxLinks) {
        in.close();
        return failAndRename("link count exceeds sanity limit");
    }

    const uint64_t minBytesPerConcept = 8ULL + static_cast<uint64_t>(filePatternSize) * 4ULL + 4ULL;
    if (fileConceptCount > reader.payloadRemaining() / minBytesPerConcept) {
        in.close();
        return failAndRename("concept count exceeds remaining file bytes (corrupt or truncated)");
    }

    // Verify full payload checksum before parsing concept/link/fact bodies so any mid-file byte
    // corruption is reliably caught as a checksum mismatch.
    {
        uint64_t precheckHash = reader.checksum();
        uint64_t remainingToHash = reader.payloadRemaining();
        uint8_t chunk[8192];
        while (remainingToHash > 0) {
            const std::size_t toRead = static_cast<std::size_t>(
                std::min<uint64_t>(remainingToHash, sizeof(chunk)));
            if (!in.read(reinterpret_cast<char*>(chunk), static_cast<std::streamsize>(toRead))) {
                in.close();
                return failAndRename("failed while reading file payload for checksum");
            }
            updateFnv1a(precheckHash, chunk, toRead);
            remainingToHash -= toRead;
        }
        uint64_t storedChecksum = 0;
        if (!reader.readRawU64NoHash(storedChecksum, err)) {
            in.close();
            return failAndRename(err);
        }
        if (in.peek() != std::char_traits<char>::eof()) {
            in.close();
            return failAndRename("unexpected extra bytes after checksum");
        }
        if (precheckHash != storedChecksum) {
            in.close();
            return failAndRename("checksum mismatch (file may be corrupted)");
        }
        in.clear();
        in.seekg(static_cast<std::streamoff>(kHeaderBytes), std::ios::beg);
        if (!in.good()) {
            in.close();
            return failAndRename("failed to rewind stream after checksum verification");
        }
    }

    std::unordered_map<uint64_t, Concept> tempConcepts;
    std::unordered_map<std::string, uint64_t> tempWordToConcept;
    std::unordered_map<uint64_t, std::unordered_map<uint64_t, float>> tempLinks;
    std::vector<Fact> tempFacts;
    uint64_t tempNextFactOrder = 1;
    std::unordered_map<CueKey, CueCounts, CueKeyHash> tempCues;

    tempConcepts.reserve(static_cast<std::size_t>(fileConceptCount));

    for (uint64_t i = 0; i < fileConceptCount; ++i) {
        uint64_t id = 0;
        if (!reader.readU64(id, err)) {
            in.close();
            return failAndRename(err);
        }
        if (id == 0) {
            in.close();
            return failAndRename("invalid concept id 0");
        }
        if (id >= fileNextConceptId) {
            in.close();
            return failAndRename("concept id " + std::to_string(id) +
                                 " is not less than nextConceptId " +
                                 std::to_string(fileNextConceptId));
        }
        if (tempConcepts.find(id) != tempConcepts.end()) {
            in.close();
            return failAndRename("duplicate concept id " + std::to_string(id));
        }

        Concept concept;
        concept.id = id;
        concept.pattern.resize(filePatternSize);
        for (uint32_t p = 0; p < filePatternSize; ++p) {
            float val = 0.0f;
            if (!reader.readF32(val, err)) {
                in.close();
                return failAndRename(err);
            }
            concept.pattern[p] = val;
        }

        uint32_t labelCount = 0;
        if (!reader.readU32(labelCount, err)) {
            in.close();
            return failAndRename(err);
        }
        if (labelCount > kMaxLabelsPerConcept ||
            static_cast<uint64_t>(labelCount) * 4ULL > reader.payloadRemaining()) {
            in.close();
            return failAndRename("label count exceeds sanity limit or file bounds");
        }

        for (uint32_t l = 0; l < labelCount; ++l) {
            uint32_t labelLen = 0;
            if (!reader.readU32(labelLen, err)) {
                in.close();
                return failAndRename(err);
            }
            if (labelLen == 0 || labelLen > kMaxLabelLength ||
                static_cast<uint64_t>(labelLen) > reader.payloadRemaining()) {
                in.close();
                return failAndRename("invalid label length in concept " + std::to_string(id));
            }

            std::string label(labelLen, '\0');
            if (!reader.readPayloadBytes(reinterpret_cast<uint8_t*>(label.data()), labelLen, err)) {
                in.close();
                return failAndRename(err);
            }
            if (!tempWordToConcept.emplace(std::move(label), id).second) {
                in.close();
                return failAndRename("duplicate label mapped to multiple concepts");
            }
        }

        tempConcepts.emplace(id, std::move(concept));
    }

    if (fileLinkCount > reader.payloadRemaining() / kLinkBytes) {
        in.close();
        return failAndRename("link count exceeds remaining file bytes (corrupt or truncated)");
    }

    for (uint64_t i = 0; i < fileLinkCount; ++i) {
        uint64_t idA = 0;
        uint64_t idB = 0;
        float strength = 0.0f;
        if (!reader.readU64(idA, err) ||
            !reader.readU64(idB, err) ||
            !reader.readF32(strength, err)) {
            in.close();
            return failAndRename(err);
        }

        if (idA == idB) {
            in.close();
            return failAndRename("self-link found in file for concept " + std::to_string(idA));
        }
        if (tempConcepts.find(idA) == tempConcepts.end() ||
            tempConcepts.find(idB) == tempConcepts.end()) {
            in.close();
            return failAndRename("link refers to non-existent concept id");
        }

        auto& neighborsA = tempLinks[idA];
        if (neighborsA.find(idB) != neighborsA.end()) {
            in.close();
            return failAndRename("duplicate link pair in file");
        }
        neighborsA[idB] = strength;
        tempLinks[idB][idA] = strength;
    }

    if (version >= 2) {
        uint64_t fileFactCount = 0;
        if (!reader.readU64(fileFactCount, err)) {
            in.close();
            return failAndRename(err);
        }
        if (fileFactCount > kMaxFacts) {
            in.close();
            return failAndRename("fact count exceeds sanity limit");
        }
        if (fileFactCount > reader.payloadRemaining() / kFactBytes) {
            in.close();
            return failAndRename("fact count exceeds remaining file bytes (corrupt or truncated)");
        }

        tempFacts.reserve(static_cast<std::size_t>(fileFactCount));
        std::set<std::tuple<uint64_t, uint64_t, uint64_t>> seenFacts;

        for (uint64_t i = 0; i < fileFactCount; ++i) {
            uint64_t subjectId = 0;
            uint64_t relationId = 0;
            uint64_t objectId = 0;
            float strength = 0.0f;
            if (!reader.readU64(subjectId, err) ||
                !reader.readU64(relationId, err) ||
                !reader.readU64(objectId, err) ||
                !reader.readF32(strength, err)) {
                in.close();
                return failAndRename(err);
            }

            if (subjectId == objectId) {
                in.close();
                return failAndRename("fact has identical subject and object id " +
                                     std::to_string(subjectId));
            }
            if (tempConcepts.find(subjectId) == tempConcepts.end() ||
                tempConcepts.find(relationId) == tempConcepts.end() ||
                tempConcepts.find(objectId) == tempConcepts.end()) {
                in.close();
                return failAndRename("fact refers to non-existent concept id");
            }
            if (!seenFacts.emplace(subjectId, relationId, objectId).second) {
                in.close();
                return failAndRename("duplicate fact triple in file");
            }

            tempFacts.push_back(
                Fact{subjectId, relationId, objectId, strength, tempNextFactOrder++});
        }
    }

    if (version >= 3) {
        uint64_t fileCueCount = 0;
        if (!reader.readU64(fileCueCount, err)) {
            in.close();
            return failAndRename(err);
        }
        if (fileCueCount > kMaxCues) {
            in.close();
            return failAndRename("cue count exceeds sanity limit");
        }
        if (fileCueCount > reader.payloadRemaining() / kCueBytes) {
            in.close();
            return failAndRename("cue count exceeds remaining file bytes (corrupt or truncated)");
        }

        tempCues.reserve(static_cast<std::size_t>(fileCueCount));
        for (uint64_t i = 0; i < fileCueCount; ++i) {
            uint32_t slotRaw = 0;
            uint64_t conceptId = 0;
            uint32_t s = 0;
            uint32_t q = 0;
            if (!reader.readU32(slotRaw, err) ||
                !reader.readU64(conceptId, err) ||
                !reader.readU32(s, err) ||
                !reader.readU32(q, err)) {
                in.close();
                return failAndRename(err);
            }

            if (slotRaw != 0U && slotRaw != 1U) {
                in.close();
                return failAndRename("invalid cue slot " + std::to_string(slotRaw) +
                                     " (expected 0 or 1)");
            }
            if (tempConcepts.find(conceptId) == tempConcepts.end()) {
                in.close();
                return failAndRename("cue refers to non-existent concept id " +
                                     std::to_string(conceptId));
            }
            if (s > kMaxCueCountPerSlot || q > kMaxCueCountPerSlot || (s == 0U && q == 0U)) {
                in.close();
                return failAndRename("invalid cue counts s=" + std::to_string(s) +
                                     " q=" + std::to_string(q));
            }

            const CueKey key{static_cast<CueSlot>(slotRaw), conceptId};
            if (!tempCues.emplace(key, CueCounts{s, q}).second) {
                in.close();
                return failAndRename("duplicate cue entry in file for slot " +
                                     std::to_string(slotRaw) + " concept " +
                                     std::to_string(conceptId));
            }
        }
    }

    if (reader.payloadRemaining() != 0) {
        in.close();
        return failAndRename("unexpected extra bytes before checksum");
    }

    uint64_t storedChecksum = 0;
    if (!reader.readRawU64NoHash(storedChecksum, err)) {
        in.close();
        return failAndRename(err);
    }

    if (in.peek() != std::char_traits<char>::eof()) {
        in.close();
        return failAndRename("unexpected extra bytes after checksum");
    }

    if (reader.checksum() != storedChecksum) {
        in.close();
        return failAndRename("checksum mismatch (file may be corrupted)");
    }

    in.close();

    // Validate finite floats and numeric bounds after checksum verification.
    for (const auto& [id, concept] : tempConcepts) {
        for (float val : concept.pattern) {
            if (!std::isfinite(val)) {
                return failAndRename("non-finite pattern value in concept " + std::to_string(id));
            }
        }
    }
    for (const auto& [idA, neighbors] : tempLinks) {
        for (const auto& [idB, strength] : neighbors) {
            if (!std::isfinite(strength) || strength < 0.0f || strength > 1.0f) {
                return failAndRename("link strength out of [0, 1] range or non-finite");
            }
        }
    }
    for (const Fact& fact : tempFacts) {
        if (!std::isfinite(fact.strength) || fact.strength <= 0.0f || fact.strength > 1.0f) {
            return failAndRename("fact strength out of (0, 1] range or non-finite");
        }
    }

    // Commit validated state atomically into `this`.
    tick_ = fileTick;
    nextConceptId_ = fileNextConceptId;
    nextFactOrder_ = tempNextFactOrder;
    concepts_ = std::move(tempConcepts);
    wordToConcept_ = std::move(tempWordToConcept);
    links_ = std::move(tempLinks);
    facts_ = std::move(tempFacts);
    cues_ = std::move(tempCues);
    lastSentence_ = LastSentenceRecord{};
    undo_ = UndoInfo{};

    result.status = LoadResult::Status::Loaded;
    return result;
}
