# Observation-driven execution

Build one evaluator from a Quad relation and a set of requested Boolean fields. The unit of work is one replica of the same law. Each replica receives a command and, optionally, a reading supplied by an external producer. The reader asks for any subset of replicas at each settled boundary.

## Acceptance plan

1. Use the existing front end and exact joint projection to compile ordinary Boolean laws. Derive dependencies, predictive equivalence and recovery bounds from the declared relation. Reject missing transitions and ambiguous query definitions.
2. Implement continuous execution, incremental maintenance and deferred replay behind one signed observation stream. Explain admission and cost decisions. Never discard information needed for a later demand or for validation.
3. Compare every published tuple and transition against an independent continuous evaluator. Include branching, correlation, external readings, inadequate history, invalid evidence and switches under changing demand.
4. Measure the complete plan against fixed strategies on identical traces. Report retained state, recovery work and costs even when selection loses.

Keep this prototype separate from the production kernel interface. Replicas are independent. Coupled coordinates within each replica share one joint relation.
