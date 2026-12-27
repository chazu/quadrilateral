# When can a component hide its state?

For one boundary the answer is exact. Keep the **joint relation on the whole interface**. For later boundaries also preserve the relation to the next state or a proved quotient. The declared interface must include everything that another component can use, including identity, choices and events where relevant.

Run `make composition` to exercise the existing front end, typed ports, propagator network and [an exact evaluator](projection.c). [The checks](composition.c) keep the production implementation unchanged.

## One boundary

Let B contain the shared fields and H the private ones. Each complete tuple either satisfies the component's laws or fails. For each assignment b of B, define W(b) as the number of private assignments h satisfying those laws. A presence query only needs the predicate W(b)>0.

Two components give the same existence answers in every external context using only B exactly when their presence predicates agree. For sufficiency, join with any context on B and project the desired columns. The context never names H, so existential quantification of H commutes with that join. For necessity, a context can fix any distinguishing tuple b. This requires that the permitted contexts can test each boundary tuple. A weaker interface may admit a smaller equivalence.

When the context counts witnesses, equality of W is necessary and sufficient by the same test. The joined count sums W(b) times the context's count at b, assuming disjoint private coordinates. Counts here refer to distinct assignments, not probabilities or the number of solver derivations. If two components share a nominally private identity, move that identity into B before using the rule.

**Counterexample.** One relation requires two Booleans to agree. Another requires them to differ. Each column permits both values in both relations. Their join on the two columns is empty. Forgetting correlations can permit a commitment that neither component can jointly honor.

## Across boundaries

Treat a transition label as the entire instantaneous boundary tuple. Include the command, declared observations and every choice visible to a partner. For each fine state record all pairs (label, successor block). Include the current observation in the partition. A block is interchangeable from every member for this one-step contract precisely when all members have the same set of pairs. A difference has an immediate distinguishing test when that pair can be requested.

At stability each abstract transition lifts from every concrete member. Synchronous composition first matches boundary fields, then hides them. Since each participant can lift the matched label with the required successor block, the product can lift the step. Conversely every fine step projects. Induct to get identical finite traces and enabled joint choices. This argument assumes disjoint private states, explicit shared coordinates and exact simultaneous constraints. A loop need not have any joint solution. With branching, a mere match of trace sets is weaker than this per-member lifting criterion.

This is a form of [strong bisimulation](https://www.mcrl2.org/web/user_manual/fundamentals/labelled_transition_systems.html). It preserves possibility. To delegate an action also check the [causal contract](CAUSAL.md) with the actual choice order and authority. Matching a trace does not preserve a particular random draw or recover a particular hidden state. For that stronger obligation use [history](../observations/HISTORY.md).

## Compiling an exact query

[The source](ports.quad) declares terminals with Boolean ports and separate equality, inversion, conjunction and disjunction constraints. Connections share actual IR cells. The instance references are acyclic. The simultaneous constraints can contain cycles.

The pass uses [variable elimination](https://ics.uci.edu/~dechter/publications/r48b.pdf). Each law gives a table of zeros and ones for assignments of its distinct cells. A repeated path names one coordinate. Each cell adds a unary factor for its current domain.

1. Keep the requested cells. Choose a hidden cell whose incident tables together mention the fewest distinct cells.
2. Multiply the incident factors on compatible assignments. Sum over the two values of the hidden cell. Replace those factors with the result.
3. Repeat until only the boundary remains. Multiply the remaining factors on each requested tuple.

Each step distributes a sum past factors independent of the eliminated cell. Thus the final result is exactly W. The compiler emits a circuit of sums and products, related to [relational provenance](https://www.cs.ucdavis.edu/~green/papers/pods07.pdf). Products combine witnesses on disjoint eliminated coordinates. Sums choose one supported alternative and record its bit. This recovers one consistent assignment for each nonempty tuple. Its identity can change with the elimination order.

The table cost depends exponentially on the largest joint scope encountered. The prototype refuses scopes over eight cells, more than 60 Boolean cells or 128 propagators, kernels, models, one-way advice and unsupported operators. The state limit bounds every count by 2⁶⁰. A nine-cell clique of equalities exceeds this budget even though merging equal variables would solve it. Refusal describes this algorithm and order only. It is not a contradiction.

## Results

Generate every assignment of four law types to a ring of four terminals. Each reads its predecessor and the binary laws also read its successor. Stage every combination of false, true and unknown domains. For each store, compare the compiled projection on two adjacent terminals with all 16 assignments. Then apply every one of the 16 possible external predicates on those two ports.

| Check | Count |
|---|---:|
| Stores | 20,736 |
| No joint solution | 15,776 |
| No joint solution but the network settled without contradiction | 124 |
| Feasible but at least one settled domain was too wide | 172 |
| Exact separate marginals admitted an impossible boundary pair | 128 |
| Boundary tuples with multiple witnesses, summed over stores | 32 |
| Incorrect counts after an external predicate | 0 of 331,776 |

Every valid assignment survived propagation. Every nonempty projected row supplied a valid witness. The test also checks repeated use of the same typed port and the incompatible two-column join.

**Decision.** Keep the relational contract. Use propagation for sound narrowing. Request a joint existence proof or a witness before an exact commitment. Compile away private coordinates only at a declared boundary. For large unrestricted interactions, no bound on table width follows from typing alone.
