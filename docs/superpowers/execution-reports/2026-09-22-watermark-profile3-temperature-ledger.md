# SDD ledger — plan: docs/superpowers/plans/2026-09-22-watermark-profile3-temperature.md

Spec: docs/superpowers/specs/2026-09-22-watermark-profile3-temperature-design.md (read)
Worktree: /home/phil/Repos/LoRa_STM32-claude/.worktrees/watermark-temperature
Branch: feature/watermark-profile3-temperature, base b5aa5d7 (origin/feature/watermark-dual-prototype)
Baseline before Task 1: all four gates green at b5aa5d7 (test_core, test_decoder, check_arm 7 TUs, SHA256SUMS 16 files)

## Preflight conflict scan

Shared-file pairs:
| Tasks | File | Produces vs consumes | Finding |
|---|---|---|---|
| 2, 3 | src/wm_core.c | T2 conversions + wm_pack; T3 wm_acquire | Disjoint functions. Clean |
| 2, 3, 4 | watermark/tests/test_core.c | T2 fixes compile + placeholder; T3 appends; T4 replaces placeholder | T4 explicitly replaces T2 block. Clean |
| 9, 10 | watermark/SHA256SUMS | both regenerate | T10 runs last and regenerates after doc edits. Clean |
| 5, 6, 7 | check_arm.py / wm_stm32.c / main.c+bsp.c | disjoint files | Clean |
| 1 | iwdg.c/h, test_iwdg_guard.c | no other task touches | Clean |

Interface pairs:
| Producer | Consumer | Symbol | Finding |
|---|---|---|---|
| T2 | T4, T5, T7 | wm_temperature_t, wm_pack(out, supply_mv, r, const wm_temperature_t*) | Signature identical at all 3 call sites. Clean |
| T2 | T5 | wm_ds18b20_to_centi_c, wm_die_to_centi_c(ts, vrefint, vrefint_cal, cal1, cal2) | Arg order matches T2 test vectors. Clean |
| T2 | T3 | WM_CHARGE_IMBALANCE, WM_PHASE_TOLERANCE_US | Clean |
| T5 | T7 | WM_ReadTemperature(wm_temperature_t*) | Clean |
| T4 | T8 | 27-byte frame, probes at 9 and 18 | T8 packet() builder matches T4 golden[] byte for byte. Clean |
| T5 | T6, T7 | check_arm TU count 7 -> 9 | T1 expects 7 (runs first), T5/T6/T7 expect 9. Ordering correct. Clean |

Self-consistency, per task: T1 code/test agree; T2 tests match the arithmetic specified;
T3 traced by hand against the existing mock for fail_wait, slow_read and the 4-case
fail_read loop (all still pass, none trip charge imbalance); T4 golden bytes recomputed
(0x0CE4=3300, 0x04E2=1250, 0x0929=2345, 27 total); T5 headers reachable; T6 CMSIS
intrinsics available via wm_stm32.h; T7 buffer 256 >= 27; T8 offset table complete;
T9 count 16 -> 19 verified; T10 gates listed.

Ruling: if wm_temp.c fails -Werror because "hw.h" drags in warning-producing vendor
headers, keep -Werror and add a single targeted -Wno-<specific> in check_arm.py with a
comment naming the vendor file. Do not drop -Werror on wm_ sources. — Why: -Werror on
new code is the packages only guard against silent defects, and wm_stm32.c already proves
the HAL headers are clean enough. — Cost if wrong: one suppressed warning class on new
firmware code, visible in check_arm.py.

Ruling: implementers run on Sonnet per the users explicit instruction, above the skills
cost heuristic; the final whole-branch review runs on Fable per the projects model ladder.
— Why: user instruction and recorded project preference both outrank the default. — Cost
if wrong: slower or pricier than strictly needed.

## Progress
Task 1: implemented by Sonnet, commit 89b0308. Review: PASS with 2 Important findings.
Task 1: Ruling: the brief told the implementer to delete `static uint32_t GetLSIFrequency(void);`
  from iwdg.h, but this branch carries the non-static form instead (verified: base c68fe5d has
  `uint32_t GetLSIFrequency(void);`, chameleon 1ee0970~1 has the static one). The implementer
  deleted the non-static line. I accept the deviation. — Why: leaving a non-static declaration
  in a header included above a static definition in the same TU is a hard compile error, and no
  other caller exists. — Cost if wrong: none found; the symbol is file-local by design.
Task 1: Ruling: finding 2 (iwdg.c is compiled by no toolchain in this branch) is real but its fix
  belongs in check_arm.py, which Task 1 is forbidden to touch and Task 5 already edits. I added
  iwdg.c to Task 5s EXTRA_SOURCES in the plan and swept the expected TU count 9 -> 10. — Why:
  keeps Task 1s cherry-pick scope clean while still closing the gap before the branch is done.
  — Cost if wrong: the bounded-wait fix stays text-verified only until Task 5 runs.
Task 1: fix round 1/5 dispatched — vacuous header assertion in test_iwdg_guard.c:88.
Task 1: fix round 1/5 (1 addressed, 0 open — vacuous iwdg.h guard assertion; commits 89b0308..4403c42)
Task 1: complete (commits c68fe5d..4403c42, review clean)
Task 2: implemented by Sonnet, commit aaaff76. Review: PASS, 1 Important + 2 Minor.
Task 2: Ruling: the reviewer found a latent int32 overflow in wm_die_to_centi_c that the
  briefs verbatim code did not guard — a glitched vrefint_data of 1 gives vdda_mv near 2e8
  and the following multiply is UB. The briefs own comment claiming a 4.1e7 bound describes
  plausible magnitudes, not an enforced one. I am changing the specified function: reject
  ts_data > 4095 and vdda_mv outside 1600..3700 mV before the multiply, and add three
  rejection vectors plus one genuine non-3.0 V vector. — Why: Task 5 feeds this function raw
  ADC registers straight from HW_AdcReadChannel, so an out-of-envelope read is reachable, and
  the guard is physically motivated rather than an arbitrary clamp. Existing vectors are
  unaffected (vdda 3000 and 2613 both stay in range). — Cost if wrong: a die temperature at a
  genuinely out-of-spec supply reports unknown instead of a number, which is the safe direction.
Task 2: minor (deferred): truncation-toward-zero in wm_die_to_centi_c biases up to 0.01 C
  toward the 30 C calibration point. No requirement violated; below the sensor tolerance.
Task 2: minor (deferred): stale "24-byte packet" string in test_core.c final puts — Task 4
  replaces it.
Task 2: fix round 1/5 dispatched — overflow guard + 4 vectors.
Task 2: fix round 1/5 (1 addressed, 0 open — die-temp overflow guard; commits aaaff76..d8d5393)
Task 2: complete (commits 4403c42..d8d5393, review clean)
Task 3: Ruling: before dispatch I found two defects in my own Task 3 text. (a) A comment
  claimed an ADC failure produces "a real imbalance" while the assertion beneath it asserted
  the opposite; the assertion was right, the comment wrong. (b) No test could ever set
  WM_CHARGE_IMBALANCE true, because the mocks wait_until refusal was not direction-aware, so
  forward and reverse always truncated together. I added a fail_wait_dir knob and a positive
  test. — Why: a flag with no positive test is dead code that reviewers and future readers
  will trust anyway. — Cost if wrong: one extra mock field.
Task 3: dispatched.
Task 3: implemented by Sonnet, commit 01e520d. Review: PASS, 1 Important.
Task 3: Ruling: the reviewer showed that neither new fault scenario distinguishes the real fix
  (reverse mirrors the forwards achieved length) from a fake one (reverse still hard-coded to
  WM_PHASE_US, flag bookkeeping added on top) — both scenarios yield identical duration pairs
  either way. I traced it and agree. Adding a forward-only fault case (fail_wait_dir = 1),
  which gives (82, 82) under the real fix and (82, 100) under the fake one. Also asserting the
  reverse took no samples, which covers the sample gate. — Why: without it the suite would pass
  a regression that reintroduces the exact electrode-corrosion bug this task exists to fix.
  — Cost if wrong: four extra assertions.
Task 3: fix round 1/5 dispatched — forward-only fault case.
Task 3: fix round 1/5 (1 addressed, 0 open — mirroring isolation test; commits 01e520d..a936bb5)
Task 3: complete (commits 7be225c..a936bb5, review clean)
Task 4: dispatched.
Task 4: complete (commits a936bb5..f192121, review clean — reviewer independently derived all 27 bytes, matched)
Task 4: minor (deferred): assert(!(pair[0].flags & 0x40u)) is vacuous today by design; it guards
  against the deleted WM_ASSUMED_TEMPERATURE bit resurfacing. Disclosed by both implementer and
  reviewer, kept deliberately.
Task 5: dispatched.
Task 5: implemented by Sonnet, commit e127e57. Compiling ds18b20.c for the first time surfaced
  4 vendor warnings.
Task 5: Ruling: leave all four ds18b20.c warnings unfixed, consistent with how this repo has
  treated vendor defects before (the GCC port documented five and fixed none). Three are
  -Wenum-compare on HAL_GPIO_ReadPin(...) == SET, cosmetic, same class as the pre-existing
  bsp.c:596; RESET/SET and GPIO_PIN_RESET/GPIO_PIN_SET share values. The fourth,
  -Wmaybe-uninitialized on `dat` at ds18b20.c:311, is real: DS18B20_ReadBit chains
  if(num==1)/else if(num==2)/else if(num==3) with no else, so any other slot returns an
  uninitialized byte. It is unreachable in our build only because wm_temp.h rejects any
  WM_DS18B20_SLOT outside 1..3 at compile time. — Why: editing vendor sources breaks the
  packages clean-upstream patch model, and the compile-time guard already closes the reachable
  path. — Cost if wrong: if someone relaxes that #error, DS18B20 reads return garbage that
  looks like a real soil temperature. Requiring the guards comment to state this, so the
  reasoning is not lost.
Task 5: minor (deferred): wm_temp.c:14 zero-check duplicates one inside wm_die_to_centi_c.
  Brief-specified boundary translation of a hardware sentinel; harmless.
Task 5: fix round 1/5 dispatched — #error text must state the uninitialised-dat consequence.
Task 5: fix round 1/5 (1 addressed, 0 open — slot-guard consequence; commits e127e57..f62bd8c)
Task 5: complete (commits f192121..f62bd8c, review clean)
Task 6: dispatched.
Task 6: complete (commits f62bd8c..53dbd2f, review clean, no findings above Minor)
Task 6: note for the final review and for Task 10 docs: the clock-derived LowPowerFrequencyMode
  incidentally fixes a latent STOCK-path bug. The old #else branch set ENABLE unconditionally,
  but SystemClock_Config is the only clock config this firmware runs (HSI 16 -> PLL -> 32 MHz,
  APB1 DIV1), so the stock battery ADC was running with low-frequency mode set at an 8 MHz ADC
  clock, against ST guidance. Not a regression, a bonus; worth one line in the docs.
Task 6: note: my brief text was internally inconsistent — prose said replace WM_InitPins idle(0)
  with idle_fenced(), the code block showed an inline fence. The implementer followed the code
  block and flagged the discrepancy. Correct call; no action.
Task 7: dispatched.
Task 7: complete (commits 53dbd2f..b61a7f9, review clean, no findings at any severity)
Task 7: note for Task 10 docs: reviewer computed the IWDG timeout at 28.3 s and traced the
  console path. AT+GETSENSORVALUE blocks the superloop for up to 2.3 s while the 18 s software
  refresh timer runs, so the worst-case gap between refreshes is about 20.3 s — safe, but the
  margin is ~8 s versus the uplink paths ~26 s. Worth stating before anyone adds more blocking
  work to that path.
Task 8: dispatched.
Task 8: complete (commits b61a7f9..8df4df8, review clean — reviewer brute-forced 72 gate
  combinations, zero non-null tension_kpa escaped the calibration and bench gates; decoder
  agrees with the C golden frame field for field)
Task 8: Ruling: the briefs remap-table row [18,0x10] was my defect. Once 0x10 became the
  legitimate charge-imbalance flag it stopped being a reserved bit, so that malformed-frame
  case would have failed rather than tested anything. The implementer substituted [18,0x40],
  the retired WM_ASSUMED_TEMPERATURE bit, which is still out of mask. Reviewer independently
  agreed. — Cost if wrong: none; both reviewers derived it separately.
Task 8: minor (deferred): test_decoder.js:79 is a pre-existing double-redundant smoke test that
  dies at the FPort guard before reaching its 0xA1 payload; two later cases cover both intents.
Task 8: minor (deferred): decoder.js:115 source-code-3 rejection and :137 die_temperature_valid
  have no assertions pinning them.
Task 8: minor (deferred): decoder.js:135,137 can report die_temperature_c null alongside
  die_temperature_valid true on a frame the C side never emits.
Task 9: Ruling: integrate.py stays scoped to WATERMARK and does NOT apply Task 1s bounded-LSI
  watchdog fix. The portable package exists to be a minimal, auditable delta against a pinned
  upstream; folding in an unrelated OSI fix would blur that, and the two OSI branches already
  disagree on whether iwdg.hs GetLSIFrequency declaration is static, so one patch text would
  not apply cleanly everywhere. — Why: the packages value is reviewability against a known
  base. — Cost if wrong: someone integrating from the package rather than this branch ships an
  unbounded LSI spin. Mitigated by requiring Task 10 to say so in README-watermark.mds build
  section, not a footnote. Plan updated.
Task 9: note: the pinned upstream b87de79 is the current HEAD of dragino/LoRa_STM32, so a
  --depth 1 clone lands exactly on it. Neither local clone has the object.
Task 9: dispatched.
Task 9: complete (commits 11d5002..5e874a3, review clean — integrate.py replacements verified
  byte-exact against the live application files; the stm32l0xx_hw.c drift traced to ee1ac626
  from 2026-05-01, genuinely pre-existing and cosmetic)
Task 10: dispatched.
Task 10: implemented by Sonnet, commit fed9a9b. Review: PASS, 1 Important + 2 Minor.
Task 10: Ruling: promoting the reviewers Minor about the 1-Wire pull-up to Important. Verified
  myself: DS18B20_Mode_IPU in ds18b20.c sets GPIO_NOPULL despite its name, so the MCU supplies
  no pull-up and a 1-Wire bus needs an external one (~4.7k to VDD). The wiring table lists only
  Data, VDD and GND. A bench engineer wiring a bare sensor from that table gets a floating bus
  and no readings, and the docs whole audience is that engineer. — Cost if wrong: hours lost at
  the bench chasing a wiring fault the document could have named.
Task 10: Ruling: the watchdog-margin sentence in README-watermark.md:23 is wrong and I am
  replacing it rather than deleting the warning. Verified: the console path returns at bsp.c:131
  before the stock IWDG_Refresh() at bsp.c:163, so it has no explicit refresh; the uplink path
  calls IWDG_Refresh() immediately before LORA_send. The sentence quotes "the uplink paths 26 s
  worst-case gap", but 26 s was Task 7s MARGIN figure, not a gap — as written it claims the
  uplink is the tighter path and then calls the consoles 8 s "thinner", contradicting itself.
  The console path is in fact the tighter of the two. Dropping the 26 s figure entirely. — Cost
  if wrong: a maintainer adds blocking work to the wrong path.
Task 10: fix round 1/5 dispatched — pull-up gap + watchdog sentence + evidence paper trail.
Task 10: fix round 1/5 (3 addressed, 0 open — pull-up gap, watchdog sentence, evidence trail;
  commits fed9a9b..b1c0083)
Task 10: complete (commits 5e874a3..b1c0083, review clean)
ALL TASKS COMPLETE. Dispatching final whole-branch review.

## Final whole-branch review (Fable)
Verdict: fit to hand over except ONE Critical. Cross-task coherence clean across all seven
surfaces. Five gates re-run green by the reviewer.

FINAL Ruling: C1 is real and I verified it myself. The spec sentence I wrote — that the vendor
  driver "verifies the scratchpad CRC, rejects the 85 C power-on artefact" — is false. Traced:
  DS18B20_GetTemp_SkipRom resets read_status at the top of each do-iteration, so the second
  consecutive 85.0 breaks with read_status 0 and returns 85.0 as valid; and crcCalc is standard
  Dallas CRC-8 with init 0, so an all-zero scratchpad self-validates and returns 0.00 C. I
  recomputed the CRC: eight zero bytes give 0x00, matching scratchpad byte 8. Both land inside
  wm_ds18b20_to_centi_c range check and are stamped SOURCE_PROBE.
FINAL Ruling: fixing C1 with the value-level rejection (reject exactly 85.0f and 0.0f) rather
  than the reviewers preferred scratchpad-level validation. — Why: the scratchpad fix means
  hand-rolling the 1-Wire read sequence in wm_temp.c, and nothing in this branch can test a bus
  protocol on the host; introducing an unverifiable timing-sensitive sequence to fix a
  correctness bug trades one untested risk for another. The value-level fix closes both
  demonstrated failure modes, is host-testable, and costs one legitimate reading at exactly
  0.0000 C where the soil is frozen and tension is meaningless. — Cost if wrong: a marginal bus
  could still fabricate some other in-range value. Recommending the scratchpad fix as a
  bench-gated follow-up, when there is hardware to verify it against.
FINAL Ruling: accepting the reviewers reversal of my Task 9 integrate.py scoping. Their argument
  is better than mine: the package targets exactly ONE pinned upstream text, so the branch
  static/non-static divergence I cited is irrelevant to it, and the packages purpose is a
  firmware that does not hang before the IWDG arms. Including the iwdg hunks in the fix wave,
  with a bounded fallback — if the anchors do not match the pinned upstream cleanly, revert that
  part and keep the documented gap. — Cost if wrong: patch regeneration churn.

## Fix-wave re-review (Opus)
All 9 items verdicted ADDRESSED in the source, but the wave INTRODUCED a Critical.
FINAL Ruling: dispatching one more narrow remediation despite the skills "no second fix wave"
  rule. — Why: this is not a new round of findings, it is breakage the fix wave itself
  introduced, it is Critical, and it is mechanical. dragino-watermark.patch was regenerated at
  d395157 from a clone that predated the C1 mirror update at e085d4f, so the patch carries
  wm_core.c WITHOUT the 85.0f/0.0f guard. Verified myself: zero occurrences of 85.0f in the
  patch, one in watermark/firmware/wm_core.c, and the patchs +lines show the old function body.
  Anyone integrating by the documented patch route ships firmware that still trusts a fabricated
  85.0 C or 0.00 C. Shipping a known Critical to honour a process rule would be the wrong call.
  — Cost if wrong: one more review cycle.
FINAL Ruling: the claim correction I mandated in the fix wave was itself garbled by the
  implementer and must be re-corrected. Verified in ds18b20.c: the FIRST 85.0 sets read_status=1
  and retries; the SECOND hits flag_ftem==2 and breaks with read_status still 0, so it is
  RETURNED AS VALID. The committed text says the opposite — that a single 85.0 is returned and
  that the driver "only rejects two consecutive" readings. The driver rejects neither; it
  accepts the second. — Cost if wrong: a future engineer trusts an inverted description of the
  exact failure mode this guard exists for.
