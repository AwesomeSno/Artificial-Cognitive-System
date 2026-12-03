#pragma once

#include <cstddef>

// Central configuration for all Mind parameters.
// Tune numbers here without digging through implementation files.
struct MindSettings {
    // Step 3: Concepts
    std::size_t patternSize = 2048; // Number of random values in each concept's internal pattern
    float patternMin = -1.0f;
    float patternMax = 1.0f;

    // Step 4: Links
    float initialLinkStrength = 0.5f; // Default strength [0, 1] for newly created links

    // Step 5: Spreading activation
    float spreadFactor = 0.8f;         // Multiplier applied per hop along a link
    float activationThreshold = 0.05f; // Minimum energy required to activate/propagate
    int maxHops = 5;                   // Maximum hop depth from the starting concept

    // Step 6: Learning and forgetting
    float learningRate = 0.2f;         // Hebbian strengthening rate per co-occurrence
    float decayRate = 0.02f;           // Multiplicative link decay per tick
    float forgetThreshold = 0.05f;     // Links and facts below this strength are deleted
    bool learnFromPunctuation = false; // Whether punctuation tokens form learned links
    int maxTickAmount = 100000;        // Maximum ticks allowed in a single /tick command

    // Step 8: Facts
    float taughtFactStrength = 0.7f;   // Initial strength (0, 1] for a newly taught fact
    float factDecayRate = 0.002f;      // Multiplicative fact decay per tick

    // Step 9: Intent recognition
    float intentMargin = 0.6f;          // Score >= intentMargin classifies as asking
    bool typedLinesLearnLinks = false;  // Whether typed lines also learn word-pair links

    // Step 10: Replies
    std::size_t maxAnswerFacts = 3;     // Maximum facts printed per question answer
};
