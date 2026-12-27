# Can the evaluator commit a witness?

A relation describes admissible histories. A live evaluator also needs a strategy for choosing rows from the information available at each boundary. Even a relation admitting every finite input word can fail this test.

Run `make causal` for [the checks](causal.c), `make interfaces` for this series, or `make test` for the complete suite. These finite safety tests build on ideas from [history determinism](https://cgi.csc.liv.ac.uk/~patrick/assets/pdf/HLT2022.pdf) and [games with incomplete information](https://www.lsv.fr/~doyen/papers/Strategy_Construction_Parity_Games_J.pdf). The experiment requires a response to every input at every step. It makes no claim about eventual progress, probabilities or simultaneous decisions.

## A relation that requires knowledge of the future

Take states start, zero and one. From start either command permits either numbered successor. A numbered state allows only the matching command. It can again choose either numbered successor. Every finite command word from start has a path. Choose at each step the state matching the next command. But any committed first choice can be defeated by the second command.

For a fully informed evaluator that owns the entire choice, let W start with all states. Keep x when for every input u there is some successor in W. Repeat until stable. This is the greatest set closed under such a strategy. At stability choose any certified successor for each input. This stays in W by induction. Conversely the first removal means an input cannot be answered at all. In round j an input forces every choice into an earlier removal, so no strategy survives j more steps. A bounded evaluation budget does not change the meaning of this test.

[The enumerator](causal.c) covers all 2¹⁸ relations on three states with two inputs and every initial state. It checks the fixed point against explicit deterministic choices on every nonempty closed region. Each successful choice certifies every superset of its rows. A separate search follows candidate sets to find an input word with no path. The empty set witnesses failure. Exhausting the reachable sets decides all finite lengths.

| Obligation | Starts satisfying it out of 786,432 |
|---|---:|
| Every finite command sequence admits a path | 503,697 |
| A causal strategy can commit a successor forever | 499,107 |
| Only the first property holds | 4,590 |

The longest shortest rejected word had length four. A speculative evaluator may keep alternatives until a later observation. Publishing a fact that differs across those alternatives commits to a choice.

## Who chooses, and who knows?

Use the [original binary row universe](../observations/README.md) with x, command u, successor y and output e. Consider an evaluator that can choose e. Another participant may choose any compatible successor.

Suppose the evaluator knows x at every step. Keep x when each u admits an e with a nonempty successor set entirely inside W. Merely finding one good successor gives the evaluator authority that it might lack.

Suppose the reader knows only the initial state, inputs and chosen outputs. It keeps a belief B, the set of possible states. It may choose e only if every member of B permits it under u. The next belief is the union of their compatible successors. Apply the same greatest fixed point to nonempty beliefs using this rule. The belief represents exactly the paths consistent with the public history. Removing a belief means some legal input defeats every output, now or through a previously removed belief. A strategy at the fixed point needs only the current belief and command. A richer sensor would partition the successors by its readings.

The test enumerates all 65,536 relations and both known starts. It also starts with both states possible. It checks belief decisions against all 64 policies mapping three beliefs and two commands to a bit. The policy checker scans raw rows and explores reachable beliefs.

| Rights and evidence | Successful known starts out of 131,072 |
|---|---:|
| Choose the entire row, see the state | 110,178 |
| Choose only the output, see the state | 104,288 |
| Choose only the output, retain public history | 94,352 |

Of the last group, 3,168 require memory. For example, let the successor equal the command and the output equal the old state. Remember the last command after the first step. No command-only policy works. With both states initially possible, only 42,849 of 65,536 relations admit a public strategy.

**Decision for Quadrilateral.** Use one relation for admissibility and bidirectional queries. A kernel that commits must additionally declare its input assumptions, reading rights and choice authority. Require a strategy only over the admissible input language. An environment contract can restrict that language by adding its own state. An unknown branch can remain existential in an explanation. A strategy cannot assume control over it. Refuse an uncovered commitment or obtain more evidence.
