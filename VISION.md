# NS_AI Vision
 
Read this file before writing any code for this project. It explains what we are building, why, and the rules every change must follow. It is context, not a task. Do not edit it unless the project owner asks you to.
 
## The central question
 
What is the minimum set of innate computational mechanisms necessary for a machine to independently develop increasingly complex intelligence?
 
Everything in this project is an attempt to answer that question by building and testing, not by arguing.
 
## What we are building
 
NS_AI is not another AI model. It does not use artificial neural networks, large-scale statistical training, or pretrained parameters. It is a computational foundation from which understanding is meant to develop through interaction, the way a baby develops: it is not blank, because it has innate mechanisms (reflexes, instincts, the ability to notice and connect), but it starts with no knowledge of language, mathematics, physics, or the world.
 
We do not program intelligence as a finished product. We engineer the conditions under which intelligence can develop, organize, adapt, and expand through its own experience of reality.
 
## Principles
 
1. **Innate mechanisms, not innate answers.** The system starts with a small set of built-in abilities (see the table below) and no built-in knowledge. It must never ship with word lists, dictionaries, grammar tables, fact databases, or pretrained models.
2. **Meaning comes from connections and experience, not from names.** A concept is a unique internal thing. Words are only labels attached to concepts. What a concept means is decided by what it is connected to and what it causes the system to do.
3. **Language is an interface, not the mind.** The system should decide what it needs to say from its internal knowledge first, and only then express it in words. It must never generate answers by predicting likely text.
4. **No word is special in the code.** The program must not contain special handling for "what", "is", "?", "yes", or any other word or punctuation mark. Roles such as relation, thing, statement, and question must be learned or derived from stored knowledge and user corrections. English text may appear only in messages printed for the user.
5. **Honest uncertainty.** If the system has not learned something, it says it does not know. It never guesses and never invents. "I could not find it" is never reported as "No". It reports "I don't know that yet."
6. **Different kinds of knowledge stay different.** Told facts, observed facts, derived conclusions, assumptions, and unsupported associations are not the same thing and must not be mixed. (Tracking this properly is planned work. Until then, do not add shortcuts that make it harder.)
7. **Transparent and correctable.** Every conclusion must be traceable to the facts and links that produced it. There must always be a command to inspect the mind and a command to fix a mistake. No hidden state, no unexplained behavior.
8. **Bias is handled by visibility, not by pretending.** No learning system is free of bias, including this one. Human-taught input can carry prejudice. Our answer is that assumptions and reasoning stay inspectable and correctable, and that conclusions need evidence.
9. **Small and light.** The system should run on an ordinary CPU with little memory. Prefer event-driven work (only re-evaluate what a change affects) over recomputing everything. A native C++ runtime is the first step. Specialized hardware is a possible far-future step, not a current goal.
10. **Grow in small, tested steps.** One capability at a time. Every step has a written test with expected numbers, and the real output is shown before moving on.
## Innate mechanisms: status
 
| Mechanism | Status |
|---|---|
| Observe (take in words, later camera input) | built for text |
| Associate (links between concepts) | built |
| Strengthen with repetition | built |
| Forget with time | built |
| Spread activation ("one thing leads to another") | built |
| Preserve (save and load the whole mind safely) | built |
| Store exact facts (subject, relation, object) | built |
| Recognize intent (telling versus asking), learned from corrections | built |
| Act and reply (store statements, answer questions from facts) | Step 10 |
| Track the source of each fact (told, observed, derived) | planned |
| Compare | planned |
| Detect contradictions | planned |
| Derive new conclusions from facts | planned |
| Recognize and report uncertainty (full version) | partly built, more planned |
| Perceive through a camera | planned |
| Predict and notice surprise | planned |
| Investigate unexplained things (curiosity) | planned |
| Abstract (form new concepts from similar things) | planned |
| Mathematical operations | planned |
| Imagine by blending known concepts under constraints | planned |
| Internal state (confidence, surprise) | planned |
 
## Rules for anyone writing code here
 
- No word lists, no pre-made knowledge, no machine learning libraries, no pretrained models.
- All tunable numbers live in `src/mind_settings.hpp`. No magic numbers in the logic.
- Save files are versioned, written atomically, strictly validated on load, and older versions keep loading. A bad file is renamed and never deleted or half-loaded.
- Work one step at a time. Build, run every test in the prompt, show the real and complete output, then stop and wait for approval.
- Never shorten or summarize test output, and never write "identical" without showing the evidence.
- If a real result differs from the expected result in the prompt, say so clearly. Do not quietly change the test or the code to hide it.
- If a requirement is unclear or seems to conflict with this file, say so and ask. Do not guess.
- Keep changes small and inside the existing structure. Do not add features that were not asked for.
## Roadmap
 
Done:
- Phase 1, the body: camera window and console input.
- Phase 2, the mind: concepts, links, spreading activation, learning, forgetting, memory file.
- Phase 3, Step 8: facts. Step 9: intent recognition.
Next:
- Step 10: replies. Statements are stored as facts and questions are answered from them.
- Step 10b: epistemics. Source of each fact, contradiction detection, derived conclusions, and explicit "I don't know".
- Phase 4, the eyes: ground words in what the camera sees, so facts can be observed and not only told.
- Phase 5: prediction and curiosity, abstraction, imagination, and internal state.
- Phase 6: ablation experiments. Remove one mechanism at a time and see what ability disappears. The mechanisms whose removal breaks something are our candidate minimum set, which is the answer to the central question.
- Much later: event-driven runtime tuning, embedded hardware, a physical or simulated body that runs its own experiments.
## What we admit we do not know
 
This is open research. Nobody knows whether a small set of innate mechanisms is enough for open-ended intelligence to emerge. We may discover that more mechanisms are needed, and that discovery would be a result, not a failure. The hardest unsolved part is making the system build its own abstractions from raw experience instead of having them taught.
 
Related work worth studying: NARS (Pei Wang), the schema mechanism (Gary Drescher, "Made-Up Minds"), Soar, ACT-R, predictive coding, active inference, and hyperdimensional computing.
 
## How we measure progress
 
- A fixed set of questions, some about things it was taught and some about things it was not, scored after every phase.
- Learning from very few examples.
- Handling combinations it was never taught directly.
- Never answering what it has not learned.
- Ablation results from Phase 6.
 