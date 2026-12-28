# Production implementation of the observation planner

Start with `quad-l6p.1`. It takes a typed observation from an ordinary Quad file through `quad check`, `quad ir`, `quad run` and the public C API.

The [research milestones](milestones.md) established results for specific classes of laws. The [research executable](../proto/plan/README.md) supplies examples and comparison tests. Production support requires the normal compiler, library and world to deliver the behavior without linking or invoking `quad-plan`.

## Work in br

The `production` label groups eight epics and 53 stories. One epic covers the observation and history contracts shared by the other seven. Use the issue tracker for current status, acceptance criteria and prerequisites.

```sh
br list --label production --type epic
br ready --label production --type story --sort priority
br show quad-l6p.1
br dep tree quad-mj2.7 --max-depth 2
```

| Epic | Stories | Production outcome | Research |
|---|---:|---|---|
| `quad-l6p` | 7 | Subscribe to typed observations, follow bindings and lifetimes, and revise dated evidence. | [Observation history](../proto/observations/HISTORY.md), [delivery](../proto/interfaces/DELIVERY.md) |
| `quad-tjz` | 7 | Preserve joint answers across typed ports, feedback and changes of demand. Explain the plan. | [Compositional planning](../proto/plan/COMPOSITION.md) |
| `quad-ydp` | 7 | Evaluate typed joins, counts, retractions, positive recursion and explicit temporal transitions. | [Computational primitives](../proto/plan/RULES.md) |
| `quad-441` | 6 | Verify symbolic and numerical specializations against the observations each reader requests. | [Symbolic and quantitative evaluation](../proto/plan/SYMBOLIC.md) |
| `quad-9vf` | 5 | Answer interval questions, revoke predictions and advance to a certified boundary. | [Temporal semantics](../proto/plan/TIME.md) |
| `quad-pht` | 7 | Derive retention requirements, recover exact detail and choose a valid representation within budget. | [Automatic fidelity](../proto/plan/FIDELITY.md) |
| `quad-vvq` | 7 | Commit causal choices, isolate batches and publish corrections across replay and restore. | [Authority and publication](../proto/plan/AUTHORITY.md) |
| `quad-mj2` | 7 | Compare production policies, verify deterministic workers and decide which features to enable. | [Parallel execution](../proto/plan/PARALLEL.md), [measured costs](../proto/plan/SCALE.md) |

## Independent starting points

Three stories have no prerequisites. Each delivers an independently testable result.

1. `quad-l6p.1` establishes the source and API contract for one observation. It unlocks subscriptions, dated evidence and explicit arithmetic.
2. `quad-vvq.2` isolates a batch of existing world calls. A late contradiction must leave the public clock, state, logs and callbacks unchanged.
3. `quad-mj2.1` establishes a serial control on the production toolchain. Verify the results before measuring the cost of alternative methods.

The `blocks` edges specify required work. A `related` edge identifies an existing responsibility to coordinate with. For example, `quad-ijx.5` covers the broader relation engine. The new stories specify how typed observations and signed support enter that engine. Likewise, `quad-ft5.3` covers general model selection. The new fidelity stories supply its exact recovery requirements.

## Acceptance for production

Keep a reference implementation available for every supported contract. A specialization must satisfy its declared guarantees or give a reason for refusal. A working prototype alone cannot close a production story.

The final decision in `quad-mj2.7` depends on two separate results.

- `quad-mj2.5` measures the cost of evaluation, validation, promotion and delivery against fixed policies. Include workloads where an optimization loses.
- `quad-mj2.6` checks integrated replay, failure isolation, compatibility and deterministic output. Include a clean build with the research executable absent.

Both depend on `quad-mj2.4`, which combines interacting phenomena, changing fidelity, rule evaluation and ordered parallel delivery. Keep features opt-in until the evidence supports changing the defaults.
