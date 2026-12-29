# Quadrilateral — Research and Architectural Review

Conversation export · December 3, 2026

This Markdown export preserves the user-visible review exchange. Interactive cards, badges, and diagrams have been converted to headings, tables, and Mermaid or text diagrams. Repository links and illustrative code are retained. Internal tool calls are not part of this transcript.

---

## User

Can you look at my git repo chazu/quadrilateral and conduct a review. I want you to read the original chat and the fable document that summarizes it. Then look at the actual project and assess whether it is on track to fulfill the research ambitions of the original idea or whether it has taken some architectural missteps. Additionally assess whether the mental model and architecture of the current project are suboptimal with regard to separation of concerns or with user facing abstractions.

## Assistant — progress updates

I’ll reconstruct the original research goals from our conversation and the fable document, then compare those against the repository’s implementation, tests, and user-facing language. I’ll distinguish fundamental architectural problems from ordinary prototype incompleteness.

I found the original exported chat and `quadrilateral-review-fable.md` in the repository itself. The fable records several deliberate departures from the original discussion, including fresh C code and a global-clock scheduler, so I’ll judge those against the decisions you actually made rather than treating them as accidental drift.

## Assistant — review

# Quadrilateral: research and architectural review

## 1. The original research ambition

Reading the original November 20 conversation alongside the subsequent Fable review, I think Quadrilateral's ambition is considerably more interesting than building a declarative simulation engine.

The central research hypothesis is that **typed feature structures can provide a unifying semantic foundation for deep simulation**, including the processes that constitute a world, rather than merely describing its contents.

There are several particularly important implications:

- **Phenomena, not entities, are the fundamental units of simulation.** Combustion, metabolism, locomotion, negotiation and economic activity should all be describable within the same conceptual framework.
- **Phenomena have identities independent of their computational implementations.** A fire remains the same fire whether evaluated as a spatial model, a statistical approximation or an event prediction.
- **Fidelity is a dynamic constraint-solving and model-selection problem**, rather than a conventional level-of-detail setting.
- **Interactions are typed and composable.** Phenomena should not need intimate knowledge of one another's representations.
- **Constraints, inference and evolution belong to a coherent semantic system.** Unification should do substantially more than validate configuration.
- **Execution strategy is subordinate to semantics.** Numerical kernels, scheduling, concurrency and optimization are mechanisms for realizing a simulation, not its primary authoring abstractions.

These are drawn from the [original conversation](https://github.com/chazu/quadrilateral/blob/main/Brigadoon%20Triangle%20Language%20%282026-11-20%29.md), the [design document](https://github.com/chazu/quadrilateral/blob/main/quadrilateral-design.md) and the [Fable design review](https://github.com/chazu/quadrilateral/blob/main/quadrilateral-review-fable.md).

The Fable document subsequently made some reasonable engineering decisions that modify the original proposal: fresh C code instead of a literal Triangle fork, fixed-point authoritative state, deterministic execution, conservative scheduling, and a distinction between feature structures and mutable runtime cells. I do not consider those departures inherently problematic.

The question is whether the architecture built on top of those decisions still serves the original research hypothesis.

> **Progress update:** The prototype has progressed well beyond the Fable’s initial plan: there are working-language examples for thermal models, reactions, feedback systems and model switching, plus substantial tests. I’m now tracing how those examples lower into the runtime, particularly where model switching, constraint propagation and state commitment could undermine the research goals.

## 2. Where the project stands

**My overall assessment: Quadrilateral is a promising implementation of the engineering foundations, but it is beginning to prioritize the mechanics of simulation over the semantics of simulation.**

It has not taken a fundamentally wrong direction. I would not recommend starting over. I would, however, reconsider several abstractions before implementing substantially more of the language.

### Research alignment

Qualitative assessment of the current main branch, not a measured benchmark.

| Area | Assessment | Status |
|---|---:|---|
| Typed feature structures and unification | 4/5 | Strong foundation |
| Constraint propagation | 4/5 | Substantial implementation |
| Typed interactions and ownership | 3/5 | Promising, needs refinement |
| Phenomena independent of evaluators | 3/5 | Partially realized |
| Variable-fidelity switching | 3/5 | Implemented mechanism |
| Automatic fidelity selection | 1/5 | Research pending |
| Temporal and trajectory reasoning | 1/5 | Research pending |
| Runtime composability and inference | 1/5 | Research pending |
| Scalable incremental execution | 1/5 | Architectural bottlenecks |

The implementation already goes considerably beyond a parser and configuration language. There are real bidirectional propagators, a fixed-point constraint network, a typed kernel ABI, conservative scheduling, model-specific state, seeded refinement, dynamically rebound ports, reactions, finite-set domains, snapshots and deterministic replay.

The examples are particularly encouraging. [Ohm's law](https://github.com/chazu/quadrilateral/blob/main/examples/ohm.quad) works relationally rather than as a directional assignment. [The tank](https://github.com/chazu/quadrilateral/blob/main/examples/tank.quad) expresses evolving quantities without a custom native kernel. [The power plant](https://github.com/chazu/quadrilateral/blob/main/examples/plant.quad) composes several interacting phenomena into a feedback system.

The [test inventory](https://github.com/chazu/quadrilateral/blob/main/tests/tests.def) includes analytic comparisons, propagation soundness tests, conservation across model switches, determinism, invalidation and source-to-runtime equivalence. This is the right sort of testing for a research language.

There is also a reasonably clear separation between the existing implementation layers:

### Current architecture

```mermaid
flowchart TD
    A[Quadrilateral source: types, laws, phenomena, ports, models] --> B[Parser, resolver and unifier: typed feature structures]
    B --> C[Elaborator and IR: cells, bindings, propagators and transfers]
    C --> W
    subgraph W[World runtime]
        N[Constraint network: monotonic narrowing]
        S[Scheduler: temporal evolution]
        M[Model switching: maps and active models]
        H[Kernel host: prediction and commitment]
    end
    W --> E[Native evaluators: conduction, diffusion, rates and reconstruction]
```

The broad structure is sound. My concerns arise primarily at the semantic boundaries between these layers, not from the choice of C or the existence of the IR and kernel host.

## 3. The most significant architectural concerns

### 3.1. The phenomenon is becoming a state container rather than a temporal relation

**High importance**

This is the most fundamental concern.

In the original discussion, a phenomenon was conceived as a relation over states and time. An evaluator was a mechanism for computing that relation.

In the current implementation, `QiPhen` in [ir.h](https://github.com/chazu/quadrilateral/blob/main/include/quad/ir.h#L54-L63) principally describes an instance name, a source type, a set of models and a starting model. The phenomenon's operational meaning is distributed across cells, propagators, attached kernels and transitions.

Consequently, there is no independent representation in the runtime IR of the temporal relation that an evaluator purports to implement.

Consider the actual wall example:

```cue
#Wall: #Phenomenon & {
    hot: #ThermalPort
    cold: #ThermalPort
    conductance: %conductance

    evaluator: "native.conduction"

    heat: #Interaction & {
        source: .hot.energy
        sink: .cold.energy
    }

    power: %energy / %time
    flow: .power == .conductance *
          (.hot.temperature - .cold.temperature)
}
```

The `flow` law describes the physics. But the native conduction kernel independently calculates the amount of energy transferred. The example itself comments that the kernel does not need the law.

That means an author could change the law without correspondingly changing the actual evolution of the simulation.

The problem is not the existence of native kernels. It is that **the law and its implementation can have independent, potentially contradictory semantics.**

The rate-based interactions added later are a very encouraging correction to this: a declared law actually determines the rate at which state evolves. I would generalize that approach.

A phenomenon should ultimately have a meaning something like:

$$
P(S_0,S_1,[t_0,t_1],I)
$$

Where $S_0$ and $S_1$ are states, the interval describes the duration, and $I$ describes the interactions occurring over that interval.

Different evaluators should approximate, solve, constrain or otherwise realize this same relation.

This doesn't require implementing a general-purpose temporal theorem prover. It requires preserving the distinction between the relation and its execution strategy in the architecture.

**Recommendation:** introduce a semantic representation of phenomena and their temporal laws before lowering them to the executable cell-and-kernel representation.

Sources: [original design, §6](https://github.com/chazu/quadrilateral/blob/main/quadrilateral-design.md), [thermal.quad](https://github.com/chazu/quadrilateral/blob/main/examples/thermal.quad), [conduction.c](https://github.com/chazu/quadrilateral/blob/main/src/kernels/conduction.c).

### 3.2. Typed feature structures mostly disappear at runtime

**High importance**

The front end contains a substantial typed feature structure implementation. But once a world is elaborated, the simulation operates predominantly on flattened numeric intervals, finite-set cells and specialized runtime records.

This is perfectly reasonable as an optimization. It is problematic if it becomes the *only* semantic representation.

The original idea was that processes themselves could be subject to unification, specialization and composition. At present, much of that expressive power belongs to compilation rather than to the running world.

The practical difference is substantial:

| Capability | Current direction | Original ambition |
|---|---|---|
| Specialize a phenomenon type | During elaboration | Also during simulation |
| Infer an interaction's compatibility | Compile-time checks | Runtime reasoning |
| Create phenomena from discovered relationships | C lifecycle API | Typed declarative rules |
| Choose an evaluator | Named kernel or model transition | Unify requirements with model capabilities |
| Communicate partial descriptions | Cell-level interfaces | Typed feature structures |
| Compose mechanisms | Declared structures and wiring | Semantic composition |

The repository explicitly tracks runtime unification, relational evaluation and source-level instantiation rules as unfinished work. So this is not an overlooked requirement. The risk is that the current runtime representation may make them unnecessarily difficult to introduce later.

I would retain a typed, inspectable semantic graph alongside the flattened execution graph, with stable identities connecting the two.

The execution graph should be a compiled realization of the semantic graph, not a replacement for it.

Sources: [ADR 0011](https://github.com/chazu/quadrilateral/blob/main/docs/adr/0011-language-front-end.md), [ir.h](https://github.com/chazu/quadrilateral/blob/main/include/quad/ir.h), [instantiate.c](https://github.com/chazu/quadrilateral/blob/main/src/front/instantiate.c).

### 3.3. The model-selection system is becoming a state machine

**High importance**

The [detail-room example](https://github.com/chazu/quadrilateral/blob/main/examples/detail-room.quad#L40-L54) is revealing:

```cue
#DetailRoom: #Phenomenon & {
    west: #ThermalPort
    spread: %temperature
    model: *"coarse" | text
    visible: *false | bool
    limit: %temperature

    coarse: #CoarseRoom
    fine: #FineRoom

    refine: #Map & {
        from: "coarse"
        to: "fine"
        evaluator: "native.room.refine"
        when: .visible || .west.temperature > .limit
    }

    abstract: #Map & {
        from: "fine"
        to: "coarse"
        evaluator: "native.room.abstract"
        when: !.visible && .west.temperature <= .limit
    }
}
```

This is a useful demonstration that switching works. It is not yet the model of fidelity that motivated Quadrilateral.

The author currently has to prescribe *when to switch to a particular representation*.

The original ambition was for the author to specify *what the simulation needs to know*, and for the runtime to determine which representation satisfies that requirement.

```mermaid
flowchart TD
    subgraph Current[Current abstraction: authors program model transitions]
        C[Coarse] -->|Visible or too warm| F[Fine]
        F -->|Not visible and cool| C
    end
    subgraph Intended[Intended abstraction: authors declare requirements]
        O[Observation requirements: accuracy, scope, time] --> P[Model selection: validity, capabilities, cost]
        P --> M[Suitable model]
    end
```

A visibility requirement is not an intrinsic property of thermodynamics. Nor is a computational budget. These belong to an observation or simulation policy layer.

A coarse model should describe what it can reliably predict, under which assumptions, and at what cost. An observer, interacting phenomenon or application should declare what accuracy it requires.

The model-selection mechanism reconciles those two descriptions.

There is also a composability problem with pairwise maps. With $n$ models, the worst case is $n(n-1)$ directional reconstruction functions. ADR 0010 acknowledges this. A better long-term foundation would be shared abstraction and reconstruction contracts organized around model-independent semantic descriptions. Specialized direct maps could still exist as optimizations.

Explicit switches should remain available, but as an advanced override rather than the fundamental authoring mechanism.

Sources: [ADR 0010](https://github.com/chazu/quadrilateral/blob/main/docs/adr/0010-models-and-switching.md), [ADR 0022](https://github.com/chazu/quadrilateral/blob/main/docs/adr/0022-transition-conditions.md), [world.c: transitions_step](https://github.com/chazu/quadrilateral/blob/main/src/world.c#L2349-L2382).

### 3.4. The port abstraction leaks the implementation of a phenomenon

**High importance**

The current thermal port exposes temperature, capacity and energy. The coarse room binds them to its aggregate state. The fine room binds them to its first spatial cell.

This is clever mechanically: the wall doesn't need to know which model is active.

But it is not quite representation independence.

The conduction kernel reads both temperatures and both heat capacities, uses the capacities to determine its timestep, and transfers energy into the particular stock behind the port.

The wall therefore depends on how the room discretizes its internal energy storage.

If you introduce a genuinely different model — an analytic trajectory, an event-based approximation, or a spatial solver with adaptive geometry — it may not have a single meaningful capacity or energy cell corresponding to the port.

I would distinguish three aspects of an interaction interface:

| Interface aspect | Example |
|---|---|
| Observation | A bounded estimate of boundary temperature |
| Exchange capability | Accept or release a quantity of thermal energy |
| Validity contract | Conditions and duration under which that exchange is accurate |

A thermal port should represent a capability of a phenomenon, not merely a collection of aliases for cells inside that phenomenon.

Similarly, a typed interaction should be able to represent non-additive communication: requests, proposals, commitments, observations and events. The current interaction abstraction is particularly good for flows of conserved quantities, but considerably less natural for the social, cognitive and institutional phenomena envisioned in the original discussion.

This does not require giving up bidirectional inference. It requires distinguishing the ability to constrain a possible value from the authority to change the simulated world.

Sources: [thermal.quad](https://github.com/chazu/quadrilateral/blob/main/examples/thermal.quad), [detail-room.quad](https://github.com/chazu/quadrilateral/blob/main/examples/detail-room.quad), [conduction.c](https://github.com/chazu/quadrilateral/blob/main/src/kernels/conduction.c), [kernel.h](https://github.com/chazu/quadrilateral/blob/main/include/quad/kernel.h).

### 3.5. The scheduler and epoch model will undermine scalability

**High importance**

The Fable document deliberately chose a conservative global-boundary scheduler as the initial implementation. That was a sensible decision.

But there are three concrete scaling problems in the current code.

**First, all active evolving kernels advance to every global boundary.** In [world.c:1449–1497](https://github.com/chazu/quadrilateral/blob/main/src/world.c#L1449-L1497), the shortest horizon determines the next boundary, and all active kernels advance to it.

**Second, every epoch resets the entire constraint network.** In [network.c:780–796](https://github.com/chazu/quadrilateral/blob/main/src/network.c#L780-L796), `qn_begin_epoch()` resets every cell to its base and schedules propagators again.

**Third, switching a single model rebinds kernels throughout the world.** The implementation of [qw_switch](https://github.com/chazu/quadrilateral/blob/main/src/world.c#L1513-L1636) loops over phenomena and models to rebuild bindings.

These undermine the fundamental performance proposition of variable fidelity.

#### Why the global boundary is a problem

Illustrative phenomena operating on different timescales.

```text
Current scheduler
Combustion   ● ● ● ● ● ● ● ● ● ● ●
Walking      ● ● ● ● ● ● ● ● ● ● ●
Negotiation  ● ● ● ● ● ● ● ● ● ● ●

Desired scheduler
Combustion   ● ● ● ● ● ● ● ● ● ● ●
Walking      ●         ●         ●
Negotiation  ●                   ●
```

Dots represent execution steps, not physical time units. Independent phenomena should not inherit the fastest phenomenon's execution frequency.

Imagine a world containing 100,000 mostly inactive phenomena and one tightly coupled, high-fidelity fire simulation.

The computational cost of that fire should principally be localized to its causal neighborhood. Under the current scheduler and epoch implementation, it can drive work across the entire world.

Importantly, **a single world clock is not the problem**. You can have one common time coordinate while allowing different groups of phenomena to evaluate and commit over different intervals.

I would prioritize dependency-local invalidation and scheduling islands before pursuing a multithreaded runtime. Parallelizing unnecessary global work is less valuable than eliminating it.

The project's open issues `quad-5xe.4` and `quad-h21.3` already recognize these concerns. I would elevate their importance considerably.

### 3.6. Physical uncertainty is being confused with incomplete information

**High importance**

This is an especially interesting theoretical problem for Quadrilateral.

The interval constraint system is sound as a means of representing incomplete information about a quantity. But there are several reasons why a value might be represented by an interval:

- The exact value is unknown.
- The quantity has numerical rounding uncertainty.
- A coarse simulation model has a bounded approximation error.
- The quantity genuinely varies across space or time.
- The world permits multiple possible outcomes.

These are not semantically interchangeable.

The [native rate kernel](https://github.com/chazu/quadrilateral/blob/main/src/kernels/rate.c#L80-L95) takes the midpoint of a bounded rate interval. The conduction kernel also uses midpoints when advancing.

That is a reasonable provisional numerical policy, but it collapses uncertainty into a point without an explicit semantic justification.

If a coarse room exposes a temperature range of 290–310 K, a kernel must not necessarily behave as though the room is at exactly 300 K. Another phenomenon might depend specifically on whether the temperature could exceed 305 K.

A useful long-term interpretation of abstract and detailed models would be borrowed from abstract interpretation.

Let $\gamma(a)$ be the set of detailed states represented by an abstract state $a$. A sound coarse evolution should satisfy a condition such as:

$$
F_{\text{fine}}(\gamma(a))
\subseteq
\gamma(F_{\text{coarse}}(a))
$$

In other words, all the detailed outcomes permitted by the abstract starting state should be covered by the coarse prediction, under its declared assumptions.

Not every practical simulation approximation can provide this guarantee. Quadrilateral could therefore distinguish guaranteed bounds from statistical estimates and heuristic predictions rather than claiming that they are all sound intervals.

This is where the project could produce genuinely interesting research: combining typed feature structures, abstract interpretation, dynamic model selection and simulation.

### 3.7. Commitment is not fully transactional

**Concrete correctness concern**

I found a more immediate issue in the implementation.

The scheduler stages writes and transfers, checks them, commits them, advances the clock and begins a new epoch. It then runs constraint propagation.

If the new state produces a contradiction, the scheduler returns an error **after the authoritative state has changed**.

The same general pattern appears in model switches and external inputs. The [change-log documentation](https://github.com/chazu/quadrilateral/blob/main/include/quad/world.h#L332-L348) explicitly acknowledges this behavior.

Moreover, a kernel can mutate its private state during `advance()`. If a subsequent kernel fails during the same boundary, the host clears the staged world changes, but the scheduler does not restore the already-mutated private kernel state and event counters.

That creates a distinction between atomic stock transfers and atomic simulation transitions. The former exists; the latter is incomplete.

I would introduce a transaction boundary with the following semantics:

1. **Evaluate:** Produce proposed writes, transfers and events.
2. **Validate:** Check ownership, conservation, capacities and constraints.
3. **Settle candidate state:** Propagate constraints against the proposed next epoch.
4. **Commit:** Publish the state, clock, events and kernel state together.

A rejected transition leaves the previously committed state intact.

This is not merely defensive programming. For a constraint-based simulation language, rejecting an inadmissible evolution is part of its computational semantics.

A related concern is that input APIs replace a cell's base domain. Permanent schema constraints should be stored independently of mutable state and always enforced. The present `base`/`current` distinction doesn't cleanly capture all three of schema, committed value and inferred knowledge.

Sources: [world.c: commit and scheduler](https://github.com/chazu/quadrilateral/blob/main/src/world.c#L1391-L1508), [world.c: inputs](https://github.com/chazu/quadrilateral/blob/main/src/world.c#L2448-L2490), [network.h](https://github.com/chazu/quadrilateral/blob/main/include/quad/network.h).

## 4. Separation of concerns in the implementation

The directory structure is better than the semantic architecture in several respects. The quantity library, propagator network, kernel ABI and front end are sensibly separated.

There are, however, two emerging concentrations of responsibility.

**`src/world.c`** is approximately 2,950 lines and combines world topology, cell lookup, ownership enforcement, kernel hosting, prediction, scheduling, transactional commitment, model switching, lifecycle management, condition overrides, snapshots, logging and replay.

**`src/front/elab.c`** is approximately 3,070 lines and combines semantic classification, cell construction, port resolution, law lowering, native-kernel resolution, reaction compilation, transition compilation, initial-state solving and dependency-graph generation.

The line counts themselves aren't particularly concerning. The coupling of responsibilities is.

The clearest architectural violation I found is in [elab.c:1449–1473](https://github.com/chazu/quadrilateral/blob/main/src/front/elab.c#L1449-L1473). The general-purpose compiler explicitly recognizes:

```c
"native.diffusion"
"native.room.refine"
"native.room.abstract"
```

It also knows to count fields named `c0.energy`, `c1.energy`, and so forth to construct the thermal kernels.

**A general simulation language's compiler should know absolutely nothing about rooms.**

This is understandable as a shortcut to getting the experiment working, but it should be removed before introducing other domains. Otherwise, the compiler gradually becomes a collection of domain-specific lowering rules.

A generic evaluator registry should support parameterized kernel factories, contract introspection, explicit binding and capability declarations. The room kernels would then be ordinary consumers of that facility.

Other places where I'd establish clearer boundaries:

| Responsibility | Recommended component |
|---|---|
| Semantic types and live descriptions | Semantic graph |
| Current authoritative state | State store |
| Inference and domain narrowing | Constraint engine |
| Candidate changes and conservation | Transaction engine |
| Dependency tracking and time advancement | Scheduler |
| Evaluator applicability and selection | Model planner |
| Native evaluator binding and execution | Kernel host |
| Snapshots and provenance | History subsystem |

These need not be separate libraries or independently running services. Simple C modules are sufficient. The goal is to establish ownership of invariants, not to introduce more framework code.

## 5. The user-facing mental model

This is the area in which I would be most inclined to reconsider the language itself.

The power plant example is a useful test of expressiveness. It contains equations, stocks, reactions, interactions and coupled systems. But it also shows the amount of runtime machinery an author must understand to describe a phenomenon.

At present, a moderately sophisticated author needs to reason about:

- Quantity kinds, units and scales.
- Stocks versus ordinary cells.
- Derived fields and initial values.
- Port aliases and bindings.
- Evaluators and their slot names.
- Interactions and reaction ratios.
- Active models and map kernels.
- Transition conditions and tolerances.

These are individually justifiable concepts. Collectively, they expose too much of the execution architecture.

I think Quadrilateral should have a much smaller conceptual vocabulary at its highest level.

| Concept | Meaning |
|---|---|
| **Description** | What something is, what is known about it, and which constraints apply to it. |
| **Phenomenon** | What happens, involving which participants, under which laws. |
| **Interaction** | How phenomena affect one another. |
| **Observation** | What information must be available, and with what guarantees. |
| **Model** | An admissible representation of a phenomenon, with particular capabilities and costs. |

Everything else should largely follow from these concepts or belong to advanced implementation interfaces.

### A concrete example of a problematic abstraction

In Quadrilateral, `conserved: true` on a quantity kind effectively means that cells of that kind can only change through transfers.

But conservation and mutation policy are distinct concepts.

Consider position. Position changes over time according to velocity. If the author wants to express that change through a rate interaction, the current mechanism requires treating position as a conserved kind while specifying that the interaction is non-conservative.

This is conceptually awkward. The repository's `quad-iil` issue explicitly identifies the problem.

I would distinguish:

- **Dimension:** What kind of quantity is this?
- **State:** Does it persist across time?
- **Authority:** Which phenomenon can change it?
- **Evolution:** What relation governs its changes?
- **Conservation:** What aggregate invariant must changes preserve?

Conservation should be a law over a defined scope, not fundamentally a property of a storage type.

The fixed-point stock ledger should remain. It is an excellent optimization for realizing a particular class of conservation laws.

### The author should not need to know how a law is lowered

There are other smaller symptoms of this problem. Declaring an intermediate field, assigning its quantity kind, giving its equation a name, and then referencing that field as an interaction rate is more verbose than necessary.

Similarly, requiring a separately named type for a reaction because the type system does not permit adding fields inline exposes a feature-structure implementation decision to the domain author.

These are already recognized in open issues `quad-pr0` and `quad-14w`. I would treat them as opportunities to simplify the mental model rather than just opportunities for syntactic sugar.

## 6. An alternative architecture

I would evolve Quadrilateral toward an architecture resembling a constraint solver combined with a query planner and a hybrid simulation engine.

```mermaid
flowchart TD
    S[Semantic world: typed descriptions, phenomena, laws, interactions and identities]
    R[Requirements: observations, accuracy, causal relevance]
    M[Model library: applicability, capabilities, guarantees, cost]
    S --> P[Model planner: select representations, derive coupling groups and produce execution plans]
    R --> P
    M --> P
    P --> E
    subgraph E[Executable IR]
        A[Propagators: inference]
        B[Evaluators: evolution]
        C[Relation engine: derived facts]
        D[Temporal solver: event windows]
    end
    E --> T[Conservative scheduler and transaction engine: dependency-local execution and admissible state transitions]
    T --> V[Versioned world state: committed facts, changes, provenance and predictions]
    V -.->|Invalidate predictions and plans| P
    V -.-> S
```

Changes in the world invalidate predictions and plans, feeding back into the semantic and planning layers.

The important addition here is the **model planner**. The current elaborator effectively performs much of the planning statically. But the original research ambition requires the plan to be revisable while the world evolves.

I would have two IRs:

| Semantic IR | Execution IR |
|---|---|
| What is being simulated | How it is currently simulated |
| Typed descriptions | Compact cells |
| Phenomenon identities | Kernel instances |
| Laws and relations | Propagator instructions |
| Interaction contracts | Concrete bindings |
| Model capabilities | Selected evaluators |
| Temporal constraints | Scheduled work |
| Stable across fidelity changes | Recompilable |

The existing `QIr` would be a good starting point for the execution IR.

This is also a way of realizing the original idea of the type system serving as the dependency system without having to operate on feature-structure graphs in every computational hot path.

### What the language might look like

The following is speculative syntax, not something the current parser supports.

A domain author describes heat transfer:

```cue
#Conduction: #Phenomenon & {
    hot:  #ThermalBoundary
    cold: #ThermalBoundary
    conductance: %conductance

    power: hot.temperature - cold.temperature
           // multiplied by conductance in the law below

    laws: {
        .power == .conductance *
                  (.hot.temperature - .cold.temperature)
    }

    exchange: #EnergyExchange & {
        from: .hot
        to:   .cold
        rate: .power
    }
}
```

A simulation specialist supplies alternative implementations:

```cue
#LumpedThermalModel: #Model & {
    represents: #ThermalRegion

    assumptions: {
        wellMixed: true
    }

    provides: {
        meanTemperature: #Estimate
        boundaryTemperature: #Estimate & {
            maxError: 2K
        }
    }

    evaluator: "native.lumped_thermal"
}
```

The application specifies what it needs to observe:

```cue
#RoomObservation: #Observation & {
    target: #ThermalRegion

    requires: {
        boundaryTemperature: {
            maxError: 0.1K
        }
    }
}
```

The planner determines that the lumped model does not satisfy this observation requirement and chooses a more suitable representation.

The details of the syntax are unimportant at this stage. The critical distinction is that **describing a phenomenon, implementing a model of that phenomenon, and demanding information about it are three different activities.**

They should not all be the responsibility of a single author.

## 7. Is the research program still on track?

I examined the project's [.beads issue backlog](https://github.com/chazu/quadrilateral/blob/main/.beads/issues.jsonl). Encouragingly, almost every major omission from the original research discussion is represented there.

The issue is prioritization.

The project has made rapid progress on conventional language and runtime engineering. Much of the actual research is categorized as later work.

| Research question | Status in the repository |
|---|---|
| Can laws support bidirectional inference? | Implemented and covered by tests |
| Can models switch without losing conserved stocks? | Implemented and covered by tests |
| Can typed ports survive representation changes? | Implemented for existing examples |
| Can coarse predictions bound fine behavior? | Open |
| Can model selection be inferred from requirements? | Open |
| Can simulation work scale with causal relevance? | Open |
| Can time and trajectories themselves be constrained? | Open |
| Can phenomena be unified and composed at runtime? | Open |
| Can one formalism handle physical and social phenomena? | Largely unexplored |

The first three questions are valuable foundations. The remaining questions are what make Quadrilateral potentially novel.

There is a danger of spending a great deal of effort making a polished declarative stock-and-flow simulation language before establishing whether the more radical research hypothesis works.

I would change the development strategy to prioritize experiments that could falsify the original hypothesis.

## 8. Recommended research roadmap

Rather than continue implementing language features in sequence, I would organize the next work around five experiments.

### 1. Sound variable fidelity

Run aggregate and detailed thermal models side by side. Give the aggregate model explicit error bounds. Introduce a changing environmental condition and require automatic refinement when the bounds become inadequate.

**Success:** bounded predictions, conserved quantities, credible reconstruction and measured computational savings.

### 2. Causal locality

Construct a world with thousands of mostly independent phenomena and a small, intensely active region. Implement dependency-local epochs and measure work as that region changes.

**Success:** computational cost primarily follows affected dependencies rather than total world size.

### 3. Temporal reasoning

Represent predicted event times as constrained values. Allow interactions to narrow, invalidate or replace those predictions.

**Success:** meaningful deductions about future events without having to simulate every intermediate state.

### 4. A nonphysical simulation

Implement a workshop with workers, skills, tools, resources, reservations, intentions and tasks. Use typed interactions rather than reducing everything to numeric transfers.

**Success:** the same semantic framework naturally describes physical, logistical and intentional phenomena.

### 5. Runtime unification of phenomena

Discover and instantiate a new phenomenon from partial descriptions of participants and their circumstances. Allow alternative models to be matched through the same feature-structure formalism.

**Success:** unification contributes directly to the evolving simulation rather than merely constructing it at load time.

I would also implement a minimal `EXPLAIN` facility alongside these experiments. Without provenance, it will be very difficult to understand unexpected model-selection decisions or diagnose emergent simulation behavior.

## 9. What I would change immediately

In order of priority:

| Priority | Change |
|---|---|
| P0 | Establish an independent semantic representation of phenomena and models. |
| P0 | Define model applicability, approximation guarantees and observation requirements. |
| P0 | Make candidate-state validation and commitment genuinely transactional. |
| P1 | Separate semantic state constraints from mutable values and inferred information. |
| P1 | Generalize kernel registration and remove domain-specific compiler knowledge. |
| P1 | Implement dependency-local epochs and a scale benchmark. |
| P1 | Distinguish interaction capabilities from direct cell aliases. |
| P2 | Introduce event-time constraints and runtime relational evaluation. |
| P2 | Simplify source-level authoring abstractions based on the workshop experiment. |

I would defer BEAM integration, distributed execution, sophisticated numerical libraries, additional syntax features and full computational self-hosting until the semantic architecture is clearer.

None of those technologies will resolve the fundamental questions.

---

## 10. Final assessment

The current implementation is worth preserving. In particular, I would retain the typed feature structure front end, fixed-point arithmetic, propagator network, kernel ABI, deterministic randomness, conservative scheduling principles and conservation machinery.

I would not do another wholesale rewrite.

But I would reorient the project around one principle:

**The simulation is a changing system of typed relations. The execution plan is an expendable computational representation of that system.**

This is subtly different from the architecture Quadrilateral is currently trending toward, in which the simulation is a collection of typed state containers connected to executable mechanisms.

The latter could become a very capable simulation engine. The former has the potential to become a genuinely interesting new programming model for simulation.

I think the distinction is worth defending aggressively, particularly while Quadrilateral is still young enough that its abstractions can be changed relatively inexpensively.

---

*Review scope:* I inspected the original exported conversation, the design document, the complete Fable review, the repository tree, relevant ADRs, source implementations, example programs, test definitions and open issue backlog. The reviewed `main` HEAD was [84dfeefd](https://github.com/chazu/quadrilateral/commit/84dfeefd7f89b72db04ef21c4da842df92519008), dated November 25, 2026. This was a static architectural review; network restrictions prevented cloning and independently executing the test suite. The performance concerns are therefore based on the implemented algorithms, not independently measured benchmarks. The proposed architecture and syntax are my recommendations, not existing project decisions. No repository files were modified.

---

## User — export request

can you export this entire conversation to a pdf or markdown file?
