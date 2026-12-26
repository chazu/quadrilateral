---
status: accepted
---

# Propagation is monotonic inside an epoch, and every non-monotonic step happens at an epoch boundary

Within an epoch the network refines knowledge. Across epochs the simulation can replace state. Order independence, completeness of inference and detection of global completion are separate questions. The [finite semantics checks](../../RESEARCH.md) distinguish them.

## Decision

- An epoch is an immutable version of the authoritative state. The scheduler opens a new epoch at each boundary (ADR 0006). The epoch number is the evaluation time (ADR 0005).
- A relational propagator must be monotonic and contracting: it can only narrow a cell, and a narrower input never gives a wider output. Interval functions with outward rounding meet this rule (ADR 0001). On a finite domain, fair propagation of such operators to a fixed point gives the same result in every order (Apt, "The essence of constraint propagation", 1999). An empty domain is a contradiction, and it is a result like any other.
- These steps are non-monotonic, and they happen only at an epoch boundary:
  - Commitment of an evolution step: a value is replaced.
  - Invalidation of a prediction.
  - Selection of a model, for example the cheapest valid model.
  - Turning an "unknown" match into "no match", because that decision depends on the absence of information.
  - Retraction of an assumption.
- The scheduler runs the non-monotonic steps sequentially, in a defined order.
- Keep logical deductions separate from operational hints. The IR distinguishes one-way computations. The public `qn_compute` helper keeps an existing value on conflict. Two incompatible writers can therefore depend on registration order. Exclude those helpers from the relational theorem unless the particular use is shown safe. Custom callbacks also need an explicit monotonicity argument.
- A new epoch starts from the committed state and the schema constraints. Propagation then runs again. It can be incremental: only the propagators whose input cells changed run again.
- A world chooses how many old epochs it keeps: none, the last N, or all. Old epochs support debugging by evaluation time and, later, backward reasoning.

## Consequences

- Interval propagation can converge slowly. For example, `x = y + 1` and `y = x - 2` contradict each other, but on wide domains propagation narrows them by one quantum at a time before it finds the empty domain. Propagation therefore has a budget. A budget that stops before the fixed point gives a sound but wider result. That result depends on the agenda order, so the agenda order is defined (ADR 0004).
- A settled domain can contain unsupported values, even when no joint assignment exists. Establish feasibility separately when a decision requires a witness.
- A commutative meet permits reordering of compatible information. A parallel implementation still has to deliver every dependency update and detect completion before a decision that needs it.
- Related work: Dedalus and Bloom (deductive rules inside a timestep, inductive rules between timesteps), LVars (threshold reads and freezing), and Radul and Sussman's propagator networks.
