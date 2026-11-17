# ADR-0172: Mastering rules are data, not code

Status: accepted (2026-11-15). Written after the fact from the code merged in #771; cited by `plugins/analyze`.

## Context
The mastering suggestion pass in `sonora-analyze` (ADR-0046) turns a mix analysis into settings for the mastering console. Its target curve, thresholds and balance groups were constants in C++, so tuning a rule meant a rebuild and the numbers were hard to review next to the sentence that explains them.

## Decision
1. The rule table lives in `plugins/analyze/data/mastering_rules.json`: target curve per octave band, anchor bands, balance groups (which bands drive which console control), dynamics thresholds, stereo thresholds and loudness limits.
2. `parse_mastering_rules` / `load_mastering_rules` (`mastering_rules.h`) fill a `MasteringRules`. A missing or malformed file fails with a message; there is no built-in fallback.
3. `suggest_mastering` refuses a `MasteringConfig` without a loaded table. The tool fails at start-up, not in the middle of a job.
4. The pass stays deterministic: the same analysis and table give the same settings, each with the measurement and rule behind it.

## Rationale
Tuning is a data change reviewed as data. Failing loudly on a bad table beats silently mastering with a curve nobody chose, which is the same stance as for a take.

## Consequences
The JSON is installed with the tool and covered by `test_mastering_rules_data.cpp`. Changing a rule's meaning, not just its number, still needs an ADR amendment.

## Alternatives rejected
- Constants in C++: rebuild per tweak, rules hidden from review.
- Built-in default when the file is missing: the output would depend on whether the file shipped, and the failure would be invisible.
